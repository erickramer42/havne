#ifndef ECUIO_SURROGATE_TEST_H
#define ECUIO_SURROGATE_TEST_H

#include "ecuio/surrogate_protocol.h"

#include <stddef.h>
#include <stdint.h>

#ifdef ECUIO_TEST_SEAMS
void sur_test_read_knobs(uint32_t* fingerprint);
size_t sur_test_first_read(size_t want);
bool sur_test_skew(uint32_t opcode, ecuio_sur_response_t* resp);
bool sur_test_reply_twice(uint32_t opcode);
void sur_test_inject(const ecuio_sur_request_t& req, ecuio_sur_response_t* resp);
#else
inline void sur_test_read_knobs(uint32_t*) {}
inline size_t sur_test_first_read(size_t want) { return want; }
inline bool sur_test_skew(uint32_t, ecuio_sur_response_t*)
{
    return false;
}
inline bool sur_test_reply_twice(uint32_t) { return false; }
#endif

#endif
