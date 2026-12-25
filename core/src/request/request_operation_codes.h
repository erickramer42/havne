#ifndef ECUIO_REQUEST_OPERATION_CODES_H
#define ECUIO_REQUEST_OPERATION_CODES_H

#include "bounded_text.h"
#include "request_operation_keyoff.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>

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

inline bool codes_past(const session_run& o, int64_t now_us)
{
    return now_us - o.codes_from_us >= kCodesWaitUs;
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
                              const ecuio_talk_result& r, const char* why)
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
    } else {
        d.before_silent = why == nullptr && r.end == ecuio_talk_end::unanswered;
        codes_why("before:", r, why, what, sizeof what);
    }
    d.at = codes_next::live;
    codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead, what);
}

inline ecuio_operation_code_t* codes_entry(session_run& o, uint32_t rx,
                                           uint32_t dtc)
{
    for (uint32_t i = 0; i < o.codes_n; ++i) {
        ecuio_operation_code_t& c = o.codes_list[i];
        if (c.rx == rx && c.dtc == dtc &&
            c.outcome != ECUIO_OPERATION_CODE_SILENT_AFTER &&
            c.outcome != ECUIO_OPERATION_CODE_NOT_JUDGED) {
            return &c;
        }
    }
    return nullptr;
}

inline bool codes_known(session_run& o, uint32_t rx, uint32_t code,
                        uint8_t status)
{
    ecuio_operation_code_t* c = codes_entry(o, rx, code);
    if (c == nullptr) {
        return false;
    }
    if (c->outcome == ECUIO_OPERATION_CODE_CLEARED &&
        (status & ECUIO_MODULE_CODES_MASK_DEFAULT) != 0) {
        c->outcome = ECUIO_OPERATION_CODE_LEFT;
        c->flags = ECUIO_OPERATION_CODE_SET_AGAIN;
        c->status = status;
    }
    return true;
}

inline bool codes_set_again(const session_run& o, uint32_t rx)
{
    for (uint32_t i = 0; i < o.codes_n; ++i) {
        const ecuio_operation_code_t& c = o.codes_list[i];
        if (c.rx == rx && (c.flags & ECUIO_OPERATION_CODE_SET_AGAIN) != 0) {
            return true;
        }
    }
    return false;
}

inline bool codes_write_whole(const session_run& o)
{
    return o.p == nullptr || !o.p->has_flash ||
           o.f.result == flash_end::written;
}

inline void codes_judge(const ecuio_session_t* s, session_run& o, uint32_t m)
{
    module_codes& d = o.cmods[m];
    const uint32_t rx = module_rx_of(s, m);
    const uint32_t kept =
        (std::min)(static_cast<uint32_t>(o.got_found), kCodesKept);
    const bool judged = d.before_read && !d.before_more;
    bool any = false;
    for (uint32_t i = 0; i < kept; ++i) {
        const uint32_t code = o.got_codes[i];
        if (!judged) {
            (void)codes_add(s, o, m, 0, ECUIO_OPERATION_CODE_NOT_JUDGED);
            break;
        }
        if (codes_known(o, rx, code, o.got_status[i]) || codes_holds(d, code) ||
            (o.got_status[i] & ECUIO_MODULE_CODES_MASK_DEFAULT) == 0) {
            continue;
        }
        (void)codes_add(s, o, m, code,
                        o.clear_caused ? ECUIO_OPERATION_CODE_LEFT
                                       : ECUIO_OPERATION_CODE_NO_CONSENT,
                        o.got_status[i]);
        any = true;
    }
    if (judged && o.got_found > kCodesKept) {
        (void)codes_add(s, o, m, 0, ECUIO_OPERATION_CODE_NOT_JUDGED);
    }
    const bool due = o.clear_caused && !d.plan_cleared && judged &&
                     o.got_found <= kCodesKept && any &&
                     (!o.codes_again || !codes_set_again(o, rx));
    const bool clear = due && codes_write_whole(o);
    o.codes_withheld = o.codes_withheld || (due && !clear);
    for (uint32_t i = 0; clear && any && i < kept; ++i) {
        if (codes_entry(o, rx, o.got_codes[i]) == nullptr) {
            (void)codes_add(s, o, m, o.got_codes[i],
                            ECUIO_OPERATION_CODE_STORED, o.got_status[i]);
        }
    }
    d.at = clear ? codes_next::clear : codes_next::done;
}

inline void codes_set_again_line(ecuio_session_t* s, session_run& o, uint32_t m)
{
    const uint32_t rx = module_rx_of(s, m);
    char what[100];
    size_t at = 0;
    ecuio_append_text(what, sizeof what, at, "set again after its clear:");
    bool any = false;
    for (uint32_t i = 0; i < o.codes_n && at + 24 < sizeof what; ++i) {
        const ecuio_operation_code_t& c = o.codes_list[i];
        if (c.rx == rx && c.outcome == ECUIO_OPERATION_CODE_LEFT &&
            (c.flags & ECUIO_OPERATION_CODE_SET_AGAIN) != 0) {
            codes_dtc(what, sizeof what, at, c.dtc);
            any = true;
        }
    }
    if (any) {
        codes_line(s, rx, kClosingRead, sizeof kClosingRead, what);
    }
}

inline void codes_after_told(ecuio_session_t* s, session_run& o, uint32_t m,
                             const ecuio_talk_result& r, const char* why,
                             int64_t now_us)
{
    module_codes& d = o.cmods[m];
    const char* head = o.codes_again ? "again:" : "after:";
    char what[100];
    if (r.end == ecuio_talk_end::answered && o.got_read) {
        codes_text(head, o.got_found, o.got_codes, what, sizeof what);
        d.after_read = true;
        codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead,
                   what);
        d.again = !o.codes_again && d.before_read && !d.before_more &&
                  o.got_found <= kCodesKept;
        codes_judge(s, o, m);
        codes_set_again_line(s, o, m);
        d.due_us = now_us;
        o.codes_first = static_cast<uint8_t>(m);
        return;
    }
    const bool again = r.end != ecuio_talk_end::refused &&
                       (!o.codes_again || r.end == ecuio_talk_end::unsent) &&
                       !codes_past(o, now_us);
    if (again) {
        d.due_us =
            r.end == ecuio_talk_end::unsent ? now_us + kClosingAgainUs : now_us;
        return;
    }
    codes_why(head, r, why, what, sizeof what);
    codes_line(s, module_rx_of(s, m), kClosingRead, sizeof kClosingRead, what);
    d.at = codes_next::done;
    if (!o.codes_again) {
        (void)codes_add(s, o, m, 0, ECUIO_OPERATION_CODE_SILENT_AFTER);
        o.codes_own_silent = o.codes_own_silent || m == o.channel;
    }
}

inline codes_clear codes_clear_of(const ecuio_talk_result& r)
{
    return r.end == ecuio_talk_end::answered     ? codes_clear::whole
           : r.end == ecuio_talk_end::unanswered ? codes_clear::unknown
                                                 : codes_clear::refused;
}

/* A code the read back shows was left; one it can't show is unknown
 * unless the clear never reached the module */
inline void codes_settle(ecuio_operation_code_t& c, codes_clear clear,
                         bool read, bool present)
{
    const bool held = c.outcome == ECUIO_OPERATION_CODE_LEFT ||
                      c.outcome == ECUIO_OPERATION_CODE_STORED;
    if (!held || present) {
        return;
    }
    if (!read) {
        c.flags |= clear == codes_clear::refused
                       ? 0u
                       : ECUIO_OPERATION_CODE_CLEAR_UNKNOWN;
        return;
    }
    c.flags &= ~ECUIO_OPERATION_CODE_CLEAR_UNKNOWN;
    c.flags |= ECUIO_OPERATION_CODE_MODULE_CLEARED;
    c.outcome = c.outcome == ECUIO_OPERATION_CODE_LEFT
                    ? ECUIO_OPERATION_CODE_CLEARED
                    : c.outcome;
}

inline void codes_settle_module(ecuio_session_t* s, session_run& o, uint32_t m,
                                bool read)
{
    module_codes& d = o.cmods[m];
    const uint32_t rx = module_rx_of(s, m);
    const uint32_t kept =
        d.clear == codes_clear::refused
            ? 0u
            : (std::min)(static_cast<uint32_t>(o.got_found), kCodesKept);
    char what[100];
    size_t at = 0;
    ecuio_append_text(
        what, sizeof what, at, "%s",
        read || d.clear == codes_clear::refused ? "caused:" : "not read back:");
    bool named = false;
    for (uint32_t i = 0; i < o.codes_n; ++i) {
        ecuio_operation_code_t& c = o.codes_list[i];
        if (c.rx != rx) {
            continue;
        }
        const bool caused = c.outcome == ECUIO_OPERATION_CODE_LEFT;
        named = named || caused;
        codes_settle(c, d.clear, read,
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
    if (!named && read) {
        codes_text("read back:", o.got_found, o.got_codes, what, sizeof what);
    } else if (!named) {
        std::snprintf(what, sizeof what, "not read back");
    }
    codes_line(s, rx, kClosingRead, sizeof kClosingRead, what);
    d.at = codes_next::done;
}

/* One whole clear; read back once unless it never reached the module */
inline void codes_caused_told(ecuio_session_t* s, session_run& o, uint32_t m,
                              const ecuio_talk_result& r, int64_t now_us)
{
    module_codes& d = o.cmods[m];
    char what[32];
    codes_why("", r, r.end == ecuio_talk_end::answered ? "answered" : nullptr,
              what, sizeof what);
    codes_line(s, module_rx_of(s, m), kCodesClearWhole, sizeof kCodesClearWhole,
               what + 1);
    d.clear = codes_clear_of(r);
    if (d.clear == codes_clear::refused) {
        codes_settle_module(s, o, m, false);
        return;
    }
    d.at = codes_next::read;
    d.due_us = now_us;
}

inline void codes_reread_told(ecuio_session_t* s, session_run& o, uint32_t m,
                              const ecuio_talk_result& r)
{
    const bool listed = r.end == ecuio_talk_end::answered && o.got_read;
    o.got_found = listed ? o.got_found : uint8_t{0};
    codes_settle_module(s, o, m, listed && o.got_found <= kCodesKept);
}

inline bool codes_busy_again(session_run& o, uint32_t m, closing_ask a,
                             const ecuio_talk_result& r, int64_t now_us)
{
    const int64_t window_us =
        a == closing_ask::caused || a == closing_ask::reread ? kCodesWaitUs : 0;
    if (r.end != ecuio_talk_end::refused ||
        r.nrc != ECUIO_NRC_BUSY_REPEAT_REQUEST ||
        codes_past(o, now_us - window_us)) {
        return false;
    }
    o.cmods[m].due_us = now_us + kBusyGapUs;
    return true;
}

inline void codes_told(ecuio_session_t* s, session_run& o, uint32_t m,
                       closing_ask a, const ecuio_talk_result& r,
                       int64_t now_us)
{
    if (codes_busy_again(o, m, a, r, now_us)) {
        return;
    }
    if (a == closing_ask::before) {
        codes_before_told(s, o, m, r, nullptr);
    } else if (a == closing_ask::after) {
        codes_after_told(s, o, m, r, nullptr, now_us);
    } else if (a == closing_ask::caused) {
        codes_caused_told(s, o, m, r, now_us);
    } else {
        codes_reread_told(s, o, m, r);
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
        if (a == closing_ask::caused) {
            o.clear_by_codes = true;
        }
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
    const bool over =
        o.r.at == run_stage::done || now_us - o.codes_from_us >= kCodesWaitUs;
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
            codes_before_told(s, o, m, r, "skipped");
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
                          got == reach::unopened ? "not opened" : nullptr);
    }
    o.codes = o.r.at == run_stage::done ? codes_stage::done : codes_stage::live;
    return false;
}

inline void codes_drop(ecuio_session_t* s, session_run& o,
                       ecuio_request_engine* e, int64_t now_us)
{
    const int64_t clears_us = o.ask == closing_ask::after ? 0 : kCodesWaitUs;
    const bool over = o.codes == codes_stage::before
                          ? now_us - o.codes_from_us >= kCodesWaitUs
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
        codes_before_told(s, o, o.talk_at, r, "skipped");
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
            d.at = d.before_read ? codes_next::after : codes_next::done;
            d.due_us = now_us;
        }
    }
}

inline bool codes_read_again(session_run& o, uint32_t n, int64_t now_us)
{
    if (o.codes_again) {
        return false;
    }
    o.codes_again = true;
    o.codes_from_us = now_us;
    bool any = false;
    for (uint32_t m = 0; m < n; ++m) {
        module_codes& d = o.cmods[m];
        d.at = d.again ? codes_next::after : d.at;
        d.due_us = now_us;
        any = any || d.again;
    }
    return any;
}

inline bool codes_after(ecuio_session_t* s, session_run& o,
                        ecuio_request_engine* e, int64_t now_us)
{
    if (o.p->close_ignition_off && o.codes != codes_stage::off &&
        o.codes != codes_stage::done) {
        o.codes_checks = codes_checks_of(o);
        o.codes = codes_stage::done;
    }
    if (o.codes == codes_stage::live && o.closing_silent) {
        if (o.cmods[o.channel].before_read) {
            (void)codes_add(s, o, o.channel, 0,
                            ECUIO_OPERATION_CODE_SILENT_AFTER);
        }
        o.codes_checks = codes_checks_of(o);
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
        if (m != o.channel && o.cmods[o.channel].at == codes_next::after) {
            left = true;
            continue;
        }
        if (m != o.channel && (o.codes_own_silent || module_held(o, e))) {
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
    if (left || codes_read_again(o, e->chan_count, now_us)) {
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
    static const uint32_t kinds[6] = {
        ECUIO_OPERATION_CODE_LEFT,         ECUIO_OPERATION_CODE_NO_CONSENT,
        ECUIO_OPERATION_CODE_SILENT_AFTER, ECUIO_OPERATION_CODE_NOT_JUDGED,
        ECUIO_OPERATION_CODE_LEFT,         ECUIO_OPERATION_CODE_LEFT};
    static const char* const heads[6] = {
        "left: ",
        "left with no consent to clear: ",
        "not read after: ",
        "not judged, so not cleared: ",
        "cleared or not: ",
        "set again after its clear, so not cleared again: "};
    for (uint32_t k = 0; k < 6; ++k) {
        const char* sep = heads[k];
        for (uint32_t i = 0; i < o.codes_n; ++i) {
            const ecuio_operation_code_t& c = o.codes_list[i];
            const bool unknown =
                (c.flags & ECUIO_OPERATION_CODE_CLEAR_UNKNOWN) != 0;
            const bool again = (c.flags & ECUIO_OPERATION_CODE_SET_AGAIN) != 0;
            const uint32_t is = unknown ? 4u : again ? 5u : 0u;
            if (c.outcome != kinds[k] ||
                (c.outcome == ECUIO_OPERATION_CODE_LEFT && is != k)) {
                continue;
            }
            ecuio_append_text(out, cap, at, "%s%s%X", lead, sep,
                              static_cast<unsigned>(c.rx));
            if (k < 2 || k >= 4) {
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
    if (o.codes_withheld) {
        ecuio_append_text(out, cap, at,
                          "%sthe write didn't end whole: its clear of the "
                          "modules' codes wasn't sent",
                          at == 0 ? "" : "; ");
    }
}

inline size_t words_room(size_t cap, std::initializer_list<const char*> parts)
{
    size_t used = 0;
    for (const char* part : parts) {
        if (part[0] != '\0') {
            used += std::strlen(part) + 2;
        }
    }
    return used < cap ? cap - used : 0;
}

inline void codes_coverage(const ecuio_session_t* s, const session_run& o,
                           char* out, size_t cap)
{
    constexpr size_t kRoom = 120;
    cap = (std::min)(cap, kRoom);
    out[0] = '\0';
    if (o.codes != codes_stage::done || o.codes_n != 0 || o.codes_over != 0 ||
        o.codes_withheld || o.codes_unkept) {
        return;
    }
    const size_t n = (std::min)(s->module_rx.size(),
                                static_cast<size_t>(ECUIO_MAX_CHANNELS));
    const auto group = [&o, n](size_t m) {
        const module_codes& d = o.cmods[m];
        return d.before_read ? (d.after_read ? 0u : 1u)
                             : (d.before_silent ? 2u : 3u);
    };
    static const char* const heads[] = {"; read ", "; not read after ",
                                        "; silent ", "; not asked "};
    uint32_t seen[std::size(heads)] = {};
    for (size_t m = 0; m < n; ++m) {
        ++seen[group(m)];
    }
    if (seen[0] + seen[1] + seen[2] == 0) {
        return;
    }
    const char* const lead = seen[1] == 0 ? "codes the run caused: none"
                                          : "codes the run caused: unknown";
    if (std::strlen(lead) >= cap) {
        return;
    }
    size_t at = 0;
    ecuio_append_text(out, cap, at, "%s", lead);
    constexpr size_t kAddress = 8;
    constexpr size_t kTail = 26;
    uint32_t left = seen[0] + seen[1] + seen[2] + seen[3];
    for (uint32_t k = 0; k < std::size(heads); ++k) {
        const char* sep = heads[k];
        for (size_t m = 0; m < n && left != 0; ++m) {
            if (group(m) != k) {
                continue;
            }
            const size_t head = std::strlen(sep);
            if (at + head + kAddress + (left > 1 ? kTail : 0) >= cap) {
                const bool here = left == seen[k];
                char tail[sizeof "; not read after +4294967295 more modules"];
                if (here) {
                    std::snprintf(tail, sizeof tail, "%s+%u more", sep,
                                  static_cast<unsigned>(left));
                } else {
                    std::snprintf(tail, sizeof tail, "; +%u more modules",
                                  static_cast<unsigned>(left));
                }
                if (at + std::strlen(tail) < cap) {
                    ecuio_append_text(out, cap, at, "%s", tail);
                } else if (at == std::strlen(lead)) {
                    out[0] = '\0';
                }
                return;
            }
            ecuio_append_text(out, cap, at, "%s%X", sep,
                              static_cast<unsigned>(s->module_rx[m]));
            sep = ", ";
            --left;
            --seen[k];
        }
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_CODES_H */
