// File/layer: core/src/request/request_conversation.h | internal, C++17, Qt-free,
//             every platform, header-only
// Testing: UNIT: ConversationSessionTest (test_core)
//
// A requesting worker's half of a bound session (conversation_bind.h):
// the calls each of the three workers makes on its engine, on its own
// thread, beside its clears and talks. Nothing here locks but the
// support mutex for a publish, and nothing waits.
//
//   ecuio_conversations_start  once before the loop: a bound channel's
//                              built-in ?session=03 step is undone, its
//                              module's begin decides
//   ecuio_conversations_frame  after ecuio_engine_on_frame
//   ecuio_step_conversations   once a pass: the caller's word, the step,
//                              the settle, the publish
//   ecuio_conversations_next_us   bounds the worker's wait
//   ecuio_conversations_end    at the close, before the engine's 10 01
//
// A run of the plugin's operation (request_operation.h) is stepped from
// the same calls, after the conversations: no worker's source names it.

#ifndef ECUIO_REQUEST_CONVERSATION_H
#define ECUIO_REQUEST_CONVERSATION_H

#include "conversation_bind.h"
#include "conversation_publish.h"
#include "request_did_read.h"
#include "request_monitor_read.h"
#include "request_raw.h"
#include "request_engine.h"
#include "request_operation.h"
#include "session.h"

#include <chrono>
#include <cstdint>
#include <mutex>

/* Each begin goes before the first request: no DID ahead of its 10 03 */
inline void ecuio_conversations_start(ecuio_session_t* s,
                                      ecuio_request_engine* e, int64_t now_us)
{
    for (uint32_t c = 0; c < e->chan_count && c < ECUIO_MAX_CHANNELS; ++c) {
        e->chans[c].part_written = ((s->part_written.load() >> c) & 1u) != 0;
    }
    ecuio_session_talk* t = s->talk.get();
    for (uint32_t k = 0; t != nullptr && k < t->count; ++k) {
        const uint32_t c = t->bound[k].conversation.channel;
        if (c < e->chan_count) {
            t->bound[k].talk_bound.store(ecuio_engine_talk_bound(e, c));
            t->bound[k].write_bound.store(
                e->chans[c].functional ? 0u : e->write_max);
        }
        const bool entering =
            c < e->chan_count && e->chans[c].session_entries == 0 &&
            e->chans[c].session_step == ECUIO_SESSION_STATE_ENTERING;
        if (entering) {
            ecuio_engine_session_step(e->chans[c],
                                      ECUIO_SESSION_STATE_NOT_ASKED);
        }
        ecuio_conversation_begin(&t->bound[k].conversation, e, now_us);
        const ecuio_conversation_state after =
            t->bound[k].conversation.report.state;
        if (entering && e->chans[c].session_step == ECUIO_SESSION_STATE_NOT_ASKED &&
            (after == ecuio_conversation_state::declined ||
             after == ecuio_conversation_state::faulted)) {
            ecuio_engine_session_step(e->chans[c],
                                      ECUIO_SESSION_STATE_ENTERING);
        }
    }
}

inline void ecuio_conversations_frame(ecuio_session_t* s,
                                      const ecuio_request_engine* e, uint32_t c,
                                      const uint8_t* bytes, uint32_t len)
{
    if (ecuio_bound_channel* b = ecuio_bound_channel_of(s, c)) {
        ecuio_conversation_frame(&b->conversation, e, bytes, len);
    }
    ecuio_operation::on_frame(s, e, c, bytes, len);
    ecuio_did_read_frame(s, e, c, bytes, len);
    ecuio_raw_frame(s, e, c, bytes, len);
    ecuio_monitor_read_frame(s, e, c, bytes, len);
}

/* The store's counts the unlock caller handed over, to the machine */
inline void ecuio_conversation_restore(ecuio_bound_channel& b, int64_t now_us)
{
    const uint32_t seq = b.restore_seq.load(std::memory_order_acquire);
    if (seq == b.restore_seen) {
        return;
    }
    b.restore_seen = seq;
    ecuio_security::module_access& a = b.conversation.access;
    for (uint32_t k = 0; k < a.count; ++k) {
        (void)ecuio_security::restore_level(a, k, b.restore_failed[k],
                                            b.restore_last_utc[k],
                                            b.restore_utc, now_us);
    }
}

/* One bound channel's pass: the word taken, the step */
inline void ecuio_step_one(ecuio_session_t* s, ecuio_session_talk& t,
                           ecuio_bound_channel& b, ecuio_request_engine* e,
                           int64_t now_us)
{
    ecuio_conversation& v = b.conversation;
    b.functional.store(ecuio_engine_functional_session(e),
                       std::memory_order_relaxed);
    ecuio_conversation_restore(b, now_us);
    const uint32_t seq = b.word_seq.load(std::memory_order_acquire);
    if (seq != b.word_seen) {
        b.word_seen = seq;
        const uint8_t level = b.word_level.load(std::memory_order_relaxed);
        if (ecuio_conversation_unlock(&v, level)) {
            b.word_taken = level;
        } else {
            v.report.level = level; /* not talking: the word ends here */
            v.report.unlock = ecuio_unlock_state::refused;
            if (!v.word) {
                v.report.nrc = 0;
            }
            ++v.report.words_ended;
        }
    }
    ecuio_conversation_step(&v, e, now_us);
    ecuio_conversation_publish(s, t, b, now_us);
}

// trap: a call's budget bounds one call, not 32 channels' steps; a pass past this leaves the rest to the next, which starts with them
constexpr int64_t ECUIO_CONVERSATION_PASS_US = 20000;

inline void ecuio_step_conversations(
    ecuio_session_t* s, ecuio_request_engine* e, int64_t now_us,
    int64_t pass_cap_us = ECUIO_CONVERSATION_PASS_US)
{
    ecuio_operation::take_armed(s, e, now_us);
    ecuio_session_talk* t = s->talk.get();
    if (t != nullptr && t->count > 0) {
        const auto began = std::chrono::steady_clock::now();
        const uint32_t n = t->count;
        uint32_t k = t->resume < n ? t->resume : 0;
        t->resume = 0;
        for (uint32_t i = 0; i < n; ++i, k = (k + 1) % n) {
            ecuio_step_one(s, *t, t->bound[k], e, now_us);
            const int64_t spent_us =
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - began)
                    .count();
            if (i + 1 < n && spent_us >= pass_cap_us) {
                t->resume = (k + 1) % n;
                break;
            }
        }
    }
    ecuio_operation::on_pass(s, e, now_us);
}

/* The wait until the next conversation's step, from now_us (INT64_MAX
 * for none): a word waiting is now */
inline int64_t ecuio_conversations_next_us(ecuio_session_t* s,
                                           const ecuio_request_engine* e,
                                           int64_t now_us)
{
    int64_t next = ecuio_operation::wait_us(s, e, now_us);
    ecuio_session_talk* t = s->talk.get();
    for (uint32_t k = 0; t != nullptr && k < t->count; ++k) {
        const ecuio_bound_channel& b = t->bound[k];
        if (b.word_seq.load(std::memory_order_acquire) != b.word_seen) {
            return 0;
        }
        const int64_t at =
            ecuio_conversation_next_us(&b.conversation, e, now_us);
        if (at != INT64_MAX && at - now_us < next) {
            next = at > now_us ? at - now_us : 0;
        }
    }
    return next;
}

/* Each module's end, while its channel's session still stands (the
 * engine's 10 01 comes after): the report says ended */
inline void ecuio_conversations_end(ecuio_session_t* s, ecuio_request_engine* e)
{
    ecuio_operation::on_close(s, e);
    ecuio_session_talk* t = s->talk.get();
    for (uint32_t k = 0; t != nullptr && k < t->count; ++k) {
        ecuio_bound_channel& b = t->bound[k];
        const uint32_t c = b.conversation.channel;
        b.ended_in_session =
            c < e->chan_count &&
            e->chans[c].session_step == ECUIO_SESSION_STATE_ENTERED;
        const uint32_t seq = b.word_seq.load(std::memory_order_acquire);
        if (seq != b.word_seen) {
            b.word_seen = seq;
            ecuio_conversation_report& r = b.conversation.report;
            if (!b.conversation.word) {
                b.word_taken = b.word_level.load(std::memory_order_relaxed);
                r.level = b.word_taken;
            }
            r.unlock = ecuio_unlock_state::ended;
            r.nrc = 0;
            ++r.words_ended;
        }
        ecuio_conversation_end(&b.conversation);
        if (b.conversation.report.words_ended != b.ends_seen) {
            /* a word a run owed and dropped at the close: its settle */
            b.ends_seen = b.conversation.report.words_ended;
            ecuio_conversation_settle(*t, b);
        }
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        b.published = b.conversation.report;
        ++b.generation;
    }
}

#endif /* ECUIO_REQUEST_CONVERSATION_H */
