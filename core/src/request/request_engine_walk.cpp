#include "request_engine.h"

#include "signal/signal_labels.h"

namespace {

constexpr uint8_t kLabelPids[2] = {0x13, 0x1D};

}

bool ecuio_engine_label_next(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    for (uint32_t i = 0; i < 2; ++i) {
        const uint8_t bit = static_cast<uint8_t>(1u << i);
        const uint8_t pid = kLabelPids[i];
        if ((ch.label_asked & bit) != 0 ||
            !ecuio_engine_pid_bit(ch.known, pid) ||
            !ecuio_engine_pid_bit(ch.supported, pid)) {
            continue;
        }
        ch.label_asked = static_cast<uint8_t>(ch.label_asked | bit);
        ch.walk = ecuio_request{};
        ch.walk.bytes[0] = 0x01;
        ch.walk.bytes[1] = pid;
        ch.walk.len = 2;
        ch.walk.channel = static_cast<uint8_t>(c);
        ch.walk_stray = false;
        ch.walk_reasked = false;
        ch.labeling = true;
        ch.walking = true;
        return true;
    }
    ch.labeling = false;
    ch.walking = false;
    const uint8_t layout = ecuio_label_layout(ch.label_have);
    const uint8_t mask =
        layout == ECUIO_LABEL_NONE
            ? uint8_t{0}
            : ch.label_masks[layout == ECUIO_LABEL_PID1D ? 1 : 0];
    if (layout != ch.label_layout || mask != ch.label_mask) {
        ch.label_layout = layout;
        ch.label_mask = mask;
        ++ch.generation;
    }
    return false;
}

void ecuio_engine_label_begin(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.label_asked = 0;
    ch.label_have = 0;
    ch.walk_timed = false;
    (void)ecuio_engine_label_next(e, c);
}

void ecuio_engine_label_take(ecuio_request_engine* e, uint32_t c,
                             const uint8_t* data, uint16_t len)
{
    ecuio_engine_channel& ch = e->chans[c];
    const uint8_t pid = ch.walk.bytes[1];
    if (len >= 3 && data[1] == pid) {
        const uint32_t i = pid == kLabelPids[1] ? 1u : 0u;
        ch.label_have = static_cast<uint8_t>(ch.label_have | (1u << i));
        ch.label_masks[i] = data[2];
    }
    (void)ecuio_engine_label_next(e, c);
}

void ecuio_engine_end_walk(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.labeling) {
        (void)ecuio_engine_label_next(e, c);
        return;
    }
    ch.walking = false;
    ch.walk_ended = true;
    ++ch.generation;
    for (uint32_t i = 0; i < e->count; ++i) {
        const ecuio_request& r = e->requests[i];
        if (r.channel == c && r.dropped == 0 && r.bytes[0] == 0x01 &&
            r.bytes[1] != 0 && ecuio_engine_pid_bit(ch.known, r.bytes[1]) &&
            !ecuio_engine_pid_bit(ch.supported, r.bytes[1])) {
            ecuio_engine_drop(e, i, ECUIO_DROP_BITMAP, 0);
        }
    }
    ecuio_engine_judge_duplicates(e, c);
    ecuio_engine_label_begin(e, c);
}

void ecuio_engine_take_bitmap(ecuio_request_engine* e, uint32_t c,
                              const uint8_t* data, int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.walk_stray = false;
    ch.walk_reasked = false;
    const uint32_t range = ch.walk.bytes[1] / 0x20u;
    for (uint32_t b = 0; b < 4; ++b) {
        ch.known[range * 4 + b] = 0xFF;
        ch.supported[range * 4 + b] = data[2 + b];
    }
    ch.ranges = static_cast<uint8_t>(ch.ranges | (1u << range));
    const bool next = (data[5] & 0x01u) != 0;
    if (!next) {
        for (uint32_t b = (range + 1) * 4; b < sizeof(ch.known); ++b) {
            ch.known[b] = 0xFF;
        }
    }
    if (!next || range == 7) {
        ch.walked = true;
        ecuio_engine_end_walk(e, c);
        return;
    }
    ch.walk.bytes[1] = static_cast<uint8_t>((range + 1) * 0x20u);
    if (ch.walk_timed && now_us >= ch.walk_until_us) {
        ecuio_engine_end_walk(e, c);
    }
}

void ecuio_engine_probe(ecuio_request_engine* e)
{
    e->probe = true;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        ch.walk_timed = false;
        if (ch.walked || ch.walking) {
            if (ch.walked && !ch.walking) {
                ecuio_engine_label_begin(e, c);
            }
            continue;
        }
        bool asks_pids = false;
        for (uint32_t i = 0; i < e->count && !asks_pids; ++i) {
            const ecuio_request& r = e->requests[i];
            asks_pids = r.channel == c && r.dropped == 0 && r.bytes[0] == 0x01;
        }
        if (!asks_pids) {
            continue;
        }
        uint32_t range = 0;
        while (range < 8 && (ch.ranges & (1u << range)) != 0) {
            ++range;
        }
        if (range == 8) {
            continue;
        }
        ch.walk = ecuio_request{};
        ch.walk.bytes[0] = 0x01;
        ch.walk.bytes[1] = static_cast<uint8_t>(range * 0x20u);
        ch.walk.len = 2;
        ch.walk.channel = static_cast<uint8_t>(c);
        ch.walk_stray = false;
        ch.walk_reasked = false;
        ch.walking = true;
        ch.probed = true;
    }
}

uint8_t ecuio_engine_session_asked(const ecuio_request_engine*,
                                   const ecuio_engine_channel& ch)
{
    const bool asked = ch.session_step != ECUIO_SESSION_STATE_NOT_ASKED ||
                       ch.session_entries != 0;
    return asked ? ecuio_engine_session_sub(ch) : uint8_t{0};
}

void ecuio_engine_support_scan(const ecuio_request_engine* e, uint32_t c,
                               ecuio_channel_support_t* out)
{
    for (uint32_t i = 0; i < e->scan_count; ++i) {
        const ecuio_scan_entry& s = e->scan[i];
        if (s.channel != c) {
            continue;
        }
        ++out->scan_total;
        if (s.outcome == ECUIO_SCAN_FOUND) {
            ++out->scan_done;
            ++out->scan_found;
            out->scan_polled =
                static_cast<uint16_t>(out->scan_polled + s.polled);
        } else if (s.outcome == ECUIO_SCAN_REFUSED) {
            ++out->scan_done;
            ++out->scan_refused;
        } else if (s.outcome == ECUIO_SCAN_UNANSWERED &&
                   s.nrc == ECUIO_NRC_RESPONSE_PENDING) {
            ++out->scan_capped;
        }
    }
    if (out->scan_total > 0 && out->scan_done == out->scan_total) {
        out->flags |= ECUIO_SUPPORT_SCAN_COMPLETE;
    }
}

void ecuio_engine_support(const ecuio_request_engine* e, uint32_t c,
                          ecuio_channel_support_t* out)
{
    const ecuio_engine_channel& ch = e->chans[c];
    *out = ecuio_channel_support_t{};
    const bool ended = !ch.walking || ch.walk_ended;
    out->flags = ((ch.probed && ended) ? ECUIO_SUPPORT_PROBED : 0u) |
                 (ch.walked ? ECUIO_SUPPORT_COMPLETE : 0u) |
                 (ch.packed ? ECUIO_SUPPORT_PACKED : 0u) |
                 (ch.unpacked ? ECUIO_SUPPORT_UNPACKED : 0u) |
                 (ch.module_state == ECUIO_MODULE_STATE_CLOSED
                      ? ECUIO_SUPPORT_CLOSED
                      : 0u) |
                 (ch.module_state == ECUIO_MODULE_STATE_NO_ROOM
                      ? ECUIO_SUPPORT_NO_ROOM
                      : 0u);
    out->open_reasons = ch.reasons;
    out->generation = ch.generation;
    out->ranges = ch.ranges;
    for (uint32_t b = 0; b < sizeof(out->pid_bitmap); ++b) {
        out->pid_bitmap[b] = ch.supported[b];
    }
    out->pids_supported = ecuio_supported_pid_count(ch.supported);
    out->pids_through = ecuio_pids_through(ch.ranges);
    uint32_t listed = 0;
    for (int bitmap = 0; bitmap < 2; ++bitmap) {
        for (uint32_t i = 0; i < e->count; ++i) {
            const ecuio_request& r = e->requests[i];
            if (r.channel != c) {
                continue;
            }
            if (bitmap == 0) {
                ++out->requests;
                out->dropped += r.dropped != 0 ? 1u : 0u;
            }
            if (r.dropped == 0 ||
                (r.dropped == ECUIO_DROP_BITMAP) != (bitmap == 1) ||
                listed >= ECUIO_SUPPORT_MAX_DROPPED) {
                continue;
            }
            ecuio_dropped_request_t& d = out->dropped_list[listed++];
            for (uint8_t k = 0; k < r.len; ++k) {
                d.request[k] = r.bytes[k];
            }
            d.length = r.len;
            d.reason = r.dropped;
            d.nrc = r.nrc;
        }
    }
    ecuio_engine_support_scan(e, c, out);
    const uint8_t sub = ecuio_engine_session_sub(ch);
    const bool extended =
        sub != 0 && ch.session_step == ECUIO_SESSION_STATE_ENTERED;
    out->session_asked = ecuio_engine_session_asked(e, ch);
    out->session = extended ? sub : ECUIO_SESSION_DEFAULT;
    out->session_state =
        sub != 0 ? ch.session_step : ECUIO_SESSION_STATE_NOT_ASKED;
    out->session_nrc = ch.session_nrc;
    out->session_entries = ch.session_entries;
    out->session_lost = ch.session_lost;
    out->session_source = ch.session_source;
    out->session_idle = ecuio_engine_session_idle(ch);
    if (extended) {
        out->flags |= ECUIO_SUPPORT_EXTENDED;
    }
}
