// File/layer: core/src/request/request_engine_focus.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// The focus (ADR-0056): the parked rows, the counts and the
// sweep with its minimum time.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest, RequestTableTest (test_obd2),
//          CoreTest (test_core); HARNESS: each transport's AFocus cases

#ifndef ECUIO_REQUEST_ENGINE_FOCUS_H
#define ECUIO_REQUEST_ENGINE_FOCUS_H

#include "request_engine_table.h"

/* Each channel's count of requests in the rotation, after a focus
 * changed which are in it. A channel whose count changed moves its
 * generation on, so its support report is published again; one whose
 * count stayed keeps its generation: its report reads the same. */
void ecuio_engine_recount(ecuio_request_engine* e);

/* Channel c's next request starts a sweep: nothing counted in one */
void ecuio_engine_clear_sweep(ecuio_request_engine* e, uint32_t c);

/* A focus was asked for: starts every channel's sweep over and sets its
 * minimum time between sweeps. A wait under way stands while the time is
 * the same, and ends with a new one, which judges only the sweeps after
 * it. */
void ecuio_engine_restart_sweeps(ecuio_request_engine* e,
                                 int64_t min_sweep_us);

/* ADR-0056: parks every request keep (one byte per table row,
 * nonzero kept) leaves out and runs the kept ones in the fast class, so
 * the rotation is as short as the picks allow. The walk, the scan,
 * identification, diagnostics, a clear and a request already out are
 * untouched: a parked request's reply still correlates by the table. A
 * dropped request stays dropped. Alone, it is the driver's answer to
 * focus_joined: the sweep under way and its wait stand, so DIDs found
 * faster than a sweep runs can't keep it from ever ending. */
void ecuio_engine_focus_keep(ecuio_request_engine* e,
                             const uint8_t* keep);

/* A focus asked for: ecuio_engine_focus_keep, with a sweep of the picks
 * starting at most once every min_sweep_us (section 4; 0: none) */
void ecuio_engine_focus(ecuio_request_engine* e, const uint8_t* keep,
                        int64_t min_sweep_us = 0);

/* The focus's end: every parked request back in the rotation, each in
 * the class it was given. Nothing moves when no focus is on. A table
 * that asks only its picks (ecuio_engine_pick_only) parks every request
 * instead, and stays so until the next focus. */
void ecuio_engine_unfocus(ecuio_request_engine* e);

/* Rotation request r has just been chosen on channel c at now_us: counts
 * its rows toward the sweep. The rows are consecutive in the rotation's
 * one class (a focus runs its picks fast), so as many as the rotation
 * holds have asked every pick; a pack that runs past that asks some
 * twice, and its surplus counts for nothing, since the wait can only
 * fall between two requests. A row asked and then dropped
 * (ecuio_engine_drop) left ch.requests but stays in sweep_asked, so it
 * counts in sweep_dropped too. */
void ecuio_engine_count_sweep(ecuio_request_engine* e, uint32_t c,
                              int32_t r, int64_t now_us);

#endif
