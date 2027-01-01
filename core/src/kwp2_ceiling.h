#ifndef ECUIO_KWP2_CEILING_H
#define ECUIO_KWP2_CEILING_H

#include "tier2_ceiling.h"
#include "tier3_ceiling.h"

#include <cstdint>

constexpr uint8_t kKwpDefaultSession = 0x81;
constexpr uint8_t kKwpPlanSession = 0x85;

constexpr bool ecuio_kwp_session_byte_ok(uint8_t stated)
{
    return stated != 0x00 && stated != kKwpDefaultSession &&
           stated != kKwpPlanSession;
}

constexpr bool ecuio_kwp2_allowed(uint8_t sid, uint8_t sub, uint8_t session)
{
    switch (sid) {
    case 0x1A:
    case 0x21:
    case 0x22:
    case 0x18:
    case 0x17:
    case 0x12:
    case 0x13:
    case 0x2C:
        return true;
    case 0x27:
        return sub >= 0x01 && sub <= 0x7E;
    case 0x3E:
        return sub == 0x00 || sub == 0x01;
    case 0x10:
        return sub == kKwpDefaultSession ||
               (ecuio_kwp_session_byte_ok(session) && sub == session);
    default:
        return false;
    }
}

constexpr bool ecuio_kwp_2c_mode_allowed(uint8_t mode)
{
    return mode == 0x01 || mode == 0x02 || mode == 0x04;
}

constexpr bool ecuio_kwp_core_alone(uint8_t sid)
{
    return sid == 0x81 || sid == 0x82 || sid == 0x14;
}

constexpr bool ecuio_kwp_never(uint8_t sid)
{
    return sid == 0x33 || sid == 0x34 || sid == 0x2E || sid == 0x2F ||
           sid == 0x30 || sid == 0x32 || sid == 0x38 || sid == 0x3B ||
           sid == 0x3D || sid == 0x31 || (sid >= 0xA0 && sid <= 0xBF);
}

constexpr uint8_t kKwpProbes[] = {0x00, 0x01, 0x02, 0x03, 0x7E, 0x7F,
                                  0x80, 0x81, 0x85, 0x86, 0xFF};

constexpr unsigned ecuio_kwp2_count(uint8_t sid, uint8_t session)
{
    unsigned n = 0;
    for (unsigned sub = 0; sub <= 0xFF; ++sub) {
        n += ecuio_kwp2_allowed(sid, static_cast<uint8_t>(sub), session) ? 1u
                                                                         : 0u;
    }
    return n;
}

constexpr bool ecuio_kwp2_ceiling_holds()
{
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        const uint8_t s = static_cast<uint8_t>(sid);
        const bool listed = s == 0x1A || s == 0x21 || s == 0x22 || s == 0x18 ||
                            s == 0x17 || s == 0x12 || s == 0x13 || s == 0x2C ||
                            s == 0x27 || s == 0x3E || s == 0x10;
        for (const uint8_t b : kKwpProbes) {
            const uint8_t states[] = {0x00, 0x86, b};
            for (const uint8_t stated : states) {
                if (stated == b && s != 0x10) {
                    continue;
                }
                const bool on = ecuio_kwp2_allowed(s, b, stated);
                if (on && (!listed || ecuio_kwp_never(s) ||
                           ecuio_kwp_core_alone(s))) {
                    return false;
                }
                if (s == 0x10 && on &&
                    (b == kKwpPlanSession || (b == 0x03 && stated != b))) {
                    return false;
                }
            }
        }
    }
    return ecuio_kwp2_count(0x10, 0x00) == 1 &&
           ecuio_kwp2_count(0x10, 0x86) == 2 &&
           ecuio_kwp2_count(0x10, kKwpPlanSession) == 1 &&
           ecuio_kwp2_count(0x27, 0x00) == 126 &&
           ecuio_kwp2_count(0x3E, 0x00) == 2 &&
           ecuio_kwp2_count(0x2C, 0x00) == 256 &&
           ecuio_kwp2_count(0x21, 0x00) == 256;
}

constexpr bool ecuio_kwp2_holds_tier2_levels()
{
    for (unsigned sub = 0; sub <= 0xFF; ++sub) {
        const auto b = static_cast<uint8_t>(sub);
        if (ecuio_tier2_allowed(0x27, b) && !ecuio_kwp2_allowed(0x27, b, 0)) {
            return false;
        }
    }
    return true;
}

static_assert(ecuio_kwp2_holds_tier2_levels(),
              "kwp2: every 27 a level passes by tier 2's is on kwp2's list");

static_assert(
    ecuio_kwp2_ceiling_holds() && ecuio_kwp2_allowed(0x21, 0x01, 0) &&
        ecuio_kwp2_allowed(0x1A, 0x9B, 0) && ecuio_kwp2_allowed(0x10, 0x86, 0x86) &&
        !ecuio_kwp2_allowed(0x10, 0x86, 0x00) &&
        !ecuio_kwp2_allowed(0x10, 0x85, 0x85) &&
        !ecuio_kwp2_allowed(0x31, 0x01, 0) && !ecuio_kwp2_allowed(0x14, 0xFF, 0) &&
        !ecuio_kwp2_allowed(0x19, 0x02, 0) && !ecuio_kwp2_allowed(0x2A, 0x01, 0) &&
        !ecuio_kwp2_allowed(0x23, 0x00, 0) && !ecuio_kwp2_allowed(0x35, 0x00, 0) &&
        !ecuio_kwp2_allowed(0x83, 0x03, 0) && !ecuio_kwp2_allowed(0x27, 0x80, 0) &&
        ecuio_kwp_2c_mode_allowed(0x01) && ecuio_kwp_2c_mode_allowed(0x02) &&
        ecuio_kwp_2c_mode_allowed(0x04) && !ecuio_kwp_2c_mode_allowed(0x03) &&
        !ecuio_tier2_allowed(0x21, 0x01) && !ecuio_tier2_allowed(0x1A, 0x9B) &&
        !ecuio_tier2_allowed(0x18, 0x00) && !ecuio_tier2_allowed(0x10, 0x81) &&
        ecuio_tier2_allowed(0x10, 0x03) && !ecuio_kwp2_allowed(0x10, 0x03, 0),
    "kwp2: 1A 21 22 18 17 12 13 2C 27 3E and 10 81 or the stated byte, its "
    "own list and no widening of tier 2's");

#endif
