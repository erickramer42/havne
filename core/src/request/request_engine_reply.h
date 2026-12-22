// File/layer: core/src/request/request_engine_reply.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// What became of a request: sent, expired or answered by a frame.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest, EngineTalkTest, RequestTurnsTest
//          (test_obd2); HARNESS: every transport's suites

#ifndef ECUIO_REQUEST_ENGINE_REPLY_H
#define ECUIO_REQUEST_ENGINE_REPLY_H

#include "request_engine_pack.h"
#include "request_engine_scan.h"
#include "request_engine_walk.h"
#include "request_engine_diag.h"
#include "request_engine_session.h"
#include "request_engine_quiet.h"

/* After the driver's write of request r on channel c, at now_us: a sent
 * request waits for its reply until the wait ends; one that wasn't sent
 * leaves nothing outstanding, and a one-shot stays due. The wait and the
 * latency run from now, the write's return; the floor from start_us, the
 * write's start (now when the driver gives none), so the write's own
 * time isn't added to it. A sent table row, and each row of a sent pack,
 * is stamped in asked_us. */
int64_t ecuio_engine_pending_wait_us(const ecuio_engine_channel& ch,
                                     int32_t out);

bool ecuio_engine_clear_out(const ecuio_engine_channel& ch, int32_t out);

void ecuio_engine_sent(ecuio_request_engine* e, uint32_t c, int32_t r,
                       bool sent, int64_t now_us, int64_t start_us = -1);

/* Whether a reply may still come on any channel: a request out, or one
 * whose wait ended with its reply not yet in (out of step). While none
 * may, nothing the driver could read answers a request. */
bool ecuio_engine_awaiting(const ecuio_request_engine* e);

int64_t ecuio_engine_read_covers(int64_t read_at, int64_t read_end,
                                 int64_t timeout_us, bool got);

/* Whether a wait has run out at now that no read covered: its deadline
 * past read_us, the time up to which the adapter is known to have held
 * nothing more. A reply that came before it may wait in the adapter,
 * so the worker reads before ecuio_engine_expire ends the wait */
bool ecuio_engine_wait_unread(const ecuio_request_engine* e,
                              int64_t read_us, int64_t now_us);

/* Ends channel c's request once its wait has run out: true when one
 * timed out, which is that request's outcome. Its reply may still come,
 * so the channel is out of step until a positive reply. A bitmap that
 * times out ends the walk, unless a reply naming another PID came
 * while it waited: then it's asked once more, while the budget lasts.
 * A scanned DID, an identification item, a diagnostics item or a
 * clear's request that times out is unanswered. A table row that times
 * out never answered counts one frame from then (reply_segmented), until
 * an answer, a late one too (ecuio_engine_late_frames), teaches it, or a
 * recovery or its module's waking takes it back (ran_out). Each wait
 * counts toward the channel's quiet run, a pack's rows each; a table
 * row's or a pack's is a lost reply. */
bool ecuio_engine_expire(ecuio_request_engine* e, uint32_t c,
                         int64_t now_us);

/* A PID's own reply to request r: its length, for packing */
void ecuio_engine_learn_pid_len(ecuio_engine_channel& ch,
                                const ecuio_request& r, uint16_t len);

/* The one-shot channel c had out, answered by the frame: the item it
 * held is settled, or the walk takes the bitmap */
void ecuio_engine_once_answered(ecuio_request_engine* e, uint32_t c,
                                const uint8_t* data, uint16_t len,
                                int64_t now_us);

/* The positive reply to request r, out on channel c: it completes the
 * request and puts the channel back in step. Out of step a Service 01
 * PID's reply teaches r only at J1979's length for it alone, as
 * ecuio_engine_late_frames: the match reads the PID alone, so a late
 * pack's reply that starts with r's PID would give r the pack's. */
ecuio_reply ecuio_engine_take_positive(ecuio_request_engine* e,
                                       uint32_t c, int32_t out,
                                       const ecuio_request& r,
                                       const uint8_t* data, uint16_t len,
                                       int64_t now_us);

/* A positive reply that came after its row's wait ran out, on channel c,
 * teaches that row its frames as an answer in time does: a DID's by its
 * key, a Service 01 PID's only at J1979's length for it alone, which a
 * pack's reply never has (reply_segmented) */
void ecuio_engine_late_frames(ecuio_request_engine* e, uint32_t c,
                              const uint8_t* data, uint16_t len);

/* While the walk's bitmap is out, a reply of its service that isn't the
 * bitmap's: another PID's answer, so a silence may be asked once more */
void ecuio_engine_mark_stray(ecuio_engine_channel& ch, int32_t out,
                             const ecuio_request& r, const uint8_t* data,
                             uint16_t len);

/* While the probe is on and channel c in step, what a refusal of
 * request out (service, code) drops: its request, or for 0x11 every
 * request of its service on the channel; a talk drops nothing */
void ecuio_engine_drop_refused(ecuio_request_engine* e, uint32_t c,
                               int32_t out, uint8_t service,
                               uint8_t code, bool talk);

/* The one-shot channel c had out, refused with code: the item it held
 * is settled, or the walk ends */
void ecuio_engine_once_refused(ecuio_request_engine* e, uint32_t c,
                               uint8_t code, bool talk, int64_t now_us);

/* The negative reply (code, not pending) to request r, out on channel
 * c: the session's own, a loss that enters the session again, or a
 * refusal that completes the request */
ecuio_reply ecuio_engine_take_negative(ecuio_request_engine* e,
                                       uint32_t c, int32_t out,
                                       const ecuio_request& r,
                                       uint8_t code, int64_t now_us);

/* A frame received on channel c, its payload after the CAN ID (at most
 * the first six bytes are read, except that an identification reply's
 * data becomes the item's text). A positive or negative reply completes
 * the outstanding request; a pending one keeps it outstanding and
 * extends its wait to the pending wait from now. A bitmap carries on the
 * walk; while the probe is on, a negative reply drops what its code says
 * (ecuio_engine_drop_reason): its request, or for 0x11 every request of
 * its service on the channel. A negative reply names the service but not
 * the key, so one that came late, after its request timed out, would
 * name the request now outstanding: it drops only while the channel is
 * in step. An ECU answers in order, so a positive reply, which carries
 * the key, puts the channel back in step. A scanned DID is settled by
 * either reply, in step or not: its answer counts once, and a late
 * negative reply can at worst count the DID out now as refused, while
 * the reply that was really its own still decodes through its def. An
 * identification item, a diagnostics item and a clear's request are
 * settled the same way;
 * a one-byte request (03, 07, 0A) has no key, so its service's reply
 * alone answers it. *out_nrc (when not NULL) gets the code of a negative
 * or pending reply. */
ecuio_reply ecuio_engine_take_reply(ecuio_request_engine* e, uint32_t c,
                                    const uint8_t* data, uint16_t len,
                                    int64_t now_us, uint8_t* out_nrc);

/* ecuio_engine_take_reply, and the channel's counts: each pending and
 * busy answer, and a reply completing its request past P2 */
ecuio_reply ecuio_engine_take_frame(ecuio_request_engine* e, uint32_t c,
                                    const uint8_t* data, uint16_t len,
                                    int64_t now_us, uint8_t* out_nrc);

/* The transport said frames were lost before one it hands over */
void ecuio_engine_overflowed(ecuio_request_engine* e);

/* The kernel refused a write for want of buffers */
void ecuio_engine_write_refused(ecuio_request_engine* e);

void ecuio_engine_functional_heard(ecuio_request_engine* e, uint32_t c,
                                   const uint8_t* data, uint16_t len,
                                   int64_t now_us);

/* The driver's call for a frame received on channel c:
 * ecuio_engine_take_frame, and the channel's ECU is answering and heard,
 * whatever the frame answered, which ends a quiet state. A closed
 * module's frame is no reply: the driver dispatches it, the engine
 * takes nothing from it. */
ecuio_reply ecuio_engine_on_frame(ecuio_request_engine* e, uint32_t c,
                                  const uint8_t* data, uint16_t len,
                                  int64_t now_us, uint8_t* out_nrc);

#endif
