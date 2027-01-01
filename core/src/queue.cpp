// File/layer: core/src/queue.cpp | C++17, Qt-free
// Testing: UNIT: QueueTest (test_core); c_abi, c_abi_shared
//
// ecuio/queue.h (ADR-0053, its appendix "the pull queue as
// built"): a ring of fixed slots made at open, so the worker's copy never
// allocates. The worker copies under the queue's mutex and notifies only
// when a reader waits; a reader copies out in chunks, the mutex let go
// between them, so a large read never holds the worker up for long. A
// full ring drops its oldest entry.

#include "ecuio/queue.h"
#include "ecuio/internal.h" /* ecuio_queue_test_waiting */

#include "error_detail.h"
#include "pull_queue.h"
#include "session.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <new>
#include <thread>

namespace {

/* Entries a reader copies out per hold of the mutex: about 130 KB of
 * frames, 40 KB of values */
constexpr uint32_t kFrameChunk = 32;
constexpr uint32_t kValueChunk = 256;

} // namespace

struct ecuio_queue {
    uint32_t kind = 0;
    uint32_t capacity = 0;
    std::shared_ptr<ecuio_queue_link> link;
    std::unique_ptr<ecuio_frame_t[]> frames;
    std::unique_ptr<ecuio_queue_value_t[]> values;
    std::unique_ptr<ecuio_condition_event_t[]> events;
    std::unique_ptr<ecuio_check_finding_t[]> findings;

    std::mutex m;
    std::condition_variable cv;
    uint32_t head = 0; /* the oldest entry's slot */
    uint32_t size = 0; /* entries waiting */
    uint64_t dropped = 0;
    uint32_t waiting = 0; /* readers waiting for an entry */
    uint32_t readers = 0; /* reads under way */
    bool ended = false;   /* the session has closed */
    bool stream_ended = false; /* a replay has played its last frame */
    bool closing = false; /* ecuio_queue_close has begun */

    /* The slot the next entry goes in, the oldest dropped when full */
    uint32_t take_slot()
    {
        if (size == capacity) {
            head = (head + 1) % capacity;
            --size;
            ++dropped;
        }
        return (head + size++) % capacity;
    }

    void wake_readers(std::unique_lock<std::mutex>& lock)
    {
        const bool wake = waiting > 0;
        lock.unlock();
        if (wake) {
            cv.notify_all();
        }
    }
};

namespace {

void copy_frame(ecuio_frame_t& to, const ecuio_frame_t& from)
{
    const uint32_t length =
        (std::min)(uint32_t{from.data_length}, ECUIO_FRAME_DATA_MAX);
    to.timestamp_us = from.timestamp_us;
    to.arbitration_id = from.arbitration_id;
    to.channel_id = from.channel_id;
    to.data_length = static_cast<uint16_t>(length);
    std::memcpy(to.data, from.data, length);
    to.flags = from.flags;
    to.reserved = from.reserved;
}

void copy_value(ecuio_queue_value_t& to, const ecuio_value_batch_t& batch,
                const ecuio_value_t& v)
{
    to.timestamp_us = batch.timestamp_us;
    to.arbitration_id = batch.arbitration_id;
    to.signal_id = v.signal_id;
    to.kind = v.kind;
    to.flags = 0;
    to.value = v.value;
    to.reserved = 0;
    uint32_t length = 0;
    if (v.text != nullptr) {
        length = v.text_len;
        if (length > ECUIO_QUEUE_TEXT_MAX - 1) {
            length = ECUIO_QUEUE_TEXT_MAX - 1;
            to.flags |= ECUIO_QUEUE_VALUE_TEXT_CUT;
        }
        std::memcpy(to.text, v.text, length);
    }
    to.text_len = length;
    /* The NUL and past it zero, so no older entry's text shows */
    std::memset(to.text + length, 0, ECUIO_QUEUE_TEXT_MAX - length);
}

/* One read, either kind: waits for the first entry, then copies out in
 * chunks through `copy(slot, out index)` */
template <typename Copy>
ecuio_status_t read_queue(ecuio_queue_t* q, uint32_t capacity, uint32_t chunk,
                          uint32_t* count, uint64_t* dropped,
                          uint32_t timeout_ms, Copy copy)
{
    *count = 0;
    std::unique_lock<std::mutex> lock(q->m);
    ++q->readers;
    if (q->size == 0 && timeout_ms > 0 && !q->ended && !q->closing &&
        !q->stream_ended) {
        const auto until = std::chrono::steady_clock::now() +
                           std::chrono::milliseconds(timeout_ms);
        ++q->waiting;
        q->cv.wait_until(lock, until, [q] {
            return q->size > 0 || q->ended || q->closing || q->stream_ended;
        });
        --q->waiting;
    }
    uint32_t taken = 0;
    while (taken < capacity && q->size > 0 && !q->closing) {
        const uint32_t n = (std::min)({chunk, capacity - taken, q->size});
        for (uint32_t i = 0; i < n; ++i) {
            copy(q->head, taken + i);
            q->head = (q->head + 1) % q->capacity;
            --q->size;
        }
        taken += n;
        if (taken < capacity && q->size > 0) {
            /* Let the worker in between chunks */
            lock.unlock();
            lock.lock();
        }
    }
    *count = taken;
    *dropped = q->dropped;
    const ecuio_status_t rc = taken > 0         ? ECUIO_OK
                              : q->stream_ended ? ECUIO_ERR_STREAM_ENDED
                              : q->ended || q->closing
                                  ? ECUIO_ERR_SESSION_CLOSED
                                  : ECUIO_OK;
    --q->readers;
    /* The last read out of a closing queue wakes the close while holding the
     * mutex, so the close can't free the queue before the release below */
    if (q->closing && q->readers == 0) {
        q->cv.notify_all();
    }
    return rc;
}

} // namespace

void ecuio_queue_put_frame(ecuio_queue_t* q, const ecuio_frame_t* frame)
{
    std::unique_lock<std::mutex> lock(q->m);
    copy_frame(q->frames[q->take_slot()], *frame);
    q->wake_readers(lock);
}

void ecuio_queue_put_values(ecuio_queue_t* q, const ecuio_value_batch_t* batch)
{
    std::unique_lock<std::mutex> lock(q->m);
    for (uint32_t i = 0; i < batch->count; ++i) {
        copy_value(q->values[q->take_slot()], *batch, batch->values[i]);
    }
    q->wake_readers(lock);
}

void ecuio_queue_detach(ecuio_queue_link& link)
{
    std::lock_guard<std::mutex> g(link.m);
    ecuio_queue_t* q = link.active.exchange(nullptr, std::memory_order_seq_cst);
    while (link.pins.load(std::memory_order_acquire) != 0) {
        std::this_thread::yield();
    }
    if (q == nullptr) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(q->m);
        q->ended = true;
    }
    q->cv.notify_all();
}

void ecuio_queue_end_all(ecuio_session_t* session)
{
    for (uint32_t i = 0; i < session->queue_count; ++i) {
        ecuio_queue_link& link = *session->queues[i];
        ecuio_queue_t* q = ecuio_queue_pin(link);
        if (q == nullptr) {
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(q->m);
            q->stream_ended = true;
        }
        q->cv.notify_all(); /* pinned: the queue can't be freed yet */
        ecuio_queue_unpin(link);
    }
}

void ecuio_queue_put_conditions(ecuio_queue_t* q,
                                const ecuio_condition_event_t* events,
                                uint32_t count)
{
    std::unique_lock<std::mutex> lock(q->m);
    for (uint32_t i = 0; i < count; ++i) {
        q->events[q->take_slot()] = events[i];
    }
    q->wake_readers(lock);
}

void ecuio_queue_put_checks(ecuio_queue_t* q,
                            const ecuio_check_finding_t* findings,
                            uint32_t count)
{
    std::unique_lock<std::mutex> lock(q->m);
    for (uint32_t i = 0; i < count; ++i) {
        q->findings[q->take_slot()] = findings[i];
    }
    q->wake_readers(lock);
}

static ecuio_status_t read_args(const ecuio_queue_t* queue, uint32_t kind,
                                const void* out, uint32_t capacity,
                                const uint32_t* count, const uint64_t* dropped)
{
    if (queue == nullptr || out == nullptr || count == nullptr ||
        dropped == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    return capacity == 0 || queue->kind != kind ? ECUIO_ERR_INVALID_ARGUMENT
                                                : ECUIO_OK;
}

extern "C" {

ecuio_status_t ecuio_queue_open(ecuio_session_t* session, uint32_t kind,
                                uint32_t capacity, ecuio_queue_t** out)
{
    ecuio_detail_clear();
    if (out != nullptr) {
        *out = nullptr;
    }
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    const uint32_t ceiling =
        kind == ECUIO_QUEUE_FRAMES       ? ECUIO_QUEUE_MAX_FRAMES
        : kind == ECUIO_QUEUE_VALUES     ? ECUIO_QUEUE_MAX_VALUES
        : kind == ECUIO_QUEUE_CONDITIONS ? ECUIO_QUEUE_MAX_CONDITIONS
        : kind == ECUIO_QUEUE_CHECKS     ? ECUIO_QUEUE_MAX_CHECKS
                                         : 0;
    if (ceiling == 0 || capacity == 0 || capacity > ceiling ||
        session->started ||
        session->queue_count >= ECUIO_QUEUE_MAX_PER_SESSION) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    std::unique_ptr<ecuio_queue_t> q(new (std::nothrow) ecuio_queue_t);
    if (q == nullptr) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    q->kind = kind;
    q->capacity = capacity;
    if (kind == ECUIO_QUEUE_FRAMES) {
        q->frames.reset(new (std::nothrow) ecuio_frame_t[capacity]);
    } else if (kind == ECUIO_QUEUE_VALUES) {
        q->values.reset(new (std::nothrow) ecuio_queue_value_t[capacity]);
    } else if (kind == ECUIO_QUEUE_CONDITIONS) {
        q->events.reset(new (std::nothrow) ecuio_condition_event_t[capacity]);
    } else {
        q->findings.reset(new (std::nothrow) ecuio_check_finding_t[capacity]);
    }
    if (q->frames == nullptr && q->values == nullptr && q->events == nullptr &&
        q->findings == nullptr) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    try {
        q->link = std::make_shared<ecuio_queue_link>();
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    q->link->kind = kind;
    q->link->active.store(q.get());
    session->queues[session->queue_count++] = q->link;
    if (kind == ECUIO_QUEUE_VALUES) {
        ++session->value_queues;
    }
    *out = q.release();
    return ECUIO_OK;
}

ecuio_status_t ecuio_queue_read_frames(ecuio_queue_t* queue, ecuio_frame_t* out,
                                       uint32_t capacity, uint32_t* count,
                                       uint64_t* dropped, uint32_t timeout_ms)
{
    ecuio_detail_clear();
    if (const ecuio_status_t bad =
            read_args(queue, ECUIO_QUEUE_FRAMES, out, capacity, count, dropped);
        bad != ECUIO_OK) {
        return bad;
    }
    return read_queue(queue, capacity, kFrameChunk, count, dropped, timeout_ms,
                      [queue, out](uint32_t slot, uint32_t at) {
                          const ecuio_frame_t& from = queue->frames[slot];
                          copy_frame(out[at], from);
                          std::memset(out[at].data + from.data_length, 0,
                                      ECUIO_FRAME_DATA_MAX - from.data_length);
                      });
}

ecuio_status_t ecuio_queue_read_values(ecuio_queue_t* queue,
                                       ecuio_queue_value_t* out,
                                       uint32_t capacity, uint32_t* count,
                                       uint64_t* dropped, uint32_t timeout_ms)
{
    ecuio_detail_clear();
    if (const ecuio_status_t bad =
            read_args(queue, ECUIO_QUEUE_VALUES, out, capacity, count, dropped);
        bad != ECUIO_OK) {
        return bad;
    }
    return read_queue(queue, capacity, kValueChunk, count, dropped, timeout_ms,
                      [queue, out](uint32_t slot, uint32_t at) {
                          out[at] = queue->values[slot];
                      });
}

ecuio_status_t ecuio_queue_read_conditions(ecuio_queue_t* queue,
                                           ecuio_condition_event_t* out,
                                           uint32_t capacity, uint32_t* count,
                                           uint64_t* dropped,
                                           uint32_t timeout_ms)
{
    ecuio_detail_clear();
    if (const ecuio_status_t bad = read_args(queue, ECUIO_QUEUE_CONDITIONS, out,
                                             capacity, count, dropped);
        bad != ECUIO_OK) {
        return bad;
    }
    return read_queue(queue, capacity, kValueChunk, count, dropped, timeout_ms,
                      [queue, out](uint32_t slot, uint32_t at) {
                          out[at] = queue->events[slot];
                      });
}

ecuio_status_t ecuio_queue_read_checks(ecuio_queue_t* queue,
                                       ecuio_check_finding_t* out,
                                       uint32_t capacity, uint32_t* count,
                                       uint64_t* dropped, uint32_t timeout_ms)
{
    if (const ecuio_status_t bad =
            read_args(queue, ECUIO_QUEUE_CHECKS, out, capacity, count, dropped);
        bad != ECUIO_OK) {
        return bad;
    }
    return read_queue(queue, capacity, kValueChunk, count, dropped, timeout_ms,
                      [queue, out](uint32_t slot, uint32_t at) {
                          out[at] = queue->findings[slot];
                      });
}

#ifdef ECUIO_TEST_SEAMS
uint32_t ecuio_queue_test_waiting(ecuio_queue_t* queue)
{
    std::lock_guard<std::mutex> lock(queue->m);
    return queue->waiting;
}
#endif

void ecuio_queue_close(ecuio_queue_t* queue)
{
    if (queue == nullptr) {
        return;
    }
    /* Off the session first: once the pins are gone the worker can't
     * reach it */
    {
        std::lock_guard<std::mutex> g(queue->link->m);
        queue->link->active.exchange(nullptr, std::memory_order_seq_cst);
        while (queue->link->pins.load(std::memory_order_acquire) != 0) {
            std::this_thread::yield();
        }
    }
    /* Then the reads under way: each returns, the last one wakes us */
    {
        std::unique_lock<std::mutex> lock(queue->m);
        queue->closing = true;
        queue->cv.notify_all();
        queue->cv.wait(lock, [queue] { return queue->readers == 0; });
    }
    delete queue;
}

} // extern "C"
