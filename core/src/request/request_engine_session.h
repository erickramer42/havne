// File/layer: core/src/request/request_engine_session.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// Session control (ADR-0060): entering, keeping, re-entering and
// leaving the extended session.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: SessionControlTest (test_obd2); HARNESS: each transport's
//          close cases

#ifndef ECUIO_REQUEST_ENGINE_SESSION_H
#define ECUIO_REQUEST_ENGINE_SESSION_H

#include "request_engine_services.h"
#include "request_engine_rotation.h"

/* ADR-0060: every channel enters session sub (only the extended session,
 * 03) before anything else goes out, and keeps it with tester present
 * after keepalive_us without a request (clamped to the bounds). False,
 * and nothing changed, for any other session. */
bool ecuio_engine_session(ecuio_request_engine* e, uint8_t sub,
                          int64_t keepalive_us);

/* A conversation's step (ADR-0066): channel c alone enters
 * the extended session, through the step ecuio_engine_session starts for
 * every channel, so its keep-alive, its re-entry bound and the close's
 * 10 01 are the built-in step's. A channel asked already keeps its step
 * (an entry refused stands, a custom keep-alive too). A functional
 * channel is refused: its 10 03 would reach every module. True when the
 * channel enters or keeps the session. */
bool ecuio_engine_session_enter(ecuio_request_engine* e, uint32_t c);

/* A run entered channel c's session itself (request_operation.h): the
 * engine keeps it with tester present and never enters one of its own
 * there, a 7E or 7F is the run's to judge, and a close leaves it by
 * 10 01. A conversation reads each hand-over and return as a session
 * lost (its levels lock). */
void ecuio_engine_session_handed(ecuio_request_engine* e, uint32_t c,
                                 int64_t now_us);

void ecuio_engine_session_taken(ecuio_request_engine* e, uint32_t c);

void ecuio_engine_session_kept(ecuio_request_engine* e, uint32_t c);

void ecuio_engine_session_returned(ecuio_request_engine* e, uint32_t c);

void ecuio_engine_session_keyed_off(ecuio_request_engine* e);

/* Whether channel c has a session to enter or keep */
bool ecuio_engine_session_live(const ecuio_request_engine* e,
                               const ecuio_engine_channel& ch);

/* When the key's window that keeps channel ch from sending ends: its own,
 * or for a functional channel the latest of every channel's; 0 for none.
 * A window that ended by the time alone still reads here, in the past. */
int64_t ecuio_engine_key_held_until(const ecuio_request_engine* e,
                                    const ecuio_engine_channel& ch);

int64_t ecuio_engine_floor_us(const ecuio_engine_channel& ch);

/* Whether a functional channel was asked into a session. Another
 * channel's window would hold its keep-alive, a long one past S3, and
 * the 10 03 that follows returns every module that hears it to a new
 * session. So an engine with one takes no seed (ecuio_engine_offer_talk). */
bool ecuio_engine_functional_session(const ecuio_request_engine* e);

/* Whether a key's window keeps channel ch from sending at now_us */
bool ecuio_engine_key_awaited(const ecuio_request_engine* e,
                              const ecuio_engine_channel& ch,
                              int64_t now_us);

/* Ends channel c's window: the caller's, when no key follows a seed (one
 * of all zeroes: the level is unlocked) */
void ecuio_engine_key_window_end(ecuio_request_engine* e, uint32_t c);

/* Ends every channel's window: the driver's call while its link isn't
 * OK, since a seed may not have outlived what failed */
void ecuio_engine_key_windows_end(ecuio_request_engine* e);

/* When channel c's session next needs a request: at once while 10 03 is
 * due, keepalive_us after its last request while entered, neither before
 * a key's window that holds the channel ends; else never */
int64_t ecuio_engine_session_next_us(const ecuio_request_engine* e,
                                     const ecuio_engine_channel& ch);

/* When channel c's session is urgent (request_turns.h's rule 4): at once
 * while 10 03 is due; while entered, max(keepalive_us, S3 less
 * ECUIO_ENGINE_S3_MARGIN_US) after its last request, the margin left for
 * the exchanges ahead of its hand-over; neither before a key's window
 * that holds the channel ends; else never */
int64_t ecuio_engine_session_urgent_us(const ecuio_request_engine* e,
                                       const ecuio_engine_channel& ch);

/* Session request sid sub into channel c's one-shot, through the
 * allow-list: a request it refuses goes nowhere, and the channel reads in
 * default. False when it was refused. */
bool ecuio_engine_session_fill(ecuio_request_engine* e, uint32_t c,
                               uint8_t sid, uint8_t sub);

/* Channel c's session entry, when due at now_us: 10 <session> to enter,
 * and again once ECUIO_ENGINE_S3_LATE_US has passed with nothing sent
 * (the session counted lost: a request now may land past S3). Into the
 * one-shot; true when it went there. */
bool ecuio_engine_session_entry_due(ecuio_request_engine* e, uint32_t c,
                                    int64_t now_us);

/* Channel c's keep-alive, when due at now_us: 3E 00 once entered with
 * nothing sent for keepalive_us. ecuio_engine_due asks it last, so any
 * other request due stands in for it (ADR-0060: any request restarts
 * S3). Into the one-shot; true when it went there. */
bool ecuio_engine_keepalive_due(ecuio_request_engine* e, uint32_t c,
                                int64_t now_us);

bool ecuio_engine_keepalive_passes_floor(const ecuio_request_engine* e,
                                         const ecuio_engine_channel& ch);

bool ecuio_engine_loss_abandons(ecuio_engine_channel& ch, int64_t now_us);

void ecuio_engine_reentry_refused(ecuio_engine_channel& ch,
                                  int64_t now_us);

/* Settles channel c's session request: a positive reply to 10 xx enters
 * the session; a refusal of it reads on in default with its code; one
 * unanswered reads on in default until ecuio_engine_rescan; tester
 * present unanswered means the session may be gone, so it's entered
 * again, and refused leaves it standing (the other requests keep it). A
 * closing module's 10 01 (ecuio_engine_due_closing) changes nothing: it
 * reads in default after, whatever came. */
void ecuio_engine_session_settle(ecuio_request_engine* e, uint32_t c,
                                 uint8_t outcome, uint8_t nrc,
                                 int64_t now_us);

/* Whether a and b ask the same thing: the session's memory of a refused
 * request, which may have been a one-shot then and a rotation row now */
bool ecuio_engine_same_request(const ecuio_request& a,
                               const ecuio_request& b);

void ecuio_engine_row_first(ecuio_request_engine* e, uint32_t c,
                            int32_t out);

/* A 7E or 7F reply on channel c in its session, to a request other than
 * the session's: the ECU has left the session (a reset, S3 run out on its
 * side), unless it was entered and has answered nothing else since, or
 * the request is the one whose refusal made the last re-entry and hasn't
 * answered since: then it's the request's own answer, and the loss that
 * refusal counted is given back once. Otherwise the session is entered
 * again and the request isn't counted against itself: it's asked first
 * once back in (a one-shot goes back unasked, a rotation request's
 * cursor goes back to it), so each DID kept to another session is
 * settled before the next can add a loss. The
 * ECUIO_SESSION_LOSSES_MAX-th within the window abandons the session
 * instead: a module that keeps leaving it reads in default. True when it
 * was entered again; false leaves the reply to the usual rules. */
bool ecuio_engine_session_reenter(ecuio_request_engine* e, uint32_t c,
                                  int32_t out, uint8_t code,
                                  int64_t now_us);

/* A 31 may be a session lost unseen, or never entered: entered again once
 * per row until it answers, so only a second 31 drops */
bool ecuio_engine_session_recheck(ecuio_request_engine* e, uint32_t c,
                                  int32_t out, uint8_t code);

/* At a close: the request that returns channel c to the default session
 * (10 01), when it entered one, into *out. False when it never did, its
 * module closed (it left then) or is held part-written. */
bool ecuio_engine_session_leave(ecuio_request_engine* e, uint32_t c,
                                ecuio_request* out);

int64_t ecuio_engine_leave_wait_until(const ecuio_request_engine* e,
                                      const bool* leave,
                                      int64_t start_us);

bool ecuio_engine_pending_out(const ecuio_request_engine* e);

inline bool ecuio_engine_ends_leave(const uint8_t* p, size_t len)
{
    if (len >= 2 && p[0] == ECUIO_SESSION_CONTROL + 0x40 &&
        p[1] == ECUIO_SESSION_DEFAULT) {
        return true;
    }
    return len >= 3 && p[0] == ECUIO_NEGATIVE_RESPONSE &&
           p[1] == ECUIO_SESSION_CONTROL && p[2] != ECUIO_NRC_RESPONSE_PENDING;
}

#endif
