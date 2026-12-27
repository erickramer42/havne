#include "request_engine.h"

uint32_t ecuio_engine_talk_bound(const ecuio_request_engine* e,
                                 uint32_t c)
{
    return e->chans[c].functional && e->pdu_max > ECUIO_ENGINE_PDU_SINGLE
               ? ECUIO_ENGINE_PDU_SINGLE
               : e->pdu_max;
}

ecuio_talk_offer ecuio_engine_offer_talk(ecuio_request_engine* e,
                                         uint32_t c,
                                         const ecuio_talk_request& q,
                                         int64_t now_us)
{
    if (c >= e->chan_count) {
        return ecuio_talk_offer::refused;
    }
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.functional && q.kind != ecuio_talk_kind::plain) {
        return ecuio_talk_offer::refused;
    }
    const bool changes = q.kind == ecuio_talk_kind::seed ||
                         q.kind == ecuio_talk_kind::key ||
                         q.kind == ecuio_talk_kind::write ||
                         q.kind == ecuio_talk_kind::session ||
                         q.kind == ecuio_talk_kind::closing;
    if (ch.unpaired && changes) {
        return ecuio_talk_offer::refused;
    }
    if (q.kind == ecuio_talk_kind::seed && ecuio_engine_functional_session(e)) {
        return ecuio_talk_offer::refused;
    }
    bool other_write = false;
    for (uint32_t k = 0; q.kind == ecuio_talk_kind::write && k < e->chan_count;
         ++k) {
        other_write = other_write || (k != c && e->chans[k].talk.wide_len != 0);
    }
    return ecuio_engine_talk(ch.talk, ch.key, ecuio_engine_talk_bound(e, c), q,
                             now_us, e->write_pdu, e->write_max, other_write);
}

const uint8_t* ecuio_engine_wire(const ecuio_request_engine* e,
                                 uint32_t c, bool once,
                                 const uint8_t* bytes, uint8_t count,
                                 uint32_t* len)
{
    return ecuio_engine_wire_of(e->chans[c].talk, e->write_pdu, once, bytes,
                                count, len);
}

int32_t ecuio_engine_talk_slot(ecuio_engine_channel& ch, uint32_t c)
{
    ch.once = ecuio_request{};
    ch.once.len = ecuio_talk_take_slot(ch.talk, ch.once.bytes);
    ch.once.channel = static_cast<uint8_t>(c);
    return ECUIO_ENGINE_ONCE;
}

bool ecuio_engine_due_lead(ecuio_request_engine* e, uint32_t c,
                           int64_t now_us, int32_t* r)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.outstanding != ECUIO_ENGINE_NONE) {
        *r = ECUIO_ENGINE_NONE;
        return true;
    }
    (void)ecuio_talk_key_lapsed(ch.talk, ch.key, now_us);
    if (now_us < ecuio_engine_floor_us(ch)) {
        const bool keep = ecuio_engine_keepalive_passes_floor(e, ch) &&
                          now_us - ch.last_sent_us >= e->keepalive_us &&
                          !ecuio_engine_key_awaited(e, ch, now_us);
        const bool built = ch.identifying || ch.diagnosing || ch.scanning ||
                           ch.clearing || ch.codes.out || ch.sessioning ||
                           ch.talk.out;
        ch.keepalive_under_floor =
            keep && (built || ecuio_engine_keepalive_due(e, c, now_us));
        *r = ch.keepalive_under_floor ? ECUIO_ENGINE_ONCE : ECUIO_ENGINE_NONE;
        return true;
    }
    const bool awaited = ecuio_engine_key_awaited(e, ch, now_us);
    if (ch.functional && awaited) {
        *r = ECUIO_ENGINE_NONE;
        return true;
    }
    if (ch.identifying || ch.diagnosing || ch.scanning || ch.clearing ||
        ch.codes.out || ch.sessioning || ch.talk.out) {
        *r = ECUIO_ENGINE_ONCE;
        return true;
    }
    if (ecuio_talk_turn(ch.talk, true, false)) {
        *r = ecuio_engine_talk_slot(ch, c);
        return true;
    }
    if (awaited) {
        *r = ECUIO_ENGINE_NONE;
        return true;
    }
    ecuio_engine_obd_return(e, c, now_us);
    if (ecuio_engine_session_entry_due(e, c, now_us) ||
        ecuio_engine_declared_leave_due(e, c) ||
        ecuio_engine_obd_leave_due(e, c)) {
        *r = ECUIO_ENGINE_ONCE;
        return true;
    }
    if (e->operation_hold) {
        if (ecuio_talk_turn(ch.talk, false, false)) {
            *r = ecuio_engine_talk_slot(ch, c);
        } else if (ecuio_engine_keepalive_due(e, c, now_us)) {
            *r = ECUIO_ENGINE_ONCE;
        } else {
            *r = ECUIO_ENGINE_NONE;
        }
        return true;
    }
    if (ch.walking) {
        if (!ch.walk_timed) {
            ch.walk_timed = true;
            ch.walk_until_us = now_us + ECUIO_ENGINE_PROBE_BUDGET_US;
        }
        if (now_us < ch.walk_until_us) {
            ch.once = ch.walk;
            *r = ECUIO_ENGINE_ONCE;
            return true;
        }
        ecuio_engine_end_walk(e, c);
    }
    return false;
}

void ecuio_engine_take_clear(ecuio_engine_channel& ch, uint32_t c)
{
    ch.once = ecuio_request{};
    if (ch.judge_step == ECUIO_CLEAR_STEP_SPEED) {
        ch.once.bytes[0] = ECUIO_CLEAR_SPEED_REQUEST[0];
        ch.once.bytes[1] = ECUIO_CLEAR_SPEED_REQUEST[1];
        ch.once.len = 2;
    } else if (ch.judge_step == ECUIO_CLEAR_STEP_VEHICLE) {
        ch.once.bytes[0] = ECUIO_CLEAR_VEHICLE_SPEED_REQUEST[0];
        ch.once.bytes[1] = ECUIO_CLEAR_VEHICLE_SPEED_REQUEST[1];
        ch.once.len = 2;
    } else if (ch.clear_service == ECUIO_CLEAR_UDS_SERVICE) {
        ch.once.bytes[0] = ECUIO_CLEAR_UDS_SERVICE;
        ch.once.bytes[1] = static_cast<uint8_t>(ch.clear_group >> 16);
        ch.once.bytes[2] = static_cast<uint8_t>(ch.clear_group >> 8);
        ch.once.bytes[3] = static_cast<uint8_t>(ch.clear_group);
        ch.once.len = ECUIO_CLEAR_UDS_LEN;
    } else {
        ch.once.bytes[0] = ECUIO_CLEAR_SERVICE;
        ch.once.len = 1;
        if (ch.session_source == ECUIO_SESSION_SOURCE_SET &&
            (ch.obd_out || ch.session_step == ECUIO_SESSION_STATE_ENTERING) &&
            ecuio_engine_declared_wanted(ch)) {
            ch.reentry = ECUIO_ENGINE_REENTRY_CLEAR;
        }
    }
    ch.once.channel = static_cast<uint8_t>(c);
    ch.clearing = true;
    ch.scan_turn = false;
}

void ecuio_engine_take_ident_at(ecuio_request_engine* e, uint32_t c,
                                uint32_t i)
{
    ecuio_engine_channel& ch = e->chans[c];
    const ecuio_identity_item_t& it = ch.ident[i];
    ch.once = ecuio_request{};
    for (uint8_t k = 0; k < it.length; ++k) {
        ch.once.bytes[k] = it.request[k];
    }
    ch.once.len = it.length;
    ch.once.channel = static_cast<uint8_t>(c);
    ch.identifying = true;
    ch.ident_index = i;
    ch.scan_turn = false;
}

bool ecuio_engine_take_ident(ecuio_request_engine* e, uint32_t c,
                             bool skip_obd)
{
    const int32_t i = ecuio_engine_ident_next(e, c, skip_obd);
    if (i >= 0) {
        ecuio_engine_take_ident_at(e, c, static_cast<uint32_t>(i));
        return true;
    }
    if (!skip_obd) {
        e->chans[c].ident_pending = 0;
    }
    return false;
}

void ecuio_engine_take_diag_at(ecuio_request_engine* e, uint32_t c,
                               uint32_t i)
{
    ecuio_engine_channel& ch = e->chans[c];
    const ecuio_diag_item& it = ch.diag_items[i];
    ch.once = ecuio_request{};
    for (uint8_t k = 0; k < it.len; ++k) {
        ch.once.bytes[k] = it.request[k];
    }
    ch.once.len = it.len;
    ch.once.channel = static_cast<uint8_t>(c);
    ch.diagnosing = true;
    ch.diag_index = i;
    ch.scan_turn = false;
}

bool ecuio_engine_take_diag(ecuio_request_engine* e, uint32_t c)
{
    const int32_t i = ecuio_engine_diag_next(e, c);
    if (i >= 0) {
        ecuio_engine_take_diag_at(e, c, static_cast<uint32_t>(i));
        return true;
    }
    e->chans[c].diag_pending = 0;
    return false;
}

void ecuio_engine_take_scan_at(ecuio_request_engine* e, uint32_t c,
                               uint32_t i)
{
    ecuio_engine_channel& ch = e->chans[c];
    const ecuio_scan_entry& s = e->scan[i];
    ch.once = ecuio_request{};
    ch.once.bytes[0] = 0x22;
    ch.once.bytes[1] = static_cast<uint8_t>(s.did >> 8);
    ch.once.bytes[2] = static_cast<uint8_t>(s.did);
    ch.once.len = 3;
    ch.once.channel = static_cast<uint8_t>(c);
    ch.scanning = true;
    ch.scan_index = i;
    ch.scan_turn = false;
}

bool ecuio_engine_take_scan(ecuio_request_engine* e, uint32_t c)
{
    const int32_t i = ecuio_engine_scan_next(e, c);
    if (i >= 0) {
        ecuio_engine_take_scan_at(e, c, static_cast<uint32_t>(i));
        return true;
    }
    e->chans[c].scan_pending = 0;
    return false;
}

int32_t ecuio_engine_due_quiet_item(ecuio_request_engine* e, uint32_t c,
                                    int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    const int32_t found = ecuio_engine_quiet_item(e, c);
    if (found < 0 || now_us < ecuio_engine_quiet_due_us(e, ch)) {
        return ECUIO_ENGINE_NONE;
    }
    const uint32_t i = static_cast<uint32_t>(found);
    ch.quiet_item = i + 1;
    if (i < ch.ident_count) {
        ecuio_engine_take_ident_at(e, c, i);
    } else if (i - ch.ident_count < ch.diag_count) {
        ecuio_engine_take_diag_at(e, c, i - ch.ident_count);
        ch.diag_step = true;
    } else {
        ecuio_engine_take_scan_at(e, c, i - ch.ident_count - ch.diag_count);
    }
    ecuio_engine_quiet_asked(e, c, now_us);
    return ECUIO_ENGINE_ONCE;
}

int32_t ecuio_engine_due_once(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    const bool once_turn = ch.requests == 0 || ch.scan_turn ||
                           (e->scan_first && ch.scan_pending > 0);
    if (ch.codes.step == ECUIO_CODES_STEP_LIST && once_turn &&
        ecuio_engine_take_codes(ch, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ecuio_engine_clear_asks(ch) && once_turn) {
        ecuio_engine_take_clear(ch, c);
        return ECUIO_ENGINE_ONCE;
    }
    if (once_turn && ecuio_engine_take_codes(ch, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    const bool waits = ecuio_engine_obd_waits(ch);
    if (ch.ident_pending > 0 && once_turn &&
        ecuio_engine_take_ident(e, c, waits)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ecuio_engine_diag_due(ch) && once_turn) {
        ecuio_engine_diag_skip_unsupported(e, c);
    }
    if (ecuio_engine_diag_due(ch) && once_turn &&
        ecuio_engine_take_diag(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (once_turn && ecuio_talk_turn(ch.talk, false, ch.scan_pending > 0)) {
        ch.scan_turn = false;
        return ecuio_engine_talk_slot(ch, c);
    }
    if (ch.scan_pending > 0 && once_turn && ecuio_engine_take_scan(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    return ECUIO_ENGINE_NONE;
}

bool ecuio_engine_closing_leaves(const ecuio_request_engine*,
                                 const ecuio_engine_channel& ch)
{
    return ecuio_engine_session_sub(ch) != 0 &&
           ch.session_step == ECUIO_SESSION_STATE_ENTERED;
}

bool ecuio_engine_closing_owes(const ecuio_request_engine* e,
                               const ecuio_engine_channel& ch)
{
    return ecuio_engine_clear_on(ch) || ch.diag_pending > 0 || ch.diagnosing ||
           ch.clearing || ecuio_engine_codes_asks(ch) || ch.codes.out ||
           ch.sessioning || ch.closing_visit ||
           ecuio_engine_closing_leaves(e, ch);
}

int64_t ecuio_engine_closing_next_us(const ecuio_request_engine* e,
                                     const ecuio_engine_channel& ch)
{
    return ch.module_state == ECUIO_MODULE_STATE_CLOSING &&
                   ch.outstanding == ECUIO_ENGINE_NONE &&
                   ecuio_engine_closing_owes(e, ch)
               ? ch.next_send_us
               : INT64_MAX;
}

bool ecuio_engine_visit_sends(const ecuio_engine_channel& ch)
{
    return ecuio_engine_clear_asks(ch) || ch.clearing ||
           ecuio_engine_codes_asks(ch) || ch.codes.out ||
           ch.ident_pending > 0 || ch.identifying || ch.diag_pending > 0 ||
           ch.diagnosing;
}

bool ecuio_engine_visit_owes(const ecuio_engine_channel& ch)
{
    return ecuio_engine_clear_on(ch) || ecuio_engine_visit_sends(ch);
}

int64_t ecuio_engine_limited_next_us(const ecuio_request_engine* e,
                                     const ecuio_engine_channel& ch)
{
    if (e->operation_hold && ch.closing_visit && !ch.part_written &&
        ecuio_engine_module_hears(ch)) {
        return ch.outstanding == ECUIO_ENGINE_NONE &&
                       (ch.talk.offered || ch.talk.out)
                   ? ch.next_send_us
                   : INT64_MAX;
    }
    if (e->operation_hold || ch.part_written) {
        return INT64_MAX;
    }
    if (ch.module_state == ECUIO_MODULE_STATE_OPEN && ch.visiting) {
        return ch.outstanding == ECUIO_ENGINE_NONE &&
                       ecuio_engine_visit_sends(ch)
                   ? ch.next_send_us
                   : INT64_MAX;
    }
    return ecuio_engine_closing_next_us(e, ch);
}

int32_t ecuio_engine_due_closing_visit(ecuio_request_engine* e,
                                       uint32_t c, int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ch.closing_visit || !ecuio_engine_module_hears(ch) ||
        ch.outstanding != ECUIO_ENGINE_NONE || now_us < ch.next_send_us) {
        return ECUIO_ENGINE_NONE;
    }
    if (ch.talk.out) {
        return ECUIO_ENGINE_ONCE;
    }
    return ecuio_talk_turn(ch.talk, false, false)
               ? ecuio_engine_talk_slot(ch, c)
               : ECUIO_ENGINE_NONE;
}

int32_t ecuio_engine_due_visit(ecuio_request_engine* e, uint32_t c,
                               int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.outstanding != ECUIO_ENGINE_NONE || now_us < ch.next_send_us) {
        return ECUIO_ENGINE_NONE;
    }
    if (ch.identifying || ch.diagnosing || ch.clearing || ch.codes.out) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.codes.step == ECUIO_CODES_STEP_LIST &&
        ecuio_engine_take_codes(ch, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ecuio_engine_clear_asks(ch)) {
        ecuio_engine_take_clear(ch, c);
        return ECUIO_ENGINE_ONCE;
    }
    if (ecuio_engine_take_codes(ch, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.ident_pending > 0 && ecuio_engine_take_ident(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.diag_pending > 0) {
        ecuio_engine_diag_skip_unsupported(e, c);
    }
    if (ch.diag_pending > 0 && ecuio_engine_take_diag(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    return ECUIO_ENGINE_NONE;
}

bool ecuio_engine_closing_leave(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ecuio_engine_closing_leaves(e, ch) ||
        !ecuio_engine_session_leave(e, c, &ch.once)) {
        return false;
    }
    ecuio_engine_declared_let_go(ch);
    ch.sessioning = true;
    return true;
}

int32_t ecuio_engine_due_closing(ecuio_request_engine* e, uint32_t c,
                                 int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.module_state != ECUIO_MODULE_STATE_CLOSING ||
        ch.outstanding != ECUIO_ENGINE_NONE || now_us < ch.next_send_us) {
        return ECUIO_ENGINE_NONE;
    }
    if (ch.identifying || ch.diagnosing || ch.scanning || ch.clearing ||
        ch.codes.out || ch.sessioning) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.codes.step == ECUIO_CODES_STEP_LIST &&
        ecuio_engine_take_codes(ch, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.session_source == ECUIO_SESSION_SOURCE_SET &&
        ecuio_engine_closing_leave(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ecuio_engine_clear_asks(ch)) {
        ecuio_engine_take_clear(ch, c);
        return ECUIO_ENGINE_ONCE;
    }
    if (ecuio_engine_take_codes(ch, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.diag_pending > 0) {
        ecuio_engine_diag_skip_unsupported(e, c);
    }
    if (ch.diag_pending > 0 && ecuio_engine_take_diag(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ecuio_engine_closing_leave(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.session_step != ECUIO_SESSION_STATE_ENTERED) {
        ecuio_engine_declared_let_go(ch);
    }
    return ECUIO_ENGINE_NONE;
}

int32_t ecuio_engine_due_check(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ch.check_due) {
        return ECUIO_ENGINE_NONE;
    }
    ch.check_due = false;
    return ecuio_engine_unpicked(e) ? ecuio_engine_check_row(e, c)
                                    : ECUIO_ENGINE_NONE;
}

int32_t ecuio_engine_due_rotation(ecuio_request_engine* e, uint32_t c,
                                  int64_t now_us, bool held)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.requests == 0) {
        return ECUIO_ENGINE_NONE;
    }
    if (held ? now_us < ecuio_engine_quiet_due_us(e, ch)
             : e->min_sweep_us > 0 && now_us < ch.next_sweep_us) {
        return ECUIO_ENGINE_NONE;
    }
    const bool slow_turn = ch.fast_run >= ECUIO_ENGINE_FAST_PER_SLOW;
    int32_t i = ecuio_engine_next_of(e, c, slow_turn);
    if (i < 0) {
        i = ecuio_engine_next_of(e, c, !slow_turn);
    }
    if (i < 0) {
        return ECUIO_ENGINE_NONE;
    }
    if (e->requests[i].slow != 0) {
        ch.fast_run = 0;
    } else if (ch.fast_run < ECUIO_ENGINE_FAST_PER_SLOW) {
        ++ch.fast_run;
    }
    if (held) {
        ecuio_engine_quiet_asked(e, c, now_us);
    }
    const int32_t asked = held ? i : ecuio_engine_gather(e, c, i);
    ecuio_engine_count_sweep(e, c, asked, now_us);
    return asked;
}

int32_t ecuio_engine_due_obd(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ecuio_engine_clear_asks(ch)) {
        ecuio_engine_take_clear(ch, c);
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.ident_pending > 0 && ecuio_engine_take_ident(e, c)) {
        return ECUIO_ENGINE_ONCE;
    }
    if (ch.diag_pending > 0) {
        ecuio_engine_diag_skip_unsupported(e, c);
    }
    return ch.diag_pending > 0 && ecuio_engine_take_diag(e, c)
               ? ECUIO_ENGINE_ONCE
               : ECUIO_ENGINE_NONE;
}

int32_t ecuio_engine_due(ecuio_request_engine* e, uint32_t c,
                         int64_t now_us)
{
    // trap: a flag left by an unsent pick would let a later ONCE skip the gap
    e->chans[c].keepalive_under_floor = false;
    if (e->chans[c].part_written) {
        return ECUIO_ENGINE_NONE;
    }
    if (e->operation_hold &&
        (!ecuio_engine_module_open(e->chans[c]) || e->chans[c].visiting)) {
        return ecuio_engine_due_closing_visit(e, c, now_us);
    }
    if (!ecuio_engine_module_open(e->chans[c])) {
        return ecuio_engine_due_closing(e, c, now_us);
    }
    if (e->chans[c].visiting) {
        return ecuio_engine_due_visit(e, c, now_us);
    }
    int32_t r = ECUIO_ENGINE_NONE;
    if (ecuio_engine_due_lead(e, c, now_us, &r)) {
        return r;
    }
    const bool held = ecuio_engine_quiet_held(e, e->chans[c]);
    if (held) {
        ecuio_engine_quiet_settle(e, c);
    }
    if (ecuio_engine_obd_holds(e->chans[c])) {
        return ecuio_engine_due_obd(e, c);
    }
    r = ecuio_engine_due_once(e, c);
    if (r != ECUIO_ENGINE_NONE) {
        return r;
    }
    e->chans[c].scan_turn = true;
    r = ecuio_engine_due_check(e, c);
    if (r >= 0) {
        return r;
    }
    r = held && e->chans[c].requests == 0
            ? ecuio_engine_due_quiet_item(e, c, now_us)
            : ecuio_engine_due_rotation(e, c, now_us, held);
    const ecuio_engine_channel& ch = e->chans[c];
    if (r == ECUIO_ENGINE_NONE && ch.requests > 0 &&
        (held || (e->min_sweep_us > 0 && now_us < ch.next_sweep_us))) {
        r = ecuio_engine_due_once(e, c);
    }
    if (r == ECUIO_ENGINE_NONE && ecuio_engine_keepalive_due(e, c, now_us)) {
        return ECUIO_ENGINE_ONCE;
    }
    return r;
}

int32_t ecuio_engine_due_session(ecuio_request_engine* e, uint32_t c,
                                 int64_t now_us)
{
    e->chans[c].keepalive_under_floor = false;
    const ecuio_engine_channel& ch = e->chans[c];
    if (ch.part_written || ch.outstanding != ECUIO_ENGINE_NONE ||
        now_us < ch.next_send_us || !ecuio_engine_module_open(ch) ||
        ch.visiting) {
        return ECUIO_ENGINE_NONE;
    }
    if (ch.identifying || ch.diagnosing || ch.scanning || ch.clearing ||
        ch.codes.out || ch.sessioning || ch.talk.out ||
        ecuio_engine_session_entry_due(e, c, now_us) ||
        ecuio_engine_keepalive_due(e, c, now_us)) {
        return ECUIO_ENGINE_ONCE;
    }
    return ECUIO_ENGINE_NONE;
}

bool ecuio_engine_once_waiting(const ecuio_engine_channel& ch)
{
    return ch.walking || ch.scan_pending > 0 || ecuio_engine_ident_due(ch) ||
           ecuio_engine_diag_due(ch) || ecuio_engine_clear_asks(ch) ||
           ecuio_engine_codes_asks(ch) || ch.identifying || ch.diagnosing ||
           ch.scanning || ch.clearing || ch.codes.out || ch.sessioning ||
           ch.session_step == ECUIO_SESSION_STATE_ENTERING || ch.talk.offered ||
           ch.talk.out;
}

uint32_t ecuio_engine_out_count(const ecuio_request_engine* e)
{
    uint32_t n = 0;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        n += e->chans[c].outstanding != ECUIO_ENGINE_NONE ? 1u : 0u;
    }
    return n;
}

uint32_t ecuio_engine_slots_most(const ecuio_request_engine* e)
{
    return e->cap < e->ceiling ? e->cap : e->ceiling;
}

bool ecuio_engine_slots_full(const ecuio_request_engine* e)
{
    return ecuio_engine_out_count(e) >= ecuio_engine_slots_most(e);
}

int64_t ecuio_engine_limited_in_us(const ecuio_request_engine* e,
                                   const ecuio_engine_channel& ch,
                                   int64_t now_us)
{
    const int64_t at = ch.outstanding != ECUIO_ENGINE_NONE
                           ? ch.deadline_us
                           : ecuio_engine_limited_next_us(e, ch);
    return at == INT64_MAX ? INT64_MAX : at > now_us ? at - now_us : 0;
}

bool ecuio_engine_asks_more(const ecuio_engine_channel& ch, bool items)
{
    return ch.requests > 0 || items || ch.scan_pending > 0 ||
           ecuio_engine_ident_due(ch) || ecuio_engine_diag_due(ch) ||
           ch.walking || ch.talk.offered || ecuio_engine_clear_asks(ch) ||
           ecuio_engine_codes_asks(ch);
}

bool ecuio_engine_hold_asks(const ecuio_engine_channel& ch)
{
    return ch.talk.offered || ch.talk.out || ch.identifying || ch.diagnosing ||
           ch.scanning || ch.clearing || ch.codes.out || ch.sessioning;
}

int64_t ecuio_engine_obd_at_us(const ecuio_engine_channel& ch)
{
    if (ecuio_engine_clear_asks(ch) || ch.ident_pending > 0 ||
        ch.diag_pending > 0 || (ch.obd_out && !ecuio_engine_obd_work(ch))) {
        return ch.next_send_us;
    }
    return ch.retry_us != 0 ? ch.retry_us : INT64_MAX;
}

int64_t ecuio_engine_open_at_us(const ecuio_request_engine* e,
                                const ecuio_engine_channel& ch,
                                bool asks_more, bool window)
{
    if (ch.outstanding != ECUIO_ENGINE_NONE) {
        return window && ch.deadline_us == INT64_MAX ? ch.key.until_us
                                                     : ch.deadline_us;
    }
    if (ecuio_engine_obd_holds(ch) && !e->operation_hold) {
        return ecuio_engine_obd_at_us(ch);
    }
    int64_t at = ecuio_engine_floor_us(ch);
    if (e->min_sweep_us > 0 && !ecuio_engine_once_waiting(ch) &&
        ch.next_sweep_us > at) {
        at = ch.next_sweep_us;
    }
    if (!ch.check_due && !ecuio_engine_once_waiting(ch) &&
        ecuio_engine_quiet_held(e, ch)) {
        const int64_t q = ecuio_engine_quiet_due_us(e, ch);
        at = q > at ? q : at;
    }
    if (!asks_more) {
        at = INT64_MAX;
    }
    const int64_t s = ecuio_engine_session_next_us(e, ch);
    at = s < at ? s : at;
    if (at != INT64_MAX && !ecuio_talk_key_waits(ch.talk)) {
        const int64_t held = ecuio_engine_key_held_until(e, ch);
        at = held > at ? held : at;
    } else if (window && at == INT64_MAX) {
        at = ch.key.until_us;
    }
    return at;
}

int64_t ecuio_engine_next_event_us(const ecuio_request_engine* e,
                                   int64_t now_us, uint32_t skip)
{
    int64_t next = INT64_MAX;
    const bool full = ecuio_engine_slots_full(e);
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        const ecuio_engine_channel& ch = e->chans[c];
        if (((skip >> c) & 1u) != 0 || ch.part_written ||
            (full && ch.outstanding == ECUIO_ENGINE_NONE)) {
            continue;
        }
        if (!ecuio_engine_module_open(ch) || ch.visiting) {
            const int64_t in = ecuio_engine_limited_in_us(e, ch, now_us);
            next = in < next ? in : next;
            continue;
        }
        const bool window = ecuio_key_window_open(ch.key, now_us);
        const bool items = ch.quiet && ecuio_engine_quiet_asks_items(e, ch);
        const bool asks_more = e->operation_hold
                                   ? ecuio_engine_hold_asks(ch)
                                   : ecuio_engine_asks_more(ch, items);
        if (ch.outstanding == ECUIO_ENGINE_NONE && !asks_more &&
            !ecuio_engine_session_live(e, ch) && !window) {
            continue;
        }
        const int64_t at = ecuio_engine_open_at_us(e, ch, asks_more, window);
        const int64_t in = (at > now_us) ? at - now_us : 0;
        if (in < next) {
            next = in;
        }
    }
    return next;
}
