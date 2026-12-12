#ifndef ECUIO_CONVERSATION_PUBLISH_H
#define ECUIO_CONVERSATION_PUBLISH_H

#include "conversation_bind.h"
#include "session.h"

#include <chrono>
#include <cstdint>
#include <mutex>

inline void ecuio_conversation_settle(ecuio_session_talk& t,
                                      ecuio_bound_channel& b)
{
    const ecuio_conversation_report& r = b.conversation.report;
    if (!b.box_attached || r.unlock == ecuio_unlock_state::busy) {
        return;
    }
    ecuio_security::settle_box& x = b.box;
    x.key = {b.vehicle, b.conversation.rx, b.word_taken};
    x.unlocked = r.unlock == ecuio_unlock_state::unlocked;
    x.failed = r.unlock == ecuio_unlock_state::failed;
    x.delay = x.failed || r.nrc == ecuio_security::kNrcExceededAttempts ||
              r.nrc == ecuio_security::kNrcDelayNotExpired;
    x.utc = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
    x.posted.fetch_add(1, std::memory_order_release);
    t.store->wake();
}

inline bool ecuio_conversation_levels_moved(const ecuio_bound_channel& b)
{
    const ecuio_security::module_access& a = b.conversation.access;
    if (a.count != b.level_count) {
        return true;
    }
    for (uint32_t k = 0; k < a.count; ++k) {
        if (a.levels[k].failed != b.levels[k].failed ||
            (a.levels[k].wait_until_us != 0) !=
                (b.levels[k].delay_left_us != 0)) {
            return true;
        }
    }
    return false;
}

inline void ecuio_conversation_view(ecuio_bound_channel& b, int64_t now_us)
{
    const ecuio_security::module_access& a = b.conversation.access;
    b.level_count = a.count;
    for (uint32_t k = 0; k < a.count; ++k) {
        const int64_t until = a.levels[k].wait_until_us;
        b.levels[k].level = a.levels[k].level;
        b.levels[k].failed = a.levels[k].failed;
        b.levels[k].delay_left_us = until > now_us ? until - now_us : 0;
    }
    b.published_at = std::chrono::steady_clock::now();
}

inline bool ecuio_conversation_same(const ecuio_conversation_report& a,
                                    const ecuio_conversation_report& b)
{
    return a.state == b.state && a.session == b.session && a.fault == b.fault &&
           a.level == b.level && a.unlock == b.unlock && a.nrc == b.nrc &&
           a.left_us == b.left_us && a.words_ended == b.words_ended &&
           a.requests == b.requests;
}

inline void ecuio_conversation_publish(ecuio_session_t* s,
                                       ecuio_session_talk& t,
                                       ecuio_bound_channel& b, int64_t now_us)
{
    const ecuio_conversation_report& r = b.conversation.report;
    if (r.words_ended != b.ends_seen) {
        b.ends_seen = r.words_ended;
        if (b.hold_settle && (ecuio_conversation_seed_retried(r) || r.late)) {
            b.settle_held = true;
        } else {
            b.settle_held = false;
            ecuio_conversation_settle(t, b);
        }
    }
    const bool moved = !ecuio_conversation_same(r, b.published);
    if (moved || ecuio_conversation_levels_moved(b)) {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        if (moved) {
            b.published = r;
            ++b.generation;
        }
        ecuio_conversation_view(b, now_us);
    }
}

#endif /* ECUIO_CONVERSATION_PUBLISH_H */
