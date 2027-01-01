#include "request_engine.h"

#include <algorithm>

int64_t ecuio_engine_pending_wait_us(const ecuio_engine_channel& ch,
                                     int32_t out)
{
    return out == ECUIO_ENGINE_ONCE && ch.talk.out &&
                   ch.talk.pending_us > ECUIO_ENGINE_PENDING_WAIT_US
               ? ch.talk.pending_us
               : ECUIO_ENGINE_PENDING_WAIT_US;
}

bool ecuio_engine_clear_out(const ecuio_engine_channel& ch, int32_t out)
{
    const uint8_t sid = ch.talk.pdu[0];
    return out == ECUIO_ENGINE_ONCE && ch.talk.out && ch.talk.len > 0 &&
           (sid == ECUIO_CLEAR_SERVICE || sid == ECUIO_CLEAR_UDS_SERVICE);
}

void ecuio_engine_sent(ecuio_request_engine* e, uint32_t c, int32_t r,
                       bool sent, int64_t now_us, int64_t start_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    const bool bus_four =
        e->clear_reaches_bus && ecuio_engine_clear_four_out(e, c, r);
    if (bus_four && !sent && ch.outstanding == ECUIO_ENGINE_ONCE) {
        return; // trap: a legacy 04 is never typed twice: its wait runs out
    }
    if (r == ECUIO_ENGINE_ONCE && ch.talk.out) {
        ecuio_talk_sent(ch.talk, ch.key, sent, now_us);
    }
    ch.outstanding = sent ? r : ECUIO_ENGINE_NONE;
    ch.out_before_rescan = false;
    ch.pending_capped = false;
    ch.pending_heard = false;
    const int64_t wait_us =
        r == ECUIO_ENGINE_ONCE && ch.talk.out && ch.talk.wait_ms > 0
            ? int64_t{ch.talk.wait_ms} * 1000
            : ECUIO_ENGINE_WAIT_US;
    ch.deadline_us =
        now_us + (ecuio_engine_clear_out(ch, r)
                      ? (std::max)(wait_us, ecuio_engine_pending_wait_us(ch, r))
                      : wait_us);
    if (sent) {
        ch.sent_us = now_us;
        ch.last_sent_us = now_us;
        if (r >= 0 && static_cast<uint32_t>(r) < e->count) {
            e->asked_us[r] = now_us;
            e->requests[r].unlocks_at_send = e->unlocks;
        }
        for (uint32_t k = 0; r == ECUIO_ENGINE_PACK && k < ch.pack_count;
             ++k) {
            e->asked_us[ch.pack_rows[k]] = now_us;
        }
        if (bus_four) {
            ecuio_engine_bus_four_sent(e, c, now_us);
        }
    }
    if (r == ECUIO_ENGINE_ONCE && ch.keepalive_under_floor) {
        ch.keepalive_under_floor = false;
        return;
    }
    const int64_t from =
        (start_us < 0 || start_us > now_us) ? now_us : start_us;
    ch.next_send_us = from + e->gap_us;
}

bool ecuio_engine_awaiting(const ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].outstanding != ECUIO_ENGINE_NONE ||
            !e->chans[c].in_step) {
            return true;
        }
    }
    return false;
}

// trap: read_end may follow a stall after the adapter looked, so cover to read_at + timeout_us
int64_t ecuio_engine_read_covers(int64_t read_at, int64_t read_end,
                                 int64_t timeout_us, bool got)
{
    return !got && read_end - read_at >= timeout_us ? read_at + timeout_us
                                                    : read_at;
}

bool ecuio_engine_wait_unread(const ecuio_request_engine* e,
                              int64_t read_us, int64_t now_us)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        const ecuio_engine_channel& ch = e->chans[c];
        if (ch.outstanding != ECUIO_ENGINE_NONE && ch.deadline_us <= now_us &&
            ch.deadline_us > read_us) {
            return true;
        }
    }
    return false;
}

bool ecuio_engine_expire(ecuio_request_engine* e, uint32_t c,
                         int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.outstanding == ECUIO_ENGINE_NONE || now_us < ch.deadline_us) {
        return false;
    }
    const int32_t out = ch.outstanding;
    const bool once = out == ECUIO_ENGINE_ONCE;
    const bool pack = out == ECUIO_ENGINE_PACK;
    if (!ch.out_before_rescan) {
        ecuio_engine_quiet_expired(e, c, pack ? ch.pack_count : 1u, now_us);
    }
    ch.out_before_rescan = false;
    ch.outstanding = ECUIO_ENGINE_NONE;
    ch.in_step = false;
    if (!once) {
        e->answering &= ~(1u << c);
        ecuio_engine_count(ch.counts.lost);
    }
    const auto timed_out = [e](uint32_t row) {
        if (e->timing != nullptr && row < e->count &&
            e->timing_of[row] < ECUIO_TIMING_SPENT) {
            ++e->timing->rows[e->timing_of[row]].timeouts;
        }
    };
    if (out >= 0) {
        timed_out(static_cast<uint32_t>(out));
        ch.check_from = static_cast<uint32_t>(out) + 1;
        if (static_cast<uint32_t>(out) < e->count) {
            ecuio_engine_row_ran_out(e->requests[out]);
        }
    } else if (pack) {
        for (uint32_t k = 0; k < ch.pack_count; ++k) {
            timed_out(ch.pack_rows[k]);
        }
    }
    if (pack) {
        ecuio_engine_pack_failed(e, c);
    } else if (once && ch.sessioning) {
        ecuio_engine_session_settle(e, c, ECUIO_DIAG_UNANSWERED, 0, now_us);
    } else if (once && ch.clearing) {
        ecuio_engine_clear_settle(e, c, ECUIO_DIAG_UNANSWERED, 0, nullptr, 0);
    } else if (once && ch.codes.out) {
        ecuio_engine_codes_settle(e, c, ECUIO_DIAG_UNANSWERED, 0, nullptr, 0,
                                  now_us);
    } else if (once && ch.identifying) {
        ecuio_engine_ident_settle(e, c, ECUIO_IDENTITY_UNANSWERED, 0,
                                  nullptr, 0);
    } else if (once && ch.diagnosing) {
        ecuio_engine_diag_settle(e, c, ECUIO_DIAG_UNANSWERED, 0, nullptr, 0);
    } else if (once && ch.scanning) {
        ecuio_engine_scan_settle(e, c, ECUIO_SCAN_UNANSWERED,
                                 ch.pending_capped ? ECUIO_NRC_RESPONSE_PENDING
                                                   : uint8_t{0});
    } else if (once && ch.talk.out) {
        ecuio_talk_settle(ch.talk, ch.key, ecuio_talk_end::unanswered, 0,
                          now_us);
    } else if (once) {
        if (ch.walk_stray && !ch.walk_reasked &&
            (!ch.walk_timed || now_us < ch.walk_until_us)) {
            ch.walk_reasked = true;
        } else {
            ecuio_engine_end_walk(e, c);
        }
    }
    ch.walk_stray = false;
    return true;
}

void ecuio_engine_learn_pid_len(ecuio_engine_channel& ch,
                                const ecuio_request& r, uint16_t len)
{
    const uint32_t bytes = len - 2u;
    const uint32_t table = ECUIO_OBD2_PID_BYTES[r.bytes[1]];
    ch.pid_len[r.bytes[1]] = bytes == 0       ? 0
                             : bytes <= table ? static_cast<uint8_t>(bytes)
                                              : ECUIO_ENGINE_PID_LONG;
}

void ecuio_engine_once_answered(ecuio_request_engine* e, uint32_t c,
                                const uint8_t* data, uint16_t len,
                                int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.clearing) {
        ecuio_engine_clear_settle(e, c, ECUIO_DIAG_ANSWERED, 0, data, len);
    } else if (ch.codes.out) {
        ecuio_engine_codes_settle(e, c, ECUIO_DIAG_ANSWERED, 0, data, len,
                                  now_us);
    } else if (ch.identifying) {
        ecuio_engine_ident_settle(e, c, ECUIO_IDENTITY_ANSWERED, 0, data, len);
    } else if (ch.diagnosing) {
        ecuio_engine_diag_settle(e, c, ECUIO_DIAG_ANSWERED, 0, data, len);
    } else if (ch.scanning) {
        ecuio_engine_scan_settle(e, c, ECUIO_SCAN_FOUND, 0, len);
    } else if (ch.talk.out) {
        ecuio_talk_settle(ch.talk, ch.key, ecuio_talk_end::answered, 0, now_us);
    } else if (ch.labeling) {
        ecuio_engine_label_take(e, c, data, len);
    } else if (len >= ECUIO_BITMAP_REPLY_LEN) {
        ecuio_engine_take_bitmap(e, c, data, now_us);
    } else {
        ecuio_engine_end_walk(e, c);
    }
}

ecuio_reply ecuio_engine_take_positive(ecuio_request_engine* e,
                                       uint32_t c, int32_t out,
                                       const ecuio_request& r,
                                       const uint8_t* data, uint16_t len,
                                       int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    const bool pid = r.len == 2 && r.bytes[0] == 0x01;
    const bool learns =
        out >= 0 &&
        (ch.in_step || !pid ||
         ecuio_obd2_reply_is_its_pids_own(r.bytes[1], len));
    ch.outstanding = ECUIO_ENGINE_NONE;
    ch.in_step = true;
    if (out >= 0) {
        ecuio_engine_time_reply(e, c, static_cast<uint32_t>(out), true, false,
                                now_us);
        e->requests[out].recheck = ECUIO_RECHECK_ANSWERED;
    }
    if (learns) {
        ecuio_engine_row_frames(e->requests[out],
                                ecuio_engine_reply_frames(len));
    } else if (out >= 0) {
        e->requests[out].ran_out = 0;
    }
    if (learns && pid) {
        ecuio_engine_learn_pid_len(ch, r, len);
    }
    if (out == ECUIO_ENGINE_ONCE && ch.sessioning) {
        ecuio_engine_session_settle(e, c, ECUIO_DIAG_ANSWERED, 0, now_us);
        return ecuio_reply::positive;
    }
    ch.session_fresh = false;
    if (ecuio_engine_same_request(ch.session_refused, r)) {
        ch.session_refused = ecuio_request{};
    }
    if (out == ECUIO_ENGINE_ONCE) {
        ecuio_engine_once_answered(e, c, data, len, now_us);
    }
    return ecuio_reply::positive;
}

void ecuio_engine_late_frames(ecuio_request_engine* e, uint32_t c,
                              const uint8_t* data, uint16_t len)
{
    const bool did = len >= 3 && data[0] == 0x62;
    const bool pid_reply = len >= 2 && data[0] == 0x41;
    const bool pid = pid_reply && ECUIO_OBD2_PID_BYTES[data[1]] != 0 &&
                     ecuio_obd2_reply_is_its_pids_own(data[1], len);
    if (!did && !pid_reply) {
        return;
    }
    const uint8_t req[3] = {static_cast<uint8_t>(data[0] - 0x40), data[1],
                            did ? data[2] : uint8_t{0}};
    const int32_t row = ecuio_engine_find(e, c, req, did ? 3 : 2);
    if (row < 0) {
        return;
    }
    if (did || pid) {
        ecuio_engine_row_frames(e->requests[row],
                                ecuio_engine_reply_frames(len));
    } else {
        e->requests[row].ran_out = 0;
    }
}

void ecuio_engine_mark_stray(ecuio_engine_channel& ch, int32_t out,
                             const ecuio_request& r, const uint8_t* data,
                             uint16_t len)
{
    if (out == ECUIO_ENGINE_ONCE && ch.walking && !ch.identifying &&
        !ch.diagnosing && !ch.scanning && !ch.clearing && !ch.codes.out &&
        !ch.sessioning && !ch.talk.out && len >= 2 &&
        data[0] == static_cast<uint8_t>(r.bytes[0] + 0x40)) {
        ch.walk_stray = true;
    }
}

void ecuio_engine_drop_refused(ecuio_request_engine* e, uint32_t c,
                               int32_t out, uint8_t service,
                               uint8_t code, bool talk)
{
    const ecuio_engine_channel& ch = e->chans[c];
    const uint8_t reason =
        (e->probe && ch.in_step && !talk) ? ecuio_engine_drop_reason(code) : 0;
    if (reason == ECUIO_DROP_SERVICE) {
        for (uint32_t i = 0; i < e->count; ++i) {
            if (e->requests[i].channel == c &&
                e->requests[i].bytes[0] == service) {
                ecuio_engine_drop(e, i, reason, code);
            }
        }
    } else if (reason != 0 && out != ECUIO_ENGINE_ONCE &&
               !(code == ECUIO_NRC_SECURITY_ACCESS_DENIED &&
                 e->requests[out].unlocks_at_send != e->unlocks)) {
        ecuio_engine_drop(e, static_cast<uint32_t>(out), reason, code);
    }
}

void ecuio_engine_once_refused(ecuio_request_engine* e, uint32_t c,
                               uint8_t code, bool talk, int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.clearing) {
        ecuio_engine_clear_settle(e, c, ECUIO_DIAG_REFUSED, code, nullptr, 0);
    } else if (ch.codes.out) {
        ecuio_engine_codes_settle(e, c, ECUIO_DIAG_REFUSED, code, nullptr, 0,
                                  now_us);
    } else if (ch.identifying) {
        ecuio_engine_ident_settle(e, c, ECUIO_IDENTITY_REFUSED, code, nullptr,
                                  0);
    } else if (ch.diagnosing) {
        ecuio_engine_diag_settle(e, c, ECUIO_DIAG_REFUSED, code, nullptr, 0);
    } else if (ch.scanning) {
        ecuio_engine_scan_settle(e, c, ECUIO_SCAN_REFUSED, code);
    } else if (talk) {
        ecuio_talk_settle(ch.talk, ch.key, ecuio_talk_end::refused, code,
                          now_us);
    } else {
        ecuio_engine_end_walk(e, c);
    }
}

ecuio_reply ecuio_engine_take_negative(ecuio_request_engine* e,
                                       uint32_t c, int32_t out,
                                       const ecuio_request& r,
                                       uint8_t code, int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (out >= 0 && ch.in_step) {
        ecuio_engine_row_frames(e->requests[out], 1);
    }
    if (out == ECUIO_ENGINE_ONCE && ch.sessioning) {
        ch.outstanding = ECUIO_ENGINE_NONE;
        ecuio_engine_session_settle(e, c, ECUIO_DIAG_REFUSED, code, now_us);
        return ecuio_reply::negative;
    }
    if (ch.in_step && (ecuio_engine_session_reenter(e, c, out, code, now_us) ||
                       ecuio_engine_session_recheck(e, c, out, code))) {
        return ecuio_reply::negative;
    }
    ch.outstanding = ECUIO_ENGINE_NONE;
    if (out >= 0) {
        ecuio_engine_time_reply(e, c, static_cast<uint32_t>(out), false, false,
                                now_us);
    }
    const uint8_t service = r.bytes[0];
    const bool talk = out == ECUIO_ENGINE_ONCE && ch.talk.out;
    ecuio_engine_drop_refused(e, c, out, service, code, talk);
    if (out == ECUIO_ENGINE_ONCE) {
        ecuio_engine_once_refused(e, c, code, talk, now_us);
    }
    return ecuio_reply::negative;
}

ecuio_reply ecuio_engine_take_reply(ecuio_request_engine* e, uint32_t c,
                                    const uint8_t* data, uint16_t len,
                                    int64_t now_us, uint8_t* out_nrc)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.outstanding == ECUIO_ENGINE_NONE || len == 0) {
        ecuio_engine_late_frames(e, c, data, len);
        (void)ecuio_engine_scan_late(e, c, data, len);
        return ecuio_reply::none;
    }
    const int32_t out = ch.outstanding;
    if (out == ECUIO_ENGINE_PACK) {
        if (data[0] != 0x41) {
            ecuio_engine_late_frames(e, c, data, len);
        }
        if (ecuio_engine_scan_late(e, c, data, len)) {
            return ecuio_reply::none;
        }
        const ecuio_reply reply =
            ecuio_engine_pack_reply(e, c, data, len, now_us, out_nrc);
        ecuio_engine_time_pack(e, c, reply, data, len, now_us);
        return reply;
    }
    const ecuio_request& r = ecuio_engine_request_of(e, c, out);
    const bool once = out == ECUIO_ENGINE_ONCE;
    const uint8_t echo =
        once && ch.codes.out ? uint8_t{2}
        : once && ch.clearing && r.bytes[0] == ECUIO_CLEAR_UDS_SERVICE
            ? uint8_t{1}
            : r.len;
    if (len >= echo && data[0] == static_cast<uint8_t>(r.bytes[0] + 0x40) &&
        (echo < 2 || data[1] == r.bytes[1]) &&
        (echo < 3 || data[2] == r.bytes[2]) &&
        (!once || !ch.talk.out || ecuio_talk_dids_asked(ch.talk, data, len))) {
        return ecuio_engine_take_positive(e, c, out, r, data, len, now_us);
    }
    ecuio_engine_mark_stray(ch, out, r, data, len);
    ecuio_engine_late_frames(e, c, data, len);
    if (ecuio_engine_scan_late(e, c, data, len)) {
        return ecuio_reply::none;
    }
    if (len < 3 || data[0] != ECUIO_NEGATIVE_RESPONSE ||
        data[1] != r.bytes[0]) {
        return ecuio_reply::none;
    }
    const uint8_t code = data[2];
    if (out_nrc != nullptr) {
        *out_nrc = code;
    }
    if (code == ECUIO_NRC_RESPONSE_PENDING) {
        ch.pending_heard = true;
        const int64_t wait_us = ecuio_engine_pending_wait_us(ch, out);
        ch.deadline_us = out == ECUIO_ENGINE_ONCE && ch.talk.out &&
                                 !ecuio_talk_pending_capped(ch.talk.kind)
                             ? now_us + wait_us
                             : ecuio_engine_pending_until(ch, now_us, wait_us);
        return ecuio_reply::pending;
    }
    return ecuio_engine_take_negative(e, c, out, r, code, now_us);
}

ecuio_reply ecuio_engine_take_frame(ecuio_request_engine* e, uint32_t c,
                                    const uint8_t* data, uint16_t len,
                                    int64_t now_us, uint8_t* out_nrc)
{
    const bool out = e->chans[c].outstanding != ECUIO_ENGINE_NONE;
    const int64_t sent_us = e->chans[c].sent_us;
    uint8_t nrc = 0;
    const ecuio_reply r =
        ecuio_engine_take_reply(e, c, data, len, now_us, &nrc);
    ecuio_engine_counts& n = e->chans[c].counts;
    const bool done = r == ecuio_reply::positive || r == ecuio_reply::negative;
    if (r == ecuio_reply::pending) {
        ecuio_engine_count(n.pending);
    } else if (r == ecuio_reply::negative &&
               nrc == ECUIO_NRC_BUSY_REPEAT_REQUEST) {
        ecuio_engine_count(n.busy);
    }
    if (out && done && now_us - sent_us > ECUIO_ENGINE_P2_US) {
        ecuio_engine_count(n.late);
    }
    if (out_nrc != nullptr && (r == ecuio_reply::negative ||
                               r == ecuio_reply::pending)) {
        *out_nrc = nrc;
    }
    return r;
}

void ecuio_engine_overflowed(ecuio_request_engine* e)
{
    ecuio_engine_count(e->overflowed);
}

void ecuio_engine_write_refused(ecuio_request_engine* e)
{
    ecuio_engine_count(e->writes_refused);
}

void ecuio_engine_functional_heard(ecuio_request_engine* e, uint32_t c,
                                   const uint8_t* data, uint16_t len,
                                   int64_t now_us)
{
    const uint8_t sid = e->functional_sid;
    if (sid == 0 || len == 0) {
        return;
    }
    int64_t& pending = e->chans[c].functional_pending_us;
    if (len >= 3 && data[0] == ECUIO_NEGATIVE_RESPONSE && data[1] == sid) {
        pending = data[2] == ECUIO_NRC_RESPONSE_PENDING ? now_us : 0;
    } else if (data[0] == static_cast<uint8_t>(sid + 0x40)) {
        pending = 0;
    }
}

ecuio_reply ecuio_engine_on_frame(ecuio_request_engine* e, uint32_t c,
                                  const uint8_t* data, uint16_t len,
                                  int64_t now_us, uint8_t* out_nrc)
{
    ecuio_engine_functional_heard(e, c, data, len, now_us);
    if (c < 32) {
        e->heard |= 1u << c;
    }
    if (!ecuio_engine_module_hears(e->chans[c])) {
        return ecuio_reply::none;
    }
    e->answering |= 1u << c;
    const ecuio_reply r =
        ecuio_engine_take_frame(e, c, data, len, now_us, out_nrc);
    ecuio_engine_quiet_heard(e, c, now_us);
    return r;
}
