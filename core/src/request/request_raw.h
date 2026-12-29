#ifndef ECUIO_REQUEST_RAW_H
#define ECUIO_REQUEST_RAW_H

#include "conversation_bind.h"
#include "operation/operation_session.h"
#include "raw_ceiling.h"
#include "request_engine.h"
#include "session.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <mutex>

constexpr uint32_t ECUIO_RAW_P2_DEFAULT_MS = 50;
constexpr uint32_t ECUIO_RAW_P2STAR_DEFAULT_MS = 5000;
constexpr int64_t ECUIO_RAW_ADAPTER_MARGIN_US = 50000;

inline void ecuio_raw_count(uint32_t& n)
{
    if (n != UINT32_MAX) {
        ++n;
    }
}

inline bool ecuio_raw_timing_heard(const ecuio_pair_stats_t& p)
{
    return (p.flags & ECUIO_RAW_ANSWER_TIMING_HEARD) != 0;
}

inline uint32_t ecuio_raw_p2_ms(const ecuio_pair_stats_t& p)
{
    return ecuio_raw_timing_heard(p) ? p.p2_ms : ECUIO_RAW_P2_DEFAULT_MS;
}

inline uint32_t ecuio_raw_p2star_ms(const ecuio_pair_stats_t& p)
{
    return ecuio_raw_timing_heard(p) ? p.p2star_ms
                                     : ECUIO_RAW_P2STAR_DEFAULT_MS;
}

inline void ecuio_raw_take_session_timing(ecuio_pair_stats_t& p,
                                          const uint8_t* reply, uint32_t len)
{
    if (len < 6 || reply[0] != 0x50) {
        return;
    }
    p.p2_ms = (uint32_t{reply[2]} << 8u) | reply[3];
    p.p2star_ms = ((uint32_t{reply[4]} << 8u) | reply[5]) * 10u;
    p.flags |= ECUIO_RAW_ANSWER_TIMING_HEARD;
}

inline uint32_t ecuio_raw_state_of(ecuio_talk_end end, bool suppressed)
{
    switch (end) {
    case ecuio_talk_end::answered:
        return ECUIO_RAW_ANSWERED;
    case ecuio_talk_end::refused:
        return ECUIO_RAW_REFUSED;
    case ecuio_talk_end::unanswered:
        return suppressed ? ECUIO_RAW_ANSWERED : ECUIO_RAW_UNANSWERED;
    default:
        return ECUIO_RAW_UNSENT;
    }
}

inline uint32_t ecuio_raw_offer_state(ecuio_talk_offer offer)
{
    switch (offer) {
    case ecuio_talk_offer::taken:
        return ECUIO_RAW_WAITING;
    case ecuio_talk_offer::busy:
        return ECUIO_RAW_BUSY;
    case ecuio_talk_offer::too_long:
        return ECUIO_RAW_TOO_LONG;
    default:
        return ECUIO_RAW_NOT_ALLOWED;
    }
}

inline void ecuio_raw_count_end(ecuio_pair_stats_t& p,
                                const ecuio_raw_answer_t& a)
{
    if (a.state != ECUIO_RAW_UNSENT) {
        ecuio_raw_count(p.requests);
    }
    if (a.state == ECUIO_RAW_ANSWERED && a.reply_length > 0) {
        ecuio_raw_count(p.answers);
        ecuio_raw_take_session_timing(p, a.reply, a.reply_length);
    } else if (a.state == ECUIO_RAW_REFUSED) {
        ecuio_raw_count(p.nrc_counts[a.nrc & 0xFFu]);
    } else if (a.state == ECUIO_RAW_UNANSWERED) {
        ecuio_raw_count(p.unanswered);
    }
}

inline void ecuio_raw_stamp(ecuio_raw_answer_t& a, const ecuio_pair_stats_t& p)
{
    a.p2_ms = ecuio_raw_p2_ms(p);
    a.p2star_ms = ecuio_raw_p2star_ms(p);
    a.flags |= p.flags & ECUIO_RAW_ANSWER_TIMING_HEARD;
}

inline void ecuio_raw_answer_now(ecuio_raw_slot& r, uint32_t state)
{
    r.out.store(false);
    r.answer.state = state;
    r.answer.reply_length = 0;
    ecuio_raw_stamp(r.answer, r.stats[r.channel]);
}

inline void ecuio_raw_settle(ecuio_raw_slot& r, ecuio_request_engine* e)
{
    ecuio_engine_talk_state& t = e->chans[r.channel].talk;
    ecuio_talk_result res;
    if (!ecuio_engine_talk_take(t, &res)) {
        if (t.offered || t.out) {
            return;
        }
        res.end = ecuio_talk_end::unsent;
    }
    r.out.store(false);
    ecuio_raw_answer_t& a = r.answer;
    ecuio_pair_stats_t& p = r.stats[r.channel];
    const bool suppressed =
        ecuio_raw_suppressed(r.request.payload, r.request.length);
    a.state = ecuio_raw_state_of(res.end, suppressed);
    a.nrc = res.end == ecuio_talk_end::refused ? res.nrc : 0u;
    a.elapsed_us = res.elapsed_us;
    if (!r.kept) {
        a.reply_length = 0;
    }
    if (a.state == ECUIO_RAW_ANSWERED && a.reply_length == 0 && suppressed) {
        a.flags |= ECUIO_RAW_ANSWER_SUPPRESSED;
    }
    ecuio_raw_count_end(p, a);
    ecuio_raw_stamp(a, p);
}

// trap: a raw 10 mid-run ends the run's session, and a raw talk in the slot makes its next offer busy
inline bool ecuio_raw_run_holds(const ecuio_session_t* s,
                                const ecuio_request_engine* e)
{
    const ecuio_operation::session_run* o =
        s->operation_live.load(std::memory_order_acquire);
    const uint8_t stage =
        o == nullptr ? ecuio_operation::kStageIdle : o->stage.load();
    return stage == ecuio_operation::kStageArmed ||
           stage == ecuio_operation::kStageRunning || e->operation_hold;
}

// trap: a raw 10 where core holds the session relocks the module behind the engine's back
inline bool ecuio_raw_session_held(ecuio_session_t* s,
                                   const ecuio_request_engine* e, uint32_t c,
                                   const ecuio_raw_request_t& q)
{
    if (q.payload[0] != 0x10) {
        return false;
    }
    const uint8_t step = e->chans[c].session_step;
    return step == ECUIO_SESSION_STATE_ENTERING ||
           step == ECUIO_SESSION_STATE_ENTERED ||
           ecuio_bound_channel_of(s, c) != nullptr;
}

// trap: a raw talk offered in a key's window waits in the slot for its end, so the key's offer is busy and the unlock ends
inline bool ecuio_raw_key_held(const ecuio_request_engine* e, uint32_t c,
                               int64_t now_us)
{
    return ecuio_engine_key_awaited(e, e->chans[c], now_us);
}

// trap: the rotation's own request with the same bytes out on the channel would take the raw one's reply
inline bool ecuio_raw_polled_now(const ecuio_request_engine* e, uint32_t c,
                                 const ecuio_raw_request_t& q)
{
    const int32_t r = e->chans[c].outstanding;
    return r >= 0 && static_cast<uint32_t>(r) < e->count &&
           e->requests[r].channel == c && e->requests[r].len == q.length &&
           std::memcmp(e->requests[r].bytes, q.payload, q.length) == 0;
}

inline ecuio_talk_request ecuio_raw_talk_of(const ecuio_raw_slot& r)
{
    const ecuio_pair_stats_t& p = r.stats[r.channel];
    const int64_t p2_us = int64_t{ecuio_raw_p2_ms(p)} * 1000;
    const int64_t star_us = int64_t{ecuio_raw_p2star_ms(p)} * 1000;
    ecuio_talk_request q;
    q.pdu = r.request.payload;
    q.len = r.request.length;
    q.echo = ecuio_raw_echo(q.pdu, q.len);
    q.kind = ecuio_talk_kind::raw;
    q.wait_us = static_cast<int32_t>(
        r.request.timeout_ms != 0
            ? int64_t{r.request.timeout_ms} * 1000
            : (std::max)(ECUIO_ENGINE_WAIT_US,
                         p2_us + ECUIO_RAW_ADAPTER_MARGIN_US));
    q.pending_us = static_cast<int32_t>((std::min)(
        star_us + ECUIO_RAW_ADAPTER_MARGIN_US, ECUIO_ENGINE_PENDING_MOST_US));
    return q;
}

inline void ecuio_take_raw(ecuio_session_t* s, ecuio_request_engine* e,
                           int64_t now_us)
{
    ecuio_raw_slot& r = s->raw;
    std::lock_guard<std::mutex> lock(r.mutex);
    if (r.out.load()) {
        ecuio_raw_settle(r, e);
        return;
    }
    if (r.asked == r.taken) {
        return;
    }
    const uint32_t c = r.channel;
    const bool run = ecuio_raw_run_holds(s, e);
    if (!run && c < e->chan_count && ecuio_raw_polled_now(e, c, r.request)) {
        return;
    }
    r.taken = r.asked;
    r.kept = false;
    if (run || (c < e->chan_count &&
                (ecuio_raw_session_held(s, e, c, r.request) ||
                 ecuio_raw_key_held(e, c, now_us)))) {
        ecuio_raw_answer_now(r, ECUIO_RAW_BUSY);
        return;
    }
    if (c >= e->chan_count) {
        ecuio_raw_answer_now(r, ECUIO_RAW_UNANSWERED);
        return;
    }
    const ecuio_talk_offer offer =
        ecuio_engine_offer_talk(e, c, ecuio_raw_talk_of(r), now_us);
    if (offer != ecuio_talk_offer::taken) {
        ecuio_raw_answer_now(r, ecuio_raw_offer_state(offer));
        return;
    }
    r.answer.state = ECUIO_RAW_WAITING;
    r.out.store(true);
}

inline void ecuio_raw_end(ecuio_session_t* s, ecuio_request_engine* e)
{
    ecuio_raw_slot& r = s->raw;
    std::lock_guard<std::mutex> lock(r.mutex);
    if (r.answer.state != ECUIO_RAW_WAITING) {
        return;
    }
    r.taken = r.asked;
    const bool on_engine = r.out.load() && r.channel < e->chan_count;
    if (on_engine && e->chans[r.channel].talk.result.end !=
                         ecuio_talk_end::none) {
        ecuio_raw_settle(r, e);
        return;
    }
    const bool written = on_engine && e->chans[r.channel].talk.went;
    ecuio_raw_answer_now(r, written ? ECUIO_RAW_UNANSWERED : ECUIO_RAW_UNSENT);
    ecuio_raw_count_end(r.stats[r.channel], r.answer);
}

inline bool ecuio_raw_pending_reply(const ecuio_raw_slot& r,
                                    const uint8_t* bytes, uint32_t len)
{
    return len == 3 && bytes[0] == 0x7F && bytes[1] == r.request.payload[0] &&
           bytes[2] == 0x78;
}

inline void ecuio_raw_frame(ecuio_session_t* s, const ecuio_request_engine* e,
                            uint32_t c, const uint8_t* bytes, uint32_t len)
{
    ecuio_raw_slot& r = s->raw;
    if (!r.out.load()) {
        return;
    }
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!r.out.load() || r.kept || c != r.channel || c >= e->chan_count) {
        return;
    }
    const ecuio_engine_channel& ch = e->chans[c];
    const ecuio_talk_end end = ch.talk.result.end;
    const bool on_wire = ch.talk.out && ch.outstanding == ECUIO_ENGINE_ONCE;
    if (on_wire && end == ecuio_talk_end::none &&
        ecuio_raw_pending_reply(r, bytes, len)) {
        ecuio_raw_count(r.answer.pending_count);
        ecuio_raw_count(r.stats[c].pending_count);
        return;
    }
    if (end != ecuio_talk_end::answered && end != ecuio_talk_end::refused) {
        return;
    }
    const uint32_t n = len < ECUIO_RAW_REPLY_MAX ? len : ECUIO_RAW_REPLY_MAX;
    std::memcpy(r.answer.reply, bytes, n);
    r.answer.reply_length = n;
    r.kept = true;
}

#endif
