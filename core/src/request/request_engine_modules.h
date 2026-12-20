// File/layer: core/src/request/request_engine_modules.h | internal, not
//             ABI-exported; a part of the request engine, included by
//             request_engine.h, whose description covers it
// Which modules are open and how many requests they have out (ADR-0065):
// the reasons a module is open, its close once what it began
// settles and its reopen; the cap and the transport's ceiling (sections
// 5 and 11). The gate every send passes, ecuio_engine_module_open, is in
// request_engine_state.h, the closing module's due in _send.h, and the
// free slot's picker, ecuio_engine_next_slot, beside the turns in
// request_turns.h.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestModulesTest, RequestSlotsTest (test_obd2);
//          HARNESS: J2534HealthTest (test_j2534_health)

#ifndef ECUIO_REQUEST_ENGINE_MODULES_H
#define ECUIO_REQUEST_ENGINE_MODULES_H

#include "request_engine_declared.h"
#include "request_engine_reply.h"

#include <cstdint>

/* The cap on requests out at once and the transport's ceiling, each at
 * least 1: attach calls it after ecuio_engine_init */
void ecuio_engine_slots(ecuio_request_engine* e, uint32_t cap,
                        uint32_t ceiling);

/* Whether closing module c is done: nothing out, nothing it began still
 * owed, and no key's window standing */
bool ecuio_engine_closing_done(const ecuio_request_engine* e,
                               uint32_t c, int64_t now_us);

/* Each closing module that is done becomes closed: its answering bit,
 * its quiet run and heard end, a session it was entering is let go, and
 * what it learned stays. The modules closed now, a bit each (the worker
 * drops their filters). */
uint32_t ecuio_engine_modules_settle(ecuio_request_engine* e,
                                     int64_t now_us);

/* Module c opened again: its unanswered identification items and scan
 * entries are asked again, never its diagnostics (a complete report
 * keeps its generation, which a saved clear names), and the session is
 * entered again only for a read (L10 makes the entry follow READ) */
void ecuio_engine_module_reopen(ecuio_request_engine* e, uint32_t c);

/* Visiting module c is wanted for another reason: it holds its filter
 * live from now (counted in ecuio_engine_modules_held, whatever the
 * budget's room), and what its visit began goes on as an open module's,
 * so a clear's 04 or read out is never cut by the visit's end */
void ecuio_engine_visit_hold(ecuio_request_engine* e, uint32_t c);

/* The modules live data holds a filter for: open or closing, a visit's
 * left out (it holds the one kept back) */
uint32_t ecuio_engine_modules_held(const ecuio_request_engine* e);

/* Opens the modules waiting for a filter while the budget has room, the
 * one waiting longest first */
void ecuio_engine_modules_fill(ecuio_request_engine* e);

/* Module c, wanted and holding no filter, waits for one */
void ecuio_engine_module_wait(ecuio_request_engine* e, uint32_t c);

/* What module ch's support report says of it: its CLOSED or NO_ROOM flag,
 * and with reasons its open_reasons */
uint32_t ecuio_engine_module_view(const ecuio_engine_channel& ch,
                                  bool reasons);

/* The worker's reasons for every module (reasons[c], ECUIO_ENGINE_REASON_*)
 * and the order the picks first read the modules in (order, count of
 * them). A module no reason wants starts its close (one waiting for a
 * filter closes at once); a closing one wanted again is open at once, a
 * visiting one holds its filter live from then; a module holding a
 * filter keeps it, never closed for a newcomer. The rest
 * wait for a filter in the order RANGE, CONVERSATION, the picks' order,
 * then channel order, and the budget opens them in that order. The first
 * call holds no filter yet: nothing has been sent. A module's generation
 * moves once when what its report says changed (the first call's
 * reasons replace a placeholder, so only its flag counts then). */
void ecuio_engine_modules_apply(ecuio_request_engine* e,
                                const uint8_t* reasons,
                                const uint8_t* order, uint32_t count);

#endif
