#ifndef ECUIO_REQUEST_OPERATION_KEYOFF_H
#define ECUIO_REQUEST_OPERATION_KEYOFF_H

#include "request_operation_closing_modules.h"

#include <cstdint>

namespace ecuio_operation {

constexpr uint8_t kKeyoffSilentPolls = 3;

inline uint32_t keyoff_channel_of(const ecuio_session_t* s,
                                  const ecuio_request_engine* e, uint32_t rx)
{
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        if (module_rx_of(s, m) == rx && !e->chans[m].functional) {
            return m;
        }
    }
    return UINT32_MAX;
}

inline uint32_t keyoff_rx_of(const session_run& o, const closing_step& c)
{
    if (c.each) {
        return o.keyoff_each < o.p->each_rx.size() ? o.p->each_rx[o.keyoff_each]
                                                   : 0u;
    }
    return c.to_rx != 0 ? c.to_rx : o.p->rx_id;
}

inline void keyoff_next(session_run& o, const closing_step& c)
{
    if (c.each && o.keyoff_each + 1u < o.p->each_rx.size()) {
        ++o.keyoff_each;
        return;
    }
    o.keyoff_each = 0;
    ++o.closing_at;
}

inline const char* keyoff_end_word(const ecuio_talk_result& r)
{
    switch (r.end) {
    case ecuio_talk_end::answered:
        return "answered";
    case ecuio_talk_end::refused:
        return "refused";
    case ecuio_talk_end::unanswered:
        return "unanswered";
    default:
        return "unsent";
    }
}

inline void keyoff_told(ecuio_session_t* s, session_run& o, closing_ask a,
                        const ecuio_talk_result& r, int64_t now_us)
{
    if (a == closing_ask::keyoff) {
        if (r.end != ecuio_talk_end::unanswered) {
            if (r.end == ecuio_talk_end::answered ||
                r.end == ecuio_talk_end::refused) {
                o.keyoff_silent = 0;
                o.keyoff_heard = true;
            }
            o.closing_due_us = now_us + kClosingAgainUs;
            return;
        }
        if (!o.keyoff_heard) {
            o.closing_due_us = now_us + kClosingAgainUs;
            return;
        }
        if (++o.keyoff_silent >= kKeyoffSilentPolls) {
            o.keyoff = keyoff_step::off;
            closing_wake_line(s, o, "unanswered: the ignition is off");
            return;
        }
        closing_wake_line(s, o, "unanswered: asked again");
        o.closing_due_us = now_us + kClosingAgainUs;
        return;
    }
    const closing_step& c = o.p->closing[o.closing_at];
    log_closing_at(s, c, o.keyoff_rx, keyoff_end_word(r));
    plan_clear_told(o, o.talk_at, c.bytes[0], r);
    keyoff_next(o, c);
}

inline bool keyoff_asking(ecuio_session_t* s, session_run& o,
                          ecuio_request_engine* e, int64_t now_us)
{
    if (o.cancel.load(std::memory_order_relaxed)) {
        closing_wake_line(s, o,
                          "canceled at the ignition-off prompt: nothing "
                          "cleared");
        o.closing_at = static_cast<uint8_t>(o.p->closing.size());
        o.keyoff = keyoff_step::done;
        return false;
    }
    if (now_us < o.closing_due_us) {
        return true;
    }
    if (offer_talk_to(
            o, e, o.channel,
            closing_request(kClosingWake, 2, ecuio_talk_kind::session),
            now_us) == ecuio_talk_offer::taken) {
        o.ask = closing_ask::keyoff;
    } else {
        o.closing_due_us = now_us + kClosingAgainUs;
    }
    return true;
}

inline bool keyoff_functional(ecuio_session_t* s, session_run& o,
                              ecuio_request_engine* e, const closing_step& c,
                              int64_t now_us)
{
    if (!o.closing_aside && functional_answers_owed(o, e, now_us)) {
        return true;
    }
    if (e->aside_due) {
        return true;
    }
    if (!o.closing_aside) {
        aside_bytes(s, o, e, c.bytes, c.len);
        e->functional_sid = c.bytes[0];
        for (uint32_t m = 0; m < e->chan_count; ++m) {
            e->chans[m].functional_pending_us = 0;
        }
        o.closing_aside = true;
        return true;
    }
    o.functional_sent_us = e->aside_failed ? 0 : now_us;
    o.closing_aside = false;
    functional_clear_told(s, o, e, c.bytes[0]);
    o.closing_stopped = o.closing_stopped || e->aside_failed;
    log_closing(s, o, e->aside_failed ? "unsent" : "sent to every module");
    ++o.closing_at;
    return false;
}

inline bool keyoff_clears(ecuio_session_t* s, session_run& o,
                          ecuio_request_engine* e, int64_t now_us)
{
    while (!o.out && o.closing_at < o.p->closing.size()) {
        const closing_step& c = o.p->closing[o.closing_at];
        if (const char* why = closing_skip(s, o, e, c)) {
            log_closing(s, o, why);
            ++o.closing_at;
            continue;
        }
        if (c.functional) {
            if (keyoff_functional(s, o, e, c, now_us)) {
                return true;
            }
            continue;
        }
        if (functional_answers_owed(o, e, now_us)) {
            return true;
        }
        const uint32_t rx = keyoff_rx_of(o, c);
        const uint32_t m = keyoff_channel_of(s, e, rx);
        if (m == UINT32_MAX) {
            log_closing_at(s, c, rx,
                           "skipped: not a module this session talks to");
            keyoff_next(o, c);
            continue;
        }
        const reach got = closing_reach(
            o, e, m, closing_request(c.bytes, c.len, ecuio_talk_kind::closing),
            now_us);
        if (got == reach::waiting) {
            return true;
        }
        if (got == reach::offered) {
            o.ask = closing_ask::keyoff_clear;
            o.keyoff_rx = rx;
            return true;
        }
        log_closing_at(s, c, rx,
                       got == reach::unopened ? "unanswered" : "unsent");
        keyoff_next(o, c);
    }
    return o.out;
}

inline bool keyoff_restart(session_run& o, const ecuio_talk_result& r,
                           int64_t now_us)
{
    const bool answered = r.end == ecuio_talk_end::answered;
    if (!answered && r.end != ecuio_talk_end::unanswered) {
        return false;
    }
    o.closing_need_quiet = answered;
    o.closing_restarting = true;
    o.closing_woken = o.closing_quiet_seen = false;
    o.closing_heard = o.closing_unseen = false;
    o.closing_left_us = o.closing_due_us = now_us;
    return true;
}

inline bool keyoff_routines(ecuio_session_t* s, session_run& o,
                            ecuio_request_engine* e, int64_t now_us)
{
    if (o.keyoff_routine_out) {
        o.keyoff_routine_out = false;
        if (keyoff_restart(o, o.closing_end, now_us)) {
            return true;
        }
    }
    while (o.closing_at < o.p->closing.size() &&
           !clears(o.p->closing[o.closing_at])) {
        const closing_step& c = o.p->closing[o.closing_at];
        if (const char* why = closing_skip(s, o, e, c)) {
            log_closing(s, o, why);
            ++o.closing_at;
            continue;
        }
        if (offer_closing(o, e, c, now_us) != ecuio_talk_offer::taken) {
            o.closing_stopped = true;
            log_closing(s, o, "unsent");
            ++o.closing_at;
            continue;
        }
        o.keyoff_routine_out = true;
        return true;
    }
    return false;
}

inline bool ended_past_burst(const session_run& o,
                             const ecuio_request_engine* e)
{
    return o.burst_sent && !module_held(o, e);
}

inline bool canceled_past_burst(const session_run& o,
                                const ecuio_request_engine* e)
{
    const bool canceled = o.r.result == run_end::canceled ||
                          (o.p->has_flash && o.f.result == flash_end::canceled);
    return canceled && ended_past_burst(o, e);
}

inline bool keyoff_due(ecuio_session_t* s, session_run& o,
                       ecuio_request_engine* e, int64_t now_us)
{
    if (o.out) {
        return true;
    }
    const bool finished = ended_past_burst(o, e) ||
                          (o.p->has_flash ? o.f.result == flash_end::written
                                          : o.r.result == run_end::complete);
    if (o.keyoff == keyoff_step::none && (!finished || o.closing_silent)) {
        closing_wake_line(s, o,
                          o.closing_silent ? "never came back: no ignition-off "
                                             "close"
                          : o.p->has_flash ? "the flash didn't finish: no "
                                             "ignition-off close"
                                           : "the read didn't finish: no "
                                             "ignition-off close");
        o.closing_at = static_cast<uint8_t>(o.p->closing.size());
        o.keyoff = keyoff_step::done;
    }
    if (o.keyoff == keyoff_step::none && keyoff_routines(s, o, e, now_us)) {
        return true;
    }
    if (o.keyoff == keyoff_step::none) {
        o.keyoff = keyoff_step::asking;
        o.closing_due_us = now_us;
        if (canceled_past_burst(o, e)) {
            o.cancel.store(false, std::memory_order_relaxed);
        }
        closing_wake_line(
            s, o, "ignition off asked: polled until 3 in a row go unanswered");
    }
    if (o.keyoff == keyoff_step::asking) {
        return keyoff_asking(s, o, e, now_us);
    }
    if (o.keyoff == keyoff_step::off) {
        ecuio_engine_session_keyed_off(e);
    }
    return keyoff_clears(s, o, e, now_us);
}

}

#endif
