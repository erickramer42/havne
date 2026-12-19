// File/layer: core/src/request/request_engine_scan.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// The DID scan (ADR-0020) and the link's return (rescan).
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest, UdsGenericTest (test_obd2)

#ifndef ECUIO_REQUEST_ENGINE_SCAN_H
#define ECUIO_REQUEST_ENGINE_SCAN_H

#include "isotp.h"
#include "request_engine_table.h"

/* Adds did to channel's scan (ADR-0020): asked once, 22 <DID>, outside
 * the rotation. The same DID on the same channel is kept once. False
 * when the scan is full or the channel is past the table. */
bool ecuio_engine_scan_add(ecuio_request_engine* e, uint32_t channel,
                           uint16_t did);

/* The next unasked scan entry of channel c, from its cursor round the
 * list; -1 when there is none. */
int32_t ecuio_engine_scan_next(ecuio_request_engine* e, uint32_t c);

/* The CAN frames a reply of len bytes took, for a request's
 * reply_frames */
uint8_t ecuio_engine_reply_frames(uint32_t len);

/* Row q's frames from an answer, its wait run out no more */
void ecuio_engine_row_frames(ecuio_request& q, uint8_t frames);

/* A table row's wait ran out: before any answer it counts one frame and
 * one more wait run out; past 255 the count goes on from 128, so a
 * reader's period dividing 128 keeps its rhythm */
void ecuio_engine_row_ran_out(ecuio_request& q);

/* Channel c's rows whose wait ran out before any answer go back to no
 * answer, so their defs judge them again: the module was asleep, not
 * leaving them unanswered */
void ecuio_engine_forget_ran_out(ecuio_request_engine* e, uint32_t c);

/* A found DID joins channel c's rotation, room permitting, a new row
 * knowing the frames its scan's reply of reply_len bytes took (0: none
 * seen) */
void ecuio_engine_scan_poll(ecuio_request_engine* e, uint32_t c,
                            ecuio_scan_entry& s, uint16_t reply_len = 0);

/* Channel c's scan has asked every entry: the ones whose wait ran out go
 * once more, since a reply lost on a busy bus or adapter isn't the
 * module's silence. A channel that answered no entry is silent, and so
 * is one whose unanswered are more than an eighth of its entries (16 at
 * least): neither is asked again. An entry asked again stands as it
 * settles. */
void ecuio_engine_scan_retry(ecuio_request_engine* e, uint32_t c);

/* Settles the scan entry channel c has out: found (and in the rotation
 * while the table has room, with its reply's reply_len bytes), refused
 * with its code, or unanswered. */
void ecuio_engine_scan_settle(ecuio_request_engine* e, uint32_t c,
                              uint8_t outcome, uint8_t nrc,
                              uint16_t reply_len = 0);

/* A positive reply on channel c naming a scanned DID whose wait ended
 * answers it, however late: a long reply can take longer than the wait
 * (the test car's 263-byte DA9E through the VX), and the
 * adapter hands it over only whole. The DID is found and polled, so the
 * scan completes; one waiting to be asked again needn't be, unless the
 * one-shot holds it (a send that failed), which its own ask settles.
 * Called only for a reply that answers nothing else. */
bool ecuio_engine_scan_late(ecuio_request_engine* e, uint32_t c,
                            const uint8_t* data, uint16_t len);

/* Channel c's unanswered scan entries, identification items and
 * diagnostics items are asked again, its scan in a round of its own; a
 * channel mid-clear keeps its report as the caller saved it until the
 * clear ends */
void ecuio_engine_ask_again(ecuio_request_engine* e, uint32_t c);

/* Asks every unanswered scan entry, identification item and diagnostics
 * item again: the driver's call when the link returns to ok, as the walk
 * resumes. Silence wasn't an answer: a row whose wait ran out before any
 * answer is judged by its defs again, and no channel is quiet or heard
 * (request_engine_quiet.h). */
void ecuio_engine_rescan(ecuio_request_engine* e);

#endif
