// File/layer: core/src/access_cut.h | C++17, Qt-free, pure, header-only
// Testing: UNIT: AccessCutTest (test_core)
//
// A security access's seed and key kept out of every capture (ADR-0066):
// a PDU of service 27 or its answer 67 keeps its service and
// sub-function, the bytes after them are zeroed, and the capture's line
// says their length, and their SHA-256 when they are long enough that
// trying each would not find them. A module's memory is kept out the same
// way (ADR-0066 section 4), or a capture running beside a dump would be a
// second copy of it: a read's answer 63 keeps its service, a transfer's
// answer 76 and a download's block 36 their service and block counter. The recorder's frames, the
// ELM327 wire log and the J2534 surrogate's session log share it; nothing
// here allocates, so a worker and the surrogate's child may call it.

#ifndef ECUIO_ACCESS_CUT_H
#define ECUIO_ACCESS_CUT_H

#include "bounded_text.h"
#include "hex.h"
#include "sha256.h"

#include "ecuio/core.h"

#include <cstddef>
#include <cstdint>

/* The bytes a cut PDU keeps: its service and sub-function */
constexpr size_t ECUIO_ACCESS_KEPT = 2;
constexpr size_t ECUIO_CUT_HASH_MIN = 16;
/* Room for the words of ecuio_access_cut_text, terminated */
constexpr size_t ECUIO_ACCESS_CUT_TEXT = 96;

/* Whether pdu (len bytes) is a security access's with bytes to cut */
inline bool ecuio_access_cut(const uint8_t* pdu, size_t len)
{
    return len > ECUIO_ACCESS_KEPT && (pdu[0] == 0x27 || pdu[0] == 0x67);
}

/* Whether sid asks for a module's memory: read memory by address, and a
 * transfer's block */
constexpr bool ecuio_memory_request(uint8_t sid)
{
    return sid == 0x23 || sid == 0x36;
}

constexpr uint8_t ECUIO_KLINE_SIGNIN_SID = 0x31;

constexpr bool ecuio_kline_frame(uint32_t id, uint32_t flags)
{
    return (flags & ECUIO_FRAME_FLAG_KLINE) != 0 ||
           (id & ECUIO_KLINE_KEY_TAG) != 0;
}

constexpr bool ecuio_kline_agrees(uint32_t id, uint32_t flags)
{
    return (flags & ECUIO_FRAME_FLAG_KLINE) != 0
               ? (id & ~(ECUIO_KLINE_KEY_TAG | ECUIO_KLINE_KEY_TX_BIT |
                         0xFFu)) == 0 &&
                     (id & ECUIO_KLINE_KEY_TAG) != 0
               : (id & ECUIO_KLINE_KEY_TAG) == 0;
}

inline size_t ecuio_kline_kept(uint8_t sid, bool marked)
{
    if (sid == 0x27 || sid == 0x67) {
        return ECUIO_ACCESS_KEPT;
    }
    if (sid == 0x63 || sid == 0x76 || sid == 0x36) {
        return 1;
    }
    if (!marked) {
        return 0;
    }
    return sid == ECUIO_KLINE_SIGNIN_SID ? ECUIO_ACCESS_KEPT : 1;
}

/* How many of pdu's first bytes a capture keeps, 0 for a PDU it keeps
 * whole: a security access's two, a 63's one, a 76's two, each only with
 * bytes after them */
inline size_t ecuio_capture_kept(const uint8_t* pdu, size_t len,
                                 uint32_t flags = 0)
{
    if (len == 0) {
        return 0;
    }
    size_t kept = 0;
    if ((flags & ECUIO_FRAME_FLAG_KLINE) != 0) {
        kept = ecuio_kline_kept(
            pdu[0], (flags & ECUIO_FRAME_FLAG_ACCESS_CUT) != 0);
    } else if (pdu[0] == 0x63) {
        kept = 1;
    } else if (pdu[0] == 0x76 || pdu[0] == 0x36 || pdu[0] == 0x27 ||
               pdu[0] == 0x67) {
        kept = ECUIO_ACCESS_KEPT;
    }
    return len > kept ? kept : 0;
}

/* Memory gets no hash: a short chunk's would give its bytes to a search */
constexpr bool ecuio_capture_hashed(uint8_t sid)
{
    return sid == 0x27 || sid == 0x67;
}

/* cap is at least ECUIO_ACCESS_CUT_TEXT */
inline void ecuio_capture_cut_text(const uint8_t* pdu, size_t len, size_t kept,
                                   char* out, size_t cap)
{
    const size_t cut = len > kept ? len - kept : 0;
    size_t at = 0;
    ecuio_append_text(out, cap, at, "%lu bytes cut",
                      static_cast<unsigned long>(cut));
    if (len == 0 || !ecuio_capture_hashed(pdu[0]) || cut < ECUIO_CUT_HASH_MIN ||
        at + 1 >= cap) {
        return;
    }
    ecuio_sha256::hasher h;
    h.add(pdu + (len > kept ? kept : len), cut);
    uint8_t digest[32];
    h.finish(digest);
    ecuio_append_text(out, cap, at, ", SHA-256 ");
    for (size_t i = 0; i < sizeof digest && at + 2 < cap; ++i) {
        ecuio_append_text(out, cap, at, "%02x", digest[i]);
    }
}

/* The same of a security access's bytes after its sub-function */
inline void ecuio_access_cut_text(const uint8_t* pdu, size_t len, char* out,
                                  size_t cap)
{
    ecuio_capture_cut_text(pdu, len, ECUIO_ACCESS_KEPT, out, cap);
}

inline bool ecuio_line_long_cut(const char* line, size_t len)
{
    size_t digits = 0;
    for (size_t i = 0; i < len; ++i) {
        digits += ecuio_hex::value(line[i]) >= 0 ? 1 : 0;
    }
    return digits / 2 >= ECUIO_ACCESS_KEPT + ECUIO_CUT_HASH_MIN;
}

#endif /* ECUIO_ACCESS_CUT_H */
