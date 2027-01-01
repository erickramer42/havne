// File/layer: core/src/request/request_diag_visit.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// A visit (ADR-0065): a read of a closed module's codes opens it,
// one module at a time in the filter kept back from live data, asks its
// pass (identification still unsettled, then the diagnostics read; never
// the walk, a row, a scanned DID or a session), and closes it after. A
// visit that finds no filter free ends the read at once: COMPLETE, every
// item unasked, ECUIO_DIAG_NOT_OPENED. A clear of a module that isn't open
// visits it too, for its 04 and the read after; with no filter free the
// target ends ECUIO_CLEAR_NOT_OPENED. The visiting module's own due is
// ecuio_engine_due_visit (_send.h); the worker queues and steps visits
// from request_setup.h and request_modules.h. A filter the adapter
// refuses (J2534) lowers the filters to those held here too.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: DiagVisitTest (test_obd2); HARNESS: J2534ModulesTest
//          (test_j2534_health)

#ifndef ECUIO_REQUEST_DIAG_VISIT_H
#define ECUIO_REQUEST_DIAG_VISIT_H

#include "request_engine_modules.h"

#include <cstdint>

/* A read is wanted of module c's codes: an open module reads in place,
 * a closed one (or one waiting for a filter) joins the visits' queue,
 * once, in the order asked */
inline void ecuio_engine_visit_want(ecuio_request_engine* e, uint32_t c)
{
    if (c >= e->chan_count || c >= ECUIO_MAX_CHANNELS ||
        ecuio_engine_module_hears(e->chans[c]) ||
        ((e->visit_want >> c) & 1u) != 0) {
        return;
    }
    e->visit_want |= 1u << c;
    e->visit_order[e->visit_count++] = static_cast<uint8_t>(c);
}

/* Every module not open that owes a diagnostics read is visited: the
 * session-wide read's (ecuio_take_diag_request) */
inline void ecuio_engine_visit_closed(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (e->chans[c].diag_pending > 0 ||
            ecuio_engine_codes_asks(e->chans[c])) {
            ecuio_engine_visit_want(e, c);
        }
    }
}

/* Module c's read can't open: its report is COMPLETE now, its items left
 * unasked, ECUIO_DIAG_NOT_OPENED set, the generation moved */
inline void ecuio_engine_visit_not_opened(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.diag_pending = 0;
    ch.diag.flags |= ECUIO_DIAG_COMPLETE | ECUIO_DIAG_NOT_OPENED;
    ++ch.diag.generation;
}

/* Module c's clear can't open it: the target ends NOT_OPENED, nothing
 * sent, so the request can end */
inline void ecuio_engine_clear_not_opened(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    const bool whole = e->clear_reaches_bus && ecuio_engine_bus_four_unsent(e);
    ch.judge_step = ECUIO_CLEAR_STEP_NONE;
    ecuio_engine_clear_ends(ch, ECUIO_CLEAR_NOT_OPENED, 0);
    if (whole) {
        ecuio_engine_bus_clear_unsent(e);
    }
}

/* A visit to module c found no filter: its read ends NOT_OPENED, its
 * clear NOT_OPENED, whichever it was wanted for */
inline void ecuio_engine_visit_refused(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    if (ch.closing_visit) {
        ch.closing_visit = false;
        ch.closing_unopened = true;
    }
    if (ecuio_engine_clear_on(ch)) {
        ecuio_engine_clear_not_opened(e, c);
    }
    if (ch.diag_pending > 0) {
        ecuio_engine_visit_not_opened(e, c);
    }
    ecuio_engine_codes_not_opened(ch);
}

/* Each clear target that isn't open is visited for its clear: the visit
 * sends the request's (ADR-0038) judgment on it, its 04 and the read
 * after in the filter kept back, and ends once all of it has settled */
inline void ecuio_engine_clear_visits(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (ecuio_engine_clear_on(e->chans[c])) {
            ecuio_engine_visit_want(e, c);
        }
    }
}

/* The first queued visit, taken off the queue (under a hold a closing's
 * alone: another would hold the filter through it); UINT32_MAX for none */
inline uint32_t ecuio_engine_visit_next(ecuio_request_engine* e)
{
    uint32_t at = 0;
    while (e->operation_hold && at < e->visit_count &&
           !e->chans[e->visit_order[at]].closing_visit) {
        ++at;
    }
    if (at >= e->visit_count) {
        return UINT32_MAX;
    }
    const uint32_t c = e->visit_order[at];
    for (uint32_t k = at + 1; k < e->visit_count; ++k) {
        e->visit_order[k - 1] = e->visit_order[k];
    }
    --e->visit_count;
    e->visit_want &= ~(1u << c);
    return c;
}

/* The visiting module's pass is done: the VISIT reason drops, and it
 * closes (holding the filter kept back until it has), or, wanted for
 * another reason, waits for a live filter (in its old place when it was
 * waiting before) and opens if one is free */
inline void ecuio_engine_visit_end(ecuio_request_engine* e, uint32_t c)
{
    ecuio_engine_channel& ch = e->chans[c];
    ch.reasons = static_cast<uint8_t>(ch.reasons & ~ECUIO_ENGINE_REASON_VISIT);
    ++ch.generation;
    if (ch.reasons == 0) {
        ch.module_state = ECUIO_MODULE_STATE_CLOSING;
        return;
    }
    ch.module_state = ECUIO_MODULE_STATE_NO_ROOM;
    if (!ch.visit_from_no_room) {
        ch.waiting = ++e->waiting_last;
    }
    ch.visiting = false;
    e->visit_now = UINT32_MAX;
    ecuio_engine_modules_fill(e);
}

/* The worker's step, every pass: the visit under way ends once its pass
 * is done; with none under way the next queued one opens in the filter
 * kept back, or, with none free, ends its read NOT_OPENED and the next is
 * tried. A module opened meanwhile reads in place and leaves the queue. */
inline void ecuio_engine_visits_step(ecuio_request_engine* e)
{
    ecuio_engine_clear_visits(e);
    if (e->visit_now != UINT32_MAX) {
        const uint32_t c = e->visit_now;
        ecuio_engine_channel& ch = e->chans[c];
        const bool owes =
            ch.closing_visited ? ch.closing_visit : ecuio_engine_visit_owes(ch);
        if (ch.module_state == ECUIO_MODULE_STATE_OPEN &&
            ch.outstanding == ECUIO_ENGINE_NONE && !owes) {
            ch.closing_visited = false;
            ecuio_engine_visit_end(e, c);
        }
        return;
    }
    for (;;) {
        const uint32_t c = ecuio_engine_visit_next(e);
        if (c == UINT32_MAX) {
            return;
        }
        ecuio_engine_channel& ch = e->chans[c];
        if (ecuio_engine_module_hears(ch) ||
            (ch.diag_pending == 0 && !ecuio_engine_clear_on(ch) &&
             !ecuio_engine_codes_asks(ch) && !ch.closing_visit)) {
            continue; /* open meanwhile, or owing nothing now */
        }
        if (e->filters_most != 0 &&
            ecuio_engine_modules_held(e) >= e->filters_most) {
            ecuio_engine_visit_refused(e, c);
            continue;
        }
        ch.visit_from_no_room = ch.module_state == ECUIO_MODULE_STATE_NO_ROOM;
        ch.module_state = ECUIO_MODULE_STATE_OPEN;
        ch.reasons =
            static_cast<uint8_t>(ch.reasons | ECUIO_ENGINE_REASON_VISIT);
        ch.visiting = true;
        ch.closing_visited = ch.closing_visit;
        e->visit_now = c;
        ++ch.generation;
        return;
    }
}

/* Module c's filter was refused (J2534) with a filter held on each module
 * whose bit holding has: the filters fall to those held, and the live
 * budget to those live data holds, a visit's left out, so nothing open
 * closes, live data never reaches for the filter a visit holds, and that
 * filter is the next visit's. A refused visit ends its read NOT_OPENED;
 * the module, wanted for another reason or not a visit, waits for a
 * filter with no room. */
inline void ecuio_engine_filter_refused(ecuio_request_engine* e, uint32_t c,
                                        uint32_t holding)
{
    ecuio_engine_channel& ch = e->chans[c];
    uint32_t held = 0;
    uint32_t live = 0;
    for (uint32_t k = 0; k < e->chan_count; ++k) {
        if (((holding >> k) & 1u) != 0) {
            ++held;
            live += e->chans[k].visiting ? 0u : 1u;
        }
    }
    e->filters_most = held;
    live = live > 0 ? live : 1u; /* 0 would be no limit */
    e->module_budget = live < e->module_budget ? live : e->module_budget;
    ++ch.generation;
    bool waited = false;
    if (ch.visiting) {
        waited = ch.visit_from_no_room;
        ch.visiting = false;
        ch.closing_visited = false;
        e->visit_now = UINT32_MAX;
        ch.reasons =
            static_cast<uint8_t>(ch.reasons & ~ECUIO_ENGINE_REASON_VISIT);
        ecuio_engine_visit_refused(e, c);
        if (ch.reasons == 0) {
            ch.module_state = ECUIO_MODULE_STATE_CLOSED;
            return;
        }
    }
    ch.module_state = ECUIO_MODULE_STATE_NO_ROOM;
    if (!waited) {
        ch.waiting = ++e->waiting_last;
    }
}

#endif
