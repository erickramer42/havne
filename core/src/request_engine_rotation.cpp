#include "request_engine.h"

void ecuio_engine_time_reply(ecuio_request_engine* e, uint32_t c,
                             uint32_t row, bool positive, bool packed,
                             int64_t now_us)
{
    if (e->timing == nullptr || row >= e->count ||
        e->timing_of[row] >= ECUIO_TIMING_SPENT) {
        return;
    }
    timing_row& r = e->timing->rows[e->timing_of[row]];
    const int64_t latency = now_us - e->chans[c].sent_us;
    if (positive) {
        timing_answered(r, latency, e->stamp_set ? e->stamp_us : now_us,
                        e->stamp_breaks, packed);
    } else {
        timing_refused(r, latency, packed);
    }
}

void ecuio_engine_classify(ecuio_request_engine* e,
                           bool (*fast)(uint8_t pid))
{
    for (uint32_t i = 0; i < e->count; ++i) {
        ecuio_request& r = e->requests[i];
        r.slow_default =
            (r.len == 2 && r.bytes[0] == 0x01 && !fast(r.bytes[1])) ? 1 : 0;
        r.slow = r.slow_default;
    }
}

void ecuio_engine_set_duplicates(ecuio_request_engine* e,
                                 const uint8_t* pairs, uint32_t count)
{
    e->duplicates = pairs;
    e->duplicate_count = count;
}

int32_t ecuio_engine_peek_of(const ecuio_request_engine* e, uint32_t c,
                             bool slow)
{
    const ecuio_engine_channel& ch = e->chans[c];
    const uint32_t cursor = slow ? ch.slow_cursor : ch.cursor;
    for (uint32_t k = 0; k < e->count; ++k) {
        const uint32_t i = (cursor + k) % e->count;
        const ecuio_request& r = e->requests[i];
        if (r.channel == c && ecuio_engine_in_rotation(r) &&
            (r.slow != 0) == slow) {
            return static_cast<int32_t>(i);
        }
    }
    return ECUIO_ENGINE_NONE;
}

int32_t ecuio_engine_next_of(ecuio_request_engine* e, uint32_t c,
                             bool slow)
{
    const int32_t i = ecuio_engine_peek_of(e, c, slow);
    if (i >= 0) {
        ecuio_engine_channel& ch = e->chans[c];
        (slow ? ch.slow_cursor : ch.cursor) =
            (static_cast<uint32_t>(i) + 1) % e->count;
    }
    return i;
}

const ecuio_request& ecuio_engine_request_of(
    const ecuio_request_engine* e, uint32_t c, int32_t r)
{
    return (r == ECUIO_ENGINE_ONCE)   ? e->chans[c].once
           : (r == ECUIO_ENGINE_PACK) ? e->chans[c].pack
                                      : e->requests[r];
}

void ecuio_engine_drop(ecuio_request_engine* e, uint32_t i,
                       uint8_t reason, uint8_t nrc)
{
    ecuio_request& r = e->requests[i];
    if (r.dropped != 0) {
        return;
    }
    r.dropped = reason;
    r.nrc = nrc;
    ecuio_engine_channel& ch = e->chans[r.channel];
    if (r.parked == 0) {
        --ch.requests;
    }
    if (r.swept != 0) {
        ++ch.sweep_dropped;
    }
    ++ch.generation;
}

void ecuio_engine_unlocked(ecuio_request_engine* e)
{
    ++e->unlocks;
    for (uint32_t i = 0; i < e->count; ++i) {
        ecuio_request& r = e->requests[i];
        if (r.dropped != ECUIO_DROP_ACCESS ||
            r.nrc != ECUIO_NRC_SECURITY_ACCESS_DENIED) {
            continue;
        }
        r.dropped = 0;
        r.nrc = 0;
        ecuio_engine_channel& ch = e->chans[r.channel];
        if (r.parked == 0) {
            ++ch.requests;
        }
        if (r.swept != 0 && ch.sweep_dropped > 0) {
            --ch.sweep_dropped;
        }
        ++ch.generation;
    }
}

bool ecuio_engine_pid_bit(const uint8_t* bits, uint8_t pid)
{
    return (bits[(pid - 1) / 8] & (0x80u >> ((pid - 1) % 8))) != 0;
}

void ecuio_engine_judge_duplicates(ecuio_request_engine* e, uint32_t c)
{
    const ecuio_engine_channel& ch = e->chans[c];
    for (uint32_t p = 0; p < e->duplicate_count; ++p) {
        const uint8_t keep = e->duplicates[2 * p];
        const uint8_t demote = e->duplicates[2 * p + 1];
        const bool both = ecuio_engine_pid_bit(ch.supported, keep) &&
                          ecuio_engine_pid_bit(ch.supported, demote);
        for (uint32_t i = 0; i < e->count; ++i) {
            ecuio_request& r = e->requests[i];
            if (r.channel == c && r.len == 2 && r.bytes[0] == 0x01 &&
                r.bytes[1] == demote) {
                r.slow_default = both ? 1 : 0;
                if (!e->focused) {
                    r.slow = r.slow_default;
                }
            }
        }
    }
}
