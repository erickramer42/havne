// File/layer: core/src/request/request_engine_pack.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// Packing (ADR-0039): what a pack carries, its reply and
// its failures.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest (test_obd2)

#ifndef ECUIO_REQUEST_ENGINE_PACK_H
#define ECUIO_REQUEST_ENGINE_PACK_H

#include "isotp.h"
#include "request_engine_rotation.h"
#include "request_engine_scan.h"

/* Whether request i of channel c may go in a pack: packing on and not
 * ended, the walk over, a Service 01 PID the bitmaps list that isn't a
 * bitmap, whose own reply showed a length the split will use. */
bool ecuio_engine_packable(const ecuio_request_engine* e, uint32_t c,
                           uint32_t i);

bool ecuio_engine_talk_segmented(const ecuio_engine_talk_state& t);

/* Whether the reply to request r of channel c is expected to take more
 * than one CAN frame (Known Issue #42's hold): a pack by its records'
 * lengths, a table row by its last answer, and always an identification
 * or diagnostics item (most answers take several frames, and these go
 * out on every channel at once at connect and on recovery) or any
 * one-shot asking for the VIN (09 02, 22 F1 90: 17 characters). A table
 * row with no answer and no wait run out is judged by its defs and, for
 * a Service 01 PID, J1979's length: segmented when either reaches past a
 * Single Frame, so its first ask shares the bus with no one while it is
 * out. A row whose wait ran out before any answer counts as one frame
 */
bool ecuio_engine_reply_segmented(const ecuio_request_engine* e,
                                  uint32_t c, int32_t r);

/* Request i, due on channel c, alone or as the first of a pack: the
 * next requests of its class from that class's cursor join it while
 * each may (ecuio_engine_packable) and the reply stays within
 * e->pack_frames CAN frames (0 no limit), up to ECUIO_ENGINE_PACK_MAX;
 * the first that may not stops the pack and goes next. Returns i, or
 * ECUIO_ENGINE_PACK with the pack in ch.pack, its cursor past the last
 * request it took. */
int32_t ecuio_engine_gather(ecuio_request_engine* e, uint32_t c,
                            int32_t i);

/* A pack on channel c that failed: silence, a negative reply or one
 * record. The ECUIO_ENGINE_PACK_FAILURES-th in a row ends packing on
 * the channel until ecuio_engine_rescan. */
void ecuio_engine_pack_failed(ecuio_request_engine* e, uint32_t c);

void ecuio_engine_pack_rows_answered(ecuio_request_engine* e, uint32_t c,
                                     const uint8_t* data, uint32_t end);

/* A frame on channel c while its pack is out: a positive reply whose
 * first record's PID is one of the pack's answers it, and succeeds when
 * its records, each of a PID the pack asked at the length its own reply
 * showed, fill it exactly and number two or more; a negative reply to
 * Service 01 ends it failed; a pending one extends the wait. Out of step
 * (ecuio_engine_on_frame), a reply that would fail it answers nothing:
 * the request before's, come late, can carry one of the pack's PIDs or
 * name its service, and the pack's own may follow, its wait judging it.
 * Nothing is dropped: the probe alone drops a PID. */
ecuio_reply ecuio_engine_pack_reply(ecuio_request_engine* e,
                                    uint32_t c, const uint8_t* data,
                                    uint16_t len, int64_t now_us,
                                    uint8_t* out_nrc);

/* A pack's reply, for reply timing: each PID whose record came back is
 * answered, every PID refused by a refusal; a PID the reply left out
 * gets nothing that pass (ADR-0042) */
void ecuio_engine_time_pack(ecuio_request_engine* e, uint32_t c,
                            ecuio_reply reply, const uint8_t* data,
                            uint16_t len, int64_t now_us);

#endif
