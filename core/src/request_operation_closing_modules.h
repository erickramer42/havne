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

inline void closing_cleared(module_closing& d, const ecuio_talk_result& r,
                            int64_t now_us)
{
    const bool answered = r.end == ecuio_talk_end::answered;
    const bool refused = r.end == ecuio_talk_end::refused;
    const bool unsent = r.end == ecuio_talk_end::unsent;
    d.clears = static_cast<uint8_t>(d.clears + (unsent ? 0 : 1));
    d.unsent = static_cast<uint8_t>(d.unsent + (unsent ? 1 : 0));
    d.again = !answered;
    if (answered || refused) {
        d.heard = true;
        d.cleared = d.cleared || answered;
        d.nrc = answered ? uint8_t{0} : r.nrc;
    }
    const bool busy = refused && (r.nrc == 0x21 || r.nrc == 0x22);
    d.busy = busy;
    if ((answered || refused) && !(busy && d.clears < kClosingClearsMost)) {
        d.again = false;
        d.found = 0;
        d.clean = 0;
        d.at = closing_next::read;
        d.due_us = now_us + kClosingReadFloorUs;
        return;
    }
    d.at = d.clears < kClosingClearsMost && d.unsent < kClosingClearsMost
               ? closing_next::clear
               : closing_next::done;
    d.due_us = now_us + kClosingAgainUs;
}

inline void closing_read(session_run& o, module_closing& d,
                         const ecuio_talk_result& r, int64_t now_us)
{
    if (r.end != ecuio_talk_end::answered || !o.got_read) {
        d.at = closing_next::done;
        return;
    }
    d.found = o.got_found;
    std::memcpy(d.codes, o.got_codes, sizeof d.codes);
    if (d.found > 0) {
        d.at = d.clears < kClosingClearsMost ? closing_next::clear
                                             : closing_next::done;
        d.due_us = now_us;
        return;
    }
    ++d.clean;
    d.at =
        d.clean >= kClosingCleanReads ? closing_next::done : closing_next::read;
    d.due_us = now_us + kClosingReadFloorUs;
}

inline void closing_module_told(session_run& o, uint32_t m, closing_ask a,
                                const ecuio_talk_result& r, int64_t now_us)
{
    module_closing& d = o.mods[m];
    if (a == closing_ask::wake) {
        const bool heard = r.end == ecuio_talk_end::answered ||
                           r.end == ecuio_talk_end::refused;
        const bool missed = r.end == ecuio_talk_end::unanswered;
        d.up = d.up || heard;
        if (r.end != ecuio_talk_end::unsent && d.polls < UINT8_MAX) {
            ++d.polls;
            d.answers = static_cast<uint8_t>(d.answers + (heard ? 1 : 0));
        }
        d.missed = missed ? static_cast<uint8_t>(d.missed + 1) : uint8_t{0};
        d.gone = d.gone || d.missed >= kClosingGonePolls;
        d.back = heard && (d.gone || !o.left_by_routine);
        d.canceled_up =
            heard && !d.back && o.cancel.load(std::memory_order_relaxed);
        if (d.back && d.gone && o.left_by_routine &&
            o.closing_restarted_us == 0) {
            o.closing_restarted_us = now_us;
        }
        d.at = d.back ? closing_next::woken : closing_next::wake;
        d.due_us = now_us + kClosingAgainUs;
    } else if (a == closing_ask::clear) {
        closing_cleared(d, r, now_us);
    } else if (a == closing_ask::read) {
        closing_read(o, d, r, now_us);
    } else if (a == closing_ask::beside) {
        d.returned_asked = r.end != ecuio_talk_end::unsent;
        d.returned_heard = r.end == ecuio_talk_end::answered;
        d.up = d.up || r.end == ecuio_talk_end::answered ||
               r.end == ecuio_talk_end::refused;
    } else {
        const bool heard = r.end == ecuio_talk_end::answered ||
                           r.end == ecuio_talk_end::refused;
        o.closing_hold_answered =
            static_cast<uint8_t>(o.closing_hold_answered + (heard ? 1 : 0));
        o.closing_hold_next_us = now_us + kClosingAgainUs;
    }
}

constexpr uint8_t kClosingWake[2] = {ECUIO_SESSION_CONTROL,
                                     ECUIO_SESSION_DEFAULT};
constexpr uint8_t kClosingRead[3] = {0x19, 0x02,
                                     ECUIO_MODULE_CODES_MASK_DEFAULT};

inline void closing_codes_text(const char* head, uint8_t found,
                               const uint32_t* codes, char* out, size_t cap)
{
    size_t at = 0;
    ecuio_append_text(out, cap, at, "%s", head);
    for (uint32_t i = 0; i < found && i < kClosingCodesKept; ++i) {
        char dtc[6];
        ecuio_dtc_text(static_cast<uint16_t>(codes[i] >> 8), dtc);
        ecuio_append_text(out, cap, at, " %s-%02X", dtc,
                          static_cast<unsigned>(codes[i] & 0xFFu));
    }
    if (found > kClosingCodesKept) {
        ecuio_append_text(out, cap, at, " and %u more",
                          static_cast<unsigned>(found - kClosingCodesKept));
    }
}

inline void closing_looked(ecuio_session_t* s, session_run& o, uint32_t m,
                           const ecuio_talk_result& r,
                           const char* why = nullptr)
{
    o.mods[m].looked = true;
    o.mods[m].up = o.mods[m].up || r.end == ecuio_talk_end::answered ||
                   r.end == ecuio_talk_end::refused;
    char what[80];
    const bool read = r.end == ecuio_talk_end::answered && o.got_read;
    if (read && o.got_found > 0) {
        closing_codes_text("before the clear:", o.got_found, o.got_codes, what,
                           sizeof what);
    } else if (read) {
        std::snprintf(what, sizeof what, "before the clear: no codes");
    } else if (why != nullptr) {
        std::snprintf(what, sizeof what, "before the clear: %s", why);
    } else if (r.end == ecuio_talk_end::refused) {
        std::snprintf(what, sizeof what, "before the clear: refused %02X",
                      static_cast<unsigned>(r.nrc));
    } else {
        std::snprintf(what, sizeof what, "before the clear: %s",
                      r.end == ecuio_talk_end::unsent       ? "unsent"
                      : r.end == ecuio_talk_end::unanswered ? "unanswered"
                                                            : "not read");
    }
    closing_step c;
    std::memcpy(c.bytes, kClosingRead, sizeof kClosingRead);
    c.len = sizeof kClosingRead;
    log_closing_at(s, c, module_rx_of(s, m), what);
}

inline void codes_told(ecuio_session_t* s, session_run& o, uint32_t m,
                       closing_ask a, const ecuio_talk_result& r,
                       int64_t now_us);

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
        if (a == closing_ask::look) {
            closing_looked(s, o, o.talk_at, r);
            return;
        }
        if (a >= closing_ask::before) {
            codes_told(s, o, o.talk_at, a, r, now_us);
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
    o.routine_answered = !clears(o.p->closing[o.closing_at]) &&
                         r.end == ecuio_talk_end::answered;
    ++o.closing_at;
}

inline void closing_frame(session_run& o, const uint8_t* b, uint32_t len)
{
    const bool reads =
        o.ask == closing_ask::read || o.ask == closing_ask::look ||
        o.ask == closing_ask::before || o.ask == closing_ask::after ||
        o.ask == closing_ask::reread;
    if (!reads || len < 3 || b[0] != 0x59 || b[1] != 0x02) {
        return;
    }
    o.got_read = true;
    o.got_found = 0;
    for (uint32_t at = 3; at + 4 <= len; at += 4) {
        if ((b[at + 3] & ECUIO_MODULE_CODES_MASK_DEFAULT) == 0) {
            continue;
        }
        if (o.got_found < kCodesKept) {
            o.got_codes[o.got_found] = (uint32_t{b[at]} << 16) |
                                       (uint32_t{b[at + 1]} << 8) | b[at + 2];
        }
        if (o.got_found < UINT8_MAX) {
            ++o.got_found;
        }
    }
}

inline bool plan_reaches_modules(const plan& p)
{
    for (const closing_step& c : p.closing) {
        if (sweeps(c)) {
            return true;
        }
    }
    return false;
}

inline bool closing_member(const session_run& o, const ecuio_request_engine* e,
                           uint32_t m)
{
    return plan_reaches_modules(*o.p) ? !e->chans[m].functional
                                      : m == o.channel;
}

inline bool closing_looks_at(const session_run& o,
                             const ecuio_request_engine* e, uint32_t m)
{
    for (const closing_step& c : o.p->closing) {
        if (sweeps(c) || (c.functional && clears(c))) {
            return !e->chans[m].functional;
        }
    }
    return m == o.channel;
}

inline bool closing_past(const session_run& o, int64_t now_us)
{
    const int64_t ceiling = o.p->closing_settle_ms != 0
                                ? int64_t{o.p->closing_settle_ms} * 1000
                                : kClosingWaitDefaultUs;
    return now_us - o.closing_left_us >= ceiling;
}

inline bool closing_wakes(const session_run& o, uint32_t m)
{
    return m == o.channel && o.own != own_step::none;
}

inline int64_t closing_s3_us(const session_run& o)
{
    const bool kept = o.left_by_routine && o.kept_last_us != 0;
    return (kept ? o.kept_last_us : o.closing_left_us) + kClosingS3FloorUs;
}

inline bool closing_burst_held(const session_run& o, int64_t now_us)
{
    return o.closing_burst &&
           (o.closing_left_us == 0 || now_us < closing_s3_us(o));
}

inline bool closing_held_by_burst(const session_run& o, int64_t now_us)
{
    return o.p->helper.quiet_session != 0 && now_us < closing_s3_us(o);
}

enum class reach : uint8_t { offered, waiting, unopened, unsent };

inline reach closing_reach(session_run& o, ecuio_request_engine* e, uint32_t m,
                           const ecuio_talk_request& t, int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[m];
    int64_t& until = o.mods[m].visit_until_us;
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

inline void closing_woken(session_run& o, int64_t now_us)
{
    o.closing_woken = true;
    for (module_closing& d : o.mods) {
        if (d.at == closing_next::woken || d.at == closing_next::passive) {
            d.due_us = d.at == closing_next::passive
                           ? (std::max)(now_us, closing_s3_us(o))
                           : now_us;
            d.at = closing_next::clear;
        }
    }
}

inline void closing_silent_line(ecuio_session_t* s, const session_run& o,
                                const ecuio_request_engine* e)
{
    char what[80];
    size_t at = 0;
    ecuio_append_text(what, sizeof what, at,
                      "never came back: nothing read or cleared:");
    uint32_t more = 0;
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        if (!closing_looks_at(o, e, m) || module_part_written(s, o, e, m)) {
            continue;
        }
        if (at + 20 >= sizeof what) {
            ++more;
            continue;
        }
        ecuio_append_text(what, sizeof what, at, " %X",
                          static_cast<unsigned>(module_rx_of(s, m)));
    }
    if (more != 0) {
        ecuio_append_text(what, sizeof what, at, " and %u more",
                          static_cast<unsigned>(more));
    }
    closing_step c;
    std::memcpy(c.bytes, kClosingWake, sizeof kClosingWake);
    c.len = sizeof kClosingWake;
    log_closing_at(s, c, module_rx_of(s, o.channel), what);
}

inline void closing_never_back(ecuio_session_t* s, session_run& o,
                               const ecuio_request_engine* e, module_closing& d,
                               bool ceiling)
{
    if (o.left_by_routine && d.up && !d.gone) {
        const bool canceled = !ceiling && d.canceled_up;
        o.closing_unrestarted = o.closing_unrestarted || !canceled;
        o.closing_unconfirmed = o.closing_unconfirmed || canceled;
        d.back = true;
        closing_step c;
        std::memcpy(c.bytes, kClosingWake, sizeof kClosingWake);
        c.len = sizeof kClosingWake;
        char what[80];
        std::snprintf(what, sizeof what, "answered %u of %u polls: %s",
                      static_cast<unsigned>(d.answers),
                      static_cast<unsigned>(d.polls),
                      canceled ? "restart not confirmed (canceled)"
                               : "it didn't restart");
        log_closing_at(s, c, module_rx_of(s, o.channel), what);
        return;
    }
    o.closing_silent = true;
    closing_silent_line(s, o, e);
}

inline bool closing_wake(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e, int64_t now_us)
{
    if (o.closing_woken) {
        return false;
    }
    const bool ceiling = closing_past(o, now_us);
    const bool cancel = o.cancel.load(std::memory_order_relaxed);
    const bool held = closing_held_by_burst(o, now_us);
    bool waiting = held;
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        module_closing& d = o.mods[m];
        if (!closing_member(o, e, m) || module_part_written(s, o, e, m)) {
            continue;
        }
        const bool polled = closing_wakes(o, m);
        const bool past =
            ceiling || (cancel && (!polled || d.back || d.canceled_up));
        if (d.at == closing_next::woken && held && polled) {
            d.at = closing_next::wake;
        }
        if (d.at == closing_next::wake && (past || !polled)) {
            if (past && polled && !d.back && !o.closing_silent) {
                closing_never_back(s, o, e, d, ceiling);
            }
            d.at = past ? closing_next::passive : closing_next::woken;
        }
        if (d.at != closing_next::wake || now_us < d.due_us) {
            waiting = waiting || d.at == closing_next::wake;
            continue;
        }
        const reach got = closing_reach(
            o, e, m, closing_request(kClosingWake, 2, ecuio_talk_kind::session),
            now_us);
        if (got == reach::offered) {
            o.ask = closing_ask::wake;
        }
        if (got == reach::offered || got == reach::waiting) {
            return true;
        }
        d.at = got == reach::unopened ? closing_next::unopened : d.at;
        d.due_us = now_us + kClosingAgainUs;
        waiting = waiting || d.at == closing_next::wake;
    }
    if (waiting) {
        return true;
    }
    closing_woken(o, now_us);
    return false;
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
    closing_step c;
    std::memcpy(c.bytes, kClosingWake, sizeof kClosingWake);
    c.len = sizeof kClosingWake;
    char what[80];
    if (o.closing_restarted_us == 0) {
        std::snprintf(what, sizeof what,
                      "canceled: %u of %u modules beside answered", heard,
                      asked);
    } else {
        std::snprintf(
            what, sizeof what,
            "restarted: %u of %u modules beside answered in %lld ms", heard,
            asked,
            static_cast<long long>((now_us - o.closing_restarted_us) / 1000));
    }
    log_closing_at(s, c, module_rx_of(s, o.channel), what);
}

inline bool closing_return(ecuio_session_t* s, session_run& o,
                           ecuio_request_engine* e, int64_t now_us)
{
    const bool canceled =
        o.cancel.load(std::memory_order_relaxed) && o.closing_left_us != 0;
    if (o.closing_returned || !o.burst_sent ||
        (o.closing_restarted_us == 0 && !canceled)) {
        return false;
    }
    for (const bool closed : {false, true}) {
        for (uint32_t m = 0; m < e->chan_count; ++m) {
            module_closing& d = o.mods[m];
            if (m == o.channel || d.returned || e->chans[m].functional ||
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
                return false;
            }
            d.returned = true;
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

inline bool closing_look(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e, int64_t now_us)
{
    if (o.closing_looked) {
        return false;
    }
    if (o.closing_look_from_us == 0) {
        o.closing_look_from_us = now_us;
    }
    const bool over =
        o.cancel.load(std::memory_order_relaxed) ||
        (closing_past(o, now_us) && !closing_past(o, o.closing_look_from_us)) ||
        now_us - o.closing_look_from_us >= kClosingLookBudgetUs;
    if (!over && now_us < o.closing_look_due_us) {
        return true;
    }
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        module_closing& d = o.mods[m];
        if (d.looked || !closing_looks_at(o, e, m) ||
            module_part_written(s, o, e, m)) {
            continue;
        }
        ecuio_talk_result r;
        r.end = ecuio_talk_end::unsent;
        if (over) {
            e->chans[m].closing_visit = false;
            o.mods[m].visit_until_us = 0;
            closing_looked(s, o, m, r, "skipped");
            continue;
        }
        o.got_read = false;
        o.got_found = 0;
        const reach got = closing_reach(
            o, e, m, closing_request(kClosingRead, 3, ecuio_talk_kind::plain),
            now_us);
        if (got == reach::offered) {
            o.ask = closing_ask::look;
        }
        if (got == reach::offered || got == reach::waiting) {
            return true;
        }
        if (got == reach::unsent && ++d.look_unsent < kClosingClearsMost) {
            o.closing_look_due_us = now_us + kClosingAgainUs;
            return true;
        }
        closing_looked(s, o, m, r,
                       got == reach::unopened ? "not opened" : nullptr);
    }
    o.closing_looked = true;
    return false;
}

inline closing_kind closing_kind_of(const module_closing& d, bool silent_before)
{
    if (d.at != closing_next::unopened && !d.heard && !d.up && silent_before) {
        return closing_kind::silent_before;
    }
    if (d.at == closing_next::unopened || !d.heard) {
        return closing_kind::unanswered;
    }
    if (d.found > 0) {
        return closing_kind::codes_left;
    }
    return d.clean >= kClosingCleanReads ? closing_kind::clean
                                         : closing_kind::unread;
}

inline void closing_end_line(ecuio_session_t* s, session_run& o,
                             const closing_step& c, uint32_t m)
{
    module_closing& d = o.mods[m];
    char what[80];
    d.kind = closing_kind_of(d, o.cmods[m].before_silent);
    if (d.at == closing_next::unopened) {
        std::snprintf(what, sizeof what,
                      "skipped: it couldn't be opened for the clear");
    } else if (d.kind == closing_kind::silent_before) {
        std::snprintf(what, sizeof what, "silent before the run");
    } else if (d.kind == closing_kind::unanswered) {
        std::snprintf(what, sizeof what, "never answered");
    } else if (d.kind == closing_kind::codes_left) {
        closing_codes_text("codes left:", d.found, d.codes, what, sizeof what);
    } else if (d.kind == closing_kind::clean && d.cleared) {
        std::snprintf(what, sizeof what, "clean after %u clear%s",
                      static_cast<unsigned>(d.clears),
                      d.clears == 1 ? "" : "s");
    } else if (d.kind == closing_kind::clean) {
        std::snprintf(what, sizeof what,
                      "no codes read back, clear refused %02X",
                      static_cast<unsigned>(d.nrc));
    } else if (d.cleared) {
        std::snprintf(what, sizeof what, "cleared, not read back");
    } else {
        std::snprintf(what, sizeof what, "refused %02X, not read back",
                      static_cast<unsigned>(d.nrc));
    }
    log_closing_at(s, c, module_rx_of(s, m), what);
    d.ended = true;
}

inline closing_next sweep_next(const module_closing& d, bool past)
{
    if (d.at == closing_next::clear && past && d.again && !d.busy) {
        return closing_next::done;
    }
    return d.at;
}

/* true while module m's request is out or its visit is awaited */
inline bool closing_offer(session_run& o, ecuio_request_engine* e, uint32_t m,
                          const closing_step& c, closing_next want,
                          int64_t now_us)
{
    module_closing& d = o.mods[m];
    const bool clear = want == closing_next::clear;
    const ecuio_talk_request t =
        clear ? closing_request(c.bytes, c.len, ecuio_talk_kind::closing)
              : closing_request(kClosingRead, 3, ecuio_talk_kind::plain);
    o.got_read = false;
    o.got_found = 0;
    d.begun = true;
    const reach got = closing_reach(o, e, m, t, now_us);
    if (got == reach::waiting) {
        return true;
    }
    if (got == reach::unopened) {
        d.at = d.heard ? closing_next::done : closing_next::unopened;
        return false;
    }
    const closing_ask a = clear ? closing_ask::clear : closing_ask::read;
    if (got == reach::unsent) {
        ecuio_talk_result r;
        r.end = ecuio_talk_end::unsent;
        closing_module_told(o, m, a, r, now_us);
        return false;
    }
    o.ask = a;
    return true;
}

/* true once no module's first clear is still to end */
inline bool closing_reads_due(const ecuio_session_t* s, session_run& o,
                              const ecuio_request_engine* e)
{
    for (uint32_t m = 0; m < e->chan_count && !o.closing_reading; ++m) {
        const module_closing& d = o.mods[m];
        if (closing_member(o, e, m) && !d.ended &&
            !module_part_written(s, o, e, m) && d.at == closing_next::clear) {
            return false;
        }
    }
    o.closing_reading = true;
    return true;
}

/* true while a module's clear or read-back is out or still due */
inline bool closing_sweep(ecuio_session_t* s, session_run& o,
                          ecuio_request_engine* e, const closing_step& c,
                          int64_t now_us)
{
    const bool past = closing_past(o, now_us);
    const bool reading = closing_reads_due(s, o, e);
    bool left = false;
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        module_closing& d = o.mods[m];
        if (!closing_member(o, e, m) || d.ended) {
            continue;
        }
        if (module_part_written(s, o, e, m)) {
            log_closing_at(s, c, module_rx_of(s, m),
                           "skipped: the module was left part-written");
            d.ended = true;
            continue;
        }
        const closing_next want = sweep_next(d, past);
        if (want != closing_next::clear && want != closing_next::read) {
            closing_end_line(s, o, c, m);
            continue;
        }
        if (!reading && want == closing_next::read) {
            left = true;
            continue;
        }
        if (now_us >= d.due_us && closing_offer(o, e, m, c, want, now_us)) {
            return true;
        }
        if (d.at == closing_next::unopened || d.at == closing_next::done) {
            closing_end_line(s, o, c, m);
            continue;
        }
        if (reading || d.begun) {
            return true;
        }
        left = true;
    }
    return left;
}

inline void closing_summary(const ecuio_session_t* s, const session_run& o,
                            char* out, size_t cap)
{
    static const closing_kind kinds[3] = {closing_kind::codes_left,
                                          closing_kind::unanswered,
                                          closing_kind::unread};
    static const char* const heads[3] = {"codes left on ",
                                         "never answered: ", "not read back: "};
    size_t at = 0;
    out[0] = '\0';
    if (o.closing_silent) {
        std::snprintf(out, cap,
                      "the closing: %X never came back, so no module was read "
                      "or cleared: turn the ignition off and on, then clear "
                      "the codes",
                      static_cast<unsigned>(module_rx_of(s, o.channel)));
        return;
    }
    if (o.closing_unrestarted) {
        ecuio_append_text(out, cap, at,
                          "the closing: %X didn't restart: turn the ignition "
                          "off and on",
                          static_cast<unsigned>(module_rx_of(s, o.channel)));
    } else if (o.closing_unconfirmed) {
        ecuio_append_text(out, cap, at,
                          "the closing: %X restart not seen (canceled): turn "
                          "the ignition off and on",
                          static_cast<unsigned>(module_rx_of(s, o.channel)));
    }
    for (uint32_t k = 0; k < 3; ++k) {
        const char* lead = at == 0 ? "the closing: " : "; ";
        bool first = true;
        for (uint32_t m = 0; m < ECUIO_MAX_CHANNELS && at + 1 < cap; ++m) {
            const module_closing& d = o.mods[m];
            if (!d.ended || d.kind != kinds[k]) {
                continue;
            }
            const int n =
                std::snprintf(out + at, cap - at, first ? "%s%s%X" : "%s%s, %X",
                              first ? lead : "", first ? heads[k] : "",
                              static_cast<unsigned>(module_rx_of(s, m)));
            at = n < 0 ? cap - 1
                       : (std::min)(at + static_cast<size_t>(n), cap - 1);
            first = false;
        }
    }
}

inline void closing_hold_line(ecuio_session_t* s, const session_run& o,
                              int64_t now_us)
{
    if (o.closing_hold_from_us == 0) {
        return;
    }
    closing_step c;
    c.bytes[0] = ECUIO_SESSION_CONTROL;
    c.bytes[1] = ECUIO_SESSION_DEFAULT;
    c.len = 2;
    char what[64];
    std::snprintf(
        what, sizeof what, "held %lld ms, %u of %u answered",
        static_cast<long long>((now_us - o.closing_hold_from_us) / 1000),
        static_cast<unsigned>(o.closing_hold_answered),
        static_cast<unsigned>(o.closing_hold_asked));
    log_closing_at(s, c, module_rx_of(s, o.channel), what);
}

/* true while the run's module is still asked 10 01 after the closing */
inline bool closing_hold(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e, int64_t now_us)
{
    const int64_t hold_us = int64_t{o.p->closing_hold_ms} * 1000;
    if (o.closing_hold_done) {
        return false;
    }
    const bool stop = o.cancel.load(std::memory_order_relaxed) ||
                      o.closing_stopped || hold_us == 0 ||
                      o.own == own_step::none ||
                      module_part_written(s, o, e, o.channel);
    if (o.closing_hold_from_us == 0 && !stop) {
        o.closing_hold_from_us = now_us;
    }
    if (stop || now_us - o.closing_hold_from_us >= hold_us) {
        o.closing_hold_done = true;
        closing_hold_line(s, o, now_us);
        return false;
    }
    if (now_us >= o.closing_hold_next_us) {
        o.closing_hold_next_us = now_us + kClosingAgainUs;
        if (offer_talk_to(
                o, e, o.channel,
                closing_request(kClosingWake, 2, ecuio_talk_kind::session),
                now_us) == ecuio_talk_offer::taken) {
            o.ask = closing_ask::hold;
            ++o.closing_hold_asked;
        }
    }
    return true;
}

/* true while a closing step is out or due */
inline bool closing_due(ecuio_session_t* s, session_run& o,
                        ecuio_request_engine* e, int64_t now_us)
{
    closing_told(s, o, e, now_us);
    if (o.closing_left_us == 0) {
        o.closing_left_us = now_us;
    }
    e->closing_quiet = true;
    if (!o.out && closing_return(s, o, e, now_us)) {
        return true;
    }
    if (!o.out && o.left_by_routine && closing_wake(s, o, e, now_us)) {
        return true;
    }
    while (!o.out && o.closing_at < o.p->closing.size()) {
        const closing_step& c = o.p->closing[o.closing_at];
        if (const char* why = closing_skip(s, o, e, c)) {
            log_closing(s, o, why);
            ++o.closing_at;
            continue;
        }
        if (clears(c) && closing_wake(s, o, e, now_us)) {
            return true;
        }
        if (clears(c) && o.closing_silent) {
            ++o.closing_at;
            continue;
        }
        if (clears(c) && closing_look(s, o, e, now_us)) {
            return true;
        }
        if (now_us < o.closing_floor_us) {
            return true;
        }
        if (sweeps(c)) {
            if (closing_sweep(s, o, e, c, now_us)) {
                return true;
            }
            ++o.closing_at;
            continue;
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
            o.closing_aside = true;
            return true;
        }
        o.closing_aside = false;
        o.closing_floor_us = c.bytes[0] == 0x04 ? now_us + kClosingAfterObdUs
                                                : o.closing_floor_us;
        log_closing(s, o, "sent to every module");
        ++o.closing_at;
    }
    return o.out || closing_hold(s, o, e, now_us);
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_CLOSING_MODULES_H */
