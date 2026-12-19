#include "request_engine.h"

void ecuio_engine_recount(ecuio_request_engine* e)
{
    uint32_t counts[ECUIO_MAX_CHANNELS] = {};
    for (uint32_t i = 0; i < e->count; ++i) {
        const ecuio_request& r = e->requests[i];
        if (ecuio_engine_in_rotation(r) && r.channel < e->chan_count) {
            ++counts[r.channel];
        }
    }
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].requests != counts[c]) {
            e->chans[c].requests = counts[c];
            ++e->chans[c].generation;
        }
    }
}

void ecuio_engine_clear_sweep(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.sweep_asked = 0;
    ch.sweep_dropped = 0;
    for (uint32_t i = 0; i < e->count; ++i) {
        if (e->requests[i].channel == c) {
            e->requests[i].swept = 0;
        }
    }
}

void ecuio_engine_restart_sweeps(ecuio_request_engine* e,
                                 int64_t min_sweep_us)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        ecuio_engine_clear_sweep(e, c);
        if (e->min_sweep_us != min_sweep_us) {
            ch.next_sweep_us = 0;
        }
    }
    e->min_sweep_us = min_sweep_us;
}

void ecuio_engine_focus_keep(ecuio_request_engine* e,
                             const uint8_t* keep)
{
    e->kept = 0;
    for (uint32_t i = 0; i < e->count; ++i) {
        ecuio_request& r = e->requests[i];
        r.parked = keep[i] != 0 ? 0 : 1;
        if (r.parked == 0) {
            r.slow = 0;
            ++e->kept;
            if (r.dropped == 0) {
                ecuio_engine_take_row(e, i);
            }
        }
    }
    e->focused = true;
    e->focus_joined = false;
    ecuio_engine_recount(e);
}

void ecuio_engine_focus(ecuio_request_engine* e, const uint8_t* keep,
                        int64_t min_sweep_us)
{
    ecuio_engine_restart_sweeps(e, min_sweep_us);
    ecuio_engine_focus_keep(e, keep);
}

void ecuio_engine_unfocus(ecuio_request_engine* e)
{
    if (!e->focused) {
        return;
    }
    for (uint32_t i = 0; i < e->count; ++i) {
        ecuio_request& r = e->requests[i];
        r.parked = e->pick_only ? 1 : 0;
        r.slow = r.slow_default;
    }
    e->focused = e->pick_only;
    e->kept = 0;
    e->focus_joined = false;
    ecuio_engine_restart_sweeps(e, 0);
    ecuio_engine_recount(e);
}

void ecuio_engine_count_sweep(ecuio_request_engine* e, uint32_t c,
                              int32_t r, int64_t now_us)
{
    if (e->min_sweep_us == 0) {
        return;
    }
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.sweep_asked == 0) {
        ch.sweep_start_us = now_us;
    }
    if (r == ECUIO_ENGINE_PACK) {
        for (uint32_t k = 0; k < ch.pack_count; ++k) {
            e->requests[ch.pack_rows[k]].swept = 1;
        }
        ch.sweep_asked += ch.pack_count;
    } else if (r >= 0) {
        e->requests[r].swept = 1;
        ++ch.sweep_asked;
    }
    if (ch.sweep_asked >= ch.requests + ch.sweep_dropped) {
        ecuio_engine_clear_sweep(e, c);
        ch.next_sweep_us = ch.sweep_start_us + e->min_sweep_us;
    }
}
