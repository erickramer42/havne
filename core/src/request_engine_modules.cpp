#include "request_engine.h"

void ecuio_engine_slots(ecuio_request_engine* e, uint32_t cap,
                        uint32_t ceiling)
{
    e->cap = cap > 0 ? cap : 1u;
    e->ceiling = ceiling > 0 ? ceiling : 1u;
}

bool ecuio_engine_closing_done(const ecuio_request_engine* e,
                               uint32_t c, int64_t now_us)
{
    const ecuio_engine_channel& ch = e->chans[c];
    return ch.outstanding == ECUIO_ENGINE_NONE &&
           !ecuio_engine_closing_owes(e, ch) &&
           !ecuio_key_window_open(ch.key, now_us);
}

uint32_t ecuio_engine_modules_settle(ecuio_request_engine* e,
                                     int64_t now_us)
{
    uint32_t closed = 0;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        if (ch.module_state != ECUIO_MODULE_STATE_CLOSING ||
            !ecuio_engine_closing_done(e, c, now_us)) {
            continue;
        }
        ch.module_state = ECUIO_MODULE_STATE_CLOSED;
        if (ch.visiting) {
            ch.visiting = false;
            e->visit_now = UINT32_MAX;
        }
        e->answering &= ~(1u << c);
        ch.quiet_run = 0;
        ch.quiet = false;
        ch.quiet_settled = false;
        ch.heard = false;
        ch.check_due = false;
        if (ecuio_engine_session_sub(ch) != 0) {
            ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_NOT_ASKED);
        }
        ecuio_engine_declared_let_go(ch);
        ++ch.generation;
        closed |= 1u << c;
    }
    return closed;
}

void ecuio_engine_module_reopen(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    for (uint32_t i = 0; i < e->scan_count; ++i) {
        ecuio_scan_entry& s = e->scan[i];
        if (s.channel == c && s.outcome == ECUIO_SCAN_UNANSWERED) {
            s.outcome = ECUIO_SCAN_UNASKED;
            s.retried = 0;
            ++ch.scan_pending;
        }
    }
    for (uint32_t i = 0; i < ch.ident_count; ++i) {
        if (ch.ident[i].outcome == ECUIO_IDENTITY_UNANSWERED) {
            ch.ident[i].outcome = ECUIO_IDENTITY_UNASKED;
            ++ch.ident_pending;
            ch.obd_leave = true;
        }
    }
    if (ch.session_asked != 0 && (ch.reasons & ECUIO_ENGINE_REASON_READ) != 0 &&
        ch.session_step == ECUIO_SESSION_STATE_NOT_ASKED) {
        ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERING);
    }
}

void ecuio_engine_visit_hold(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (!ch.visiting) {
        return;
    }
    ch.visiting = false;
    ch.closing_visited = false;
    e->visit_now = UINT32_MAX;
    ch.reasons = static_cast<uint8_t>(ch.reasons & ~ECUIO_ENGINE_REASON_VISIT);
    ch.waiting = 0;
    ++ch.generation;
}

uint32_t ecuio_engine_modules_held(const ecuio_request_engine* e)
{
    uint32_t n = 0;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        n += ecuio_engine_module_hears(e->chans[c]) && !e->chans[c].visiting
                 ? 1u
                 : 0u;
    }
    return n;
}

void ecuio_engine_modules_fill(ecuio_request_engine* e)
{
    for (;;) {
        if (e->module_budget != 0 &&
            ecuio_engine_modules_held(e) >= e->module_budget) {
            return;
        }
        uint32_t next = UINT32_MAX;
        for (uint32_t c = 0; c < e->chan_count; ++c) {
            const ecuio_engine_channel& ch = e->chans[c];
            if (ch.module_state == ECUIO_MODULE_STATE_NO_ROOM &&
                (next == UINT32_MAX || ch.waiting < e->chans[next].waiting)) {
                next = c;
            }
        }
        if (next == UINT32_MAX) {
            return;
        }
        ecuio_engine_channel& ch = e->chans[next];
        ch.module_state = ECUIO_MODULE_STATE_OPEN;
        ch.waiting = 0;
        ++ch.generation;
        ecuio_engine_module_reopen(e, next);
    }
}

void ecuio_engine_module_wait(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.reasons != 0 && ch.module_state == ECUIO_MODULE_STATE_CLOSED) {
        ch.module_state = ECUIO_MODULE_STATE_NO_ROOM;
        ch.waiting = ++e->waiting_last;
        ++ch.generation;
    }
}

uint32_t ecuio_engine_module_view(const ecuio_engine_channel& ch,
                                  bool reasons)
{
    const uint32_t flag =
        ch.module_state == ECUIO_MODULE_STATE_CLOSED    ? 1u
        : ch.module_state == ECUIO_MODULE_STATE_NO_ROOM ? 2u
                                                        : 0u;
    return flag | (reasons ? uint32_t{ch.reasons} << 8 : 0u);
}

void ecuio_engine_modules_apply(ecuio_request_engine* e,
                                const uint8_t* reasons,
                                const uint8_t* order, uint32_t count)
{
    const uint32_t n = e->chan_count;
    const bool first_take = !e->modules_taken;
    uint32_t view[ECUIO_MAX_CHANNELS] = {};
    uint32_t generation[ECUIO_MAX_CHANNELS] = {};
    for (uint32_t c = 0; c < n; ++c) {
        view[c] = ecuio_engine_module_view(e->chans[c], !first_take);
        generation[c] = e->chans[c].generation;
    }
    for (uint32_t c = 0; c < n; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        if (first_take) {
            ch.module_state = ECUIO_MODULE_STATE_CLOSED;
        }
        ch.reasons = static_cast<uint8_t>(
            reasons[c] | (ch.reasons & ECUIO_ENGINE_REASON_VISIT));
        if (reasons[c] != 0) {
            ecuio_engine_visit_hold(e, c);
        }
        if (ch.reasons == 0 && ch.module_state == ECUIO_MODULE_STATE_NO_ROOM) {
            ch.module_state = ECUIO_MODULE_STATE_CLOSED;
            ch.waiting = 0;
            ++ch.generation;
        } else if (ch.reasons == 0 &&
                   ch.module_state == ECUIO_MODULE_STATE_OPEN) {
            ch.module_state = ECUIO_MODULE_STATE_CLOSING;
        } else if (ch.reasons != 0 &&
                   ch.module_state == ECUIO_MODULE_STATE_CLOSING) {
            ch.module_state = ECUIO_MODULE_STATE_OPEN;
            ecuio_engine_module_reopen(e, c);
        }
    }
    e->modules_taken = true;
    for (const uint8_t first :
         {ECUIO_ENGINE_REASON_RANGE, ECUIO_ENGINE_REASON_CONVERSATION}) {
        for (uint32_t c = 0; c < n; ++c) {
            if ((reasons[c] & first) != 0) {
                ecuio_engine_module_wait(e, c);
            }
        }
    }
    for (uint32_t k = 0; k < count; ++k) {
        if (order[k] < n) {
            ecuio_engine_module_wait(e, order[k]);
        }
    }
    for (uint32_t c = 0; c < n; ++c) {
        ecuio_engine_module_wait(e, c);
    }
    ecuio_engine_modules_fill(e);
    ecuio_engine_sessions_follow(e);
    for (uint32_t c = 0; c < n; ++c) {
        const bool moved =
            ecuio_engine_module_view(e->chans[c], !first_take) != view[c];
        e->chans[c].generation = generation[c] + (moved ? 1u : 0u);
    }
}
