// File/layer: core/src/core_dispatch.cpp | C++17, Qt-free, CI-validated headless build
// Testing: UNIT: CoreTest, ConditionSessionTest (test_core)

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "access_cut.h"
#include "conversation_bind.h"
#include "session.h"
#include "core_callbacks.h"
#include "condition_eval.h"
#include "core_checks.h"
#include "probes.h"
#include "test_hook.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>
#include <utility>

namespace {
/* ecuio_session_test_after_dispatch_takes's (internal.h) */
ecuio_seam::hook g_after_dispatch_takes;

template <typename Callback>
ecuio_status_t listen(ecuio_session_t* session, Callback callback,
                      void* user_data)
{
    if (session == nullptr || callback == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    return session->listeners.add(callback, user_data);
}

template <typename Callback>
ecuio_status_t unlisten(ecuio_session_t* session, Callback callback,
                        void* user_data)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    session->listeners.remove(callback, user_data);
    return ECUIO_OK;
}
} // namespace

extern "C" {

ecuio_status_t ecuio_register_frame_callback(ecuio_session_t* session,
                                             ecuio_frame_callback_t callback,
                                             void* user_data)
{
    return listen(session, callback, user_data);
}

ecuio_status_t ecuio_unregister_frame_callback(ecuio_session_t* session,
                                               ecuio_frame_callback_t callback,
                                               void* user_data)
{
    return unlisten(session, callback, user_data);
}

ecuio_status_t ecuio_register_values_callback(
    ecuio_session_t* session,
    ecuio_values_callback_t callback,
    void* user_data)
{
    return listen(session, callback, user_data);
}

ecuio_status_t ecuio_unregister_values_callback(
    ecuio_session_t* session,
    ecuio_values_callback_t callback,
    void* user_data)
{
    return unlisten(session, callback, user_data);
}

#ifdef ECUIO_TEST_SEAMS
void ecuio_session_test_after_dispatch_takes(void (*hook)(void* user),
                                             void* user)
{
    g_after_dispatch_takes.set(hook, user);
}
#endif

ecuio_status_t
ecuio_register_conditions_callback(ecuio_session_t* session,
                                   ecuio_conditions_callback_t callback,
                                   void* user_data)
{
    return listen(session, callback, user_data);
}

ecuio_status_t
ecuio_unregister_conditions_callback(ecuio_session_t* session,
                                     ecuio_conditions_callback_t callback,
                                     void* user_data)
{
    return unlisten(session, callback, user_data);
}

ecuio_status_t ecuio_register_checks_callback(ecuio_session_t* session,
                                              ecuio_checks_callback_t callback,
                                              void* user_data)
{
    return listen(session, callback, user_data);
}

ecuio_status_t ecuio_unregister_checks_callback(
    ecuio_session_t* session, ecuio_checks_callback_t callback, void* user_data)
{
    return unlisten(session, callback, user_data);
}

namespace {

/* The worker's, last: what a frame or a link change changed among the
 * conditions, into the states for the attach they still belong to, then
 * the callbacks and queues */
void deliver_condition_events(ecuio_session_t* session,
                              const ecuio_condition_eval& conditions,
                              uint32_t changed)
{
    if (changed == 0) {
        return;
    }
    const ecuio_condition_event_t* events = conditions.events.data();
    session->condition_states.put_changed(conditions, changed);
    /* Their list is taken only by a call that changed something, so a
     * frame with no event pays nothing for it */
    snapshot_of<ecuio_conditions_callback_t> changes;
    const bool changes_taken =
        session->listeners.take_condition_callbacks(changes);
    if (changes_taken) {
        for (size_t i = 0; i < changes.size(); ++i) {
            changes[i].first(events, changed, changes[i].second);
        }
    }
    for (uint32_t i = 0; i < session->queue_count; ++i) {
        ecuio_queue_link& q = *session->queues[i];
        if (q.kind == ECUIO_QUEUE_CONDITIONS) {
            if (ecuio_queue_t* queue = ecuio_queue_pin(q)) {
                ecuio_queue_put_conditions(queue, events, changed);
                ecuio_queue_unpin(q);
            }
        }
    }
}

void hand_out_frame(ecuio_session_t* session, const ecuio_frame_t* frame,
                    const snapshot_of<ecuio_frame_callback_t>& frames,
                    bool frames_taken)
{
    if (frames_taken) {
        for (size_t i = 0; i < frames.size(); ++i) {
            frames[i].first(frame, frames[i].second);
        }
    }
    for (uint32_t i = 0; i < session->queue_count; ++i) {
        ecuio_queue_link& q = *session->queues[i];
        if (q.kind == ECUIO_QUEUE_FRAMES) {
            if (ecuio_queue_t* queue = ecuio_queue_pin(q)) {
                ecuio_queue_put_frame(queue, frame);
                ecuio_queue_unpin(q);
            }
        }
    }
}

void hand_out_cut(ecuio_session_t* session, const ecuio_frame_t* frame,
                  const snapshot_of<ecuio_frame_callback_t>& frames,
                  bool frames_taken)
{
    ecuio_frame_t cut = *frame;
    const size_t kept =
        ecuio_capture_kept(cut.data, cut.data_length, cut.flags);
    std::fill(cut.data + kept, cut.data + cut.data_length, uint8_t{0});
    cut.flags |= ECUIO_FRAME_FLAG_ACCESS_CUT;
    hand_out_frame(session, &cut, frames, frames_taken);
}

void judge_taken(ecuio_session_t* session, ecuio_condition_eval* conditions,
                 bool at_frame, bool set_took, const ecuio_live_check* check,
                 bool check_took)
{
    if (conditions == nullptr) {
        return;
    }
    if (at_frame && set_took) {
        conditions->set_link(session->last_error.load());
    }
    if (set_took || check_took) {
        ecuio_check_seed(*conditions, check);
    }
}

bool must_decode(const ecuio_session_t* session, bool want_values,
                 const ecuio_recorder_t* recorder,
                 const ecuio_condition_eval* conditions)
{
    return want_values || recorder != nullptr || conditions != nullptr ||
           !session->decoder.past.empty();
}

} // namespace

void ecuio_session_dispatch_callbacks(
    ecuio_session_t* session,
    const ecuio_frame_t* frame)
{
    if (session == nullptr || frame == nullptr) {
        return;
    }
    if (session->closed.load() ||
        !ecuio_kline_agrees(frame->arbitration_id, frame->flags)) {
        return;
    }
    ECUIO_PROBE5(frame, session, frame->arbitration_id, frame->flags,
                 frame->data_length, frame->timestamp_us);

    /* A recording's time, read before any callback (ADR-0049);
     * a recorder attaches at any time (ADR-0056), so the zero is
     * read once it is pinned below: one that comes or goes meanwhile lends
     * its zero to no other's frame */
    ecuio_record_link* link = session->record_link.get();
    uint64_t now = link->active.load(std::memory_order_relaxed) != nullptr
                       ? ecuio_record_clock_us()
                       : 0;

    /* The lists as they stand when the frame arrives, and the set to
     * judge it by: one attached since the last frame is taken here */
    snapshot_of<ecuio_frame_callback_t> frames;
    snapshot_of<ecuio_values_callback_t> values;
    bool frames_taken = false;
    bool values_taken = false;
    bool took = false;
    bool check_took = false;
    ecuio_live_check* check = nullptr;
    ecuio_condition_eval* conditions = session->listeners.take_for_frame(
        frames, frames_taken, values, values_taken, took, check, check_took);
    judge_taken(session, conditions, true, took, check, check_took);
    g_after_dispatch_takes.call();

    const bool cut = ecuio_session_cuts_frame(session, frame);
    if (cut) {
        hand_out_cut(session, frame, frames, frames_taken);
    } else {
        hand_out_frame(session, frame, frames, frames_taken);
    }

    /* Then the frame's values (ADR-0024), decoded for a values consumer,
     * a recording (frame and values one record) or the conditions */
    const bool want_values =
        (values_taken && values.size() > 0) || session->value_queues > 0;
    ecuio_recorder_t* recorder = ecuio_record_pin(*link);
    if (!must_decode(session, want_values, recorder, conditions)) {
        if (check != nullptr) {
            ecuio_check_frame(session, *check, nullptr, *frame);
            ecuio_check_deliver(session, *check);
        }
        return;
    }
    const uint32_t count = session->decoder.decode(frame);
    /* A recording begun after the set judged frames starts from the states
     * they left: taken before this frame moves them */
    if (recorder != nullptr && conditions != nullptr) {
        ecuio_recorder_hold_states(recorder, *conditions);
    }
    if (check != nullptr) {
        ecuio_check_frame(session, *check, conditions, *frame);
    }
    const uint32_t changed =
        conditions != nullptr
            ? conditions->judge(frame->timestamp_us,
                                session->decoder.values.data(), count)
            : 0;
    if (recorder != nullptr) {
        now = now != 0 ? now : ecuio_record_clock_us(); /* attached since */
        const uint64_t zero = link->zero_us.load(std::memory_order_relaxed);
        const uint64_t host_us = now > zero ? now - zero : 0;
        ecuio_recorder_put_frame(
            recorder, host_us, frame, session->decoder.values.data(), count,
            changed > 0 ? conditions->events.data() : nullptr, changed,
            conditions != nullptr ? conditions->generation : 0, cut);
        ecuio_record_unpin(*link);
    }
    if (want_values && count > 0) {
        ecuio_value_batch_t batch{};
        batch.timestamp_us = frame->timestamp_us;
        batch.arbitration_id = frame->arbitration_id;
        batch.count = count;
        batch.values = session->decoder.values.data();
        if (values_taken) {
            for (size_t i = 0; i < values.size(); ++i) {
                values[i].first(&batch, values[i].second);
            }
        }
        for (uint32_t i = 0; i < session->queue_count; ++i) {
            ecuio_queue_link& q = *session->queues[i];
            if (q.kind == ECUIO_QUEUE_VALUES) {
                if (ecuio_queue_t* queue = ecuio_queue_pin(q)) {
                    ecuio_queue_put_values(queue, &batch);
                    ecuio_queue_unpin(q);
                }
            }
        }
    }

    /* A signal's first sample since the attach: the terms sampled, for
     * the states' getter, while the attach is still the newest */
    if (conditions != nullptr &&
        conditions->first_samples != conditions->first_samples_published) {
        conditions->first_samples_published = conditions->first_samples;
        session->condition_states.put_sampled(*conditions);
    }
    if (conditions != nullptr) {
        deliver_condition_events(session, *conditions, changed);
    }
    if (check != nullptr) {
        ecuio_check_deliver(session, *check);
    }
}

int ecuio_session_conditions_waiting(const ecuio_session_t* session)
{
    return session != nullptr && session->listeners.waiting() ? 1 : 0;
}

void ecuio_session_dispatch_link(ecuio_session_t* session, int32_t state,
                                 uint64_t timestamp_us)
{
    if (session == nullptr || session->closed.load()) {
        return;
    }
    ecuio_live_check* check = nullptr;
    bool took = false;
    bool check_took = false;
    ecuio_condition_eval* conditions =
        session->listeners.take_for_link(check, took, check_took);
    judge_taken(session, conditions, false, took, check, check_took);
    const bool judged = conditions != nullptr &&
                        (!conditions->link_terms.empty() ||
                         (check != nullptr && conditions->check_kinds != 0));
    if (!judged) {
        if (check != nullptr) {
            ecuio_check_link(session, *check, nullptr, timestamp_us);
            ecuio_check_deliver(session, *check);
        }
        return;
    }
    /* The link line went in first (link_set_state), then its events: a
     * recording holds what the conditions did after what the link did */
    ecuio_record_link* link = session->record_link.get();
    ecuio_recorder_t* recorder = ecuio_record_pin(*link);
    if (recorder != nullptr) {
        ecuio_recorder_hold_states(recorder, *conditions);
    }
    if (check != nullptr) {
        conditions->at_link = 1;
        ecuio_check_link(session, *check, conditions, timestamp_us);
    }
    const uint32_t changed = conditions->judge_link(timestamp_us, state);
    if (recorder != nullptr) {
        const uint64_t now = ecuio_record_clock_us();
        const uint64_t zero = link->zero_us.load(std::memory_order_relaxed);
        ecuio_recorder_put_events(
            recorder, now > zero ? now - zero : 0, conditions->newest_us,
            conditions->events.data(), changed, conditions->generation);
        ecuio_record_unpin(*link);
    }
    deliver_condition_events(session, *conditions, changed);
    if (check != nullptr) {
        ecuio_check_deliver(session, *check);
    }
}

} // extern "C"
