#ifndef ECUIO_REQUEST_OPERATION_CLOSING_H
#define ECUIO_REQUEST_OPERATION_CLOSING_H

#include "operation_session.h"
#include "request_engine.h"
#include "session.h"
#include "tier3_ceiling.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ecuio_operation {

/* A functional request handed to the worker: to 0x18DB33F1 from a 29-bit
 * module, else 0x7DF */
inline void aside_bytes(const ecuio_session_t* s, const session_run& o,
                        ecuio_request_engine* e, const uint8_t* bytes,
                        uint8_t len)
{
    std::memcpy(e->aside, bytes, len);
    e->aside_len = len;
    e->aside_tx = s->module_tx[o.channel] > 0x7FFu ? 0x18DB33F1u : 0x7DFu;
    e->aside_due = true;
}

inline void aside(const ecuio_session_t* s, const session_run& o,
                  ecuio_request_engine* e, uint8_t sid, uint8_t sub)
{
    const uint8_t two[2] = {sid, sub};
    aside_bytes(s, o, e, two, 2);
}

/* A line for the transport's own log; one past the slot's room is lost */
inline char* log_slot(ecuio_session_t* s)
{
    ecuio_run_lines& l = s->run_lines;
    return l.count < ecuio_run_lines::kMost ? l.text[l.count++] : nullptr;
}

static_assert(ECUIO_PLUGIN_CLOSING_REQUEST_MAX <=
                  sizeof(ecuio_request_engine::aside),
              "a functional closing step is one aside");
static_assert(ECUIO_PLUGIN_CLOSING_REQUEST_MAX <= ECUIO_ENGINE_PDU_SINGLE,
              "a closing step fits one frame, an ELM327's too");

constexpr int64_t kClosingVisitUs = 2000000;

inline bool closing_done(const session_run& o)
{
    return o.closing_at >= o.p->closing.size() && !o.closing_aside &&
           !o.closing_out;
}

inline ecuio_talk_offer offer_closing_to(session_run& o,
                                         ecuio_request_engine* e, uint32_t m,
                                         const closing_step& c, int64_t now_us)
{
    ecuio_talk_request t;
    t.pdu = c.bytes;
    t.len = c.len;
    t.echo = c.bytes[0] == 0x31 ? uint8_t{3} : uint8_t{1};
    t.kind = ecuio_talk_kind::closing;
    t.pending_us = static_cast<int32_t>(o.pending_us);
    const ecuio_talk_offer taken = ecuio_engine_offer_talk(e, m, t, now_us);
    if (taken != ecuio_talk_offer::taken) {
        return taken;
    }
    o.out = true;
    o.closing_out = true;
    o.talk_at = m;
    o.sid = c.bytes[0];
    return taken;
}

inline ecuio_talk_offer offer_closing(session_run& o, ecuio_request_engine* e,
                                      const closing_step& c, int64_t now_us)
{
    return offer_closing_to(o, e, o.channel, c, now_us);
}

inline bool module_held(const session_run& o, const ecuio_request_engine* e)
{
    return o.closing_held || e->chans[o.channel].part_written;
}

/* true while a routine goes before the leave */
inline bool closing_routine(session_run& o, ecuio_request_engine* e,
                            int64_t now_us)
{
    if (o.closing_at >= o.p->closing.size() || o.closing_stopped ||
        clears(o.p->closing[o.closing_at]) || module_held(o, e)) {
        return false;
    }
    if (offer_closing(o, e, o.p->closing[o.closing_at], now_us) !=
        ecuio_talk_offer::taken) {
        o.closing_stopped = true;
        return false;
    }
    return true;
}

inline void log_closing_at(ecuio_session_t* s, const closing_step& c,
                           uint32_t rx, const char* what)
{
    char* line = log_slot(s);
    if (line == nullptr) {
        return;
    }
    char bytes[3 * ECUIO_PLUGIN_CLOSING_REQUEST_MAX] = {};
    for (uint8_t i = 0; i < c.len; ++i) {
        std::snprintf(bytes + (i == 0 ? 0 : 3 * i - 1), 4,
                      i == 0 ? "%02X" : " %02X",
                      static_cast<unsigned>(c.bytes[i]));
    }
    std::snprintf(line, sizeof s->run_lines.text[0], "run closing  %X  %s  %s",
                  static_cast<unsigned>(rx), bytes, what);
}

inline void log_closing(ecuio_session_t* s, const session_run& o,
                        const char* what)
{
    log_closing_at(s, o.p->closing[o.closing_at], o.p->rx_id, what);
}

inline uint32_t module_rx_of(const ecuio_session_t* s, uint32_t m)
{
    return m < s->module_rx.size() ? s->module_rx[m] : 0u;
}

inline void closing_told(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e)
{
    if (o.closing_told) {
        return;
    }
    o.closing_told = true;
    const ecuio_talk_result& r = o.closing_end;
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
    const closing_step& c = o.p->closing[o.closing_at];
    if (c.modules) {
        const uint32_t m = o.closing_module++;
        log_closing_at(s, c, module_rx_of(s, m), what);
        e->chans[m].closing_visit = false;
        return;
    }
    log_closing(s, o, what);
    ++o.closing_at;
}

inline bool module_part_written(const ecuio_session_t* s, const session_run& o,
                                const ecuio_request_engine* e, uint32_t m)
{
    return e->chans[m].part_written ||
           (s->part_written.load() & (1u << m)) != 0 ||
           (m == o.channel && o.closing_held);
}

/* true while a module's clear is out or its visit is awaited */
inline bool closing_modules(ecuio_session_t* s, session_run& o,
                            ecuio_request_engine* e, const closing_step& c,
                            int64_t now_us)
{
    while (o.closing_module < e->chan_count) {
        const uint32_t m = o.closing_module;
        ecuio_engine_channel& ch = e->chans[m];
        const uint32_t rx = module_rx_of(s, m);
        if (ch.functional) {
            ++o.closing_module;
            continue;
        }
        if (module_part_written(s, o, e, m)) {
            log_closing_at(s, c, rx,
                           "skipped: the module was left part-written");
            ++o.closing_module;
            continue;
        }
        if (!ecuio_engine_module_hears(ch)) {
            if (ch.closing_unopened || (o.closing_visit_until_us != 0 &&
                                        now_us >= o.closing_visit_until_us)) {
                ch.closing_unopened = false;
                ch.closing_visit = false;
                o.closing_visit_until_us = 0;
                log_closing_at(s, c, rx,
                               "skipped: it couldn't be opened for the clear");
                ++o.closing_module;
                continue;
            }
            if (!ch.closing_visit) {
                ch.closing_visit = true;
                o.closing_visit_until_us = now_us + kClosingVisitUs;
                ecuio_engine_visit_want(e, m);
            }
            return true;
        }
        o.closing_visit_until_us = 0;
        ch.closing_visit = true;
        if (offer_closing_to(o, e, m, c, now_us) != ecuio_talk_offer::taken) {
            ch.closing_visit = false;
            log_closing_at(s, c, rx, "unsent");
            ++o.closing_module;
            continue;
        }
        return true;
    }
    return false;
}

inline bool closing_settled(const session_run& o, int64_t now_us)
{
    const int64_t from =
        o.closing_keep_us != 0 ? o.closing_keep_us : o.closing_left_us;
    return now_us - from >= int64_t{o.p->closing_settle_ms} * 1000;
}

inline const char* closing_skip(const ecuio_session_t* s, const session_run& o,
                                const ecuio_request_engine* e,
                                const closing_step& c)
{
    const ecuio_engine_channel& ch = e->chans[o.channel];
    if (c.modules) {
        return nullptr;
    }
    if (module_held(o, e) ||
        (s->part_written.load() & (1u << o.channel)) != 0) {
        return "skipped: the module was left part-written";
    }
    if (c.functional && s->part_written.load() != 0) {
        return "skipped: a module was left part-written";
    }
    if (!ecuio_tier3_closing_allowed(c.bytes[0], c.bytes[1]) ||
        c.len > sizeof e->aside) {
        return "skipped: outside the closing ceiling";
    }
    if (o.closing_stopped) {
        return "skipped: a closing request wasn't sent";
    }
    const bool entered = programming_of(*o.p)
                             ? o.own == own_step::entered
                             : ch.session_step == ECUIO_SESSION_STATE_ENTERED;
    if (!clears(c) && !entered) {
        return "skipped: the run's session wasn't entered";
    }
    return nullptr;
}

/* true while a closing step is out or due */
inline bool closing_due(ecuio_session_t* s, session_run& o,
                        ecuio_request_engine* e, int64_t now_us)
{
    closing_told(s, o, e);
    if (o.closing_left_us == 0) {
        o.closing_left_us = now_us;
    }
    e->closing_quiet = true;
    while (!o.out && o.closing_at < o.p->closing.size()) {
        const closing_step& c = o.p->closing[o.closing_at];
        if (const char* why = closing_skip(s, o, e, c)) {
            log_closing(s, o, why);
            ++o.closing_at;
            continue;
        }
        if (!closing_settled(o, now_us)) {
            return true;
        }
        if (c.modules) {
            if (closing_modules(s, o, e, c, now_us)) {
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
        log_closing(s, o, "sent to every module");
        ++o.closing_at;
    }
    return o.out;
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_CLOSING_H */
