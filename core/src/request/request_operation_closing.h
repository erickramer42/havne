#ifndef ECUIO_REQUEST_OPERATION_CLOSING_H
#define ECUIO_REQUEST_OPERATION_CLOSING_H

#include "operation/operation_session.h"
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
    e->aside_failed = false;
    e->aside_due = true;
}

inline void aside(const ecuio_session_t* s, const session_run& o,
                  ecuio_request_engine* e, uint8_t sid, uint8_t sub)
{
    const uint8_t two[2] = {sid, sub};
    aside_bytes(s, o, e, two, 2);
}

inline void aside_kept(const ecuio_session_t* s, session_run& o,
                       ecuio_request_engine* e, uint8_t sid, uint8_t sub)
{
    aside(s, o, e, sid, sub);
    o.kept_out = true;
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
constexpr int64_t kClosingWaitUs = 30000000;
constexpr int64_t kClosingAgainUs = 500000;
constexpr int64_t kCodesWaitUs = 10000000;

inline bool closing_done(const session_run& o)
{
    return o.closing_at >= o.p->closing.size() && !o.closing_aside &&
           !o.closing_out && o.closing_returned;
}

inline ecuio_talk_offer offer_talk_to(session_run& o, ecuio_request_engine* e,
                                      uint32_t m, ecuio_talk_request t,
                                      int64_t now_us)
{
    t.pending_us = static_cast<int32_t>(o.pending_us);
    helper_gate none;
    if (!wire_ok(none, *o.p, t.pdu, t.len, false, flash_erase_out(o.f))) {
        return ecuio_talk_offer::refused;
    }
    const ecuio_talk_offer taken = ecuio_engine_offer_talk(e, m, t, now_us);
    if (taken != ecuio_talk_offer::taken) {
        return taken;
    }
    o.out = true;
    o.closing_out = true;
    o.talk_at = m;
    o.sid = t.pdu[0];
    if (o.sid == ECUIO_CLEAR_SERVICE || o.sid == ECUIO_CLEAR_UDS_SERVICE) {
        o.clear_by_codes = false;
    }
    return taken;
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
    return offer_talk_to(o, e, m, t, now_us);
}

inline ecuio_talk_offer offer_closing(session_run& o, ecuio_request_engine* e,
                                      const closing_step& c, int64_t now_us)
{
    return offer_closing_to(o, e, o.channel, c, now_us);
}

inline int64_t answer_wait_us(const session_run& o)
{
    return o.pending_us != 0 ? o.pending_us : ECUIO_ENGINE_PENDING_WAIT_US;
}

inline bool functional_answer_owed(const session_run& o,
                                   const ecuio_request_engine* e, uint32_t m,
                                   int64_t now_us)
{
    const int64_t pending = e->chans[m].functional_pending_us;
    const int64_t star =
        m == o.channel ? answer_wait_us(o) : ECUIO_ENGINE_PENDING_WAIT_US;
    return o.functional_sent_us != 0 &&
           (now_us - o.functional_sent_us < ECUIO_ENGINE_P2_US ||
            (pending != 0 && now_us - pending < star));
}

inline bool functional_answers_owed(const session_run& o,
                                    const ecuio_request_engine* e,
                                    int64_t now_us)
{
    for (uint32_t m = 0; m < e->chan_count; ++m) {
        if (functional_answer_owed(o, e, m, now_us)) {
            return true;
        }
    }
    return false;
}

inline bool routine_restarts(const session_run& o)
{
    return o.p->leave == ECUIO_OPERATION_LEAVE_ROUTINE && o.closing_routine_ran;
}

inline bool module_held(const session_run& o, const ecuio_request_engine* e)
{
    return o.closing_held || e->chans[o.channel].part_written;
}

inline bool closing_routine_due(const session_run& o,
                                const ecuio_request_engine* e)
{
    return o.closing_at < o.p->closing.size() && !o.closing_stopped &&
           !clears(o.p->closing[o.closing_at]) && !module_held(o, e);
}

/* true while a routine goes before the leave */
inline bool closing_routine(session_run& o, ecuio_request_engine* e,
                            int64_t now_us)
{
    if (!closing_routine_due(o, e)) {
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

inline bool module_part_written(const ecuio_session_t* s, const session_run& o,
                                const ecuio_request_engine* e, uint32_t m)
{
    return e->chans[m].part_written ||
           (s->part_written.load() & (1u << m)) != 0 ||
           (m == o.channel && o.closing_held);
}

inline const char* closing_skip(const ecuio_session_t* s, const session_run& o,
                                const ecuio_request_engine* e,
                                const closing_step& c)
{
    const ecuio_engine_channel& ch = e->chans[o.channel];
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

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_CLOSING_H */
