// File/layer: core/src/request/request_engine_quiet.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// A quiet module (ADR-0065): one that has stopped
// answering is asked one row at a time on a backoff while another module
// answers, so its silence costs the others no wait on every lap.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestQuietTest (test_obd2); MODEL: PacingTest
//          (test_pacing); HARNESS: every transport's suites
//
// The rule, one for every requesting transport, read through
// ecuio_engine_due, ecuio_engine_next_event_us and ecuio_engine_turn_next_us:
//   1. A channel counts its waits that run out in a row (a pack's rows
//      each, a one-shot's too); any frame from it ends the run. It is quiet
//      at a run of ECUIO_ENGINE_QUIET_RUN when no frame has come from it
//      since the start or the last rescan (the module that isn't there);
//      once heard, at a run as long as its rotation (that many at least)
//      with no frame from it for ECUIO_ENGINE_QUIET_SILENCE_US, so rows a
//      module never answers among rows it does, and a module losing
//      replies on a busy bus, are no quiet.
//   2. It is held back only while another channel is live (not quiet, with
//      rows in its rotation or a request out). With none live nothing
//      changes: a session of one module, or a car with every module silent,
//      asks, times out and judges its link as it would.
//   3. Held, its rotation gives one row, never a pack, each time its step
//      has passed (ECUIO_ENGINE_QUIET_STEPS_US from going quiet, the last
//      repeating); a channel with no rows (nothing picked of it) asks one
//      of its unanswered items in turn in the row's place, at every step
//      once heard, at the first four never heard. Held channels ask
//      ECUIO_ENGINE_QUIET_SPACING_US apart, and none ahead of another
//      whose step passed first.
//      What isn't held: a session's request, a key or talk, the walk, a
//      clear, the unpicked check, a one-shot already in the slot.
//   4. Held, its unasked identification, diagnostics and scan items settle
//      unanswered unasked, as each would after its own wait, so the
//      reports complete.
//   5. Any frame from it ends the quiet state, as a rescan would for its
//      channel: its rotation is asked again whole, its rows' waits run out
//      are judged by their defs again (ecuio_engine_forget_ran_out), the
//      items settled unasked are asked again (ecuio_engine_ask_again) and
//      a session whose 10 03 went unanswered is entered again, as is an
//      entered one after a silence of S3 or more: its session has lapsed
//      or it reset, and a 7F xx 7F out of step re-enters nothing. One
//      heard again within S3 stands: a needless 10 03 would lock an
//      unlocked level again.
//      ecuio_engine_rescan ends it on every channel.

#ifndef ECUIO_REQUEST_ENGINE_QUIET_H
#define ECUIO_REQUEST_ENGINE_QUIET_H

#include "request_engine_diag.h"
#include "request_engine_scan.h"

/* Rule 1's run for a channel never heard, and the least for one heard;
 * the silence a heard channel's run needs beside it */
constexpr uint32_t ECUIO_ENGINE_QUIET_RUN = 2;
constexpr int64_t ECUIO_ENGINE_QUIET_SILENCE_US = 2000000;

/* Rule 3: the time from going quiet to the first row, and from each row
 * to the next; past the list, its last. The last is the unpicked check's
 * interval (request_setup.h asserts it). */
constexpr int64_t ECUIO_ENGINE_QUIET_STEPS_US[] = {500000, 1000000, 2000000,
                                                   4000000, 5000000};
constexpr uint32_t ECUIO_ENGINE_QUIET_STEP_COUNT =
    sizeof(ECUIO_ENGINE_QUIET_STEPS_US) /
    sizeof(ECUIO_ENGINE_QUIET_STEPS_US[0]);
constexpr int64_t ECUIO_ENGINE_QUIET_CAP_US =
    ECUIO_ENGINE_QUIET_STEPS_US[ECUIO_ENGINE_QUIET_STEP_COUNT - 1];
constexpr int64_t ECUIO_ENGINE_QUIET_SPACING_US = 250000;

/* A wait on channel c ran out at now_us, rows of them (a pack's): its run
 * grows, and at rule 1's run the channel goes quiet, its first row a step
 * away */
void ecuio_engine_quiet_expired(ecuio_request_engine* e, uint32_t c,
                                uint32_t rows, int64_t now_us);

/* Whether channel ch is live (rule 2): open and not quiet, with rows in
 * its rotation or a request out */
bool ecuio_engine_quiet_live(const ecuio_engine_channel& ch);

/* Whether channel ch, one of e's, is held: quiet while another is live */
bool ecuio_engine_quiet_held(const ecuio_request_engine* e,
                             const ecuio_engine_channel& ch);

/* Whether channel c's item i went unanswered, its items counted as its
 * identification list, its diagnostics list (not mid-clear), then the
 * engine's scan entries */
bool ecuio_engine_quiet_unanswered(const ecuio_request_engine* e,
                                   uint32_t c, uint32_t i);

/* The service channel c's item i asks, counted as quiet_unanswered does */
uint8_t ecuio_engine_quiet_service(const ecuio_request_engine* e,
                                   uint32_t c, uint32_t i);

/* Rule 3 for a channel c with no rows: the item its next step asks, the
 * first unanswered from quiet_item on, around, of another service than
 * the last step's when there is one (a module may serve 22 and not 09);
 * -1 with none, and past the first four steps of a channel never heard,
 * which is absent and has nothing on screen to gain */
int32_t ecuio_engine_quiet_item(const ecuio_request_engine* e,
                                uint32_t c);

/* Whether channel ch, one of e's, is held with no rows and an item to ask */
bool ecuio_engine_quiet_asks_items(const ecuio_request_engine* e,
                                   const ecuio_engine_channel& ch);

/* Whether held channel c asks on its steps: a row, or with none an item */
bool ecuio_engine_quiet_steps(const ecuio_request_engine* e, uint32_t c);

/* When held channel ch's next ask may go: its step passed and the spacing
 * since any held channel's last; INT64_MAX while another channel's step
 * passed first. The oldest goes next whatever order a worker reaches the
 * channels in (an ELM327's turns and SocketCAN's pass start past the last
 * asked), so none starves when the slots are short (an ELM327 lap holds
 * about one) */
int64_t ecuio_engine_quiet_due_us(const ecuio_request_engine* e,
                                  const ecuio_engine_channel& ch);

/* Held channel c asked a row at now_us: its next step starts */
void ecuio_engine_quiet_asked(ecuio_request_engine* e, uint32_t c,
                              int64_t now_us);

/* Rule 4 on held channel c: its unasked items settle unanswered, a
 * Service 01 item the bitmaps state unsupported as unsupported. Called
 * with nothing in the one-shot. */
void ecuio_engine_quiet_settle(ecuio_request_engine* e, uint32_t c);

/* A frame from channel c at now_us (rules 1 and 5): heard, its run
 * ended, and a quiet channel back in its rotation, its rows' waits run
 * out judged by their defs again (it was asleep, not leaving them
 * unanswered), the items settled while it was held asked again and an
 * unanswered session, or an entered one silent for S3, entered again */
void ecuio_engine_quiet_heard(ecuio_request_engine* e, uint32_t c,
                              int64_t now_us);

#endif
