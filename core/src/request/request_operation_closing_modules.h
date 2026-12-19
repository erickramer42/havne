#ifndef ECUIO_REQUEST_OPERATION_CLOSING_MODULES_H
#define ECUIO_REQUEST_OPERATION_CLOSING_MODULES_H

#include "bounded_text.h"
#include "diagnostics.h"
#include "request_operation_closing.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ecuio_operation {

constexpr uint8_t kClosingWake[2] = {ECUIO_SESSION_CONTROL,
                                     ECUIO_SESSION_DEFAULT};
constexpr uint8_t kSuppressPositive = 0x80;
constexpr uint8_t kClosingFree[2] = {ECUIO_SESSION_CONTROL,
                                     ECUIO_SESSION_DEFAULT | kSuppressPositive};
constexpr uint8_t kClosingRead[3] = {0x19, 0x02,
                                     ECUIO_MODULE_CODES_MASK_DEFAULT};

inline void closing_module_told(session_run& o, uint32_t m, closing_ask a,
                                const ecuio_talk_result& r, int64_t now_us)
{
    const bool heard =
        r.end == ecuio_talk_end::answered || r.end == ecuio_talk_end::refused;
    if (a == closing_ask::wake) {
        o.closing_quiet_seen =
            o.closing_quiet_seen || r.end == ecuio_talk_end::unanswered;
        o.closing_heard = o.closing_heard || heard;
        o.closing_woken =
            heard && (!o.closing_need_quiet || o.closing_quiet_seen);
        o.closing_restarted_us = o.closing_woken ? now_us : 0;
        o.closing_due_us = r.end == ecuio_talk_end::unsent
                               ? now_us + kClosingAgainUs
                           : heard ? now_us + kBusyGapUs
                                   : now_us;
        return;
    }
    module_closing& d = o.mods[m];
    const bool busy = r.end == ecuio_talk_end::refused &&
                      r.nrc == ECUIO_NRC_BUSY_REPEAT_REQUEST;
    const bool again = (busy || r.end == ecuio_talk_end::unanswered) &&
                       now_us - o.closing_restarted_us < kClosingWaitUs;
    d.returned_asked = r.end != ecuio_talk_end::unsent;
    d.returned_heard = r.end == ecuio_talk_end::answered;
    d.returned = !again;
    d.due_us = busy ? now_us + kBusyGapUs : now_us;
}

inline void plan_clear_told(session_run& o, uint32_t m, uint8_t sid,
                            const ecuio_talk_result& r)
{
    const bool reached = r.end == ecuio_talk_end::answered ||
                         r.end == ecuio_talk_end::unanswered ||
                         r.end == ecuio_talk_end::refused;
    o.cmods[m].plan_cleared =
        o.cmods[m].plan_cleared || (reached && sid == 0x14);
}

inline bool iso15765_functional_listener(uint32_t tx, uint32_t functional)
{
    return functional > 0x7FFu ? (tx & 0xFFFF00FFu) == 0x18DA00F1u
                               : tx >= 0x7E0u && tx <= 0x7E7u;
}

inline void functional_clear_told(const ecuio_session_t* s, session_run& o,
                                  const ecuio_request_engine* e, uint8_t sid)
{
    if (sid != 0x14 || e->aside_failed) {
        return;
    }
    for (uint32_t m = 0; m < e->chan_count && m < s->module_tx.size(); ++m) {
        o.cmods[m].plan_cleared =
            o.cmods[m].plan_cleared ||
            iso15765_functional_listener(s->module_tx[m], e->aside_tx);
    }
}

inline void codes_told(ecuio_session_t* s, session_run& o, uint32_t m,
                       closing_ask a, const ecuio_talk_result& r,
                       int64_t now_us);
inline void keyoff_told(ecuio_session_t* s, session_run& o, closing_ask a,
                        const ecuio_talk_result& r, int64_t now_us);
inline bool keyoff_due(ecuio_session_t* s, session_run& o,
                       ecuio_request_engine* e, int64_t now_us);

inline void closing_told(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e, int64_t now_us)
{
    if (o.closing_told) {
        return;
    }
    o.closing_told = true;
    const ecuio_talk_result& r = o.closing_end;
    if (o.ask != closing_ask::none) {
        const closing_ask a = o.ask;
        o.ask = closing_ask::none;
        e->chans[o.talk_at].closing_visit = false;
        if (a >= closing_ask::before) {
            codes_told(s, o, o.talk_at, a, r, now_us);
            return;
        }
        if (a == closing_ask::keyoff || a == closing_ask::keyoff_clear) {
            keyoff_told(s, o, a, r, now_us);
            return;
        }
        closing_module_told(o, o.talk_at, a, r, now_us);
        return;
    }
    char what[32];
    std::snprintf(what, sizeof what, "%s",
                  r.end == ecuio_talk_end::answered     ? "answered"
                  : r.end == ecuio_talk_end::unanswered ? "unanswered"
                  : r.end == ecuio_talk_end::unsent     ? "unsent"
                                                        : "refused");
    if (r.end == ecuio_talk_end::refused) {
        std::snprintf(what, sizeof what, "refused %02X",
                      static_cast<unsigned>(r.nrc));
    }
    log_closing(s, o, what);
    const uint8_t sid = o.p->closing[o.closing_at].bytes[0];
    const bool answered = r.end == ecuio_talk_end::answered;
    o.closing_routine_ran = o.closing_routine_ran || (answered && sid == 0x31);
    plan_clear_told(o, o.talk_at, sid, r);
    ++o.closing_at;
}

inline void closing_frame(session_run& o, const uint8_t* b, uint32_t len)
{
    const bool reads = o.ask == closing_ask::before ||
                       o.ask == closing_ask::after ||
                       o.ask == closing_ask::reread;
    if (!reads || len < 3 || (len - 3) % 4 != 0 || b[0] != 0x59 ||
        b[1] != 0x02) {
        return;
    }
    o.got_read = true;
    o.got_found = 0;
    for (uint32_t at = 3; at + 4 <= len; at += 4) {
        if (o.got_found < kCodesKept) {
            o.got_codes[o.got_found] = (uint32_t{b[at]} << 16) |
                                       (uint32_t{b[at + 1]} << 8) | b[at + 2];
            o.got_status[o.got_found] = b[at + 3];
        }
        if (o.got_found < UINT8_MAX) {
            ++o.got_found;
        }
    }
}

enum class reach : uint8_t { offered, waiting, unopened, unsent };

inline reach closing_reach(session_run& o, ecuio_request_engine* e, uint32_t m,
                           const ecuio_talk_request& t, int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[m];
    int64_t& until = o.mods[m].visit_until_us;
    if (functional_answer_owed(o, e, m, now_us)) {
        return reach::waiting;
    }
    if (!ecuio_engine_module_hears(ch)) {
        if (ch.closing_unopened || (until != 0 && now_us >= until)) {
            ch.closing_unopened = false;
            ch.closing_visit = false;
            until = 0;
            return reach::unopened;
        }
        if (!ch.closing_visit) {
            ch.closing_visit = true;
            until = now_us + kClosingVisitUs;
            ecuio_engine_visit_want(e, m);
        }
        return reach::waiting;
    }
    until = 0;
    ch.closing_visit = true;
    if (offer_talk_to(o, e, m, t, now_us) != ecuio_talk_offer::taken) {
        ch.closing_visit = false;
        return reach::unsent;
    }
    return reach::offered;
}

inline ecuio_talk_request closing_request(const uint8_t* pdu, uint8_t len,
                                          ecuio_talk_kind kind)
{
    ecuio_talk_request t;
    t.pdu = pdu;
    t.len = len;
    t.echo = kind == ecuio_talk_kind::closing ? uint8_t{1} : uint8_t{2};
    t.kind = kind;
    return t;
}

inline void closing_wake_line(ecuio_session_t* s, const session_run& o,
                              const char* what)
{
    closing_step c;
    std::memcpy(c.bytes, kClosingWake, sizeof kClosingWake);
    c.len = sizeof kClosingWake;
    log_closing_at(s, c, module_rx_of(s, o.channel), what);
}

/* true while the run's module, reset by its leave or held by a burst
 * before its entry, has not answered */
inline bool closing_back(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e, int64_t now_us)
{
    const bool unheard =
        o.closing_restarting || (o.burst_sent && o.own == own_step::none);
    if (!unheard || o.closing_woken || o.closing_silent || o.closing_unseen ||
        module_part_written(s, o, e, o.channel)) {
        return false;
    }
    if (now_us - o.closing_left_us >= kClosingWaitUs && o.closing_heard &&
        !o.closing_quiet_seen) {
        o.closing_unseen = true;
        closing_wake_line(s, o,
                          "answered throughout, its restart not seen: the "
                          "modules beside fall back at S3");
        return false;
    }
    if (now_us - o.closing_left_us >= kClosingWaitUs) {
        o.closing_silent = true;
        closing_wake_line(s, o, "never came back: nothing read or cleared");
        return false;
    }
    if (now_us < o.closing_due_us) {
        return true;
    }
    if (offer_talk_to(
            o, e, o.channel,
            closing_request(kClosingWake, 2, ecuio_talk_kind::session),
            now_us) == ecuio_talk_offer::taken) {
        o.ask = closing_ask::wake;
    } else {
        o.closing_due_us = now_us + kClosingAgainUs;
    }
    return true;
}

inline void closing_return_line(ecuio_session_t* s, const session_run& o,
                                const ecuio_request_engine* e, int64_t now_us)
{
    unsigned asked = 0;
    unsigned heard = 0;
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        asked += o.mods[m].returned_asked ? 1u : 0u;
        heard += o.mods[m].returned_heard ? 1u : 0u;
    }
    if (asked == 0) {
        return;
    }
    char what[80];
    std::snprintf(
        what, sizeof what,
        "restarted: %u of %u modules beside answered in %lld ms", heard, asked,
        static_cast<long long>((now_us - o.closing_restarted_us) / 1000));
    closing_wake_line(s, o, what);
}

inline bool closing_free(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e)
{
    if (o.closing_freed) {
        return false;
    }
    if (e->aside_due) {
        return true;
    }
    if (!o.closing_freeing && s->part_written.load() == 0) {
        aside_bytes(s, o, e, kClosingFree, sizeof kClosingFree);
        o.closing_freeing = true;
        return true;
    }
    o.closing_freed = true;
    if (o.closing_freeing) {
        closing_step c;
        std::memcpy(c.bytes, kClosingFree, sizeof kClosingFree);
        c.len = sizeof kClosingFree;
        log_closing_at(s, c, module_rx_of(s, o.channel),
                       e->aside_failed ? "unsent" : "sent to every module");
    }
    return false;
}

/* true while a module a burst held is still to be asked 10 01: only once
 * the run's module answered after its leave, never while it is silent */
inline bool closing_return(ecuio_session_t* s, session_run& o,
                           ecuio_request_engine* e, int64_t now_us)
{
    if (o.closing_returned) {
        return false;
    }
    if (!o.burst_sent || o.closing_silent || o.closing_unseen ||
        module_held(o, e)) {
        o.closing_returned = true;
        return false;
    }
    if (o.closing_restarted_us == 0) {
        o.closing_restarted_us = now_us;
    }
    if (closing_free(s, o, e)) {
        return true;
    }
    for (const bool closed : {false, true}) {
        for (uint32_t m = 0; m < e->chan_count; ++m) {
            module_closing& d = o.mods[m];
            if (now_us < d.due_us && !d.returned) {
                return true;
            }
            if (m == o.channel || d.returned || e->chans[m].functional ||
                o.cmods[m].before_silent ||
                e->chans[m].session_step == ECUIO_SESSION_STATE_ENTERED ||
                ecuio_engine_module_hears(e->chans[m]) == closed ||
                module_part_written(s, o, e, m)) {
                continue;
            }
            const reach got = closing_reach(
                o, e, m,
                closing_request(kClosingWake, 2, ecuio_talk_kind::session),
                now_us);
            if (got == reach::waiting) {
                return true;
            }
            d.returned = got != reach::offered;
            if (got == reach::offered) {
                o.ask = closing_ask::beside;
                return true;
            }
        }
    }
    o.closing_returned = true;
    closing_return_line(s, o, e, now_us);
    return false;
}

inline void closing_summary(const ecuio_session_t* s, const session_run& o,
                            char* out, size_t cap)
{
    out[0] = '\0';
    if (o.closing_silent) {
        std::snprintf(out, cap,
                      "the closing: %X never came back, so no module was read "
                      "or cleared: turn the ignition off and on, then clear "
                      "the codes",
                      static_cast<unsigned>(module_rx_of(s, o.channel)));
    } else if (o.closing_unseen) {
        std::snprintf(out, cap,
                      "the closing: %X's restart was not seen; the modules "
                      "beside fall back by themselves",
                      static_cast<unsigned>(module_rx_of(s, o.channel)));
    }
}

/* true while a closing step is out or due */
inline bool closing_due(ecuio_session_t* s, session_run& o,
                        ecuio_request_engine* e, int64_t now_us)
{
    closing_told(s, o, e, now_us);
    if (o.closing_left_us == 0) {
        o.closing_left_us = now_us;
        o.closing_due_us = now_us;
    }
    e->closing_quiet = true;
    if (!o.out && closing_back(s, o, e, now_us)) {
        return true;
    }
    if (!o.out && closing_return(s, o, e, now_us)) {
        return true;
    }
    if (o.p->close_ignition_off) {
        return keyoff_due(s, o, e, now_us);
    }
    while (!o.out && o.closing_at < o.p->closing.size()) {
        const closing_step& c = o.p->closing[o.closing_at];
        if (const char* why = closing_skip(s, o, e, c)) {
            log_closing(s, o, why);
            ++o.closing_at;
            continue;
        }
        if (clears(c) && o.closing_silent) {
            log_closing(s, o, "skipped: the module never came back");
            ++o.closing_at;
            continue;
        }
        if (!o.closing_aside &&
            (c.functional ? functional_answers_owed(o, e, now_us)
                          : functional_answer_owed(o, e, o.channel, now_us))) {
            return true;
        }
        if (!c.functional) {
            if (offer_closing(o, e, c, now_us) != ecuio_talk_offer::taken) {
                o.closing_stopped = true;
                log_closing(s, o, "unsent");
                ++o.closing_at;
                continue;
            }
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
        log_closing(s, o,
                    e->aside_failed ? "unsent" : "sent to every module");
        ++o.closing_at;
    }
    return o.out;
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_CLOSING_MODULES_H */
