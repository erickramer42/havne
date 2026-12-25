#include "request_engine.h"

bool ecuio_engine_packable(const ecuio_request_engine* e, uint32_t c,
                           uint32_t i)
{
    const ecuio_engine_channel& ch = e->chans[c];
    const ecuio_request& r = e->requests[i];
    if (!e->pack || ch.unpacked || ch.walking || r.channel != c ||
        !ecuio_engine_in_rotation(r) || r.len != 2 || r.bytes[0] != 0x01) {
        return false;
    }
    const uint8_t pid = r.bytes[1];
    return pid % 0x20u != 0 && (ch.supported[(pid - 1u) / 8u] &
                                (0x80u >> ((pid - 1u) % 8u))) != 0 &&
           ch.pid_len[pid] != 0 && ch.pid_len[pid] != ECUIO_ENGINE_PID_LONG;
}

bool ecuio_engine_talk_segmented(const ecuio_engine_talk_state& t)
{
    const bool seed_fits = t.kind == ecuio_talk_kind::seed &&
                           t.reply_len != 0 && isotp_frames(t.reply_len) == 1;
    return t.kind != ecuio_talk_kind::key && !seed_fits;
}

bool ecuio_engine_reply_segmented(const ecuio_request_engine* e,
                                  uint32_t c, int32_t r)
{
    const ecuio_engine_channel& ch = e->chans[c];
    if (r == ECUIO_ENGINE_PACK) {
        return isotp_frames(ch.pack.reply_len) > 1;
    }
    if (r == ECUIO_ENGINE_ONCE) {
        const ecuio_request& q = ch.once;
        const bool vin_09 =
            q.len == 2 && q.bytes[0] == 0x09 && q.bytes[1] == 0x02;
        const bool vin_22 = q.len == 3 && q.bytes[0] == 0x22 &&
                            q.bytes[1] == 0xF1 && q.bytes[2] == 0x90;
        const bool list =
            ch.codes.out && ch.codes.step == ECUIO_CODES_STEP_LIST;
        if (ch.talk.out) {
            return ecuio_engine_talk_segmented(ch.talk);
        }
        return ch.identifying || ch.diagnosing || list || vin_09 || vin_22;
    }
    if (r < 0 || static_cast<uint32_t>(r) >= e->count) {
        return false;
    }
    const ecuio_request& q = e->requests[r];
    if (q.reply_frames != 0) {
        return q.reply_frames > 1;
    }
    const uint32_t pid_bytes = q.len == 2 && q.bytes[0] == 0x01
                                   ? ECUIO_OBD2_PID_BYTES[q.bytes[1]]
                                   : 0u;
    return q.long_defs != 0 || isotp_frames(2u + pid_bytes) > 1;
}

int32_t ecuio_engine_gather(ecuio_request_engine* e, uint32_t c,
                            int32_t i)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ecuio_engine_packable(e, c, static_cast<uint32_t>(i))) {
        return i;
    }
    const bool slow = e->requests[i].slow != 0;
    uint32_t& cursor = slow ? ch.slow_cursor : ch.cursor;
    ch.pack_rows[0] = static_cast<uint32_t>(i);
    ch.pack_count = 1;
    uint32_t reply = 2u + ch.pid_len[e->requests[i].bytes[1]];
    for (uint32_t k = 0; k < e->count && ch.pack_count < ECUIO_ENGINE_PACK_MAX;
         ++k) {
        const uint32_t j = (cursor + k) % e->count;
        const ecuio_request& r = e->requests[j];
        if (r.channel != c || !ecuio_engine_in_rotation(r) ||
            (r.slow != 0) != slow) {
            continue;
        }
        if (j == static_cast<uint32_t>(i) || !ecuio_engine_packable(e, c, j)) {
            break;
        }
        const uint32_t longer = reply + 1u + ch.pid_len[r.bytes[1]];
        if (e->pack_frames != 0 && isotp_frames(longer) > e->pack_frames) {
            break;
        }
        reply = longer;
        ch.pack_rows[ch.pack_count++] = j;
        cursor = (j + 1) % e->count;
        k = static_cast<uint32_t>(-1);
    }
    if (ch.pack_count < 2) {
        return i;
    }
    ch.pack = ecuio_request{};
    ch.pack.bytes[0] = 0x01;
    for (uint32_t k = 0; k < ch.pack_count; ++k) {
        ch.pack.bytes[1 + k] = e->requests[ch.pack_rows[k]].bytes[1];
    }
    ch.pack.len = static_cast<uint8_t>(1 + ch.pack_count);
    ch.pack.channel = static_cast<uint8_t>(c);
    ch.pack.slow = slow ? 1 : 0;
    ch.pack.reply_len = static_cast<uint8_t>(reply);
    return ECUIO_ENGINE_PACK;
}

void ecuio_engine_pack_failed(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (++ch.pack_failures >= ECUIO_ENGINE_PACK_FAILURES && !ch.unpacked) {
        ch.unpacked = true;
        ++ch.generation;
    }
}

void ecuio_engine_pack_rows_answered(ecuio_request_engine* e, uint32_t c,
                                     const uint8_t* data, uint32_t end)
{
    const ecuio_engine_channel& ch = e->chans[c];
    for (uint32_t at = 1; at < end; at += 1u + ch.pid_len[data[at]]) {
        for (uint32_t k = 0; k < ch.pack_count; ++k) {
            if (ch.pack.bytes[1 + k] == data[at]) {
                ecuio_engine_row_frames(
                    e->requests[ch.pack_rows[k]],
                    ecuio_engine_reply_frames(2u + ch.pid_len[data[at]]));
            }
        }
    }
}

ecuio_reply ecuio_engine_pack_reply(ecuio_request_engine* e,
                                    uint32_t c, const uint8_t* data,
                                    uint16_t len, int64_t now_us,
                                    uint8_t* out_nrc)
{
    ecuio_engine_channel& ch = e->chans[c];
    const auto asked = [&ch](uint8_t pid) {
        for (uint32_t k = 0; k < ch.pack_count; ++k) {
            if (ch.pack.bytes[1 + k] == pid) {
                return true;
            }
        }
        return false;
    };
    if (len >= 3 && data[0] == 0x41u && asked(data[1])) {
        uint32_t records = 0;
        uint32_t at = 1;
        while (at < len && asked(data[at]) &&
               at + 1u + ch.pid_len[data[at]] <= len) {
            at += 1u + ch.pid_len[data[at]];
            ++records;
        }
        const bool filled = at == len && records >= 2;
        if (!filled && !ch.in_step) {
            return ecuio_reply::none;
        }
        ch.outstanding = ECUIO_ENGINE_NONE;
        ch.in_step = true;
        ecuio_engine_pack_rows_answered(e, c, data, at);
        if (filled) {
            ch.pack_failures = 0;
            if (!ch.packed) {
                ch.packed = true;
                ++ch.generation;
            }
        } else {
            ecuio_engine_pack_failed(e, c);
        }
        return ecuio_reply::positive;
    }
    if (len < 3 || data[0] != ECUIO_NEGATIVE_RESPONSE || data[1] != 0x01u ||
        (data[2] != ECUIO_NRC_RESPONSE_PENDING && !ch.in_step)) {
        return ecuio_reply::none;
    }
    if (out_nrc != nullptr) {
        *out_nrc = data[2];
    }
    if (data[2] == ECUIO_NRC_RESPONSE_PENDING) {
        ch.pending_heard = true;
        ch.deadline_us = ecuio_engine_pending_until(
            ch, now_us, ECUIO_ENGINE_PENDING_WAIT_US);
        return ecuio_reply::pending;
    }
    ch.outstanding = ECUIO_ENGINE_NONE;
    ecuio_engine_pack_failed(e, c);
    return ecuio_reply::negative;
}

void ecuio_engine_time_pack(ecuio_request_engine* e, uint32_t c,
                            ecuio_reply reply, const uint8_t* data,
                            uint16_t len, int64_t now_us)
{
    const ecuio_engine_channel& ch = e->chans[c];
    if (e->timing == nullptr) {
        return;
    }
    if (reply == ecuio_reply::negative) {
        for (uint32_t k = 0; k < ch.pack_count; ++k) {
            ecuio_engine_time_reply(e, c, ch.pack_rows[k], false, true, now_us);
        }
        return;
    }
    if (reply != ecuio_reply::positive) {
        return;
    }
    uint32_t at = 1;
    while (at < len) {
        const uint8_t pid = data[at];
        uint32_t k = 0;
        while (k < ch.pack_count && ch.pack.bytes[1 + k] != pid) {
            ++k;
        }
        if (k == ch.pack_count || at + 1u + ch.pid_len[pid] > len) {
            return;
        }
        ecuio_engine_time_reply(e, c, ch.pack_rows[k], true, true, now_us);
        at += 1u + ch.pid_len[pid];
    }
}
