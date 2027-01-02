#include "request_engine.h"

void ecuio_engine_count16(uint16_t& n)
{
    if (n < UINT16_MAX) {
        ++n;
    }
}

void ecuio_engine_count(uint32_t& n)
{
    if (n != UINT32_MAX) {
        ++n;
    }
}

int64_t ecuio_engine_pending_until(ecuio_engine_channel& ch,
                                   int64_t now_us, int64_t wait_us)
{
    const int64_t most = ch.sent_us + ECUIO_ENGINE_PENDING_MOST_US;
    ch.pending_capped = now_us + wait_us >= most;
    return ch.pending_capped ? most : now_us + wait_us;
}

bool ecuio_engine_module_open(const ecuio_engine_channel& ch)
{
    return ch.module_state == ECUIO_MODULE_STATE_OPEN;
}

bool ecuio_engine_module_hears(const ecuio_engine_channel& ch)
{
    return ch.module_state <= ECUIO_MODULE_STATE_CLOSING;
}

uint8_t ecuio_engine_session_sub(const ecuio_engine_channel& ch)
{
    return ch.handed ? ECUIO_SESSION_EXTENDED : ch.session_asked;
}

void ecuio_engine_session_step(ecuio_engine_channel& ch, uint8_t step)
{
    ch.session_step = ch.keyed_off && step == ECUIO_SESSION_STATE_ENTERING
                          ? ECUIO_SESSION_STATE_NOT_ASKED
                          : step;
    if (step != ECUIO_SESSION_STATE_ENTERED) {
        ch.key.until_us = 0;
    }
}

bool ecuio_engine_clear_on(const ecuio_engine_channel& ch)
{
    return ch.clear_step != ECUIO_CLEAR_STEP_NONE ||
           ch.judge_step != ECUIO_CLEAR_STEP_NONE;
}

bool ecuio_engine_clear_asks(const ecuio_engine_channel& ch)
{
    return ch.judge_step != ECUIO_CLEAR_STEP_NONE ||
           ch.clear_step == ECUIO_CLEAR_STEP_CLEAR;
}

bool ecuio_engine_obd_service(uint8_t sid)
{
    return sid >= 0x01 && sid <= 0x0A;
}

bool ecuio_engine_ident_unasked(const ecuio_engine_channel& ch, bool obd)
{
    for (uint32_t i = 0; i < ch.ident_count; ++i) {
        if (ch.ident[i].outcome == ECUIO_IDENTITY_UNASKED &&
            ecuio_engine_obd_service(ch.ident[i].request[0]) == obd) {
            return true;
        }
    }
    return false;
}

bool ecuio_engine_clear_obd(const ecuio_engine_channel& ch)
{
    return ch.judge_step != ECUIO_CLEAR_STEP_NONE ||
           (ch.clear_service != ECUIO_CLEAR_UDS_SERVICE &&
            (ch.clear_step != ECUIO_CLEAR_STEP_NONE || ch.clearing));
}

bool ecuio_engine_clear_four_out(const ecuio_request_engine* e, uint32_t c,
                                 int32_t r)
{
    if (r != ECUIO_ENGINE_ONCE || c >= e->chan_count) {
        return false;
    }
    const ecuio_engine_channel& ch = e->chans[c];
    return ch.clearing && !ch.talk.out &&
           ch.judge_step == ECUIO_CLEAR_STEP_NONE &&
           ch.clear_step == ECUIO_CLEAR_STEP_CLEAR &&
           ch.clear_service == ECUIO_CLEAR_SERVICE && ch.once.len == 1 &&
           ch.once.bytes[0] == ECUIO_CLEAR_SERVICE;
}

bool ecuio_engine_bus_clear_holds(const ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count && c < 32; ++c) {
        const ecuio_engine_channel& ch = e->chans[c];
        const bool reading =
            (ch.diagnosing && (!ch.diag_step || ch.diag_again)) ||
            ch.diag_pending > 0;
        if (((e->heard >> c) & 1u) != 0 &&
            (ch.clear_step == ECUIO_CLEAR_STEP_NONE ||
             ch.clear_service != ECUIO_CLEAR_SERVICE ||
             (ch.diag.flags & ECUIO_DIAG_COMPLETE) == 0 || reading)) {
            return false;
        }
    }
    return true;
}

bool ecuio_engine_bus_four_unsent(const ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].outstanding == ECUIO_ENGINE_ONCE &&
            ecuio_engine_clear_four_out(e, c, ECUIO_ENGINE_ONCE)) {
            return false;
        }
    }
    return true;
}

bool ecuio_engine_obd_work(const ecuio_engine_channel& ch)
{
    return ecuio_engine_clear_obd(ch) || ch.diag_pending > 0 || ch.diagnosing ||
           (ch.identifying &&
            ecuio_engine_obd_service(ch.ident[ch.ident_index].request[0])) ||
           ecuio_engine_ident_unasked(ch, true);
}

bool ecuio_engine_obd_in_session(const ecuio_engine_channel& ch)
{
    return ch.session_source == ECUIO_SESSION_SOURCE_SET && !ch.handed &&
           ch.session_step == ECUIO_SESSION_STATE_ENTERED;
}

bool ecuio_engine_obd_forced(const ecuio_engine_channel& ch)
{
    return ch.obd_leave || ecuio_engine_clear_obd(ch);
}

bool ecuio_engine_obd_waits(const ecuio_engine_channel& ch)
{
    return ecuio_engine_obd_in_session(ch) && !ecuio_engine_obd_forced(ch);
}

bool ecuio_engine_obd_ahead(const ecuio_engine_channel& ch)
{
    return !ch.handed &&
           ch.session_source == ECUIO_SESSION_SOURCE_CONVERSATION &&
           ch.session_step == ECUIO_SESSION_STATE_ENTERING &&
           ecuio_engine_obd_work(ch);
}

bool ecuio_engine_obd_holds(const ecuio_engine_channel& ch)
{
    if (ch.handed) {
        return false;
    }
    if (ch.session_source == ECUIO_SESSION_SOURCE_CONVERSATION) {
        // trap: the run's hold sends no OBD item, so one listed held its entry
        return !ch.run_entry && ecuio_engine_obd_ahead(ch);
    }
    const bool entering = ch.session_step == ECUIO_SESSION_STATE_ENTERING;
    return ch.session_source == ECUIO_SESSION_SOURCE_SET &&
           (ch.obd_out || ch.retry_us != 0 ||
            (entering && ecuio_engine_obd_forced(ch) &&
             ecuio_engine_obd_work(ch)));
}

bool ecuio_engine_ident_due(const ecuio_engine_channel& ch)
{
    return ch.ident_pending > 0 && (!ecuio_engine_obd_waits(ch) ||
                                    ecuio_engine_ident_unasked(ch, false));
}

bool ecuio_engine_diag_due(const ecuio_engine_channel& ch)
{
    return ch.diag_pending > 0 && !ecuio_engine_obd_waits(ch);
}

uint8_t ecuio_engine_session_idle(const ecuio_engine_channel& ch)
{
    if (!ch.session_declared) {
        return ch.session_idle;
    }
    if (ch.session_source == ECUIO_SESSION_SOURCE_NONE) {
        return uint8_t{ECUIO_SESSION_IDLE_NOT_READ};
    }
    if (ch.retry_us != 0) {
        return uint8_t{ECUIO_SESSION_IDLE_RETRY};
    }
    return ecuio_engine_obd_holds(ch) ? uint8_t{ECUIO_SESSION_IDLE_OBD_ITEM}
                                      : uint8_t{ECUIO_SESSION_IDLE_NONE};
}

bool ecuio_engine_codes_asks(const ecuio_engine_channel& ch)
{
    return (ch.codes.step != ECUIO_CODES_STEP_NONE && !ch.codes.out) ||
           ch.codes.again;
}

bool ecuio_engine_in_rotation(const ecuio_request& r)
{
    return r.dropped == 0 && r.parked == 0;
}
