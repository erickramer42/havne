// File/layer: core/src/request/request_engine_walk.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// The supported-PID walk (ADR-0015) and the channel's
// support report.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest, RequestTurnsTest, PidSupportTest
//          (test_obd2)

#ifndef ECUIO_REQUEST_ENGINE_WALK_H
#define ECUIO_REQUEST_ENGINE_WALK_H

#include "request_engine_rotation.h"

/* Ends channel c's walk where it stands, answered or not, and drops each
 * of its Service 01 requests whose PID the answers mark unsupported.
 * PIDs it didn't reach stay: silence isn't an answer. Then judges the
 * duplicate pairs on what the answers listed. */
void ecuio_engine_end_walk(ecuio_request_engine* e, uint32_t c);

void ecuio_engine_label_begin(ecuio_request_engine* e, uint32_t c);
bool ecuio_engine_label_next(ecuio_request_engine* e, uint32_t c);
void ecuio_engine_label_take(ecuio_request_engine* e, uint32_t c,
                             const uint8_t* data, uint16_t len);

/* A bitmap reply to the walk on channel c: 41 <PID> b0 b1 b2 b3, PID
 * 0x20 * i covering PIDs 0x20 * i + 1 to 0x20 * i + 0x20, the last of
 * them the next bitmap. A clear last bit ends the chain, and with it
 * says every later PID is unsupported. */
void ecuio_engine_take_bitmap(ecuio_request_engine* e, uint32_t c,
                              const uint8_t* data, int64_t now_us);

/* Section 4: turns the probe on and starts the walk on every channel that has
 * Service 01 requests in its rotation and whose chain isn't answered to
 * its end yet. A walk resumes at the first bitmap it hasn't had, so the
 * one at connect and each after a recovery (the driver's call) together
 * ask each bitmap until it's answered. Each channel's budget starts at
 * its first bitmap (ecuio_engine_due), so other channels' turns before
 * it never count. A channel whose one-shot is taken by an identification
 * item or a scanned DID keeps it: the walk waits in ch.walk until that
 * one has settled. */
void ecuio_engine_probe(ecuio_request_engine* e);

/* The session asked of channel ch: none for one never asked (another
 * channel's conversation entered alone); a close's 10 01 leaves it asked */
uint8_t ecuio_engine_session_asked(const ecuio_request_engine*,
                                   const ecuio_engine_channel& ch);

/* Channel c's scanned DIDs in its support report: the total, those
 * settled, found and refused, the found ones' polls, and SCAN_COMPLETE */
void ecuio_engine_support_scan(const ecuio_request_engine* e, uint32_t c,
                               ecuio_channel_support_t* out);

/* What channel c has learned, for ecuio_session_get_channel_support;
 * the driver adds the channel's rx_id. */
void ecuio_engine_support(const ecuio_request_engine* e, uint32_t c,
                          ecuio_channel_support_t* out);

#endif
