// File/layer: core/src/request/request_engine_diag.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// Diagnostics (ADR-0037) and clears (ADR-0038).
// C++17, Qt-free, no platform headers.
// Testing: UNIT: DiagnosticsTest, ClearTest (test_obd2); HARNESS: each
//          transport's diagnostics and clear cases

#ifndef ECUIO_REQUEST_ENGINE_DIAG_H
#define ECUIO_REQUEST_ENGINE_DIAG_H

#include "operation/operation_checks.h"
#include "request_engine_rotation.h"
#include "request_engine_services.h"

/* Lists one more diagnostics item on channel ch, unasked; false when
 * the list is full. */
bool ecuio_engine_diag_push(ecuio_engine_channel& ch, uint8_t b0,
                            uint8_t b1, uint8_t b2, uint8_t len);

/* The diag_set's first def that reads Service 01 PID pid, or nullptr */
const ecuio_signal_def_t*
ecuio_engine_diag_def(const ecuio_request_engine* e, uint8_t pid,
                      uint32_t from = 0);

/* The freeze frame's values, once one is stored: 02 <pid> 00 for each
 * PID its bitmap lists that the diag_set decodes, up to the values the
 * report holds */
void ecuio_engine_diag_push_values(const ecuio_request_engine* e,
                                   ecuio_engine_channel& ch);

/* A freeze-frame value's reply, 42 <pid> 00 <data>, read as the Service
 * 01 reply 41 <pid> <data> it mirrors, through each diag_set def of the
 * PID (ADR-0037) */
void ecuio_engine_diag_take_value(const ecuio_request_engine* e,
                                  ecuio_channel_diagnostics_t& d,
                                  const uint8_t* data, uint16_t len);

/* Service 01's items settled into report d: readiness (01 01) or the
 * drive cycle's (01 41) */
void ecuio_engine_diag_take_status(ecuio_channel_diagnostics_t& d,
                                   const ecuio_diag_item& it,
                                   uint8_t outcome, uint8_t nrc,
                                   const uint8_t* data, uint16_t len);

/* A code list's item (03, 07, 0A) settled into report d */
void ecuio_engine_diag_take_list(ecuio_channel_diagnostics_t& d,
                                 const ecuio_diag_item& it,
                                 uint8_t outcome, uint8_t nrc,
                                 const uint8_t* data, uint16_t len);

/* A freeze frame's item (02) settled into channel c's report: its PIDs,
 * its code or a value; the answers list what comes next */
void ecuio_engine_diag_take_freeze(ecuio_request_engine* e, uint32_t c,
                                   const ecuio_diag_item& it,
                                   uint8_t outcome, uint8_t nrc,
                                   const uint8_t* data, uint16_t len);

/* Lists the first items on a channel holding none, and marks its
 * report asked */
void ecuio_engine_diag_list(ecuio_engine_channel& ch);

/* Starts channel ch's read over: its report empty but for the last
 * clear's outcome, its generation moved on */
void ecuio_engine_diag_restart(ecuio_engine_channel& ch);

/* Whether any target waits on the clear request's judgment */
bool ecuio_engine_judge_waits(const ecuio_request_engine* e);

/* The judgment with no target left waiting asks nothing more; a request
 * of it already out settles into nothing (ecuio_engine_judge_rpm) */
void ecuio_engine_judge_drop(ecuio_request_engine* e);

/* A quiet step's item on channel ch settled, the report changed or
 * not (same): a clear accepted meanwhile, nothing of it sent yet, ends
 * ECUIO_CLEAR_REPORT_CHANGED when the report changed (the user agreed to
 * the one shown); a Read again pressed meanwhile starts the read over */
void ecuio_engine_diag_step_settled(ecuio_request_engine* e,
                                    ecuio_engine_channel& ch, bool same);

/* Settles the item channel c has out: answered, with the reply (the
 * whole frame), refused with its code, or unanswered; the report takes
 * what it says, and the freeze frame's answers list what comes next */
void ecuio_engine_diag_settle(ecuio_request_engine* e, uint32_t c,
                              uint8_t outcome, uint8_t nrc,
                              const uint8_t* data, uint16_t len);

/* Diagnostics (ADR-0037): gives every channel the list to ask, through
 * the one-shot slot after identification and ahead of the scan; set
 * decodes the freeze frame (the obd2 set). Idempotent: a channel
 * already holding the list keeps its answers. */
void ecuio_engine_diagnose(ecuio_request_engine* e,
                           const ecuio_signal_set_t* set);

/* Asks the whole list again on every channel whose last read has
 * settled ("Read again"): its report starts over, its generation moves
 * on. A channel mid-read, mid-clear, or never asked, is left as it is.
 * A quiet step's item out is no read: that channel starts over at the
 * item's settle, so its reply settles no slot of the new list. */
void ecuio_engine_diagnose_channel_again(ecuio_request_engine* e,
                                         uint32_t c);

/* bit c: channel c */
void ecuio_engine_diagnose_channels_again(ecuio_request_engine* e,
                                          uint32_t channels);

void ecuio_engine_diagnose_again(ecuio_request_engine* e);

/* Whether module ch's report holds a positive answer to 01 00 or 03: an
 * emissions module, which alone a clear may clear (ADR-0038) */
bool ecuio_engine_diag_emissions(const ecuio_engine_channel& ch);

/* Whether a clear request runs: any module with a clear under way */
bool ecuio_engine_clear_running(const ecuio_request_engine* e);

/* The engine module: rpm_module when set, else the lowest channel a row
 * of the table asks PID 0C of (a pack's too); UINT32_MAX for none */
uint32_t ecuio_engine_rpm_module_of(const ecuio_request_engine* e);

uint32_t ecuio_engine_clear_rpm_module(const ecuio_request_engine* e);

/* Target c's gate (ADR-0038): its report the one the caller saved (read
 * to the end, at generation, nothing running), else
 * ECUIO_CLEAR_REPORT_CHANGED; an emissions module, else
 * ECUIO_CLEAR_NOT_EMISSIONS. Past it, the target waits on the request's
 * judgment. False for a channel past the count, one that reads no
 * diagnostics, one already clearing, or a gate not passed. A quiet
 * step's item out is no read, unless a Read again waits on it: the clear
 * goes once it settles, or ends REPORT_CHANGED if it changed the report
 * (ecuio_engine_diag_step_settled). */
bool ecuio_engine_clear_gate(ecuio_request_engine* e, uint32_t c,
                             uint32_t generation);

bool ecuio_engine_module_clear_gate(ecuio_request_engine* e, uint32_t c,
                                    uint32_t generation, uint32_t group);

bool ecuio_engine_clear_uds(const ecuio_engine_channel& ch);

uint32_t& ecuio_engine_clear_generation(ecuio_engine_channel& ch);

void ecuio_engine_clear_ends(ecuio_engine_channel& ch, uint8_t outcome,
                             uint8_t nrc);

/* Each target waiting on the judgment takes a reading: value into
 * clear_rpm or clear_kmh, as flag (ECUIO_DIAG_CLEAR_RPM, _KMH) says; its
 * generation moves with the step that settles (judge_end, judge_moved) */
void ecuio_engine_judge_note(ecuio_request_engine* e, uint32_t flag,
                             uint32_t value);

/* The judgment's step settled with more to ask: each waiting target's
 * generation moves on, as a target's own step's did */
void ecuio_engine_judge_moved(ecuio_request_engine* e);

/* The judgment's end: every waiting target sends its 04 next
 * (ECUIO_CLEAR_NONE) or ends as outcome, with nrc, nothing sent */
void ecuio_engine_judge_end(ecuio_request_engine* e, uint8_t outcome,
                            uint8_t nrc);

/* The judgment's vehicle speed from the next module not yet asked 01
 * 0D: the engine module, then each waiting target in channel order;
 * with none left, no speed (nrc the last refusal's); nothing once no
 * target waits */
void ecuio_engine_judge_speed(ecuio_request_engine* e, uint8_t nrc);

/* The judgment's engine speed read (got, raw in 0.25 rpm counts) or not
 * (nrc): 0 rpm sends every 04; under ECUIO_CLEAR_ALLOW_RUNNING it is
 * only recorded, and the vehicle speed is judged next; nothing once no
 * target waits */
void ecuio_engine_judge_rpm(ecuio_request_engine* e, bool got,
                            uint32_t raw, uint8_t nrc);

bool ecuio_engine_clear_judge(ecuio_request_engine* e, uint32_t flags);

/* A clear request (ADR-0038): each of count targets past its gate
 * (ecuio_engine_clear_gate) waits on one judgment of the engine and
 * vehicle speed, flags (ECUIO_CLEAR_ALLOW_*) for them all, then sends
 * its 04. The engine module asks 01 0C; with none open there is no rpm.
 * False when a request runs, or no target passed its gate. */
bool ecuio_engine_clear_request(ecuio_request_engine* e,
                                const ecuio_clear_target_t* targets,
                                uint32_t count, uint32_t flags);

void ecuio_engine_bus_clear_unsent(ecuio_request_engine* e);

void ecuio_engine_bus_four_sent(ecuio_request_engine* e, uint32_t c,
                                int64_t now_us);

bool
ecuio_engine_module_clear_request(ecuio_request_engine* e,
                                  const ecuio_module_clear_t* targets,
                                  uint32_t count, uint32_t flags);

/* Clears channel c's trouble codes: a clear request of one target */
bool ecuio_engine_clear(ecuio_request_engine* e, uint32_t c,
                        uint32_t generation, uint32_t flags = 0);

/* Settles the judgment's request module c had out: the engine speed's
 * answer (ecuio_engine_judge_rpm), or the vehicle speed's, whose 0 km/h
 * (or anything, under ECUIO_CLEAR_ALLOW_MOVING) sends every 04; a
 * vehicle speed refused or unanswered asks the next module */
void ecuio_engine_judge_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len);

void ecuio_engine_codes_start(ecuio_engine_channel& ch, uint8_t mask,
                              uint32_t read_id);

/* Taken when the read under way ends */
void ecuio_engine_codes_again(ecuio_engine_channel& ch, uint8_t mask,
                              uint32_t read_id);

void ecuio_engine_read_codes(ecuio_request_engine* e, uint32_t c,
                             uint8_t mask, uint32_t read_id);

void ecuio_engine_codes_again_after_clear(ecuio_engine_channel& ch);

/* A taken again starts here, so the read before it was COMPLETE for one
 * publish at least */
bool ecuio_engine_take_codes(ecuio_engine_channel& ch, uint32_t c);

void ecuio_engine_codes_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len,
                               int64_t now_us);

/* Module c's read can't open it: COMPLETE, what is left unasked, a read
 * waiting behind it ended with it */
void ecuio_engine_codes_not_opened(ecuio_engine_channel& ch);

void ecuio_engine_module_clear_settle(ecuio_request_engine* e,
                                      uint32_t c, uint8_t outcome,
                                      uint8_t nrc);

/* Settles the request channel c's clear has out: answered with the
 * reply, refused with its code, or unanswered (ECUIO_DIAG_*). The
 * judgment's request settles the judgment; 04's answer ends the target,
 * and a 44 or no answer reads the report again. */
void ecuio_engine_clear_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len);

/* The next unasked diagnostics item of channel c, in list order; -1
 * when none. */
int32_t ecuio_engine_diag_next(const ecuio_request_engine* e, uint32_t c);

/* Settles each unasked Service 01 item of channel c whose PID the walk's
 * bitmaps state unsupported, unasked: an ECU that says it lacks PID 41
 * would only let the request wait out its time */
void ecuio_engine_diag_skip_unsupported(ecuio_request_engine* e,
                                        uint32_t c);

/* What channel c's ECU has said of its diagnostics, for the session's
 * report; the driver adds the channel's rx_id. Complete once every item
 * listed has an outcome. */
void ecuio_engine_diagnostics(const ecuio_request_engine* e, uint32_t c,
                              ecuio_channel_diagnostics_t* out);

#endif
