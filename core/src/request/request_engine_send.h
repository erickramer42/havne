// File/layer: core/src/request/request_engine_send.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// What a channel sends next (ecuio_engine_due), a talk's offer and turn,
// and the next event.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest, EngineTalkTest, RequestTurnsTest,
//          RequestQuietTest (test_obd2); HARNESS: every transport's suites

#ifndef ECUIO_REQUEST_ENGINE_SEND_H
#define ECUIO_REQUEST_ENGINE_SEND_H

#include "request_engine_pack.h"
#include "request_engine_focus.h"
#include "request_engine_scan.h"
#include "request_engine_walk.h"
#include "request_engine_diag.h"
#include "request_engine_session.h"
#include "request_engine_declared.h"
#include "request_engine_quiet.h"

/* The longest talk channel c of the engine takes: the transport's bound,
 * one frame on a functional channel */
uint32_t ecuio_engine_talk_bound(const ecuio_request_engine* e,
                                 uint32_t c);

/* Offers q as channel c's talk at now_us (request_talk.h's door, with the
 * channel's window and ecuio_engine_talk_bound). Security access goes to
 * a module's own address: a seed or a key to a functional one is
 * refused, and so is a channel the engine lacks, and a seed anywhere
 * while a functional channel has a session
 * (ecuio_engine_functional_session). */
ecuio_talk_offer ecuio_engine_offer_talk(ecuio_request_engine* e,
                                         uint32_t c,
                                         const ecuio_talk_request& q,
                                         int64_t now_us);

/* What channel c's request puts on the wire (ecuio_engine_wire_of) */
const uint8_t* ecuio_engine_wire(const ecuio_request_engine* e,
                                 uint32_t c, bool once,
                                 const uint8_t* bytes, uint8_t count,
                                 uint32_t* len);

/* The offered talk takes channel c's one-shot */
int32_t ecuio_engine_talk_slot(ecuio_engine_channel& ch, uint32_t c);

/* due's lead: true when the floor, a key's window, a one-shot already in,
 * a key, the session's entry or the walk decides, with *r its answer. A key
 * whose window ended before this turn settles lapsed, and a walk out of
 * budget ends here. No session entry can be due ahead of a key: its
 * window ends with the session's step and inside S3. */
bool ecuio_engine_due_lead(ecuio_request_engine* e, uint32_t c,
                           int64_t now_us, int32_t* r);

/* A clear's next request into channel c's one-shot: the judgment's
 * first, else the target's 04 */
void ecuio_engine_take_clear(ecuio_engine_channel& ch, uint32_t c);

/* Identification item i into channel c's one-shot */
void ecuio_engine_take_ident_at(ecuio_request_engine* e, uint32_t c,
                                uint32_t i);

/* The next identification item into channel c's one-shot, but OBD's
 * services when skip_obd: false when none was unasked */
bool ecuio_engine_take_ident(ecuio_request_engine* e, uint32_t c,
                             bool skip_obd = false);

/* Diagnostics item i into channel c's one-shot */
void ecuio_engine_take_diag_at(ecuio_request_engine* e, uint32_t c,
                               uint32_t i);

/* The next diagnostics item into channel c's one-shot: false when none
 * was unasked */
bool ecuio_engine_take_diag(ecuio_request_engine* e, uint32_t c);

/* Scan entry i into channel c's one-shot */
void ecuio_engine_take_scan_at(ecuio_request_engine* e, uint32_t c,
                               uint32_t i);

/* The next scanned DID into channel c's one-shot: false when none was
 * unasked */
bool ecuio_engine_take_scan(ecuio_request_engine* e, uint32_t c);

/* due's ask for held channel c with no rows (request_engine_quiet.h's
 * rule 3): once its step has passed, an unanswered item into the
 * one-shot, its outcome standing until the item settles again; a
 * diagnostics item marked diag_step, which Read again and a clear wait
 * out (ecuio_engine_diagnose_again, ecuio_engine_clear) */
int32_t ecuio_engine_due_quiet_item(ecuio_request_engine* e, uint32_t c,
                                    int64_t now_us);

/* due's one-shot lists in their turn: a clear's next request, the next
 * identification item, the next diagnostics item, then a talk and the
 * next scanned DID in turns; ECUIO_ENGINE_ONCE when one went into the
 * one-shot, else ECUIO_ENGINE_NONE */
int32_t ecuio_engine_due_once(ecuio_request_engine* e, uint32_t c);

/* Whether closing module ch, in its session, still owes its 10 01 */
bool ecuio_engine_closing_leaves(const ecuio_request_engine*,
                                 const ecuio_engine_channel& ch);

bool ecuio_engine_closing_owes(const ecuio_request_engine* e,
                               const ecuio_engine_channel& ch);

/* When closing module ch next sends: its floor while it owes something
 * and has nothing out, else INT64_MAX (a closed module never sends) */
int64_t ecuio_engine_closing_next_us(const ecuio_request_engine* e,
                                     const ecuio_engine_channel& ch);

/* Whether visiting module ch still sends something of its pass: a clear's
 * request, identification items unsettled, a diagnostics read (a target
 * waiting on the judgment sends nothing) */
bool ecuio_engine_visit_sends(const ecuio_engine_channel& ch);

/* Whether visiting module ch still owes its pass: what it sends, and a
 * clear under way to its end */
bool ecuio_engine_visit_owes(const ecuio_engine_channel& ch);

/* When a module that isn't open, or is visiting, next sends: a closing
 * one's floor while it owes something, a visiting one's while its pass
 * sends something; INT64_MAX otherwise */
int64_t ecuio_engine_limited_next_us(const ecuio_request_engine* e,
                                     const ecuio_engine_channel& ch);

/* A run's closing clear, the one thing a module visited for it sends */
int32_t ecuio_engine_due_closing_visit(ecuio_request_engine* e,
                                       uint32_t c, int64_t now_us);

/* due for a visiting module (request_diag_visit.h): its pass alone, a
 * clear's requests first (the judgment's, the 04; the read after is the
 * diagnostics read), the identification items unsettled, then the
 * diagnostics read; no walk, row, scan or session */
int32_t ecuio_engine_due_visit(ecuio_request_engine* e, uint32_t c,
                               int64_t now_us);

bool ecuio_engine_closing_leave(ecuio_request_engine* e, uint32_t c);

/* due for a module that isn't open: a closing one finishes what it began
 * (a one-shot already in, a clear's next step, the diagnostics read's
 * next item), then leaves its session (10 01); nothing else, and nothing
 * at all once closed */
int32_t ecuio_engine_due_closing(ecuio_request_engine* e, uint32_t c,
                                 int64_t now_us);

/* The driver's check (ecuio_engine_ask_check), once: its row, else
 * ECUIO_ENGINE_NONE. No sweep counts it, and a pick taken since it fell
 * due withdraws it. */
int32_t ecuio_engine_due_check(ecuio_request_engine* e, uint32_t c);

/* due's rotation: channel c's next request by its rate class, packed,
 * or ECUIO_ENGINE_NONE with none or before a focus's next sweep; held
 * quiet, one row alone once its step has passed */
int32_t ecuio_engine_due_rotation(ecuio_request_engine* e, uint32_t c,
                                  int64_t now_us, bool held);

int32_t ecuio_engine_due_obd(ecuio_request_engine* e, uint32_t c);

/* What channel c sends next: ECUIO_ENGINE_ONCE for an identification
 * item, a diagnostics item, a clear's request or a scanned DID already
 * in the one-shot (its write failed), then for a key, and nothing more
 * while a key's window holds the channel; then for the session's entry;
 * then while its walk has a bitmap
 * to ask, then, taking turns with the rotation, for a clear's next
 * request, the next identification item, then the next diagnostics
 * item, then a talk and the next scanned DID in turns, else the next
 * request of its rotation, else its keep-alive, or ECUIO_ENGINE_NONE while
 * one is outstanding, before the floor, or when there is nothing to
 * send; the rotation's own turn also waits for a focus's next sweep. A
 * walk out of budget ends here. A quiet channel held back
 * (request_engine_quiet.h) settles its lists unasked and asks a row at
 * each step, with no rows an item. Moves the rotation past the request
 * it returns; ecuio_engine_sent records what became of it. A module that
 * isn't open asks only what ecuio_engine_due_closing gives, a visiting
 * one what ecuio_engine_due_visit gives. */
int32_t ecuio_engine_due(ecuio_request_engine* e, uint32_t c,
                         int64_t now_us);

/* Channel c's session request alone (the J2534 hold's gate, where a row
 * in its place would pass the hold): a one-shot already in, else the
 * entry, else the keep-alive; ECUIO_ENGINE_NONE while one is outstanding,
 * before the floor, on a module not open or held part-written, or with
 * neither due */
int32_t ecuio_engine_due_session(ecuio_request_engine* e, uint32_t c,
                                 int64_t now_us);

/* Whether channel c has anything to send but its rotation: what a
 * focus's wait between sweeps doesn't hold back. */
bool ecuio_engine_once_waiting(const ecuio_engine_channel& ch);

/* The channels with a request out (a pending wait's too): the slots taken */
uint32_t ecuio_engine_out_count(const ecuio_request_engine* e);

/* The most requests out at once: the least of the cap and the
 * transport's ceiling */
uint32_t ecuio_engine_slots_most(const ecuio_request_engine* e);

/* Whether every slot is taken */
bool ecuio_engine_slots_full(const ecuio_request_engine* e);

/* Microseconds until the engine next has something to do: a wait
 * ending, or a channel's floor passing while it has something to send
 * (with only its rotation left, a focus's next sweep, or held quiet its
 * step, when that is later; with a key's window holding it and no key offered, the
 * window's end); 0 when something is due now, INT64_MAX when nothing
 * is. A channel whose window is open with nothing to send after it
 * reports the window's end too: a driver counts quiet reads only at
 * INT64_MAX, and a link judged silent would end the window. With every
 * slot taken only the waits count; a module not open counts only its
 * wait and what it owes as it closes. The channels with a bit in skip
 * are left out. */
/* next_event_us's wait for module ch while it isn't open or is visiting:
 * its reply's deadline, else its own floor, from now (INT64_MAX: never) */
int64_t ecuio_engine_limited_in_us(const ecuio_request_engine* e,
                                   const ecuio_engine_channel& ch,
                                   int64_t now_us);

/* Whether open module ch asks anything besides the session's keepalive
 * (items: its quiet items are due) */
bool ecuio_engine_asks_more(const ecuio_engine_channel& ch, bool items);

/* The same under an operation's hold: a talk offered, or a one-shot taken
 * before the hold whose write is still owed */
bool ecuio_engine_hold_asks(const ecuio_engine_channel& ch);

int64_t ecuio_engine_obd_at_us(const ecuio_engine_channel& ch);

/* next_event_us's moment for open module ch: its reply's deadline, else
 * its next send behind the sweep floor, the quiet pace, the session's
 * keepalive and the key's hold (window: its key's window is open) */
int64_t ecuio_engine_open_at_us(const ecuio_request_engine* e,
                                const ecuio_engine_channel& ch,
                                bool asks_more, bool window);

int64_t ecuio_engine_next_event_us(const ecuio_request_engine* e,
                                   int64_t now_us, uint32_t skip = 0);

#endif
