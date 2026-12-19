#ifndef ECUIO_REQUEST_ENGINE_DECLARED_H
#define ECUIO_REQUEST_ENGINE_DECLARED_H

#include "request_engine_session.h"

#include <cstdint>

bool ecuio_engine_declared_wanted(const ecuio_engine_channel& ch);

void ecuio_engine_declared_let_go(ecuio_engine_channel& ch);

/* Channel c's declared session follows what is read on it: asked when a
 * signal on it is, given up when none is (an entered one leaves by
 * ecuio_engine_declared_leave_due). A refusal stands; the URI's session
 * and a conversation's are their own. */
void ecuio_engine_session_follow(ecuio_request_engine* e, uint32_t c);

/* Channel c's declaration in force when allowed, else let go before
 * anything is sent */
void ecuio_engine_session_allow(ecuio_request_engine* e, uint32_t c,
                                bool allowed);

void ecuio_engine_sessions_follow(ecuio_request_engine* e);

/* Open module c's 10 01 once the last signal on it stops being read,
 * into the one-shot; true when it went there */
bool ecuio_engine_declared_leave_due(ecuio_request_engine* e, uint32_t c);

bool ecuio_engine_obd_leave_due(ecuio_request_engine* e, uint32_t c);

void ecuio_engine_obd_return(ecuio_request_engine* e, uint32_t c,
                             int64_t now_us);

#endif
