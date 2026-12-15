#include "request_engine.h"

bool ecuio_engine_request_for_def(const ecuio_signal_def_t* d,
                                  uint8_t out[3], uint8_t* out_len)
{
    if (d->mux_offset != 0) {
        return false;
    }
    const uint32_t k = d->mux_key;
    if (d->mux_length == 2 && (k >> 8) == 0x41u) {
        out[0] = 0x01;
        out[1] = static_cast<uint8_t>(k);
        *out_len = 2;
        return true;
    }
    if (d->mux_length == 3 && (k >> 16) == 0x62u) {
        out[0] = 0x22;
        out[1] = static_cast<uint8_t>(k >> 8);
        out[2] = static_cast<uint8_t>(k);
        *out_len = 3;
        return true;
    }
    return false;
}

bool ecuio_engine_def_long(const ecuio_signal_def_t* d)
{
    const bool text = d->kind == ECUIO_VALUE_TEXT || d->kind == ECUIO_VALUE_HEX;
    if (text && d->byte_length == 0) {
        return true;
    }
    const uint32_t bytes =
        text ? uint32_t{d->byte_length}
             : (uint32_t{d->bit_offset} + d->bit_length + 7u) / 8u;
    return isotp_frames(uint32_t{d->start_byte} + bytes) > 1;
}

bool ecuio_engine_init(ecuio_request_engine* e, uint32_t chan_count,
                       uint32_t room)
{
    *e = ecuio_request_engine{};
    const uint32_t count = (chan_count == 0) ? 1
                         : (chan_count > ECUIO_MAX_CHANNELS) ? ECUIO_MAX_CHANNELS
                         : chan_count;
    const uint32_t pool = room < ECUIO_PROFILE_MAX_REQUESTS
                              ? room
                              : uint32_t{ECUIO_PROFILE_MAX_REQUESTS};
    try {
        e->chans.resize(count);
        e->requests.resize(room);
        e->timing_of.assign(room, ECUIO_TIMING_NONE);
        e->timing_rows.assign(pool, 0);
        e->marks.assign(room, 0);
        e->asked_us.assign(room, 0);
    } catch (...) {
        *e = ecuio_request_engine{};
        return false;
    }
    e->chan_count = count;
    return true;
}

void ecuio_engine_pick_only(ecuio_request_engine* e)
{
    e->pick_only = true;
    e->focused = true;
}

bool ecuio_engine_unpicked(const ecuio_request_engine* e)
{
    return (e->pick_only || e->no_rows) && e->kept == 0;
}

bool ecuio_engine_unpicked_answering(const ecuio_request_engine* e)
{
    return ecuio_engine_unpicked(e) && e->answering != 0;
}

int32_t ecuio_engine_check_row(const ecuio_request_engine* e, uint32_t c)
{
    for (uint32_t k = 0; k < e->count; ++k) {
        const uint32_t i = (e->chans[c].check_from + k) % e->count;
        if (e->requests[i].channel == c && e->requests[i].dropped == 0) {
            return static_cast<int32_t>(i);
        }
    }
    return ECUIO_ENGINE_NONE;
}

bool ecuio_engine_ask_check(ecuio_request_engine* e, uint32_t c)
{
    if (e->no_rows || c >= e->chan_count ||
        !ecuio_engine_module_open(e->chans[c]) ||
        ecuio_engine_check_row(e, c) < 0) {
        return false;
    }
    e->chans[c].check_due = true;
    return true;
}

void ecuio_engine_take_row(ecuio_request_engine* e, uint32_t i)
{
    if (e->timing_of[i] != ECUIO_TIMING_NONE) {
        return;
    }
    if (e->timing_taken >= e->timing_rows.size()) {
        e->timing_of[i] = ECUIO_TIMING_SPENT;
        ++e->untimed;
        return;
    }
    e->timing_of[i] = static_cast<uint16_t>(e->timing_taken);
    e->timing_rows[e->timing_taken++] = i;
}

void ecuio_engine_append(ecuio_request_engine* e, uint32_t channel,
                         const uint8_t* bytes, uint8_t len)
{
    ecuio_request& r = e->requests[e->count];
    r = ecuio_request{};
    for (uint8_t i = 0; i < len; ++i) {
        r.bytes[i] = bytes[i];
    }
    r.len = len;
    r.channel = static_cast<uint8_t>(channel);
    r.parked = e->focused ? 1 : 0;
    if (!e->pick_only) {
        ecuio_engine_take_row(e, e->count);
    }
    ++e->count;
    if (r.parked == 0) {
        ++e->chans[channel].requests;
    } else {
        e->focus_joined = true;
    }
}

bool ecuio_engine_has_room(const ecuio_request_engine* e)
{
    return e->count < e->requests.size() &&
           (e->pick_only || e->timing_taken < e->timing_rows.size());
}

int32_t ecuio_engine_find(const ecuio_request_engine* e,
                          uint32_t channel, const uint8_t* bytes,
                          uint8_t len)
{
    for (uint32_t i = 0; i < e->count; ++i) {
        const ecuio_request& r = e->requests[i];
        if (r.channel == channel && r.len == len && r.bytes[0] == bytes[0] &&
            r.bytes[1] == bytes[1] && (len < 3 || r.bytes[2] == bytes[2])) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

ecuio_engine_add_result ecuio_engine_add(ecuio_request_engine* e,
                                         uint32_t channel,
                                         const uint8_t* bytes,
                                         uint8_t len)
{
    if (len < 2 || len > 3 || channel >= e->chan_count ||
        !ecuio_engine_service_allowed(bytes[0])) {
        return ecuio_engine_add_result::refused;
    }
    if (ecuio_engine_find(e, channel, bytes, len) >= 0) {
        return ecuio_engine_add_result::duplicate;
    }
    if (!ecuio_engine_has_room(e)) {
        return ecuio_engine_add_result::full;
    }
    ecuio_engine_append(e, channel, bytes, len);
    return ecuio_engine_add_result::added;
}

uint32_t ecuio_engine_channel_for(const ecuio_signal_def_t* d,
                                  const uint32_t* rx_ids,
                                  uint32_t rx_count)
{
    for (uint32_t i = 0; i < rx_count; ++i) {
        if (rx_ids[i] == d->message_id) {
            return i;
        }
    }
    return 0;
}

uint32_t ecuio_engine_request_code(uint32_t channel, const uint8_t* req,
                                   uint8_t len)
{
    const uint32_t key = len == 3 ? 0x10000u | (uint32_t{req[1]} << 8) | req[2]
                                  : uint32_t{req[1]};
    return (channel << 17) | key;
}

ecuio_plan_result ecuio_engine_plan(const ecuio_signal_set_t* set,
                                    const uint32_t* rx_ids,
                                    uint32_t rx_count, uint32_t* rows,
                                    ecuio_derived* out)
{
    *out = ecuio_derived{};
    if (set == nullptr || set->defs == nullptr) {
        return ecuio_plan_result::ok;
    }
    try {
        std::vector<std::pair<uint32_t, uint32_t>> asked;
        asked.reserve(set->count);
        std::vector<uint32_t> own;
        if (rows == nullptr) {
            own.resize(set->count);
            rows = own.data();
        }
        for (uint32_t i = 0; i < set->count; ++i) {
            rows[i] = ECUIO_ROW_NONE;
            uint8_t req[3] = {};
            uint8_t len = 0;
            if (!ecuio_engine_request_for_def(&set->defs[i], req, &len)) {
                continue;
            }
            const uint32_t c =
                ecuio_engine_channel_for(&set->defs[i], rx_ids, rx_count);
            if (c < ECUIO_MAX_CHANNELS) {
                asked.emplace_back(ecuio_engine_request_code(c, req, len), i);
            }
        }
        std::sort(asked.begin(), asked.end());
        for (size_t k = 0; k < asked.size(); ++k) {
            const bool first = k == 0 || asked[k].first != asked[k - 1].first;
            rows[asked[k].second] =
                first ? asked[k].second : rows[asked[k - 1].second];
        }
        for (uint32_t i = 0; i < set->count; ++i) {
            if (rows[i] == ECUIO_ROW_NONE) {
                continue;
            }
            if (rows[i] != i) {
                rows[i] = rows[rows[i]];
                continue;
            }
            const uint32_t c =
                ecuio_engine_channel_for(&set->defs[i], rx_ids, rx_count);
            if (out->module[c] >= ECUIO_MODULE_MAX_REQUESTS) {
                out->overflow_def = i;
                return ecuio_plan_result::module_full;
            }
            ++out->module[c];
            rows[i] = out->total++;
        }
    } catch (...) {
        return ecuio_plan_result::out_of_memory;
    }
    return ecuio_plan_result::ok;
}

bool ecuio_engine_derive_planned(ecuio_request_engine* e,
                                 const ecuio_signal_set_t* set,
                                 const uint32_t* rx_ids,
                                 uint32_t rx_count, const uint32_t* rows)
{
    if (set == nullptr || set->defs == nullptr) {
        return true;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        uint8_t req[3] = {};
        uint8_t len = 0;
        if (rows[i] == e->count &&
            ecuio_engine_request_for_def(&set->defs[i], req, &len)) {
            const uint32_t c =
                ecuio_engine_channel_for(&set->defs[i], rx_ids, rx_count);
            if (c >= e->chan_count || !ecuio_engine_has_room(e)) {
                return false;
            }
            ecuio_engine_append(e, c, req, len);
        }
        if (rows[i] < e->count && ecuio_engine_def_long(&set->defs[i])) {
            e->requests[rows[i]].long_defs = 1;
        }
    }
    return true;
}

bool ecuio_engine_derive(ecuio_request_engine* e,
                         const ecuio_signal_set_t* set,
                         const uint32_t* rx_ids, uint32_t rx_count,
                         uint32_t* overflow_def)
{
    if (set == nullptr || set->defs == nullptr) {
        return true;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        uint8_t req[3] = {};
        uint8_t len = 0;
        if (!ecuio_engine_request_for_def(&set->defs[i], req, &len)) {
            continue;
        }
        const uint32_t c = ecuio_engine_channel_for(&set->defs[i], rx_ids,
                                                    rx_count);
        const ecuio_engine_add_result r = ecuio_engine_add(e, c, req, len);
        if (r == ecuio_engine_add_result::full) {
            if (overflow_def != nullptr) {
                *overflow_def = i;
            }
            return false;
        }
        const int32_t row = r == ecuio_engine_add_result::refused ||
                                    !ecuio_engine_def_long(&set->defs[i])
                                ? -1
                                : ecuio_engine_find(e, c, req, len);
        if (row >= 0) {
            e->requests[row].long_defs = 1;
        }
    }
    return true;
}
