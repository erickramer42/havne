#ifndef ECUIO_REQUEST_DID_READ_H
#define ECUIO_REQUEST_DID_READ_H

#include "request_engine.h"
#include "run_holds.h"
#include "session.h"

#include <cstdint>
#include <cstring>
#include <mutex>

inline uint32_t ecuio_did_read_state_of(ecuio_talk_end end)
{
    switch (end) {
    case ecuio_talk_end::answered:
        return ECUIO_DID_READ_ANSWERED;
    case ecuio_talk_end::refused:
        return ECUIO_DID_READ_REFUSED;
    case ecuio_talk_end::unanswered:
        return ECUIO_DID_READ_UNANSWERED;
    default:
        return ECUIO_DID_READ_UNSENT;
    }
}

inline uint32_t ecuio_did_read_offer_state(ecuio_talk_offer offer)
{
    switch (offer) {
    case ecuio_talk_offer::taken:
        return ECUIO_DID_READ_WAITING;
    case ecuio_talk_offer::busy:
        return ECUIO_DID_READ_BUSY;
    case ecuio_talk_offer::too_long:
        return ECUIO_DID_READ_TOO_LONG;
    default:
        return ECUIO_DID_READ_NOT_ALLOWED;
    }
}

inline void ecuio_did_read_settle(ecuio_did_read_slot& d,
                                  ecuio_request_engine* e)
    ECUIO_REQUIRES(d.mutex);

inline void ecuio_did_read_settle(ecuio_did_read_slot& d,
                                  ecuio_request_engine* e)
{
    ecuio_engine_talk_state& t = e->chans[d.answer.channel].talk;
    ecuio_talk_result res;
    if (!ecuio_engine_talk_take(t, &res)) {
        if (t.offered || t.out) {
            return;
        }
        res.end = ecuio_talk_end::unsent;
    }
    d.out.store(false);
    d.answer.state = ecuio_did_read_state_of(res.end);
    d.answer.nrc = res.end == ecuio_talk_end::refused ? res.nrc : 0u;
    d.answer.elapsed_us = res.elapsed_us;
    if (!d.kept) {
        d.answer.reply_length = 0;
    }
}

inline bool ecuio_did_read_polled_now(const ecuio_request_engine* e, uint32_t c,
                                      const ecuio_did_read_t& q)
{
    const int32_t r = e->chans[c].outstanding;
    return r >= 0 && static_cast<uint32_t>(r) < e->count &&
           e->requests[r].channel == c && e->requests[r].len == q.length &&
           std::memcmp(e->requests[r].bytes, q.request, q.length) == 0;
}

inline void ecuio_take_did_read(ecuio_session_t* s, ecuio_request_engine* e,
                                int64_t now_us)
{
    ecuio_did_read_slot& d = s->did_read;
    const ecuio_sync::lock lock(d.mutex);
    if (d.out.load()) {
        ecuio_did_read_settle(d, e);
        return;
    }
    if (d.asked == d.taken) {
        return;
    }
    if (ecuio_run_holds(s)) {
        d.taken = d.asked;
        d.answer.state = ECUIO_DID_READ_BUSY;
        return;
    }
    const uint32_t c = d.request.channel;
    if (c < e->chan_count && ecuio_did_read_polled_now(e, c, d.request)) {
        return;
    }
    d.taken = d.asked;
    if (c >= e->chan_count) {
        d.answer.state = ECUIO_DID_READ_UNANSWERED;
        return;
    }
    ecuio_talk_request q;
    q.pdu = d.request.request;
    q.len = d.request.length;
    const bool probe = d.request.request[0] == 0x3E;
    q.echo = probe ? 2 : 1;
    q.kind = probe ? ecuio_talk_kind::probe : ecuio_talk_kind::dids;
    const ecuio_talk_offer offer = ecuio_engine_offer_talk(e, c, q, now_us);
    d.answer.state = ecuio_did_read_offer_state(offer);
    d.kept = false;
    d.out.store(offer == ecuio_talk_offer::taken);
}

inline void ecuio_did_read_hold(ecuio_session_t* s, ecuio_request_engine* e)
{
    ecuio_did_read_slot& d = s->did_read;
    const ecuio_sync::lock lock(d.mutex);
    if (!d.out.load()) {
        return;
    }
    ecuio_engine_talk_state& t = e->chans[d.answer.channel].talk;
    if ((t.kind == ecuio_talk_kind::dids || t.kind == ecuio_talk_kind::probe) &&
        ecuio_talk_withdraw(t)) {
        d.out.store(false);
        d.answer.state = ECUIO_DID_READ_BUSY;
    }
}

inline void ecuio_did_read_frame(ecuio_session_t* s,
                                 const ecuio_request_engine* e, uint32_t c,
                                 const uint8_t* bytes, uint32_t len)
{
    ecuio_did_read_slot& d = s->did_read;
    if (!d.out.load()) {
        return;
    }
    const ecuio_sync::lock lock(d.mutex);
    if (!d.out.load() || d.kept || c != d.answer.channel ||
        c >= e->chan_count) {
        return;
    }
    const ecuio_talk_end end = e->chans[c].talk.result.end;
    if (end != ecuio_talk_end::answered && end != ecuio_talk_end::refused) {
        return;
    }
    const uint32_t n = len < ECUIO_DID_REPLY_MAX ? len : ECUIO_DID_REPLY_MAX;
    std::memcpy(d.answer.reply, bytes, n);
    d.answer.reply_length = n;
    d.kept = true;
}

#endif
