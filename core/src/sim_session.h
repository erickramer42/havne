// File/layer: core/src/sim_session.h | internal, C++17, Qt-free, header-only;
//             no platform headers
// Testing: UNIT: SimEcuTest, SimSecurityTest, SimMemoryTest (test_obd2)
//
// A node's diagnostic session (ADR-0060) and the answer to services 10, 3E
// and 27 (ADR-0066 section 2.7) and to a memory read (sim_memory.h); a
// node's session state hangs here.

#ifndef ECUIO_SIM_SESSION_H
#define ECUIO_SIM_SESSION_H

#include "sim_types.h"
#include "sim_flash.h"
#include "sim_kernel.h"
#include "sim_boot.h"
#include "sim_memory.h"
#include "sim_security.h"
#include "ecuio/plugin.h"
#include <cstdint>
#include <cstring>

/* One node's diagnostic session (ADR-0060): extended since a 10 03 and
 * until S3 of silence, or a 10 01; the ECU's own clock times it. Its
 * security access (ADR-0066 section 2.7) is locked again by each of
 * those and by a 10 03 that enters the session anew. */
struct ecuio_sim_session {
    bool extended = false;
    bool programming = false; /* since a 10 02; never with extended */
    int64_t heard_us = 0; /* the ECU's time of the last request heard */
    ecuio_sim_security security;
    ecuio_sim_memory memory; /* answers where its vin is set */
    ecuio_sim_kernel kernel; /* kernel=: region B through a helper alone */
    ecuio_sim_flash flash;   /* flash=: region B erased and written */
    ecuio_sim_boot boot;
};

static_assert(ECUIO_SIM_MEMORY_REPLY_MAX == ECUIO_SIM_REPLY_MAX,
              "a memory read's longest reply is the sim's");

/* Whether a declared module answers req only in its extended session */
inline bool ecuio_sim_declared_gated(const uint8_t* req, uint32_t len)
{
    return len >= 3 && req[0] == 0x22 && req[1] != 0xF1;
}

/* Whether s is in session (ECUIO_STEP_SESSION_*, or 01 the default) */
inline bool ecuio_sim_session_in(const ecuio_sim_session& s, uint8_t session)
{
    if (session == ECUIO_STEP_SESSION_PROGRAMMING) {
        return s.programming;
    }
    if (session == ECUIO_STEP_SESSION_EXTENDED) {
        return s.extended;
    }
    return session == 0x01 && !s.extended && !s.programming;
}

/* Whether a 23 or a 35 may reach region B, the code: the one judgment
 * both ask, its lock judged after it as region A's is */
inline bool ecuio_sim_memory_code_readable(const ecuio_sim_session& s)
{
    return s.programming;
}

/* Into session (01, 02 or 03): security locked, an upload ended */
inline void ecuio_sim_session_enter(ecuio_sim_session& s, uint8_t session)
{
    s.extended = session == ECUIO_STEP_SESSION_EXTENDED;
    s.programming = session == ECUIO_STEP_SESSION_PROGRAMMING;
    ecuio_sim_security_lock(s.security);
    ecuio_sim_memory_end(s.memory);
    ecuio_sim_kernel_end(s.kernel);
    ecuio_sim_flash_end(s.flash);
    if (session == 0x01) {
        ecuio_sim_flash_restart(s.flash);
    }
}

/* S3 of silence at the ECU's time now_us leaves the extended session,
 * locks its security access and ends an upload */
inline void ecuio_sim_session_lapse(ecuio_sim_session& s, int64_t now_us)
{
    if ((s.extended || s.programming) &&
        now_us - s.heard_us >= ECUIO_SIM_S3_US) {
        ecuio_sim_session_enter(s, 0x01);
    }
}

/* A functional request a node with memory (programs) takes, unanswered:
 * 10 82 into the programming session, 3E 80 keeping a session; true when
 * it was one of the two */
inline bool ecuio_sim_session_functional(ecuio_sim_session& s, bool programs,
                                         int64_t now_us, const uint8_t* req,
                                         uint32_t len)
{
    if (!programs || len != 2 ||
        !((req[0] == 0x10 && req[1] == 0x82) ||
          (req[0] == 0x3E && req[1] == 0x80))) {
        return false;
    }
    ecuio_sim_session_lapse(s, now_us);
    ecuio_sim_boot& w = s.boot;
    if (req[0] == 0x10 && !s.programming && w.on) {
        w.heard =
            w.heard != 0 && now_us - w.last_us < w.gap_us ? w.heard + 1 : 1;
        w.last_us = now_us;
    }
    if (req[0] == 0x10 && !s.programming && (!w.on || w.heard >= w.burst)) {
        ecuio_sim_session_enter(s, ECUIO_STEP_SESSION_PROGRAMMING);
        w.heard = 0;
        w.until_us = w.on && w.switch_us != 0 ? now_us + w.switch_us : 0;
    }
    if (s.extended || s.programming) {
        s.heard_us = now_us;
    }
    return true;
}

/* A bare 23 or 35 to region B while a helper is wanted and not running */
inline bool ecuio_sim_kernel_withholds(const ecuio_sim_session& s,
                                       const uint8_t* req, uint32_t len)
{
    return s.kernel.on && !s.kernel.running && s.programming &&
           s.security.unlocked != 0 && ecuio_sim_memory_asks_code(req, len);
}

/* A part-written module's bootloader, in programming, under bootid */
inline uint32_t ecuio_sim_boot_ident(const ecuio_sim_session& s,
                                     const uint8_t* req, uint32_t len,
                                     uint8_t* out)
{
    const ecuio_sim_flash& f = s.flash;
    if (!f.on || !f.boot || !f.faults.bootid || !s.programming || len != 3 ||
        req[0] != 0x22 || ((req[1] << 8) | req[2]) != ECUIO_SIM_HARDWARE_DID) {
        return 0;
    }
    out[0] = 0x62;
    out[1] = req[1];
    out[2] = req[2];
    std::memcpy(out + 3, ECUIO_SIM_HARDWARE_TEXT, ECUIO_SIM_IDENT_BYTES);
    return 3 + ECUIO_SIM_IDENT_BYTES;
}

/* S3's lapse and the request heard, then flash='s pending, bootloader and
 * lock, each a 3-byte refusal; the answer's length, 0 for none */
inline uint32_t ecuio_sim_session_hears(ecuio_sim_session& s, bool secured,
                                        int64_t now_us, const uint8_t* req,
                                        uint32_t len, uint8_t* out,
                                        bool* handled)
{
    using ecuio_sim_detail::refuse;
    ecuio_sim_session_lapse(s, now_us);
    s.heard_us = now_us;
    uint8_t nrc = 0;
    if (s.memory.vin == nullptr || len == 0) {
        return 0;
    }
    const uint32_t boot = ecuio_sim_boot_ident(s, req, len, out);
    if (boot != 0) {
        *handled = true;
        return boot;
    }
    if (ecuio_sim_flash_pending(s.flash, now_us)) {
        nrc = ECUIO_SIM_NRC_PENDING;
    } else if (ecuio_sim_flash_withholds(s.flash, req, len)) {
        nrc = ECUIO_SIM_NRC_NOT_SUPPORTED;
    } else if (secured && len == 2 && req[0] == 0x27 &&
               (req[1] & 0x01) != 0 && s.flash.on && s.flash.faults.locked &&
               (s.extended || s.programming)) {
        nrc = ECUIO_SIM_NRC_ATTEMPTS;
    }
    if (nrc == 0) {
        return 0;
    }
    *handled = true;
    return refuse(req[0], nrc, out);
}

/* A clear's answer: 04, or 14 FF FF FF, forgets the lost code */
inline uint32_t ecuio_sim_boot_clear(ecuio_sim_boot& w, const uint8_t* req,
                                     uint32_t len, bool functional,
                                     uint8_t* out, bool* handled)
{
    const bool obd = len == 1 && req[0] == 0x04;
    const bool all = len == 4 && req[0] == 0x14 && req[1] == 0xFF &&
                     req[2] == 0xFF && req[3] == 0xFF;
    *handled = obd || all;
    if (!*handled) {
        return 0;
    }
    w.lost = false;
    if (functional) {
        return 0;
    }
    out[0] = obd ? 0x44 : 0x54;
    return 1;
}

/* handled with 0: a request dropped mid-switch */
inline uint32_t ecuio_sim_boot_answer(ecuio_sim_session& s, int64_t now_us,
                                      const uint8_t* req, uint32_t len,
                                      uint8_t* out, bool* handled)
{
    using namespace ecuio_sim_detail;
    ecuio_sim_boot& w = s.boot;
    *handled = true;
    if (w.until_us != 0 && now_us < w.until_us) {
        return 0;
    }
    if (len == 0) {
        *handled = false;
        return 0;
    }
    if (req[0] == 0x27 && len == 2 && (req[1] & 1) != 0 &&
        (w.seed_delay > 0 ||
         (w.on && s.programming && now_us - w.entered_us < w.early_us))) {
        w.seed_delay -= w.seed_delay > 0 ? 1 : 0;
        return refuse(0x27, 0x37, out);
    }
    if (s.programming && w.busy > 0 && req[0] != 0x3E && req[0] != 0x27 &&
        req[0] != 0x10) {
        --w.busy;
        return refuse(req[0], 0x21, out);
    }
    if (w.on && s.programming && req[0] == 0x22) {
        return refuse(0x22, 0x31, out);
    }
    if (w.on && s.programming && len >= 4 && req[0] == 0x31 && req[1] == 0x01 &&
        !ecuio_sim_kernel_service(s.kernel, req) &&
        !ecuio_sim_flash_service(s.flash, req, len)) {
        out[0] = 0x71;
        out[1] = 0x01;
        out[2] = req[2];
        out[3] = req[3];
        return 4;
    }
    if (w.on && len > 0 && req[0] == 0x14) {
        if (const uint32_t n =
                ecuio_sim_boot_clear(w, req, len, false, out, handled);
            *handled) {
            return n;
        }
    }
    *handled = false;
    return 0;
}

inline uint32_t ecuio_sim_session_control(ecuio_sim_session& s,
                                          bool has_extended, bool programs,
                                          int64_t now_us, const uint8_t* req,
                                          uint32_t len, uint8_t* out)
{
    using namespace ecuio_sim_detail;
    if (len != 2) {
        return refuse(req[0], 0x13, out);
    }
    if (req[0] == 0x11) {
        if (req[1] != 0x01) {
            return refuse(0x11, 0x12, out);
        }
        ecuio_sim_session_enter(s, 0x01);
        out[0] = 0x51;
        out[1] = 0x01;
        return 2;
    }
    if (req[0] == 0x3E) {
        if (req[1] == 0x80) {
            return 0;
        }
        if (req[1] != 0x00) {
            return refuse(0x3E, 0x12, out);
        }
        out[0] = 0x7E;
        out[1] = 0x00;
        return 2;
    }
    if (req[1] == 0x02 && programs && s.boot.on && !s.programming) {
        return refuse(0x10, 0x22, out);
    }
    if (req[1] == 0x02 && programs && s.boot.entry_unanswered > 0) {
        --s.boot.entry_unanswered;
        ecuio_sim_session_enter(s, req[1]);
        return 0;
    }
    if (req[1] == 0x01 || (req[1] == 0x03 && has_extended) ||
        (req[1] == 0x02 && programs)) {
        ecuio_sim_session_enter(s, req[1]);
        s.boot.entered_us = now_us;
        const uint32_t p2 = s.boot.p2_ms;
        const uint32_t star = s.boot.p2star_ms / 10;
        const uint8_t ok[6] = {0x50,
                               req[1],
                               static_cast<uint8_t>(p2 >> 8),
                               static_cast<uint8_t>(p2),
                               static_cast<uint8_t>(star >> 8),
                               static_cast<uint8_t>(star)};
        std::memcpy(out, ok, sizeof ok);
        return sizeof ok;
    }
    return refuse(0x10, 0x12, out);
}

/* A physical request at the ECU's time now_us: S3 lapses the session
 * first, then the request counts as heard. Services 10 and 3E are
 * answered here (handled true; the length, 0 for none): 10 03 enters the
 * extended session when has_extended (else 7F 10 12), 10 01 leaves it,
 * any other 10 is 7F 10 12; a node with memory too enters the
 * programming session on 10 02 from any session, and answers 11 01 51 01
 * into the default session (any other 11 7F 11 12); 3E 00 is 7E 00, 3E 80 is silent, any other
 * 3E 7F 3E 12; a wrong length 7F <service> 13. A node with security
 * access (has_security, an extended session too) answers 27 here
 * (sim_security.h), every session entered or left locks it, and any
 * other request comes between a strict one's seed and its key. A node
 * with memory (memory.vin set) answers a memory read and an upload here
 * too (sim_memory.h), out ECUIO_SIM_REPLY_MAX bytes; a session entered,
 * left or lapsed ends an upload. Another service:
 * handled false, the caller's answer. A functional request
 * never reaches this: session control and security access to 0x7DF go
 * unanswered and change nothing. */
inline uint32_t ecuio_sim_session_answer(ecuio_sim_session& s,
                                         bool has_extended, bool has_security,
                                         int64_t now_us, const uint8_t* req,
                                         uint32_t len, uint8_t* out,
                                         bool* handled)
{
    using namespace ecuio_sim_detail;
    if (const uint32_t n =
            ecuio_sim_boot_answer(s, now_us, req, len, out, handled);
        *handled) {
        return n;
    }
    if (const uint32_t n = ecuio_sim_session_hears(
            s, has_extended && has_security, now_us, req, len, out, handled)) {
        return n;
    }
    if (has_extended && has_security && len > 0 && req[0] == 0x27) {
        *handled = true;
        return ecuio_sim_security_answer(
            s.security, s.extended || s.programming, s.security.delay_us,
            now_us, req, len, out);
    }
    ecuio_sim_security_between(s.security);
    if (s.kernel.running && s.kernel.faults.silent) {
        *handled = true;
        return 0;
    }
    if (s.memory.vin != nullptr && ecuio_sim_flash_service(s.flash, req, len)) {
        *handled = true;
        return ecuio_sim_flash_answer(s.flash, s.memory, s.security,
                                      s.programming, req, len, out);
    }
    if (s.memory.vin != nullptr && len > 0 &&
        ecuio_sim_kernel_service(s.kernel, req)) {
        *handled = true;
        return ecuio_sim_kernel_answer(s.kernel, s.security, s.programming, req,
                                       len, out);
    }
    if (s.memory.vin != nullptr && len > 0 &&
        ecuio_sim_memory_service(req[0])) {
        *handled = true;
        if (ecuio_sim_kernel_withholds(s, req, len)) {
            return refuse(req[0], ECUIO_SIM_NRC_SESSION, out);
        }
        const uint32_t n = ecuio_sim_memory_answer(
            s.memory, s.security, s.extended || s.programming, req, len, out,
            ecuio_sim_memory_code_readable(s));
        if (req[0] == 0x37 && n == 1 && out[0] == 0x77) {
            ecuio_sim_kernel_upload_done(s.kernel);
        }
        return n;
    }
    const bool programs = has_extended && s.memory.vin != nullptr;
    *handled = len > 0 && (req[0] == 0x10 || req[0] == 0x3E ||
                           (req[0] == 0x11 && programs));
    if (!*handled) {
        return 0;
    }
    return ecuio_sim_session_control(s, has_extended, programs, now_us, req,
                                     len, out);
}

#endif /* ECUIO_SIM_SESSION_H */
