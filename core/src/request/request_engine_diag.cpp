#include "request_engine.h"

#include "ecuio/signal_sets.h"

bool ecuio_engine_diag_push(ecuio_engine_channel& ch, uint8_t b0,
                            uint8_t b1, uint8_t b2, uint8_t len)
{
    if (ch.diag_count >= ECUIO_DIAG_MAX_ITEMS) {
        return false;
    }
    ecuio_diag_item& it = ch.diag_items[ch.diag_count++];
    it = ecuio_diag_item{};
    it.request[0] = b0;
    it.request[1] = b1;
    it.request[2] = b2;
    it.len = len;
    ++ch.diag_pending;
    ch.diag.flags &= ~ECUIO_DIAG_COMPLETE;
    return true;
}

static bool is_obd2_word(const ecuio_signal_def_t& d, uint8_t pid)
{
    return d.kind == ECUIO_VALUE_ENUM &&
           d.id >= ECUIO_OBD2_PID_SIG_ID(pid, 0) &&
           d.id <= ECUIO_OBD2_PID_SIG_ID(pid, 7);
}

const ecuio_signal_def_t*
ecuio_engine_diag_def(const ecuio_request_engine* e, uint8_t pid,
                      uint32_t from)
{
    const ecuio_signal_set_t* set = e->diag_set;
    if (set == nullptr || set->defs == nullptr) {
        return nullptr;
    }
    for (uint32_t i = from; i < set->count; ++i) {
        const ecuio_signal_def_t& d = set->defs[i];
        if (d.mux_offset == 0 && d.mux_length == 2 &&
            d.mux_key == (0x4100u | pid) && !is_obd2_word(d, pid)) {
            return &d;
        }
    }
    return nullptr;
}

void ecuio_engine_diag_push_values(const ecuio_request_engine* e,
                                   ecuio_engine_channel& ch)
{
    uint32_t asked = 0;
    for (uint8_t pid = 0x03; pid < 0x20 && asked < ECUIO_DIAG_MAX_FREEZE;
         ++pid) {
        if (ecuio_engine_pid_bit(ch.freeze_bits, pid) &&
            ecuio_engine_diag_def(e, pid) != nullptr &&
            ecuio_engine_diag_push(ch, 0x02, pid, 0x00, 3)) {
            ++asked;
        }
    }
}

void ecuio_engine_diag_take_value(const ecuio_request_engine* e,
                                  ecuio_channel_diagnostics_t& d,
                                  const uint8_t* data, uint16_t len)
{
    uint8_t payload[16] = {0x41, data[1]};
    uint16_t n = 2;
    for (uint16_t i = 3; i < len && n < sizeof(payload); ++i) {
        payload[n++] = data[i];
    }
    for (const ecuio_signal_def_t* def = ecuio_engine_diag_def(e, data[1]);
         def != nullptr && d.freeze_count < ECUIO_DIAG_MAX_FREEZE;
         def = ecuio_engine_diag_def(
             e, data[1], static_cast<uint32_t>(def - e->diag_set->defs) + 1)) {
        double v = 0;
        if (ecuio_decode_signal(def, payload, n, &v) == 0) {
            ecuio_freeze_value_t& f = d.freeze_values[d.freeze_count++];
            f = ecuio_freeze_value_t{};
            f.def_id = def->id;
            f.value = v;
        }
    }
}

void ecuio_engine_diag_take_status(ecuio_channel_diagnostics_t& d,
                                   const ecuio_diag_item& it,
                                   uint8_t outcome, uint8_t nrc,
                                   const uint8_t* data, uint16_t len)
{
    const bool answered = outcome == ECUIO_DIAG_ANSWERED;
    if (it.request[1] == 0x41) {
        d.cycle = outcome;
        if (answered && len >= 6) {
            ecuio_diag_take_cycle(data + 2, &d);
        }
    } else {
        d.readiness = outcome;
        d.readiness_nrc = nrc;
        if (answered && len >= 6) {
            ecuio_diag_take_readiness(data + 2, &d);
        }
    }
}

void ecuio_engine_diag_take_list(ecuio_channel_diagnostics_t& d,
                                 const ecuio_diag_item& it,
                                 uint8_t outcome, uint8_t nrc,
                                 const uint8_t* data, uint16_t len)
{
    const bool answered = outcome == ECUIO_DIAG_ANSWERED;
    ecuio_dtc_list_t& l =
        d.lists[it.request[0] == 0x03   ? ECUIO_DIAG_STORED
                : it.request[0] == 0x07 ? ECUIO_DIAG_PENDING
                                        : ECUIO_DIAG_PERMANENT];
    l.outcome = outcome;
    l.nrc = nrc;
    if (answered) {
        ecuio_diag_take_codes(data, len, &l);
    }
}

void ecuio_engine_diag_take_freeze(ecuio_request_engine* e, uint32_t c,
                                   const ecuio_diag_item& it,
                                   uint8_t outcome, uint8_t nrc,
                                   const uint8_t* data, uint16_t len)
{
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_channel_diagnostics_t& d = ch.diag;
    const bool answered = outcome == ECUIO_DIAG_ANSWERED;
    if (it.request[1] == 0x00) {
        d.freeze = outcome;
        d.freeze_nrc = nrc;
        if (answered && len >= 7) {
            for (uint32_t b = 0; b < 4; ++b) {
                ch.freeze_bits[b] = data[3 + b];
            }
            if (ecuio_engine_pid_bit(ch.freeze_bits, 0x02)) {
                ecuio_engine_diag_push(ch, 0x02, 0x02, 0x00, 3);
            } else {
                ecuio_engine_diag_push_values(e, ch);
            }
        }
    } else if (it.request[1] == 0x02) {
        if (answered && len >= 5) {
            d.freeze_dtc = static_cast<uint16_t>((data[3] << 8) | data[4]);
            if (d.freeze_dtc != 0) {
                d.flags |= ECUIO_DIAG_FREEZE_FRAME;
                ecuio_engine_diag_push_values(e, ch);
            }
        }
    } else if (answered && len >= 3) {
        ecuio_engine_diag_take_value(e, d, data, len);
    }
}

void ecuio_engine_diag_list(ecuio_engine_channel& ch)
{
    ch.diag.flags |= ECUIO_DIAG_ASKED;
    ch.obd_leave = true;
    for (const auto& q : ECUIO_DIAG_FIRST) {
        ecuio_engine_diag_push(ch, q[0], q[1], q[2], q[3]);
    }
}

void ecuio_engine_diag_restart(ecuio_engine_channel& ch)
{
    const uint32_t generation = ch.diag.generation;
    const uint8_t clear = ch.diag.clear;
    const uint8_t clear_nrc = ch.diag.clear_nrc;
    const uint32_t clear_rpm = ch.diag.clear_rpm;
    const uint32_t clear_kmh = ch.diag.clear_kmh;
    const uint32_t read_flags =
        ch.diag.flags & (ECUIO_DIAG_CLEAR_RPM | ECUIO_DIAG_CLEAR_KMH);
    ch.diag = ecuio_channel_diagnostics_t{};
    ch.diag.generation = generation + 1;
    ch.diag.clear = clear;
    ch.diag.clear_nrc = clear_nrc;
    ch.diag.clear_rpm = clear_rpm;
    ch.diag.clear_kmh = clear_kmh;
    ch.diag.flags = read_flags;
    for (uint8_t& b : ch.freeze_bits) {
        b = 0;
    }
    ch.diag_count = 0;
    ch.diag_pending = 0;
    ecuio_engine_diag_list(ch);
}

bool ecuio_engine_judge_waits(const ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].clear_step == ECUIO_CLEAR_STEP_WAIT) {
            return true;
        }
    }
    return false;
}

void ecuio_engine_judge_drop(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count && !ecuio_engine_judge_waits(e);
         ++c) {
        if (!e->chans[c].clearing) {
            e->chans[c].judge_step = ECUIO_CLEAR_STEP_NONE;
        }
    }
}

void ecuio_engine_diag_step_settled(ecuio_request_engine* e,
                                    ecuio_engine_channel& ch, bool same)
{
    ch.diag_step = false;
    const bool whole = e->clear_reaches_bus && ecuio_engine_bus_four_unsent(e);
    if (!same && (whole || !e->clear_reaches_bus) &&
        ch.clear_service != ECUIO_CLEAR_UDS_SERVICE &&
        (ch.clear_step == ECUIO_CLEAR_STEP_WAIT ||
         ch.clear_step == ECUIO_CLEAR_STEP_CLEAR ||
         ch.clear_step == ECUIO_CLEAR_STEP_SHARED)) {
        ch.clear_step = ECUIO_CLEAR_STEP_NONE;
        ch.diag.flags &= ~ECUIO_DIAG_CLEARING;
        ch.diag.clear = ECUIO_CLEAR_REPORT_CHANGED;
        if (whole) {
            ecuio_engine_bus_clear_unsent(e);
        }
        ecuio_engine_judge_drop(e);
    }
    if (ch.diag_again) {
        ch.diag_again = false;
        ecuio_engine_diag_restart(ch);
    }
}

void ecuio_engine_diag_settle(ecuio_request_engine* e, uint32_t c,
                              uint8_t outcome, uint8_t nrc,
                              const uint8_t* data, uint16_t len)
{
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_diag_item& it = ch.diag_items[ch.diag_index];
    ecuio_channel_diagnostics_t& d = ch.diag;
    const bool same =
        it.outcome == ECUIO_DIAG_UNANSWERED && outcome == ECUIO_DIAG_UNANSWERED;
    const bool step = ch.diag_step;
    ch.diagnosing = false;
    it.outcome = outcome;
    it.nrc = nrc;
    if (ch.diag_pending > 0) {
        --ch.diag_pending;
    }
    switch (it.request[0]) {
    case 0x01:
        ecuio_engine_diag_take_status(d, it, outcome, nrc, data, len);
        break;
    case 0x03:
    case 0x07:
    case 0x0A:
        ecuio_engine_diag_take_list(d, it, outcome, nrc, data, len);
        break;
    case 0x02:
        ecuio_engine_diag_take_freeze(e, c, it, outcome, nrc, data, len);
        break;
    default:
        break;
    }
    if (ch.diag_pending == 0) {
        d.flags |= ECUIO_DIAG_COMPLETE;
    }
    d.generation += same ? 0u : 1u;
    if (step) {
        ecuio_engine_diag_step_settled(e, ch, same);
    }
}

void ecuio_engine_diagnose(ecuio_request_engine* e,
                           const ecuio_signal_set_t* set)
{
    e->diag_set = set;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].diag_count == 0 && !e->chans[c].no_reads) {
            ecuio_engine_diag_list(e->chans[c]);
        }
    }
}

void ecuio_engine_diagnose_channel_again(ecuio_request_engine* e,
                                         uint32_t c)
{
    if (c >= e->chan_count) {
        return;
    }
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.diag_count == 0 ||
        (ch.diag_pending > 0 && !ecuio_engine_obd_waits(ch)) ||
        ecuio_engine_clear_on(ch)) {
        return;
    }
    if (ch.diagnosing) {
        ch.diag_again = ch.diag_again || ch.diag_step;
        return;
    }
    ecuio_engine_diag_restart(ch);
}

void ecuio_engine_diagnose_channels_again(ecuio_request_engine* e,
                                          uint32_t channels)
{
    for (uint32_t c = 0; c < e->chan_count && c < 32; ++c) {
        if (((channels >> c) & 1u) != 0) {
            ecuio_engine_diagnose_channel_again(e, c);
        }
    }
}

void ecuio_engine_diagnose_again(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_diagnose_channel_again(e, c);
    }
}

bool ecuio_engine_diag_emissions(const ecuio_engine_channel& ch)
{
    for (uint32_t i = 0; i < ch.diag_count; ++i) {
        const ecuio_diag_item& it = ch.diag_items[i];
        const bool asked =
            it.request[0] == 0x03 ||
            (it.request[0] == 0x01 && it.len == 2 && it.request[1] == 0x00);
        if (asked && it.outcome == ECUIO_DIAG_ANSWERED) {
            return true;
        }
    }
    return false;
}

bool ecuio_engine_clear_running(const ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (ecuio_engine_clear_on(e->chans[c])) {
            return true;
        }
    }
    return false;
}

uint32_t ecuio_engine_rpm_module_of(const ecuio_request_engine* e)
{
    if (e->rpm_module != UINT32_MAX) {
        return e->rpm_module;
    }
    uint32_t found = UINT32_MAX;
    for (const ecuio_request& r : e->requests) {
        for (uint8_t k = 1; r.bytes[0] == 0x01 && k < r.len; ++k) {
            if (r.bytes[k] == 0x0C && r.channel < found) {
                found = r.channel;
            }
        }
    }
    return found;
}

uint32_t ecuio_engine_clear_rpm_module(const ecuio_request_engine* e)
{
    const uint32_t m = ecuio_engine_rpm_module_of(e);
    return m < e->chan_count && !e->chans[m].functional && !e->chans[m].unpaired
               ? m
               : e->engine_reply_chan;
}

bool ecuio_engine_clear_gate(ecuio_request_engine* e, uint32_t c,
                             uint32_t generation)
{
    if (c >= e->chan_count) {
        return false;
    }
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_channel_diagnostics_t& d = ch.diag;
    if (ch.diag_count == 0 || ch.part_written || ch.functional || ch.unpaired ||
        ecuio_engine_clear_on(ch)) {
        return false;
    }
    d.clear_nrc = 0;
    d.clear_rpm = 0;
    d.clear_kmh = 0;
    d.flags &= ~(ECUIO_DIAG_CLEAR_RPM | ECUIO_DIAG_CLEAR_KMH);
    ++d.generation;
    const bool reading = ch.diagnosing && (!ch.diag_step || ch.diag_again);
    if ((d.flags & ECUIO_DIAG_COMPLETE) == 0 || reading ||
        ch.diag_pending > 0 || d.generation != generation + 1) {
        d.clear = ECUIO_CLEAR_REPORT_CHANGED;
        return false;
    }
    if (!ecuio_engine_diag_emissions(ch)) {
        d.clear = ECUIO_CLEAR_NOT_EMISSIONS;
        return false;
    }
    d.clear = ECUIO_CLEAR_NONE;
    d.flags |= ECUIO_DIAG_CLEARING;
    ch.clear_service = ECUIO_CLEAR_SERVICE;
    ch.clear_step = ECUIO_CLEAR_STEP_WAIT;
    return true;
}

bool ecuio_engine_module_clear_gate(ecuio_request_engine* e, uint32_t c,
                                    uint32_t generation, uint32_t group)
{
    if (c >= e->chan_count) {
        return false;
    }
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_module_codes_t& r = ch.codes.report;
    if (ecuio_engine_clear_on(ch)) {
        return false;
    }
    r.clear_nrc = 0;
    r.clear_rpm = 0;
    r.clear_kmh = 0;
    r.clear_group = group;
    r.flags &= ~(ECUIO_MODULE_CODES_CLEAR_RPM | ECUIO_MODULE_CODES_CLEAR_KMH);
    ++r.generation;
    if ((r.flags & ECUIO_MODULE_CODES_COMPLETE) == 0 ||
        r.generation != generation + 1 || ch.codes.again || ch.part_written ||
        ch.functional || ch.unpaired || group > ECUIO_MODULE_CLEAR_ALL) {
        r.clear = ECUIO_CLEAR_REPORT_CHANGED;
        ch.codes.after_clear = ch.codes.again;
        return false;
    }
    r.clear = ECUIO_CLEAR_NONE;
    r.flags |= ECUIO_MODULE_CODES_CLEARING;
    ch.clear_service = ECUIO_CLEAR_UDS_SERVICE;
    ch.clear_group = group;
    ch.clear_step = ECUIO_CLEAR_STEP_WAIT;
    return true;
}

bool ecuio_engine_clear_uds(const ecuio_engine_channel& ch)
{
    return ch.clear_service == ECUIO_CLEAR_UDS_SERVICE;
}

uint32_t& ecuio_engine_clear_generation(ecuio_engine_channel& ch)
{
    return ecuio_engine_clear_uds(ch) ? ch.codes.report.generation
                                      : ch.diag.generation;
}

void ecuio_engine_clear_ends(ecuio_engine_channel& ch, uint8_t outcome,
                             uint8_t nrc)
{
    ch.clear_step = ECUIO_CLEAR_STEP_NONE;
    if (ecuio_engine_clear_uds(ch)) {
        ch.codes.report.flags &= ~ECUIO_MODULE_CODES_CLEARING;
        ch.codes.report.clear = outcome;
        ch.codes.report.clear_nrc = nrc;
    } else {
        ch.diag.flags &= ~ECUIO_DIAG_CLEARING;
        ch.diag.clear = outcome;
        ch.diag.clear_nrc = nrc;
    }
    ++ecuio_engine_clear_generation(ch);
}

void ecuio_engine_judge_note(ecuio_request_engine* e, uint32_t flag,
                             uint32_t value)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        if (ch.clear_step != ECUIO_CLEAR_STEP_WAIT) {
            continue;
        }
        ecuio_module_codes_t& r = ch.codes.report;
        const bool rpm = flag == ECUIO_DIAG_CLEAR_RPM;
        if (ecuio_engine_clear_uds(ch)) {
            if (rpm) {
                r.clear_rpm = value;
            } else {
                r.clear_kmh = static_cast<uint16_t>(value);
            }
            r.flags |= rpm ? ECUIO_MODULE_CODES_CLEAR_RPM
                           : ECUIO_MODULE_CODES_CLEAR_KMH;
            continue;
        }
        if (rpm) {
            ch.diag.clear_rpm = value;
        } else {
            ch.diag.clear_kmh = value;
        }
        ch.diag.flags |= flag;
    }
}

void ecuio_engine_judge_moved(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].clear_step == ECUIO_CLEAR_STEP_WAIT) {
            ++ecuio_engine_clear_generation(e->chans[c]);
        }
    }
}

void ecuio_engine_judge_end(ecuio_request_engine* e, uint8_t outcome,
                            uint8_t nrc)
{
    bool four = false;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        if (ch.clear_step != ECUIO_CLEAR_STEP_WAIT) {
            continue;
        }
        if (outcome == ECUIO_CLEAR_NONE) {
            const bool obd = !ecuio_engine_clear_uds(ch);
            ch.clear_step = e->clear_reaches_bus && four && obd
                                ? ECUIO_CLEAR_STEP_SHARED
                                : ECUIO_CLEAR_STEP_CLEAR;
            four = four || obd;
            ++ecuio_engine_clear_generation(ch);
        } else {
            ecuio_engine_clear_ends(ch, outcome, nrc);
        }
    }
}

void ecuio_engine_judge_speed(ecuio_request_engine* e, uint8_t nrc)
{
    if (!ecuio_engine_judge_waits(e)) {
        return;
    }
    const uint32_t m = ecuio_engine_clear_rpm_module(e);
    for (uint32_t k = 0; k <= e->chan_count; ++k) {
        const uint32_t c = k == 0 ? m : k - 1;
        if (c >= e->chan_count || ((e->speed_asked >> c) & 1u) != 0 ||
            e->chans[c].part_written ||
            !ecuio_engine_module_hears(e->chans[c]) ||
            (k > 0 && e->chans[c].clear_step != ECUIO_CLEAR_STEP_WAIT)) {
            continue;
        }
        e->speed_asked |= 1u << c;
        e->chans[c].judge_step = ECUIO_CLEAR_STEP_VEHICLE;
        return;
    }
    const bool moving_ok = (e->clear_flags & ECUIO_CLEAR_ALLOW_MOVING) != 0;
    ecuio_engine_judge_end(
        e, moving_ok ? ECUIO_CLEAR_NONE : ECUIO_CLEAR_NO_VEHICLE_SPEED,
        moving_ok ? 0 : nrc);
}

void ecuio_engine_judge_rpm(ecuio_request_engine* e, bool got,
                            uint32_t raw, uint8_t nrc)
{
    if (!ecuio_engine_judge_waits(e)) {
        return;
    }
    if (got) {
        ecuio_engine_judge_note(e, ECUIO_DIAG_CLEAR_RPM, (raw + 3) / 4);
    }
    if ((e->clear_flags & ECUIO_CLEAR_ALLOW_RUNNING) != 0) {
        ecuio_engine_judge_moved(e);
        ecuio_engine_judge_speed(e, 0);
    } else if (got && ecuio_motion_of(raw, false) != ecuio_motion::stop) {
        ecuio_engine_judge_end(e, ECUIO_CLEAR_NONE, 0);
    } else if (got) {
        ecuio_engine_judge_end(e, ECUIO_CLEAR_ENGINE_RUNNING, 0);
    } else {
        ecuio_engine_judge_end(e, ECUIO_CLEAR_NO_ENGINE_SPEED, nrc);
    }
}

bool ecuio_engine_clear_judge(ecuio_request_engine* e, uint32_t flags)
{
    e->clear_flags = flags;
    e->speed_asked = 0;
    const uint32_t m = ecuio_engine_clear_rpm_module(e);
    if (m < e->chan_count && !e->chans[m].part_written &&
        ecuio_engine_module_hears(e->chans[m])) {
        e->chans[m].judge_step = ECUIO_CLEAR_STEP_SPEED;
    } else {
        ecuio_engine_judge_rpm(e, false, 0, 0);
    }
    return true;
}

bool ecuio_engine_clear_request(ecuio_request_engine* e,
                                const ecuio_clear_target_t* targets,
                                uint32_t count, uint32_t flags)
{
    if (ecuio_engine_clear_running(e)) {
        return false;
    }
    bool any = false;
    for (uint32_t k = 0; k < count; ++k) {
        any = ecuio_engine_clear_gate(e, targets[k].channel,
                                      targets[k].generation) ||
              any;
    }
    if (any && e->clear_reaches_bus && !ecuio_engine_bus_clear_holds(e)) {
        ecuio_engine_bus_clear_unsent(e);
        return false;
    }
    return any && ecuio_engine_clear_judge(e, flags);
}

void ecuio_engine_bus_clear_unsent(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        if (ch.clear_step != ECUIO_CLEAR_STEP_NONE && !ecuio_engine_clear_uds(ch)) {
            // trap: a judgment's ask still out must settle as the judgment's
            ch.clearing = ch.clearing && ch.outstanding == ECUIO_ENGINE_ONCE;
            ecuio_engine_clear_ends(ch, ECUIO_CLEAR_REPORT_CHANGED, 0);
        }
    }
}

void ecuio_engine_bus_four_sent(ecuio_request_engine* e, uint32_t c,
                                int64_t now_us)
{
    uint32_t shared = 0;
    for (uint32_t k = 0; k < e->chan_count && k < 32; ++k) {
        ecuio_engine_channel& ch = e->chans[k];
        if (k != c && ch.clear_step == ECUIO_CLEAR_STEP_SHARED) {
            // trap: a read still out would be asked again as this 04
            ch.diagnosing = false;
            ch.diag_step = false;
            ecuio_engine_take_clear(ch, k);
            ch.clear_step = ECUIO_CLEAR_STEP_CLEAR;
            shared |= 1u << k;
        }
    }
    for (uint32_t k = 0; k < e->chan_count && k < 32; ++k) {
        if (((shared >> k) & 1u) != 0) {
            ecuio_engine_sent(e, k, ECUIO_ENGINE_ONCE, true, now_us);
        }
    }
}

bool
ecuio_engine_module_clear_request(ecuio_request_engine* e,
                                  const ecuio_module_clear_t* targets,
                                  uint32_t count, uint32_t flags)
{
    if (ecuio_engine_clear_running(e)) {
        return false;
    }
    bool any = false;
    for (uint32_t k = 0; k < count; ++k) {
        any = ecuio_engine_module_clear_gate(e, targets[k].channel,
                                             targets[k].generation,
                                             targets[k].group) ||
              any;
    }
    return any && ecuio_engine_clear_judge(e, flags);
}

bool ecuio_engine_clear(ecuio_request_engine* e, uint32_t c,
                        uint32_t generation, uint32_t flags)
{
    const ecuio_clear_target_t target = {c, generation, {0, 0}};
    return ecuio_engine_clear_request(e, &target, 1, flags);
}

void ecuio_engine_judge_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len)
{
    ecuio_engine_channel& ch = e->chans[c];
    const uint8_t step = ch.judge_step;
    ch.judge_step = ECUIO_CLEAR_STEP_NONE;
    if (step == ECUIO_CLEAR_STEP_SPEED) {
        const bool got = outcome == ECUIO_DIAG_ANSWERED && len >= 4;
        const uint32_t raw = got ? (uint32_t{data[2]} << 8) | data[3] : 0;
        ecuio_engine_judge_rpm(e, got, raw, nrc);
        return;
    }
    if (outcome != ECUIO_DIAG_ANSWERED || len < 3) {
        ecuio_engine_judge_speed(e, nrc);
        return;
    }
    ecuio_engine_judge_note(e, ECUIO_DIAG_CLEAR_KMH, data[2]);
    const bool moving_ok = (e->clear_flags & ECUIO_CLEAR_ALLOW_MOVING) != 0;
    ecuio_engine_judge_end(e,
                           ecuio_motion_of(data[2], moving_ok) ==
                                   ecuio_motion::stop
                               ? ECUIO_CLEAR_MOVING
                               : ECUIO_CLEAR_NONE,
                           0);
}

void ecuio_engine_codes_start(ecuio_engine_channel& ch, uint8_t mask,
                              uint32_t read_id)
{
    const ecuio_module_codes_t was = ch.codes.report;
    ecuio_module_codes_t& r = ch.codes.report;
    r = ecuio_module_codes_t{};
    r.generation = was.generation + 1;
    r.read_id = read_id;
    r.mask = mask;
    r.flags = ECUIO_MODULE_CODES_READING;
    if (ch.codes.after_clear) {
        r.clear = was.clear;
        r.clear_nrc = was.clear_nrc;
        r.clear_kmh = was.clear_kmh;
        r.clear_rpm = was.clear_rpm;
        r.clear_group = was.clear_group;
        r.flags |= was.flags & (ECUIO_MODULE_CODES_CLEAR_RPM |
                                ECUIO_MODULE_CODES_CLEAR_KMH);
    }
    ch.codes.after_clear = false;
    ch.codes.step = ECUIO_CODES_STEP_COUNT;
    ch.codes.out = false;
}

void ecuio_engine_codes_again(ecuio_engine_channel& ch, uint8_t mask,
                              uint32_t read_id)
{
    ch.codes.again = true;
    ch.codes.again_mask = mask;
    ch.codes.again_id = read_id;
}

void ecuio_engine_read_codes(ecuio_request_engine* e, uint32_t c,
                             uint8_t mask, uint32_t read_id)
{
    if (c >= e->chan_count) {
        return;
    }
    ecuio_engine_channel& ch = e->chans[c];
    mask = mask != 0 ? mask : uint8_t{ECUIO_MODULE_CODES_MASK_DEFAULT};
    if (ch.codes.step != ECUIO_CODES_STEP_NONE ||
        (ecuio_engine_clear_on(ch) && ecuio_engine_clear_uds(ch))) {
        ecuio_engine_codes_again(ch, mask, read_id);
    } else {
        ecuio_engine_codes_start(ch, mask, read_id);
        ch.codes.again = false;
    }
}

void ecuio_engine_codes_again_after_clear(ecuio_engine_channel& ch)
{
    const ecuio_module_codes_t& r = ch.codes.report;
    if (r.read_id != 0 && ch.codes.step == ECUIO_CODES_STEP_NONE &&
        !ch.codes.again) {
        ecuio_engine_codes_again(ch, r.mask, r.read_id);
    }
}

bool ecuio_engine_take_codes(ecuio_engine_channel& ch, uint32_t c)
{
    if (ch.codes.step == ECUIO_CODES_STEP_NONE) {
        if (!ch.codes.again ||
            (ecuio_engine_clear_on(ch) && ecuio_engine_clear_uds(ch))) {
            return false;
        }
        ch.codes.again = false;
        ecuio_engine_codes_start(ch, ch.codes.again_mask, ch.codes.again_id);
    }
    ch.once = ecuio_request{};
    ch.once.bytes[0] = ECUIO_CODES_SERVICE;
    ch.once.bytes[1] = ch.codes.step == ECUIO_CODES_STEP_COUNT ? 0x01 : 0x02;
    ch.once.bytes[2] = ch.codes.report.mask;
    ch.once.len = 3;
    ch.once.channel = static_cast<uint8_t>(c);
    ch.codes.out = true;
    ch.scan_turn = false;
    return true;
}

void ecuio_engine_codes_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len,
                               int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_module_codes_t& r = ch.codes.report;
    ch.codes.out = false;
    const bool answered = outcome == ECUIO_DIAG_ANSWERED && data != nullptr;
    if (ch.codes.step == ECUIO_CODES_STEP_COUNT) {
        r.count_outcome = outcome;
        r.count_nrc = nrc;
        if (answered) {
            (void)ecuio_diag_take_uds_count(data, len, &r);
        }
        ch.codes.step = ECUIO_CODES_STEP_LIST;
    } else {
        r.list_outcome = outcome;
        r.list_nrc = nrc;
        if (answered) {
            ecuio_diag_take_uds_list(data, len, &r);
        }
        ch.codes.step = ECUIO_CODES_STEP_NONE;
        r.flags = (r.flags & ~ECUIO_MODULE_CODES_READING) |
                  ECUIO_MODULE_CODES_COMPLETE;
        r.settled_us = now_us;
    }
    ++r.generation;
}

void ecuio_engine_codes_not_opened(ecuio_engine_channel& ch)
{
    if (ch.codes.out || !ecuio_engine_codes_asks(ch)) {
        return;
    }
    if (ch.codes.again) {
        ch.codes.again = false;
        ecuio_engine_codes_start(ch, ch.codes.again_mask, ch.codes.again_id);
    }
    ecuio_module_codes_t& r = ch.codes.report;
    ch.codes.step = ECUIO_CODES_STEP_NONE;
    r.flags = (r.flags & ~ECUIO_MODULE_CODES_READING) |
              ECUIO_MODULE_CODES_COMPLETE | ECUIO_MODULE_CODES_NOT_OPENED;
    ++r.generation;
}

void ecuio_engine_module_clear_settle(ecuio_request_engine* e,
                                      uint32_t c, uint8_t outcome,
                                      uint8_t nrc)
{
    ecuio_engine_channel& ch = e->chans[c];
    const bool refused = outcome == ECUIO_DIAG_REFUSED;
    ecuio_engine_clear_ends(ch,
                            outcome == ECUIO_DIAG_ANSWERED ? ECUIO_CLEAR_CLEARED
                            : refused ? ECUIO_CLEAR_REFUSED
                                      : ECUIO_CLEAR_UNANSWERED,
                            refused ? nrc : 0);
    if (refused) {
        return;
    }
    ecuio_module_codes_t& r = ch.codes.report;
    if (r.read_id != 0) {
        r.flags = (r.flags & ~ECUIO_MODULE_CODES_COMPLETE) |
                  ECUIO_MODULE_CODES_READING;
        ch.codes.after_clear = true;
        ecuio_engine_codes_again_after_clear(ch);
    }
    ecuio_engine_diagnose_channel_again(e, c);
}

void ecuio_engine_clear_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len)
{
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_channel_diagnostics_t& d = ch.diag;
    ch.clearing = false;
    if (ch.judge_step != ECUIO_CLEAR_STEP_NONE) {
        ecuio_engine_judge_settle(e, c, outcome, nrc, data, len);
        return;
    }
    if (ecuio_engine_clear_uds(ch)) {
        ecuio_engine_module_clear_settle(e, c, outcome, nrc);
        return;
    }
    bool read = false;
    if (outcome == ECUIO_DIAG_ANSWERED) {
        d.clear = ECUIO_CLEAR_CLEARED;
        read = true;
    } else if (outcome == ECUIO_DIAG_REFUSED) {
        d.clear = ECUIO_CLEAR_REFUSED;
        d.clear_nrc = nrc;
    } else {
        d.clear = ECUIO_CLEAR_UNANSWERED;
        read = true;
    }
    ch.clear_step = ECUIO_CLEAR_STEP_NONE;
    d.flags &= ~ECUIO_DIAG_CLEARING;
    ++d.generation;
    if (read) {
        ecuio_engine_diag_restart(ch);
        ecuio_engine_codes_again_after_clear(ch);
    }
}

int32_t ecuio_engine_diag_next(const ecuio_request_engine* e, uint32_t c)
{
    const ecuio_engine_channel& ch = e->chans[c];
    for (uint32_t i = 0; i < ch.diag_count; ++i) {
        if (ch.diag_items[i].outcome == ECUIO_DIAG_UNASKED) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void ecuio_engine_diag_skip_unsupported(ecuio_request_engine* e,
                                        uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    for (uint32_t i = 0; i < ch.diag_count; ++i) {
        const ecuio_diag_item& it = ch.diag_items[i];
        if (it.outcome == ECUIO_DIAG_UNASKED && it.request[0] == 0x01 &&
            it.request[1] != 0 &&
            ecuio_engine_pid_bit(ch.known, it.request[1]) &&
            !ecuio_engine_pid_bit(ch.supported, it.request[1])) {
            ch.diag_index = i;
            ecuio_engine_diag_settle(e, c, ECUIO_DIAG_UNSUPPORTED, 0, nullptr,
                                     0);
        }
    }
}

void ecuio_engine_diagnostics(const ecuio_request_engine* e, uint32_t c,
                              ecuio_channel_diagnostics_t* out)
{
    *out = e->chans[c].diag;
}
