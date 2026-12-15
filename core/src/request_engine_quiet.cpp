#include "request_engine.h"

void ecuio_engine_quiet_expired(ecuio_request_engine* e, uint32_t c,
                                uint32_t rows, int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.quiet_run =
        ch.quiet_run > UINT32_MAX - rows ? UINT32_MAX : ch.quiet_run + rows;
    if (ch.quiet) {
        return;
    }
    const uint32_t run = ch.heard && ch.requests > ECUIO_ENGINE_QUIET_RUN
                             ? ch.requests
                             : ECUIO_ENGINE_QUIET_RUN;
    if (ch.quiet_run < run ||
        (ch.heard && now_us - ch.heard_us < ECUIO_ENGINE_QUIET_SILENCE_US)) {
        return;
    }
    ch.quiet = true;
    ch.quiet_asks = 0;
    ch.quiet_item = 0;
    ch.quiet_next_us = now_us + ECUIO_ENGINE_QUIET_STEPS_US[0];
}

bool ecuio_engine_quiet_live(const ecuio_engine_channel& ch)
{
    return !ch.quiet && ecuio_engine_module_open(ch) &&
           (ch.requests > 0 || ch.outstanding != ECUIO_ENGINE_NONE);
}

bool ecuio_engine_quiet_held(const ecuio_request_engine* e,
                             const ecuio_engine_channel& ch)
{
    if (!ch.quiet) {
        return false;
    }
    for (uint32_t k = 0; k < e->chan_count; ++k) {
        if (&e->chans[k] != &ch && ecuio_engine_quiet_live(e->chans[k])) {
            return true;
        }
    }
    return false;
}

bool ecuio_engine_quiet_unanswered(const ecuio_request_engine* e,
                                   uint32_t c, uint32_t i)
{
    const ecuio_engine_channel& ch = e->chans[c];
    if (i < ch.ident_count) {
        return ch.ident[i].outcome == ECUIO_IDENTITY_UNANSWERED;
    }
    i -= ch.ident_count;
    if (i < ch.diag_count) {
        return !ecuio_engine_clear_on(ch) &&
               ch.diag_items[i].outcome == ECUIO_DIAG_UNANSWERED;
    }
    i -= ch.diag_count;
    return e->scan[i].channel == c &&
           e->scan[i].outcome == ECUIO_SCAN_UNANSWERED;
}

uint8_t ecuio_engine_quiet_service(const ecuio_request_engine* e,
                                   uint32_t c, uint32_t i)
{
    const ecuio_engine_channel& ch = e->chans[c];
    if (i < ch.ident_count) {
        return ch.ident[i].request[0];
    }
    i -= ch.ident_count;
    return i < ch.diag_count ? ch.diag_items[i].request[0] : uint8_t{0x22};
}

int32_t ecuio_engine_quiet_item(const ecuio_request_engine* e,
                                uint32_t c)
{
    const ecuio_engine_channel& ch = e->chans[c];
    if (!ch.heard && ch.quiet_asks >= ECUIO_ENGINE_QUIET_STEP_COUNT - 1) {
        return -1;
    }
    const uint32_t n = ch.ident_count + ch.diag_count + e->scan_count;
    const bool after = ch.quiet_item > 0 && ch.quiet_item <= n;
    const uint8_t last =
        after ? ecuio_engine_quiet_service(e, c, ch.quiet_item - 1) : 0;
    int32_t any = -1;
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t i = (ch.quiet_item + k) % n;
        if (!ecuio_engine_quiet_unanswered(e, c, i)) {
            continue;
        }
        if (!after || ecuio_engine_quiet_service(e, c, i) != last) {
            return static_cast<int32_t>(i);
        }
        any = any < 0 ? static_cast<int32_t>(i) : any;
    }
    return any;
}

bool ecuio_engine_quiet_asks_items(const ecuio_request_engine* e,
                                   const ecuio_engine_channel& ch)
{
    return ch.requests == 0 && ecuio_engine_quiet_held(e, ch) &&
           ecuio_engine_quiet_item(
               e, static_cast<uint32_t>(&ch - e->chans.data())) >= 0;
}

bool ecuio_engine_quiet_steps(const ecuio_request_engine* e, uint32_t c)
{
    return e->chans[c].requests > 0 || ecuio_engine_quiet_item(e, c) >= 0;
}

int64_t ecuio_engine_quiet_due_us(const ecuio_request_engine* e,
                                  const ecuio_engine_channel& ch)
{
    for (uint32_t k = 0; k < e->chan_count; ++k) {
        const ecuio_engine_channel& o = e->chans[k];
        if (&o != &ch && o.quiet && o.quiet_next_us < ch.quiet_next_us &&
            ecuio_engine_quiet_steps(e, k)) {
            return INT64_MAX;
        }
    }
    const int64_t spaced = e->quiet_ask_us + ECUIO_ENGINE_QUIET_SPACING_US;
    return ch.quiet_next_us > spaced ? ch.quiet_next_us : spaced;
}

void ecuio_engine_quiet_asked(ecuio_request_engine* e, uint32_t c,
                              int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.quiet_asks < ECUIO_ENGINE_QUIET_STEP_COUNT) {
        ++ch.quiet_asks;
    }
    const uint32_t step = ch.quiet_asks < ECUIO_ENGINE_QUIET_STEP_COUNT
                              ? ch.quiet_asks
                              : ECUIO_ENGINE_QUIET_STEP_COUNT - 1;
    ch.quiet_next_us = now_us + ECUIO_ENGINE_QUIET_STEPS_US[step];
    e->quiet_ask_us = now_us;
}

void ecuio_engine_quiet_settle(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.ident_pending == 0 && ch.diag_pending == 0 && ch.scan_pending == 0) {
        return;
    }
    ch.quiet_settled = true;
    for (uint32_t i = 0; i < ch.ident_count; ++i) {
        if (ch.ident[i].outcome == ECUIO_IDENTITY_UNASKED) {
            ch.ident_index = i;
            ecuio_engine_ident_settle(e, c, ECUIO_IDENTITY_UNANSWERED, 0,
                                      nullptr, 0);
        }
    }
    ch.ident_pending = 0;
    ecuio_engine_diag_skip_unsupported(e, c);
    for (int32_t i = ecuio_engine_diag_next(e, c); i >= 0;
         i = ecuio_engine_diag_next(e, c)) {
        ch.diag_index = static_cast<uint32_t>(i);
        ecuio_engine_diag_settle(e, c, ECUIO_DIAG_UNANSWERED, 0, nullptr, 0);
    }
    for (uint32_t i = 0; i < e->scan_count; ++i) {
        ecuio_scan_entry& s = e->scan[i];
        if (s.channel == c && s.outcome == ECUIO_SCAN_UNASKED) {
            s.outcome = ECUIO_SCAN_UNANSWERED;
        }
    }
    if (ch.scan_pending > 0) {
        ch.scan_pending = 0;
        ++ch.generation;
    }
}

void ecuio_engine_quiet_heard(ecuio_request_engine* e, uint32_t c,
                              int64_t now_us)
{
    ecuio_engine_channel& ch = e->chans[c];
    const int64_t silent_us = now_us - ch.heard_us;
    ch.heard = true;
    ch.heard_us = now_us;
    ch.quiet_run = 0;
    if (!ch.quiet) {
        return;
    }
    ch.quiet = false;
    ecuio_engine_forget_ran_out(e, c);
    const bool lapsed = ch.session_step == ECUIO_SESSION_STATE_ENTERED &&
                        silent_us >= ECUIO_ENGINE_S3_US;
    if (ch.session_asked != 0 && !ch.handed &&
        (ch.session_step == ECUIO_SESSION_STATE_UNANSWERED || lapsed)) {
        if (lapsed) {
            ecuio_engine_count16(ch.session_lost);
        }
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERING);
        ++ch.generation;
    }
    if (ch.quiet_settled) {
        ch.quiet_settled = false;
        ecuio_engine_ask_again(e, c);
    }
}
