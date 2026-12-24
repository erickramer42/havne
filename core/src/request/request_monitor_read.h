#ifndef ECUIO_REQUEST_MONITOR_READ_H
#define ECUIO_REQUEST_MONITOR_READ_H

#include "request_engine.h"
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

inline void ecuio_monitor_settle(ecuio_monitor_slot& m, ecuio_request_engine* e)
{
    ecuio_engine_talk_state& t = e->chans[m.channel].talk;
    ecuio_talk_result res;
    if (!ecuio_engine_talk_take(t, &res)) {
        if (t.offered || t.out) {
            return;
        }
        res.end = ecuio_talk_end::unsent;
    }
    m.out.store(false);
    const bool got =
        res.end == ecuio_talk_end::answered && m.kept && m.reply_len > 0;
    if (m.walk.listing) {
        const bool first = m.walk.base == 0;
        if (got && ecuio_monitors::take_bitmap(m.walk, m.reply, m.reply_len)) {
            m.report.mids_listed = m.walk.count;
        } else if (first) {
            ecuio_monitor_finish(m, ecuio_monitor_outcome_of(res.end),
                                 res.end == ecuio_talk_end::refused ? res.nrc
                                                                    : 0u);
        } else {
            m.report.flags |= ECUIO_MONITORS_PARTIAL;
            ecuio_monitors::bitmap_failed(m.walk);
        }
        return;
    }
    const uint8_t mid = ecuio_monitors::asked(m.walk);
    if (got &&
        ecuio_monitors::take_tests(mid, m.reply, m.reply_len, m.report)) {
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
    ecuio_monitor_offer(m, e, now_us);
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
    const ecuio_talk_end end = e->chans[c].talk.result.end;
    if (end != ecuio_talk_end::answered && end != ecuio_talk_end::refused) {
        return;
    }
    if (len <= ECUIO_MONITOR_REPLY_MAX) {
        std::memcpy(m.reply, bytes, len);
        m.reply_len = len;
    } else {
        m.reply_len = 0;
    }
    m.kept = true;
}

#endif
