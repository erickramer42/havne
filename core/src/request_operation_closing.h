#ifndef ECUIO_REQUEST_OPERATION_CLOSING_H
#define ECUIO_REQUEST_OPERATION_CLOSING_H

#include "operation_session.h"
#include "request_engine.h"
#include "session.h"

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

inline bool offer_closing(session_run& o, ecuio_request_engine* e,
                          const closing_step& c, int64_t now_us)
{
    ecuio_talk_request t;
    t.pdu = c.bytes;
    t.len = c.len;
    t.echo = c.bytes[0] == 0x31 ? uint8_t{3} : uint8_t{1};
    t.kind = ecuio_talk_kind::closing;
    t.pending_us = static_cast<int32_t>(o.pending_us);
    if (ecuio_engine_offer_talk(e, o.channel, t, now_us) !=
        ecuio_talk_offer::taken) {
        return false;
    }
    o.out = true;
    o.closing_out = true;
    o.talk_at = o.channel;
    o.sid = c.bytes[0];
    return true;
}

/* true while a routine goes before the leave */
inline bool closing_routine(session_run& o, ecuio_request_engine* e,
                            int64_t now_us)
{
    if (o.closing_at >= o.p->closing.size() || o.closing_stopped ||
        clears(o.p->closing[o.closing_at]) ||
        e->chans[o.channel].part_written) {
        return false;
    }
    if (!offer_closing(o, e, o.p->closing[o.closing_at], now_us)) {
        o.closing_stopped = true;
        return false;
    }
    return true;
}

inline void log_closing(ecuio_session_t* s, const session_run& o,
                        const char* what)
{
    char* line = log_slot(s);
    if (line == nullptr) {
        return;
    }
    const closing_step& c = o.p->closing[o.closing_at];
    char bytes[3 * ECUIO_PLUGIN_CLOSING_MAX] = {};
    for (uint8_t i = 0; i < c.len; ++i) {
        std::snprintf(bytes + (i == 0 ? 0 : 3 * i - 1), 4,
                      i == 0 ? "%02X" : " %02X",
                      static_cast<unsigned>(c.bytes[i]));
    }
    std::snprintf(line, sizeof s->run_lines.text[0], "run closing  %X  %s  %s",
                  static_cast<unsigned>(o.p->rx_id), bytes, what);
}

inline void closing_told(ecuio_session_t* s, session_run& o)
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
    log_closing(s, o, what);
    ++o.closing_at;
}

inline const char* closing_skip(const session_run& o,
                                const ecuio_request_engine* e,
                                const closing_step& c)
{
    const ecuio_engine_channel& ch = e->chans[o.channel];
    if (ch.part_written) {
        return "skipped: the module was left part-written";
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
    closing_told(s, o);
    while (!o.out && o.closing_at < o.p->closing.size()) {
        const closing_step& c = o.p->closing[o.closing_at];
        if (const char* why = closing_skip(o, e, c)) {
            log_closing(s, o, why);
            ++o.closing_at;
            continue;
        }
        if (!c.functional) {
            if (!offer_closing(o, e, c, now_us)) {
                o.closing_stopped = true;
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
