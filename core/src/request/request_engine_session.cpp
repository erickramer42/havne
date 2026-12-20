#include "request_engine.h"

bool ecuio_engine_session(ecuio_request_engine* e, uint8_t sub,
                          int64_t keepalive_us)
{
    if (sub != ECUIO_SESSION_EXTENDED ||
        !ecuio_engine_session_request_allowed(ECUIO_SESSION_CONTROL, sub)) {
        return false;
    }
    e->keepalive_us = keepalive_us < ECUIO_ENGINE_KEEPALIVE_MIN_US
                          ? ECUIO_ENGINE_KEEPALIVE_MIN_US
                      : keepalive_us > ECUIO_ENGINE_KEEPALIVE_MAX_US
                          ? ECUIO_ENGINE_KEEPALIVE_MAX_US
                          : keepalive_us;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        e->chans[c].session_asked = sub;
        e->chans[c].session_source = ECUIO_SESSION_SOURCE_URI;
        ecuio_engine_session_step(e->chans[c], ECUIO_SESSION_STATE_ENTERING);
    }
    return true;
}

bool ecuio_engine_session_enter(ecuio_request_engine* e, uint32_t c)
{
    if (c >= e->chan_count || e->chans[c].functional || e->chans[c].keyed_off) {
        return false;
    }
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.session_asked == 0) {
        ch.session_asked = ECUIO_SESSION_EXTENDED;
    }
    if (ch.session_source == ECUIO_SESSION_SOURCE_SET) {
        ch.obd_out = false;
        ch.retry_us = 0;
        ch.reentry = ECUIO_ENGINE_REENTRY_NONE;
    }
    if (ch.session_source != ECUIO_SESSION_SOURCE_URI) {
        ch.session_source = ECUIO_SESSION_SOURCE_CONVERSATION;
    }
    if (ch.session_step == ECUIO_SESSION_STATE_NOT_ASKED) {
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERING);
        ++ch.generation;
    }
    return ch.session_step == ECUIO_SESSION_STATE_ENTERING ||
           ch.session_step == ECUIO_SESSION_STATE_ENTERED;
}

void ecuio_engine_session_handed(ecuio_request_engine* e, uint32_t c,
                                 int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ch.handed) {
        ch.handed_prior = ch.session_step;
    }
    ch.handed = true;
    ch.taken = false;
    ch.run_left = false;
    for (uint32_t k = 0; k < e->chan_count; ++k) {
        e->chans[k].keyed_off = false;
    }
    ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERED);
    ch.session_fresh = true;
    ch.last_sent_us = now_us;
    ++ch.session_handed;
    ++ch.generation;
}

void ecuio_engine_session_taken(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.handed) {
        return;
    }
    ch.handed_prior = ch.session_step;
    ch.handed = true;
    ch.taken = true;
    ++ch.session_handed;
    ++ch.generation;
}

void ecuio_engine_session_kept(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.taken = ch.handed;
}

void ecuio_engine_session_returned(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ch.handed) {
        return;
    }
    ch.handed = false;
    ch.taken = false;
    ecuio_engine_session_step(ch,
                              ch.run_left ? ECUIO_SESSION_STATE_NOT_ASKED
                              : ch.handed_prior == ECUIO_SESSION_STATE_ENTERED
                                  ? ECUIO_SESSION_STATE_ENTERING
                                  : ch.handed_prior);
    ++ch.session_handed;
    ++ch.generation;
}

void ecuio_engine_session_keyed_off(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        ch.run_left = true;
        ch.keyed_off = true;
        if (!ch.handed && ch.session_step != ECUIO_SESSION_STATE_NOT_ASKED) {
            ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_NOT_ASKED);
            ++ch.generation;
        }
    }
}

bool ecuio_engine_session_live(const ecuio_request_engine* e,
                               const ecuio_engine_channel& ch)
{
    if (ch.taken || e->closing_quiet ||
        (e->operation_hold && ch.session_step == ECUIO_SESSION_STATE_ENTERING &&
         !ch.run_entry)) {
        return false;
    }
    return ecuio_engine_session_sub(ch) != 0 &&
           (ch.session_step == ECUIO_SESSION_STATE_ENTERING ||
            ch.session_step == ECUIO_SESSION_STATE_ENTERED);
}

int64_t ecuio_engine_key_held_until(const ecuio_request_engine* e,
                                    const ecuio_engine_channel& ch)
{
    if (!ch.functional) {
        return ch.key.until_us;
    }
    int64_t latest = 0;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].key.until_us > latest) {
            latest = e->chans[c].key.until_us;
        }
    }
    return latest;
}

int64_t ecuio_engine_floor_us(const ecuio_engine_channel& ch)
{
    return ecuio_talk_key_waits(ch.talk) ? 0 : ch.next_send_us;
}

bool ecuio_engine_functional_session(const ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        const ecuio_engine_channel& ch = e->chans[c];
        if (ch.functional && ch.session_step != ECUIO_SESSION_STATE_NOT_ASKED) {
            return true;
        }
    }
    return false;
}

bool ecuio_engine_key_awaited(const ecuio_request_engine* e,
                              const ecuio_engine_channel& ch,
                              int64_t now_us)
{
    return now_us < ecuio_engine_key_held_until(e, ch);
}

void ecuio_engine_key_window_end(ecuio_request_engine* e, uint32_t c)
{
    e->chans[c].key.until_us = 0;
}

void ecuio_engine_key_windows_end(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        e->chans[c].key.until_us = 0;
    }
}

int64_t ecuio_engine_session_next_us(const ecuio_request_engine* e,
                                     const ecuio_engine_channel& ch)
{
    if (!ecuio_engine_session_live(e, ch) || ecuio_engine_obd_holds(ch)) {
        return INT64_MAX;
    }
    int64_t at = ch.next_send_us;
    if (ch.session_step == ECUIO_SESSION_STATE_ENTERED) {
        const int64_t keep = ch.last_sent_us + e->keepalive_us;
        if (keep > at || ecuio_engine_keepalive_passes_floor(e, ch)) {
            at = keep;
        }
    }
    const int64_t held = ecuio_engine_key_held_until(e, ch);
    return held > at ? held : at;
}

int64_t ecuio_engine_session_urgent_us(const ecuio_request_engine* e,
                                       const ecuio_engine_channel& ch)
{
    if (!ecuio_engine_session_live(e, ch) || ecuio_engine_obd_holds(ch)) {
        return INT64_MAX;
    }
    int64_t at = ch.next_send_us;
    if (ch.session_step == ECUIO_SESSION_STATE_ENTERED) {
        const int64_t s3 = ECUIO_ENGINE_S3_US - ECUIO_ENGINE_S3_MARGIN_US;
        const int64_t wait = e->keepalive_us > s3 ? e->keepalive_us : s3;
        at = ch.last_sent_us + wait > at ? ch.last_sent_us + wait : at;
    }
    const int64_t held = ecuio_engine_key_held_until(e, ch);
    return held > at ? held : at;
}

bool ecuio_engine_session_fill(ecuio_request_engine* e, uint32_t c,
                               uint8_t sid, uint8_t sub)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ecuio_engine_session_request_allowed(sid, sub)) {
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_REFUSED);
        ch.session_nrc = 0;
        ++ch.generation;
        return false;
    }
    ch.once = ecuio_request{};
    ch.once.bytes[0] = sid;
    ch.once.bytes[1] = sub;
    ch.once.len = 2;
    ch.once.channel = static_cast<uint8_t>(c);
    ch.sessioning = true;
    return true;
}

bool ecuio_engine_session_entry_due(ecuio_request_engine* e, uint32_t c,
                                    int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.handed || !ecuio_engine_session_live(e, ch) ||
        (e->operation_hold && !ch.run_entry)) {
        return false;
    }
    if (ch.session_step == ECUIO_SESSION_STATE_ENTERED &&
        now_us - ch.last_sent_us >= ECUIO_ENGINE_S3_LATE_US) {
        ecuio_engine_session_step(ch,
                                  ECUIO_SESSION_STATE_ENTERING);
        ecuio_engine_count16(ch.session_lost);
        ++ch.generation;
    }
    return ch.session_step == ECUIO_SESSION_STATE_ENTERING &&
           !ecuio_engine_obd_holds(ch) &&
           ecuio_engine_session_fill(e, c, ECUIO_SESSION_CONTROL,
                                     ch.session_asked);
}

namespace {

bool keepalive_free(const ecuio_request_engine* e,
                    const ecuio_engine_channel& ch)
{
    const bool write_unsettled = ch.talk.kind == ecuio_talk_kind::write &&
                                 ch.talk.result.end != ecuio_talk_end::none;
    return ecuio_engine_session_sub(ch) != 0 && !ch.taken &&
           !e->closing_quiet && !write_unsettled &&
           ch.session_step == ECUIO_SESSION_STATE_ENTERED;
}

}

bool ecuio_engine_keepalive_due(ecuio_request_engine* e, uint32_t c,
                                int64_t now_us)
{
    const ecuio_engine_channel& ch = e->chans[c];
    return keepalive_free(e, ch) &&
           now_us - ch.last_sent_us >= e->keepalive_us &&
           ecuio_engine_session_fill(e, c, ECUIO_TESTER_PRESENT, 0x00);
}

bool ecuio_engine_keepalive_passes_floor(const ecuio_request_engine* e,
                                         const ecuio_engine_channel& ch)
{
    return keepalive_free(e, ch) && !ecuio_engine_obd_holds(ch);
}

bool ecuio_engine_loss_abandons(ecuio_engine_channel& ch, int64_t now_us)
{
    if (ch.refused_losses == 0 ||
        now_us - ch.loss_window_us >= ECUIO_ENGINE_LOSS_WINDOW_US) {
        ch.refused_losses = 0;
        ch.loss_window_us = now_us;
    }
    return ++ch.refused_losses >= ECUIO_SESSION_LOSSES_MAX;
}

void ecuio_engine_reentry_refused(ecuio_engine_channel& ch,
                                  int64_t now_us)
{
    if (ch.reentry == ECUIO_ENGINE_REENTRY_RETRIED) {
        if (ecuio_engine_loss_abandons(ch, now_us)) {
            ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ABANDONED);
            ch.reentry = ECUIO_ENGINE_REENTRY_NONE;
            return;
        }
        ecuio_engine_count16(ch.session_lost);
    }
    ch.reentry = ECUIO_ENGINE_REENTRY_RETRIED;
    ch.retry_us = now_us + ECUIO_ENGINE_REENTRY_RETRY_US;
}

void ecuio_engine_session_settle(ecuio_request_engine* e, uint32_t c,
                                 uint8_t outcome, uint8_t nrc,
                                 int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.sessioning = false;
    if (ch.once.bytes[0] == ECUIO_SESSION_CONTROL &&
        ch.once.bytes[1] == ECUIO_SESSION_DEFAULT) {
        return;
    }
    if (ch.once.bytes[0] == ECUIO_TESTER_PRESENT) {
        if (outcome == ECUIO_DIAG_UNANSWERED) {
            ecuio_engine_session_step(ch, ch.handed
                                              ? ECUIO_SESSION_STATE_UNANSWERED
                                              : ECUIO_SESSION_STATE_ENTERING);
            ecuio_engine_count16(ch.session_lost);
            ++ch.generation;
        }
        return;
    }
    if (outcome == ECUIO_DIAG_ANSWERED) {
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERED);
        ch.session_nrc = 0;
        ch.session_fresh = true;
        ch.last_sent_us = now_us;
        ch.run_left = false;
        ecuio_engine_count16(ch.session_entries);
        ch.reentry = ECUIO_ENGINE_REENTRY_NONE;
    } else if (outcome == ECUIO_DIAG_REFUSED) {
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_REFUSED);
        ch.session_nrc = nrc;
    } else {
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_UNANSWERED);
    }
    if (outcome != ECUIO_DIAG_ANSWERED &&
        ch.reentry != ECUIO_ENGINE_REENTRY_NONE) {
        ecuio_engine_reentry_refused(ch, now_us);
    }
    ++ch.generation;
}

bool ecuio_engine_same_request(const ecuio_request& a,
                               const ecuio_request& b)
{
    if (a.len == 0 || a.len != b.len) {
        return false;
    }
    for (uint8_t k = 0; k < a.len; ++k) {
        if (a.bytes[k] != b.bytes[k]) {
            return false;
        }
    }
    return true;
}

void ecuio_engine_row_first(ecuio_request_engine* e, uint32_t c,
                            int32_t out)
{
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_request& row = e->requests[out];
    (row.slow != 0 ? ch.slow_cursor : ch.cursor) = static_cast<uint32_t>(out);
    if (row.swept != 0 && ch.sweep_asked > 0) {
        row.swept = 0;
        --ch.sweep_asked;
    }
}

bool ecuio_engine_session_reenter(ecuio_request_engine* e, uint32_t c,
                                  int32_t out, uint8_t code,
                                  int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.session_asked == 0 ||
        ch.session_step != ECUIO_SESSION_STATE_ENTERED || ch.handed ||
        ch.sessioning || ch.clearing || out == ECUIO_ENGINE_PACK ||
        (code != ECUIO_NRC_SUBFUNCTION_NOT_IN_ACTIVE_SESSION &&
         code != ECUIO_NRC_NOT_IN_ACTIVE_SESSION)) {
        return false;
    }
    const ecuio_request& r = ecuio_engine_request_of(e, c, out);
    const bool again = ecuio_engine_same_request(ch.session_refused, r);
    if (ch.session_fresh || again) {
        if (again && !ch.refused_own) {
            ch.refused_own = true;
            if (ch.refused_losses > 0) {
                --ch.refused_losses;
            }
            if (ch.session_lost > 0 && ch.session_lost < UINT16_MAX) {
                --ch.session_lost;
            }
            ++ch.generation;
        }
        return false;
    }
    if (ecuio_engine_loss_abandons(ch, now_us)) {
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ABANDONED);
        ch.session_nrc = code;
        ++ch.generation;
        return false;
    }
    ch.session_refused = r;
    ch.refused_own = false;
    ch.outstanding = ECUIO_ENGINE_NONE;
    ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERING);
    ecuio_engine_count16(ch.session_lost);
    ++ch.generation;
    if (out != ECUIO_ENGINE_ONCE) {
        ecuio_engine_row_first(e, c, out);
        return true;
    }
    if (ch.scanning) {
        ch.scanning = false;
        ch.scan_cursor = ch.scan_index;
    }
    ch.identifying = false;
    ch.diagnosing = false;
    ch.codes.out = false;
    if (ch.talk.out) {
        ecuio_talk_settle(ch.talk, ch.key, ecuio_talk_end::refused, code,
                          now_us);
    }
    return true;
}

bool ecuio_engine_session_recheck(ecuio_request_engine* e, uint32_t c,
                                  int32_t out, uint8_t code)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (code != ECUIO_NRC_REQUEST_OUT_OF_RANGE || out < 0 ||
        ch.session_source != ECUIO_SESSION_SOURCE_CONVERSATION || ch.handed ||
        ch.sessioning || ch.clearing ||
        (e->requests[out].recheck & ECUIO_RECHECK_ASKED) != 0) {
        return false;
    }
    const bool lost = ch.session_step == ECUIO_SESSION_STATE_ENTERED &&
                      e->requests[out].recheck == ECUIO_RECHECK_ANSWERED;
    const bool outside =
        ch.session_step == ECUIO_SESSION_STATE_UNANSWERED ||
        (ch.run_left && !ch.keyed_off && ch.session_asked != 0 &&
         ch.session_step == ECUIO_SESSION_STATE_NOT_ASKED);
    if (!lost && !outside) {
        return false;
    }
    e->requests[out].recheck |= ECUIO_RECHECK_ASKED;
    if (lost) {
        ecuio_engine_count16(ch.session_lost);
    }
    ch.outstanding = ECUIO_ENGINE_NONE;
    ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERING);
    ++ch.generation;
    ecuio_engine_row_first(e, c, out);
    return true;
}

bool ecuio_engine_session_leave(ecuio_request_engine* e, uint32_t c,
                                ecuio_request* out)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.part_written || ch.run_left || ch.keyed_off ||
        ecuio_engine_session_sub(ch) == 0 ||
        (ch.session_entries == 0 && !ch.handed) ||
        !ecuio_engine_module_hears(ch) ||
        !ecuio_engine_session_request_allowed(ECUIO_SESSION_CONTROL,
                                              ECUIO_SESSION_DEFAULT)) {
        return false;
    }
    *out = ecuio_request{};
    out->bytes[0] = ECUIO_SESSION_CONTROL;
    out->bytes[1] = ECUIO_SESSION_DEFAULT;
    out->len = 2;
    out->channel = static_cast<uint8_t>(c);
    ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_NOT_ASKED);
    return true;
}

int64_t ecuio_engine_leave_wait_until(const ecuio_request_engine* e,
                                      const bool* leave,
                                      int64_t start_us)
{
    int64_t until = 0;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        const ecuio_engine_channel& ch = e->chans[c];
        if (ch.outstanding == ECUIO_ENGINE_NONE ||
            !(leave[c] || ch.pending_heard)) {
            continue;
        }
        const int64_t bound =
            start_us + (ch.pending_heard ? ECUIO_ENGINE_PENDING_WAIT_US
                                         : ECUIO_ENGINE_WAIT_US);
        until = (std::max)(until, (std::min)(ch.deadline_us, bound));
    }
    return until;
}

bool ecuio_engine_pending_out(const ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].outstanding != ECUIO_ENGINE_NONE &&
            e->chans[c].pending_heard) {
            return true;
        }
    }
    return false;
}
