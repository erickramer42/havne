#ifndef ECUIO_REQUEST_MONITOR_READ_H
#define ECUIO_REQUEST_MONITOR_READ_H

#include "request_engine.h"
#include "run_holds.h"
#include "session.h"

#include <cstdint>
#include <cstring>
#include <mutex>

inline void ecuio_monitor_finish(ecuio_monitor_slot& m, uint8_t outcome,
                                 uint8_t nrc)
{
    m.running = false;
    m.out.store(false);
    m.report.state = ECUIO_MONITOR_READ_DONE;
    m.report.outcome = outcome;
    m.report.nrc = nrc;
    m.report.mids_listed = m.walk.count;
}

inline uint8_t ecuio_monitor_outcome_of(ecuio_talk_end end)
{
    switch (end) {
    case ecuio_talk_end::answered:
        return ECUIO_MONITOR_NOT_PARSED;
    case ecuio_talk_end::refused:
        return ECUIO_MONITOR_REFUSED;
    case ecuio_talk_end::unanswered:
        return ECUIO_MONITOR_UNANSWERED;
    default:
        return ECUIO_MONITOR_UNSENT;
    }
}

inline bool ecuio_monitor_owns(const ecuio_monitor_slot& m,
                               const ecuio_engine_talk_state& t)
{
    uint8_t request[2];
    ecuio_monitors::request_of(m.walk, request);
    return t.kind == ecuio_talk_kind::monitors && t.len == 2 &&
           t.pdu[0] == request[0] && t.pdu[1] == request[1];
}

inline void ecuio_monitor_settle(ecuio_monitor_slot& m, ecuio_request_engine* e)
{
    ecuio_engine_talk_state& t = e->chans[m.channel].talk;
    ecuio_talk_result res;
    const bool own = ecuio_monitor_owns(m, t);
    if (!own || !ecuio_engine_talk_take(t, &res)) {
        if (own && (t.offered || t.out)) {
            return;
        }
        res.end = ecuio_talk_end::unsent;
    }
    m.out.store(false);
    const bool got =
        res.end == ecuio_talk_end::answered && m.kept && m.reply_len > 0;
    if (m.walk.listing) {
        const bool first = m.walk.base == 0;
        const bool listed =
            got && (m.older ? ecuio_monitors::take_older_bitmap(
                                  m.walk, m.reply, m.reply_len, m.report)
                            : ecuio_monitors::take_bitmap(m.walk, m.reply,
                                                          m.reply_len));
        if (listed) {
            m.report.mids_listed = m.walk.count;
        } else if (first) {
            const uint8_t nrc =
                res.end == ecuio_talk_end::refused ? res.nrc : uint8_t{0};
            ecuio_monitor_finish(m, ecuio_monitor_outcome_of(res.end), nrc);
        } else {
            m.report.flags |= ECUIO_MONITORS_PARTIAL;
            ecuio_monitors::bitmap_failed(m.walk);
        }
        return;
    }
    const uint8_t mid = ecuio_monitors::asked(m.walk);
    const bool read =
        got && (m.older ? ecuio_monitors::take_older_tests(
                              mid, m.reply, m.reply_len, m.report)
                        : ecuio_monitors::take_tests(mid, m.reply, m.reply_len,
                                                     m.report));
    if (read) {
        ++m.report.mids_read;
    } else {
        m.report.flags |= ECUIO_MONITORS_PARTIAL;
    }
    ++m.walk.next;
}

inline void ecuio_monitor_offer(ecuio_monitor_slot& m, ecuio_request_engine* e,
                                int64_t now_us)
{
    if (m.channel >= e->chan_count) {
        ecuio_monitor_finish(m, ECUIO_MONITOR_UNANSWERED, 0);
        return;
    }
    uint8_t request[2];
    ecuio_monitors::request_of(m.walk, request);
    ecuio_talk_request q;
    q.pdu = request;
    q.len = 2;
    q.echo = 2;
    q.kind = ecuio_talk_kind::monitors;
    switch (ecuio_engine_offer_talk(e, m.channel, q, now_us)) {
    case ecuio_talk_offer::taken:
        m.kept = false;
        m.reply_len = 0;
        m.out.store(true);
        break;
    case ecuio_talk_offer::busy:
        break;
    default:
        ecuio_monitor_finish(m, ECUIO_MONITOR_NOT_ALLOWED, 0);
        break;
    }
}

inline void ecuio_take_monitor_read(ecuio_session_t* s, ecuio_request_engine* e,
                                    int64_t now_us)
{
    ecuio_monitor_slot& m = s->monitors;
    std::lock_guard<std::mutex> lock(m.mutex);
    if (m.out.load()) {
        ecuio_monitor_settle(m, e);
    }
    if (m.out.load()) {
        return;
    }
    if (!m.running) {
        if (m.asked == m.taken) {
            return;
        }
        m.taken = m.asked;
        m.walk = ecuio_monitors::walk{};
        m.running = true;
    }
    if (ecuio_monitors::finished(m.walk)) {
        ecuio_monitor_finish(m, ECUIO_MONITOR_OK, 0);
        return;
    }
    if (ecuio_run_holds(s)) {
        if (m.walk.count > 0) {
            m.report.flags |= ECUIO_MONITORS_PARTIAL;
        }
        ecuio_monitor_finish(m, ECUIO_MONITOR_UNSENT, 0);
        return;
    }
    ecuio_monitor_offer(m, e, now_us);
}

// trap: a withdrawn talk ends the read here; the next take's settle would count it a talk gone, and a walk's last one would end OK
inline void ecuio_monitor_read_hold(ecuio_session_t* s, ecuio_request_engine* e)
{
    ecuio_monitor_slot& m = s->monitors;
    std::lock_guard<std::mutex> lock(m.mutex);
    if (!m.out.load()) {
        return;
    }
    ecuio_engine_talk_state& t = e->chans[m.channel].talk;
    if (ecuio_monitor_owns(m, t) && ecuio_talk_withdraw(t)) {
        if (m.walk.count > 0) {
            m.report.flags |= ECUIO_MONITORS_PARTIAL;
        }
        ecuio_monitor_finish(m, ECUIO_MONITOR_UNSENT, 0);
    }
}

inline bool ecuio_monitor_running(const ecuio_session_t* s)
{
    ecuio_monitor_slot& m = s->monitors;
    std::lock_guard<std::mutex> lock(m.mutex);
    return m.running || m.asked != m.taken;
}

inline void ecuio_monitor_read_frame(ecuio_session_t* s,
                                     const ecuio_request_engine* e, uint32_t c,
                                     const uint8_t* bytes, uint32_t len)
{
    ecuio_monitor_slot& m = s->monitors;
    if (!m.out.load()) {
        return;
    }
    std::lock_guard<std::mutex> lock(m.mutex);
    if (!m.out.load() || m.kept || c != m.channel || c >= e->chan_count) {
        return;
    }
    const ecuio_engine_talk_state& t = e->chans[c].talk;
    if (!ecuio_monitor_owns(m, t) ||
        (t.result.end != ecuio_talk_end::answered &&
         t.result.end != ecuio_talk_end::refused)) {
        return;
    }
    if (m.older && t.result.end == ecuio_talk_end::answered &&
        len < ecuio_monitors::kOlderHead) {
        return; // trap: a line too short to name its test ID is no join's
    }
    constexpr uint32_t room = 1 + (ECUIO_MONITOR_REPLY_MAX - 1) /
                                      ecuio_monitors::kRecordLen *
                                      ecuio_monitors::kRecordLen;
    const bool over = len > room;
    const bool whole = (len - 1) % ecuio_monitors::kRecordLen == 0;
    const uint32_t keep =
        over && (m.walk.listing || !whole) ? 0u : (len < room ? len : room);
    if (keep > 0) {
        std::memcpy(m.reply, bytes, keep);
    }
    m.reply_len = keep;
    if (over && keep > 0) {
        m.report.flags |= ECUIO_MONITORS_TRUNCATED;
    }
    m.kept = true;
}

#endif
