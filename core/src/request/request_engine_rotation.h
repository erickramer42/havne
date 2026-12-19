// File/layer: core/src/request/request_engine_rotation.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// The rotation (ADR-0015) and its rate classes (ADR-0039):
// the next request, a drop, the duplicates, reply timing's hook.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest, RequestTimingTest (test_obd2);
//          HARNESS: J2534AdoptionTest (test_j2534_stream)

#ifndef ECUIO_REQUEST_ENGINE_ROTATION_H
#define ECUIO_REQUEST_ENGINE_ROTATION_H

#include "request_engine_state.h"

/* A rotation request's answer or refusal, for reply timing */
void ecuio_engine_time_reply(ecuio_request_engine* e, uint32_t c,
                             uint32_t row, bool positive, bool packed,
                             int64_t now_us);

/* ADR-0039: puts every Service 01 request whose PID fast() turns
 * down in the slow class. Other services, and a table never classified,
 * stay fast. */
void ecuio_engine_classify(ecuio_request_engine* e,
                           bool (*fast)(uint8_t pid));

/* ADR-0039: pairs of fast PIDs that can read one sensor, count pairs
 * of (keep, demote) bytes, which must outlive the engine. Each walk's end
 * judges them on its channel (ecuio_engine_judge_duplicates). */
void ecuio_engine_set_duplicates(ecuio_request_engine* e,
                                 const uint8_t* pairs, uint32_t count);

/* Channel c's next request of one class, from that class's cursor, the
 * cursor left alone; ECUIO_ENGINE_NONE when the class has none in the
 * rotation. */
int32_t ecuio_engine_peek_of(const ecuio_request_engine* e, uint32_t c,
                             bool slow);

/* Channel c's next request of one class, its cursor moved past it */
int32_t ecuio_engine_next_of(ecuio_request_engine* e, uint32_t c,
                             bool slow);

/* The request r names on channel c: a table index, the one-shot or the
 * pack. */
const ecuio_request& ecuio_engine_request_of(
    const ecuio_request_engine* e, uint32_t c, int32_t r);

/* Takes table entry i out of the rotation, for reason (ECUIO_DROP_*). */
void ecuio_engine_drop(ecuio_request_engine* e, uint32_t i,
                       uint8_t reason, uint8_t nrc);

/* Every channel's: one module's unlock can open another's (a gateway's) */
void ecuio_engine_unlocked(ecuio_request_engine* e);

bool ecuio_engine_pid_bit(const uint8_t* bits, uint8_t pid);

/* ADR-0039: for each duplicate pair, the demoted PID's request on
 * channel c is slow when the channel's answered bitmaps list both PIDs,
 * and fast otherwise (the pairs are of fast PIDs), so a car that answers
 * one form keeps it fast and a later walk judges again. */
void ecuio_engine_judge_duplicates(ecuio_request_engine* e, uint32_t c);

#endif
