#ifndef ECUIO_KWP3_CEILING_H
#define ECUIO_KWP3_CEILING_H

#include "kwp2_ceiling.h"

#include <cstddef>
#include <cstdint>

constexpr bool ecuio_kwp3_read_allowed(uint8_t sid, uint8_t sub)
{
    switch (sid) {
    case 0x23:
    case 0x35:
    case 0x36:
    case 0x37:
        return true;
    case 0x10:
        return sub == kKwpPlanSession;
    case 0x83:
        return sub == 0x01 || sub == 0x03;
    case 0x11:
        return sub == 0x01;
    default:
        return false;
    }
}

constexpr size_t kKwpTimingBytes = 5;

constexpr bool ecuio_kwp3_timing_fits(uint8_t sub, size_t request_bytes)
{
    return (sub == 0x03 && request_bytes == 2 + kKwpTimingBytes) ||
           (sub == 0x01 && request_bytes == 2);
}

constexpr bool ecuio_kwp3_read_ceiling_holds()
{
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        const uint8_t s = static_cast<uint8_t>(sid);
        const bool listed = s == 0x23 || s == 0x35 || s == 0x36 ||
                            s == 0x37 || s == 0x10 || s == 0x83 || s == 0x11;
        for (const uint8_t b : kKwpProbes) {
            if (!ecuio_kwp3_read_allowed(s, b)) {
                continue;
            }
            if (!listed || ecuio_kwp_never(s) || ecuio_kwp_core_alone(s) ||
                ecuio_kwp2_allowed(s, b, 0x00) ||
                ecuio_kwp2_allowed(s, b, 0x86)) {
                return false;
            }
        }
    }
    unsigned narrow = 0;
    for (unsigned sub = 0; sub <= 0xFF; ++sub) {
        const uint8_t b = static_cast<uint8_t>(sub);
        narrow += ecuio_kwp3_read_allowed(0x10, b) ? 1u : 0u;
        narrow += ecuio_kwp3_read_allowed(0x83, b) ? 1u : 0u;
        narrow += ecuio_kwp3_read_allowed(0x11, b) ? 1u : 0u;
    }
    return narrow == 4;
}

static_assert(ecuio_kwp3_read_ceiling_holds() &&
                  ecuio_kwp3_read_allowed(0x10, 0x85) &&
                  ecuio_kwp3_read_allowed(0x83, 0x03) &&
                  ecuio_kwp3_read_allowed(0x11, 0x01) &&
                  !ecuio_kwp3_read_allowed(0x11, 0x02) &&
                  !ecuio_kwp3_read_allowed(0x83, 0x02) &&
                  !ecuio_kwp3_read_allowed(0x31, 0x01) &&
                  !ecuio_kwp3_read_allowed(0x34, 0x00) &&
                  !ecuio_kwp3_read_allowed(0x33, 0x00) &&
                  !ecuio_kwp3_read_allowed(0x14, 0xFF) &&
                  !ecuio_kwp3_read_allowed(0x3D, 0x00) &&
                  !ecuio_kwp3_read_allowed(0x10, 0x81) &&
                  ecuio_kwp3_timing_fits(0x03, 7) &&
                  !ecuio_kwp3_timing_fits(0x03, 6) &&
                  !ecuio_kwp3_timing_fits(0x03, 8) &&
                  !ecuio_tier3_read_allowed(0x10, 0x85) &&
                  !ecuio_tier3_read_allowed(0x83, 0x03) &&
                  !ecuio_tier3_read_allowed(0x11, 0x01),
              "kwp3's read half: 10 85, 23, 35, 36, 37, 83 01, 83 03 and "
              "11 01, its own list and no widening of tier 3's");

#endif
