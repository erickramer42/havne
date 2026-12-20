// File/layer: core/src/request/request_engine_table.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// The request table: init, a pick-only table, the check, enrolment
// from a set's defs and the plan that sizes it.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestTableTest, RequestEngineTest (test_obd2),
//          CoreTest, PickOnlyTest (test_core)

#ifndef ECUIO_REQUEST_ENGINE_TABLE_H
#define ECUIO_REQUEST_ENGINE_TABLE_H

#include "isotp.h"
#include "request_engine_services.h"

/* Section 2: the request whose positive reply carries a def's value. The def's
 * mux key sits at payload offset 0 and opens that reply: a 2-byte
 * 41 <PID> asks for 01 <PID>, a 3-byte 62 <DID> for 22 <DID>. Any other
 * key requests nothing, though it still decodes; Service 09 values are
 * read once, never rotated. Writes out and *out_len only on true. */
bool ecuio_engine_request_for_def(const ecuio_signal_def_t* d,
                                  uint8_t out[3], uint8_t* out_len);

/* Whether def d's field reaches past a Single Frame's 7 bytes, or runs
 * to the payload's end (a text kind with byte_length 0): its reply is
 * that long at least, so the row's first ask is held as segmented */
bool ecuio_engine_def_long(const ecuio_signal_def_t* d);

/* An empty table of room rows over chan_count channels, at least one: a
 * set that declares none still counts its requests on channel 0. The
 * probe is off until ecuio_engine_probe. Allocates the channels, the
 * table and what is sized with it, so it is attach's to call, never a
 * worker's; false, with no table and nothing thrown, when they don't
 * allocate. */
bool ecuio_engine_init(ecuio_request_engine* e, uint32_t chan_count,
                       uint32_t room = ECUIO_PROFILE_MAX_REQUESTS);

/* The table asks only what a focus keeps (ADR-0065), for a set
 * that derives more requests than the pool holds: every request joins
 * parked and takes its pool row when first kept, and the focus's end
 * parks them all again. Attach's call, on an empty table. */
void ecuio_engine_pick_only(ecuio_request_engine* e);

/* A table that asks only its picks, with nothing picked: its silence is
 * the caller's choice and says nothing about the link, so a worker's
 * idle pass counts no quiet read. Picks that were all dropped are
 * another matter: those were asked, and count as any table's. */
bool ecuio_engine_unpicked(const ecuio_request_engine* e);

/* Such a table while some ECU answers: a wait that ran out then says
 * its own module is silent (absent from this car, or asleep), not the
 * vehicle, and the driver counts it toward no timeout. With a rotation
 * the other modules' replies between two timeouts say the same. */
bool ecuio_engine_unpicked_answering(const ecuio_request_engine* e);
static_assert(ECUIO_MAX_CHANNELS <= 32, "answering has a bit for each channel");

/* The request channel c's next check asks: its first that isn't
 * dropped from check_from on, around the table once. check_from is the
 * row after the channel's last whose wait ran out (ecuio_engine_expire):
 * a request the ECU is silent on isn't the only one ever tried, and one
 * answered, never sent or taken back is asked again. ECUIO_ENGINE_NONE
 * with none. */
int32_t ecuio_engine_check_row(const ecuio_request_engine* e, uint32_t c);

/* Has channel c ask one request once (ecuio_engine_check_row), parked
 * or not and outside the rotation: the driver's check that an ECU
 * answers, for a table that asks nothing (ecuio_engine_unpicked) while
 * the link is down. Its reply is the request's own, decoded as any and
 * timed only at a row a focus once kept: the check takes no pool row, so
 * its turn around the table spends none on rows nobody picked. A pick or
 * the link's recovery before it goes out withdraws it. False, nothing
 * changed, for a channel with no such request or not open. */
bool ecuio_engine_ask_check(ecuio_request_engine* e, uint32_t c);

/* Table row i's pool row, taken as the row first enters the rotation;
 * with the pool spent the row goes without one for good, counted once
 * in untimed */
void ecuio_engine_take_row(ecuio_request_engine* e, uint32_t i);

/* A new row at the table's end, whatever is there already: add's, and
 * derive's when it knows the request is new. The caller checked the
 * request and the room. */
void ecuio_engine_append(ecuio_request_engine* e, uint32_t channel,
                         const uint8_t* bytes, uint8_t len);

/* Whether the table takes one more row: room in it, and, unless it asks
 * only its picks, a pool row for the request, which it takes as it joins
 * so that the focus's end can ask every row */
bool ecuio_engine_has_room(const ecuio_request_engine* e);

/* The table row holding request bytes on channel, or -1 */
int32_t ecuio_engine_find(const ecuio_request_engine* e,
                          uint32_t channel, const uint8_t* bytes,
                          uint8_t len);

/* Adds a request to channel's rotation, after the ones already there.
 * The same request on the same channel is kept once. Refused: a service
 * section 3 doesn't allow, a length other than 2 or 3, a channel past the
 * table. Full: no room (ecuio_engine_has_room). */
ecuio_engine_add_result ecuio_engine_add(ecuio_request_engine* e,
                                         uint32_t channel,
                                         const uint8_t* bytes,
                                         uint8_t len);

/* The channel a def's request goes to: the one whose receive ID is the
 * def's message_id, or channel 0 when none is (a ?filter= override
 * replaces the set's channels with one of its own). */
uint32_t ecuio_engine_channel_for(const ecuio_signal_def_t* d,
                                  const uint32_t* rx_ids,
                                  uint32_t rx_count);

/* What a set's defs derive, worked out with no table (ecuio_engine_plan) */
struct ecuio_derived {
    uint32_t total = 0; /* distinct requests, every module's */
    /* Each channel's; a set with no channel counts on channel 0 */
    uint32_t module[ECUIO_MAX_CHANNELS] = {};
    /* The first def whose request is past its module's
     * ECUIO_MODULE_MAX_REQUESTS; ECUIO_ROW_NONE when none is */
    uint32_t overflow_def = ECUIO_ROW_NONE;
};

enum class ecuio_plan_result { ok, module_full, out_of_memory };

/* A request and its channel as one number, for the plan's lookup: 5
 * bits of channel, then Service 22's DID or Service 01's PID */
uint32_t ecuio_engine_request_code(uint32_t channel, const uint8_t* req,
                                   uint8_t len);
static_assert(ECUIO_MAX_CHANNELS <= 32,
              "a request's code holds 5 bits of channel");

/* Section 2, with no table: counts the requests a set's defs derive, one
 * for each distinct request and channel, in def order. rows, when not
 * NULL, holds one entry for each def and gets the place of the def's
 * request among them, the table row ecuio_engine_derive_planned gives
 * it, or ECUIO_ROW_NONE for a def that derives none. module_full, with
 * the def named, at the first request past its module's
 * ECUIO_MODULE_MAX_REQUESTS: the count stops there and rows holds
 * nothing to read. A NULL set derives nothing. Allocates (a list sorted
 * by request, so its cost grows as n log n), so never a worker's call. */
ecuio_plan_result ecuio_engine_plan(const ecuio_signal_set_t* set,
                                    const uint32_t* rx_ids,
                                    uint32_t rx_count, uint32_t* rows,
                                    ecuio_derived* out);

/* ecuio_engine_derive for an empty table and a set ecuio_engine_plan
 * gave rows for: each def whose row is the table's next enrols its
 * request, so the table is derive's without add's search of it, which
 * grows with the square of a car-sized set, and a def that reads past a
 * Single Frame marks its row long_defs. False when the table's room ran
 * out first. */
bool ecuio_engine_derive_planned(ecuio_request_engine* e,
                                 const ecuio_signal_set_t* set,
                                 const uint32_t* rx_ids,
                                 uint32_t rx_count, const uint32_t* rows);

/* Section 2: enrols every request a set's defs derive, in def order, one per
 * distinct request and channel, so several defs read from one reply
 * cost one request, marked long_defs when one of them reads past a
 * Single Frame. rx_ids holds each channel's receive ID. True when
 * every request fit; otherwise the table holds those that did, and
 * *overflow_def (when not NULL) names the first def whose request
 * didn't. A NULL set enrols nothing. */
bool ecuio_engine_derive(ecuio_request_engine* e,
                         const ecuio_signal_set_t* set,
                         const uint32_t* rx_ids, uint32_t rx_count,
                         uint32_t* overflow_def);

#endif
