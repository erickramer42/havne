#ifndef ECUIO_REQUEST_OPERATION_CODES_H
#define ECUIO_REQUEST_OPERATION_CODES_H

#include "bounded_text.h"
#include "request_operation_closing_modules.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ecuio_operation {

constexpr uint8_t kCodesClearWhole[4] = {0x14, 0xFF, 0xFF, 0xFF};

inline bool codes_member(const ecuio_session_t* s, const session_run& o,
                         const ecuio_request_engine* e, uint32_t m)
{
    return !e->chans[m].functional && !module_part_written(s, o, e, m);
}

inline bool codes_settled(const session_run& o)
{
    return o.codes != codes_stage::live && o.codes != codes_stage::after;
}

inline int64_t codes_ceiling_us(const session_run& o)
{
    return o.p->closing_settle_ms != 0 ? int64_t{o.p->closing_settle_ms} * 1000
                                       : kClosingLookBudgetUs;
}

inline bool codes_past(const session_run& o, int64_t now_us)
{
    return now_us - o.codes_from_us >= codes_ceiling_us(o);
}

inline bool codes_withdrawn(session_run& o, ecuio_request_engine* e,
                            closing_ask* a)
{
    if (!ecuio_talk_withdraw(e->chans[o.talk_at].talk)) {
        return false;
    }
    *a = o.ask;
    o.out = false;
    o.closing_out = false;
    o.ask = closing_ask::none;
    e->chans[o.talk_at].closing_visit = false;
    return true;
}

inline void codes_line(ecuio_session_t* s, uint32_t rx, const uint8_t* q,
                       uint8_t len, const char* what)
{
    char* line = log_slot(s);
    if (line == nullptr) {
        return;
    }
    char bytes[3 * sizeof kCodesClearWhole] = {};
    for (uint8_t i = 0; i < len; ++i) {
        std::snprintf(bytes + (i == 0 ? 0 : 3 * i - 1), 4,
                      i == 0 ? "%02X" : " %02X", static_cast<unsigned>(q[i]));
    }
    std::snprintf(line, sizeof s->run_lines.text[0], "run codes  %X  %s  %s",
                  static_cast<unsigned>(rx), bytes, what);
}

inline void codes_dtc(char* out, size_t cap, size_t& at, uint32_t code)
{
    char dtc[6];
    ecuio_dtc_text(static_cast<uint16_t>(code >> 8), dtc);
    ecuio_append_text(out, cap, at, " %s-%02X", dtc,
                      static_cast<unsigned>(code & 0xFFu));
}

inline void codes_text(const char* head, uint32_t found, const uint32_t* codes,
                       char* out, size_t cap)
{
    size_t at = 0;
    ecuio_append_text(out, cap, at, "%s", head);
    if (found == 0) {
        ecuio_append_text(out, cap, at, " no codes");
        return;
    }
    const uint32_t kept = (std::min)(found, kCodesKept);
    uint32_t i = 0;
    for (; i < kept && at + 24 < cap; ++i) {
        codes_dtc(out, cap, at, codes[i]);
    }
    if (i < found) {
        ecuio_append_text(out, cap, at, " and %u more",
                          static_cast<unsigned>(found - i));
    }
}

inline void codes_why(const char* head, const ecuio_talk_result& r,
                      const char* why, char* out, size_t cap)
{
    if (why != nullptr) {
        std::snprintf(out, cap, "%s %s", head, why);
    } else if (r.end == ecuio_talk_end::refused) {
        std::snprintf(out, cap, "%s refused %02X", head,
                      static_cast<unsigned>(r.nrc));
    } else {
        std::snprintf(out, cap, "%s %s", head,
                      r.end == ecuio_talk_end::unsent     ? "unsent"
                      : r.end == ecuio_talk_end::lapsed   ? "withdrawn"
                      : r.end == ecuio_talk_end::answered ? "not a code list"
                                                          : "never answered");
    }
}

inline bool codes_holds(const module_codes& d, uint32_t code)
{
    return std::find(d.before, d.before + d.before_n, code) !=
           d.before + d.before_n;
}

inline bool codes_add(const ecuio_session_t* s, session_run& o, uint32_t m,
                      uint32_t dtc, uint32_t outcome, uint8_t status = 0)
{
    module_codes& d = o.cmods[m];
    if (o.codes_n >= kCausedMost) {
        const bool caused = outcome == ECUIO_OPERATION_CODE_LEFT ||
                            outcome == ECUIO_OPERATION_CODE_NO_CONSENT;
        o.codes_over += caused ? 1u : 0u;
        o.codes_unkept = o.codes_unkept || !caused;
        return false;
    }
    if (d.count == 0) {
        d.first = o.codes_n;
    }
    ecuio_operation_code_t& c = o.codes_list[o.codes_n++];
    c = ecuio_operation_code_t{};
    c.struct_size = sizeof c;
    c.rx = module_rx_of(s, m);
    c.dtc = dtc;
    c.outcome = outcome;
    c.status = status;
    ++d.count;
    return true;
}

inline void codes_before_told(ecuio_session_t* s, session_run& o, uint32_t m,
                              const ecuio_talk_result& r, const char* why,
                              int64_t now_us)
{
    module_codes& d = o.cmods[m];
    char what[100];
    if (r.end == ecuio_talk_end::answered && o.got_read) {
        d.before_read = true;
        d.before_n = static_cast<uint8_t>(
            (std::min)(static_cast<uint32_t>(o.got_found), kCodesKept));
        d.before_more = o.got_found > kCodesKept;
        std::memcpy(d.before, o.got_codes, sizeof d.before);
        codes_text("before:", o.got_found, o.got_codes, what, sizeof what);
    } else if (r.end == ecuio_talk_end::unsent && why == nullptr &&
               ++d.asks < kClosingClearsMost) {
        d.due_us = now_us + kClosingAgainUs;
        return;
    } else {
        d.before_silent = why == nullptr && r.end == ecuio_talk_end::unanswered;
        codes_why("before:", r, why, what, sizeof what);
    }
    d.at = codes_next::live;
    codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead, what);
}

inline void codes_judge(const ecuio_session_t* s, session_run& o, uint32_t m)
{
    module_codes& d = o.cmods[m];
    const uint32_t kept =
        (std::min)(static_cast<uint32_t>(o.got_found), kCodesKept);
    const bool judged = d.before_read && !d.before_more;
    bool recorded = o.got_found <= kCodesKept;
    bool any = false;
    uint32_t stored = 0;
    for (uint32_t i = 0; i < kept; ++i) {
        const uint32_t code = o.got_codes[i];
        if (!judged) {
            (void)codes_add(s, o, m, 0, ECUIO_OPERATION_CODE_NOT_JUDGED);
            break;
        }
        if (codes_holds(d, code) ||
            (o.got_status[i] & ECUIO_MODULE_CODES_MASK_DEFAULT) == 0) {
            ++stored;
            continue;
        }
        const uint32_t outcome = o.clear_caused
                                     ? ECUIO_OPERATION_CODE_LEFT
                                     : ECUIO_OPERATION_CODE_NO_CONSENT;
        recorded = codes_add(s, o, m, code, outcome, o.got_status[i]) && recorded;
        any = any || (outcome == ECUIO_OPERATION_CODE_LEFT && !o.mods[m].cleared);
    }
    if (judged && o.got_found > kCodesKept) {
        (void)codes_add(s, o, m, 0, ECUIO_OPERATION_CODE_NOT_JUDGED);
    }
    recorded = recorded && o.codes_n + stored <= kCausedMost;
    for (uint32_t i = 0; recorded && any && i < kept; ++i) {
        if (codes_holds(d, o.got_codes[i]) ||
            (o.got_status[i] & ECUIO_MODULE_CODES_MASK_DEFAULT) == 0) {
            (void)codes_add(s, o, m, o.got_codes[i],
                            ECUIO_OPERATION_CODE_STORED, o.got_status[i]);
        }
    }
    d.at = recorded && any ? codes_next::clear : codes_next::done;
    d.clears = 0;
    d.asks = 0;
}

inline void codes_after_told(ecuio_session_t* s, session_run& o, uint32_t m,
                             const ecuio_talk_result& r, const char* why,
                             int64_t now_us)
{
    module_codes& d = o.cmods[m];
    char what[100];
    if (r.end == ecuio_talk_end::answered && o.got_read) {
        codes_text("after:", o.got_found, o.got_codes, what, sizeof what);
        codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead,
                   what);
        codes_judge(s, o, m);
        d.due_us = now_us;
        d.read_us = now_us;
        d.after_n = static_cast<uint8_t>(
            (std::min)(static_cast<uint32_t>(o.got_found), kCodesKept));
        std::memcpy(d.after, o.got_codes, sizeof d.after);
        o.codes_first = static_cast<uint8_t>(m);
        return;
    }
    const bool again = d.before_read && r.end != ecuio_talk_end::refused &&
                       !codes_past(o, now_us);
    if (again) {
        d.due_us = now_us + kClosingAgainUs;
        return;
    }
    codes_why("after:", r, why, what, sizeof what);
    codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead, what);
    if (d.before_read) {
        (void)codes_add(s, o, m, 0, ECUIO_OPERATION_CODE_SILENT_AFTER);
        o.codes_own_silent = o.codes_own_silent || m == o.channel;
    }
    d.at = codes_next::done;
}

inline void codes_to_read(module_codes& d, int64_t now_us)
{
    d.at = codes_next::read;
    d.asks = 0;
    d.due_us = now_us + kClosingReadFloorUs;
}

inline codes_clear codes_clear_of(const ecuio_talk_result& r)
{
    switch (r.end) {
    case ecuio_talk_end::answered:
        return codes_clear::whole;
    case ecuio_talk_end::refused:
        return r.nrc == 0x21 || r.nrc == 0x22 ? codes_clear::busy
                                              : codes_clear::refused;
    case ecuio_talk_end::unanswered:
        return codes_clear::unanswered;
    case ecuio_talk_end::unsent:
        return codes_clear::unsent;
    default:
        return codes_clear::withdrawn;
    }
}

inline bool codes_maybe(codes_clear c)
{
    return c == codes_clear::busy || c == codes_clear::unanswered ||
           c == codes_clear::unsent;
}

inline void codes_caused_told(ecuio_session_t* s, session_run& o, uint32_t m,
                              const ecuio_talk_result& r, int64_t now_us)
{
    module_codes& d = o.cmods[m];
    char what[32];
    codes_why("", r, r.end == ecuio_talk_end::answered ? "answered" : nullptr,
              what, sizeof what);
    codes_line(s, module_rx_of(s, m), kCodesClearWhole,
               sizeof kCodesClearWhole, what + 1);
    const codes_clear now = codes_clear_of(r);
    const bool sticks =
        codes_maybe(d.clear) && !codes_maybe(now) && now != codes_clear::whole;
    d.clear = sticks ? d.clear : now;
    const bool again = now != codes_clear::whole &&
                       now != codes_clear::refused &&
                       ++d.clears < kClosingClearsMost;
    if (again) {
        d.at = codes_next::check;
        d.due_us = now_us + kClosingAgainUs;
        return;
    }
    d.clears = 0;
    codes_to_read(d, now_us);
}

enum class codes_read : uint8_t { unchanged, changed, over, unread };

enum class codes_verdict : uint8_t { left, seen, hidden, unknown };

constexpr codes_verdict kCodesVerdicts[7][4] = {
    {codes_verdict::left, codes_verdict::left, codes_verdict::left,
     codes_verdict::left},
    {codes_verdict::left, codes_verdict::seen, codes_verdict::hidden,
     codes_verdict::unknown},
    {codes_verdict::left, codes_verdict::unknown, codes_verdict::unknown,
     codes_verdict::unknown},
    {codes_verdict::left, codes_verdict::unknown, codes_verdict::unknown,
     codes_verdict::unknown},
    {codes_verdict::left, codes_verdict::unknown, codes_verdict::unknown,
     codes_verdict::unknown},
    {codes_verdict::left, codes_verdict::left, codes_verdict::left,
     codes_verdict::left},
    {codes_verdict::left, codes_verdict::left, codes_verdict::left,
     codes_verdict::left},
};
static_assert(static_cast<int>(codes_clear::withdrawn) == 6 &&
                  static_cast<int>(codes_read::unread) == 3,
              "kCodesVerdicts is one row a clear and one column a read");

inline codes_verdict codes_verdict_of(codes_clear c, codes_read r)
{
    return kCodesVerdicts[static_cast<size_t>(c)][static_cast<size_t>(r)];
}

inline void codes_settle(ecuio_operation_code_t& c, codes_verdict v,
                         bool present)
{
    const bool held = c.outcome == ECUIO_OPERATION_CODE_LEFT ||
                      c.outcome == ECUIO_OPERATION_CODE_STORED;
    if (!held || v == codes_verdict::left ||
        (present && v != codes_verdict::unknown)) {
        return;
    }
    if (v != codes_verdict::seen) {
        c.flags |= ECUIO_OPERATION_CODE_CLEAR_UNKNOWN;
        return;
    }
    c.flags |= ECUIO_OPERATION_CODE_MODULE_CLEARED;
    c.outcome = c.outcome == ECUIO_OPERATION_CODE_LEFT
                    ? ECUIO_OPERATION_CODE_CLEARED
                    : c.outcome;
}

inline codes_read codes_read_of(const session_run& o, const module_codes& d,
                                const ecuio_talk_result& r)
{
    if (r.end != ecuio_talk_end::answered || !o.got_read) {
        return codes_read::unread;
    }
    if (o.got_found > kCodesKept) {
        return codes_read::over;
    }
    const bool same =
        o.got_found == d.after_n &&
        std::is_permutation(d.after, d.after + d.after_n, o.got_codes);
    return same ? codes_read::unchanged : codes_read::changed;
}

inline void codes_settle_module(ecuio_session_t* s, session_run& o, uint32_t m,
                                codes_read read, const char* head)
{
    module_codes& d = o.cmods[m];
    const codes_verdict v = codes_verdict_of(d.clear, read);
    const uint32_t kept =
        (std::min)(static_cast<uint32_t>(o.got_found), kCodesKept);
    char what[100];
    size_t at = 0;
    ecuio_append_text(what, sizeof what, at, "%s", head);
    for (uint32_t i = d.first; i < uint32_t{d.first} + d.count; ++i) {
        ecuio_operation_code_t& c = o.codes_list[i];
        const bool caused = c.outcome == ECUIO_OPERATION_CODE_LEFT;
        codes_settle(c, v,
                     read != codes_read::unread &&
                         std::find(o.got_codes, o.got_codes + kept, c.dtc) !=
                             o.got_codes + kept);
        if (caused && at + 32 < sizeof what) {
            codes_dtc(what, sizeof what, at, c.dtc);
            ecuio_append_text(
                what, sizeof what, at, "%s",
                c.outcome == ECUIO_OPERATION_CODE_CLEARED ? " cleared"
                : (c.flags & ECUIO_OPERATION_CODE_CLEAR_UNKNOWN) != 0
                    ? " cleared or not"
                    : " left");
        }
    }
    codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead, what);
    d.at = codes_next::done;
}

inline void codes_reread_told(ecuio_session_t* s, session_run& o, uint32_t m,
                              const ecuio_talk_result& r, int64_t now_us)
{
    module_codes& d = o.cmods[m];
    const codes_read read = codes_read_of(o, d, r);
    if (read == codes_read::unread && ++d.asks < kClosingClearsMost) {
        d.due_us = now_us + kClosingAgainUs;
        return;
    }
    codes_settle_module(s, o, m, read,
                        read == codes_read::unread ? "not read back:"
                                                   : "caused:");
}

inline void codes_check_told(ecuio_session_t* s, session_run& o, uint32_t m,
                             const ecuio_talk_result& r, int64_t now_us)
{
    module_codes& d = o.cmods[m];
    const codes_read read = codes_read_of(o, d, r);
    char what[100];
    if (read == codes_read::unchanged) {
        codes_text("again:", o.got_found, o.got_codes, what, sizeof what);
        codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead,
                   what);
        d.at = codes_next::clear;
        d.read_us = now_us;
        d.due_us = now_us;
        o.codes_first = static_cast<uint8_t>(m);
        return;
    }
    d.due_us = now_us + kClosingAgainUs;
    codes_why("again:", r, nullptr, what, sizeof what);
    if (read == codes_read::unread && ++d.clears < kClosingClearsMost) {
        codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead,
                   what);
        return;
    }
    codes_settle_module(s, o, m, read,
                        read == codes_read::unread ? what : "again, changed:");
}

inline void codes_told(ecuio_session_t* s, session_run& o, uint32_t m,
                       closing_ask a, const ecuio_talk_result& r,
                       int64_t now_us)
{
    if (a == closing_ask::before) {
        codes_before_told(s, o, m, r, nullptr, now_us);
    } else if (a == closing_ask::after) {
        codes_after_told(s, o, m, r, nullptr, now_us);
    } else if (a == closing_ask::caused) {
        codes_caused_told(s, o, m, r, now_us);
    } else if (a == closing_ask::check) {
        codes_check_told(s, o, m, r, now_us);
    } else {
        codes_reread_told(s, o, m, r, now_us);
    }
}

inline closing_ask codes_ask_of(codes_next at)
{
    switch (at) {
    case codes_next::before:
        return closing_ask::before;
    case codes_next::after:
        return closing_ask::after;
    case codes_next::clear:
        return closing_ask::caused;
    case codes_next::check:
        return closing_ask::check;
    default:
        return closing_ask::reread;
    }
}

inline reach codes_offer(session_run& o, ecuio_request_engine* e, uint32_t m,
                         int64_t now_us)
{
    module_codes& d = o.cmods[m];
    const closing_ask a = codes_ask_of(d.at);
    const ecuio_talk_request t =
        a == closing_ask::caused
            ? closing_request(kCodesClearWhole, sizeof kCodesClearWhole,
                              ecuio_talk_kind::closing)
            : closing_request(kClosingRead, 3, ecuio_talk_kind::plain);
    o.got_read = false;
    o.got_found = 0;
    const reach got = closing_reach(o, e, m, t, now_us);
    if (got == reach::offered) {
        o.ask = a;
    }
    return got;
}

inline bool codes_before(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e, int64_t now_us)
{
    closing_told(s, o, e, now_us);
    if (o.codes != codes_stage::before) {
        return false;
    }
    if (o.codes_from_us == 0) {
        o.codes_from_us = now_us;
    }
    if (o.out) {
        return true;
    }
    const bool over = o.r.at == run_stage::done ||
                      now_us - o.codes_from_us >= kClosingLookBudgetUs;
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        module_codes& d = o.cmods[m];
        if (d.at != codes_next::before) {
            continue;
        }
        if (!codes_member(s, o, e, m)) {
            d.at = codes_next::done;
            continue;
        }
        ecuio_talk_result r;
        r.end = ecuio_talk_end::unsent;
        if (over) {
            e->chans[m].closing_visit = false;
            o.mods[m].visit_until_us = 0;
            codes_before_told(s, o, m, r, "skipped", now_us);
            continue;
        }
        if (now_us < d.due_us) {
            return true;
        }
        const reach got = codes_offer(o, e, m, now_us);
        if (got == reach::offered || got == reach::waiting) {
            return true;
        }
        codes_before_told(s, o, m, r,
                          got == reach::unopened ? "not opened" : nullptr,
                          now_us);
        if (d.at == codes_next::before) {
            return true;
        }
    }
    o.codes = o.r.at == run_stage::done ? codes_stage::done : codes_stage::live;
    return false;
}

inline void codes_drop(ecuio_session_t* s, session_run& o,
                       ecuio_request_engine* e, int64_t now_us)
{
    const int64_t clears_us =
        o.ask == closing_ask::after ? 0 : codes_ceiling_us(o);
    const bool over =
        o.codes == codes_stage::before
            ? now_us - o.codes_from_us >= kClosingLookBudgetUs
            : o.codes == codes_stage::after &&
                  codes_past(o, now_us - clears_us);
    closing_ask a = closing_ask::none;
    if (!o.out || !o.closing_out || o.ask < closing_ask::before || !over ||
        !codes_withdrawn(o, e, &a)) {
        return;
    }
    ecuio_talk_result r;
    r.end = a == closing_ask::caused ? ecuio_talk_end::lapsed
                                     : ecuio_talk_end::unanswered;
    if (a == closing_ask::before) {
        codes_before_told(s, o, o.talk_at, r, "skipped", now_us);
    } else {
        codes_told(s, o, o.talk_at, a, r, now_us);
    }
}

inline uint32_t codes_checks_of(const session_run& o)
{
    uint32_t c = 0;
    for (uint32_t i = 0; i < o.codes_n; ++i) {
        const uint32_t out = o.codes_list[i].outcome;
        const bool caused = out == ECUIO_OPERATION_CODE_CLEARED ||
                            out == ECUIO_OPERATION_CODE_LEFT ||
                            out == ECUIO_OPERATION_CODE_NO_CONSENT;
        c |= caused ? ECUIO_OPERATION_CHECK_CODES_CAUSED : 0u;
        c |= out == ECUIO_OPERATION_CODE_LEFT ||
                     out == ECUIO_OPERATION_CODE_NO_CONSENT
                 ? ECUIO_OPERATION_CHECK_CODES_LEFT
                 : 0u;
        c |= (caused || out == ECUIO_OPERATION_CODE_STORED) &&
                     (o.codes_list[i].flags &
                      ECUIO_OPERATION_CODE_CLEAR_UNKNOWN) == 0
                 ? 0u
                 : ECUIO_OPERATION_CHECK_CODES_UNREAD;
    }
    c |= o.codes_unkept ? ECUIO_OPERATION_CHECK_CODES_UNREAD : 0u;
    return c | (o.codes_over != 0 ? ECUIO_OPERATION_CHECK_CODES_CAUSED |
                                        ECUIO_OPERATION_CHECK_CODES_LEFT
                                  : 0u);
}

inline void codes_start_after(session_run& o, int64_t now_us)
{
    o.codes = codes_stage::after;
    o.codes_from_us = now_us;
    for (module_codes& d : o.cmods) {
        if (d.at == codes_next::live) {
            d.at = codes_next::after;
            d.asks = 0;
            d.due_us = now_us;
        }
    }
}

inline bool codes_after(ecuio_session_t* s, session_run& o,
                        ecuio_request_engine* e, int64_t now_us)
{
    if (o.codes == codes_stage::live && o.closing_silent) {
        o.codes = codes_stage::done;
    }
    if (o.codes == codes_stage::live) {
        codes_start_after(o, now_us);
    }
    if (o.codes != codes_stage::after) {
        return false;
    }
    if (o.out) {
        return true;
    }
    bool left = false;
    for (uint32_t k = 0; k < e->chan_count; ++k) {
        const uint32_t m = (o.codes_first + k) % e->chan_count;
        module_codes& d = o.cmods[m];
        if (d.at == codes_next::done || d.at == codes_next::before) {
            continue;
        }
        if (d.at == codes_next::clear && d.read_us != now_us) {
            d.at = ++d.clears < kClosingClearsMost ? codes_next::check
                                                   : codes_next::done;
            d.due_us = now_us;
            if (d.at == codes_next::done) {
                codes_line(s, module_rx_of(s, m), kCodesClearWhole,
                           sizeof kCodesClearWhole, "not sent");
                codes_settle_module(s, o, m, codes_read::unread, "caused:");
                continue;
            }
        }
        if (m != o.channel && o.cmods[o.channel].at == codes_next::after) {
            left = true;
            continue;
        }
        if (m != o.channel && o.codes_own_silent) {
            d.at = codes_next::done;
            continue;
        }
        if (module_part_written(s, o, e, m)) {
            d.at = codes_next::done;
            continue;
        }
        if (now_us < d.due_us) {
            left = true;
            continue;
        }
        const closing_ask a = codes_ask_of(d.at);
        const reach got = codes_offer(o, e, m, now_us);
        if (got == reach::offered || got == reach::waiting) {
            return true;
        }
        ecuio_talk_result r;
        r.end = a == closing_ask::caused       ? ecuio_talk_end::lapsed
                : got == reach::unopened ? ecuio_talk_end::unanswered
                                         : ecuio_talk_end::unsent;
        codes_told(s, o, m, a, r, now_us);
        left = left || d.at != codes_next::done;
    }
    if (left) {
        return true;
    }
    o.codes_checks = codes_checks_of(o);
    o.codes = codes_stage::done;
    return false;
}

inline bool codes_module_cleared_caused(const session_run& o, uint32_t rx)
{
    for (uint32_t i = 0; i < o.codes_n; ++i) {
        if (o.codes_list[i].rx == rx &&
            o.codes_list[i].outcome == ECUIO_OPERATION_CODE_CLEARED) {
            return true;
        }
    }
    return false;
}

inline void codes_summary(const session_run& o, char* out, size_t cap)
{
    uint32_t n[7] = {};
    uint32_t with = 0;
    uint32_t without = 0;
    for (uint32_t i = 0; i < o.codes_n; ++i) {
        const ecuio_operation_code_t& c = o.codes_list[i];
        ++n[(std::min)(c.outcome, 6u)];
        if (c.outcome == ECUIO_OPERATION_CODE_STORED &&
            (c.flags & ECUIO_OPERATION_CODE_MODULE_CLEARED) != 0) {
            ++(codes_module_cleared_caused(o, c.rx) ? with : without);
        }
    }
    out[0] = '\0';
    size_t at = 0;
    const char* lead = "codes the run caused: ";
    if (n[ECUIO_OPERATION_CODE_CLEARED] != 0) {
        ecuio_append_text(
            out, cap, at, "%s%u cleared", lead,
            static_cast<unsigned>(n[ECUIO_OPERATION_CODE_CLEARED]));
        lead = "; ";
    }
    if (with != 0) {
        ecuio_append_text(out, cap, at, "%s%u earlier codes cleared with them",
                          lead, static_cast<unsigned>(with));
        lead = "; ";
    }
    static const uint32_t kinds[5] = {
        ECUIO_OPERATION_CODE_LEFT, ECUIO_OPERATION_CODE_NO_CONSENT,
        ECUIO_OPERATION_CODE_SILENT_AFTER, ECUIO_OPERATION_CODE_NOT_JUDGED,
        ECUIO_OPERATION_CODE_LEFT};
    static const char* const heads[5] = {
        "left: ", "left with no consent to clear: ", "not read after: ",
        "not judged, so not cleared: ", "cleared or not: "};
    for (uint32_t k = 0; k < 5; ++k) {
        const char* sep = heads[k];
        for (uint32_t i = 0; i < o.codes_n; ++i) {
            const ecuio_operation_code_t& c = o.codes_list[i];
            const bool unknown =
                (c.flags & ECUIO_OPERATION_CODE_CLEAR_UNKNOWN) != 0;
            if (c.outcome != kinds[k] || (k == 0 && unknown) ||
                (k == 4 && !unknown)) {
                continue;
            }
            ecuio_append_text(out, cap, at, "%s%s%X", lead, sep,
                              static_cast<unsigned>(c.rx));
            if (k < 2 || k == 4) {
                codes_dtc(out, cap, at, c.dtc);
            }
            lead = "";
            sep = ", ";
        }
        lead = sep == heads[k] ? lead : "; ";
    }
    if (without != 0) {
        ecuio_append_text(out, cap, at,
                          "%s%u earlier codes cleared without them", lead,
                          static_cast<unsigned>(without));
    }
    if (o.codes_over != 0) {
        ecuio_append_text(out, cap, at, "%s%u more not kept",
                          o.codes_n == 0 ? "codes the run caused: " : "; ",
                          static_cast<unsigned>(o.codes_over));
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_CODES_H */
