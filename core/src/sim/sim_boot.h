#ifndef ECUIO_SIM_BOOT_H
#define ECUIO_SIM_BOOT_H

#include "sim_flash.h"
#include "sim_restart.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

/* every number made up; the counts after on are faults= */
struct ecuio_sim_boot {
    bool on = false;
    uint32_t burst = 20;
    int64_t gap_us = 50000;
    int64_t switch_us = 200000;
    uint32_t p2_ms = 50;
    uint32_t p2star_ms = 5000;
    int64_t early_us = 0;
    uint32_t entry_unanswered = 0;
    uint32_t seed_delay = 0;
    uint32_t busy = 0;
    uint32_t heard = 0;
    int64_t last_us = 0;
    int64_t until_us = 0;
    int64_t entered_us = 0;
    bool lost = false; /* another module's: it heard a bootloader's 10 82 */
    ecuio_sim_restart restart;
    int64_t held_us = -1;
    int64_t left_us = -1;
    int64_t judged_back_us = -1;
    bool stored = false;
};

/* U0100, lost communication with the engine ECU (SAE J2012), confirmed */
constexpr uint32_t ECUIO_SIM_LOST_CODE = 0xC10000;
constexpr uint8_t ECUIO_SIM_LOST_STATUS = 0x09;
constexpr uint32_t ECUIO_SIM_RETURN_CODE = 0xC40200;

namespace ecuio_sim_boot_detail {

inline bool word(const char* text, size_t n, ecuio_sim_boot* out)
{
    using ecuio_sim_flash_detail::number_after;
    uint32_t v = 0;
    if (n == 1 && text[0] == '1') {
        return true;
    }
    if (number_after(text, n, "burst", 1, 10000, &out->burst)) {
        return true;
    }
    if (number_after(text, n, "gap", 1, 1000, &v)) {
        out->gap_us = int64_t{v} * 1000;
        return true;
    }
    if (number_after(text, n, "switch", 0, 10000, &v)) {
        out->switch_us = int64_t{v} * 1000;
        return true;
    }
    if (number_after(text, n, "early", 0, 10000, &v)) {
        out->early_us = int64_t{v} * 1000;
        return true;
    }
    if (n == 9 && std::memcmp(text, "norestart", 9) == 0) {
        out->restart.on = true;
        out->restart.never = true;
        return true;
    }
    if (number_after(text, n, "restart", 0, 60000, &v)) {
        out->restart.on = true;
        out->restart.up_us = int64_t{v} * 1000;
        return true;
    }
    if (number_after(text, n, "keyoff", 0, 60000, &v)) {
        out->restart.on = true;
        out->restart.keyoff = true;
        out->restart.up_us = int64_t{v} * 1000;
        out->restart.down_us = 600000000;
        return true;
    }
    if (number_after(text, n, "down", 1, 60000, &v)) {
        out->restart.down_us = int64_t{v} * 1000;
        return true;
    }
    if (number_after(text, n, "short", 1, 10000, &v)) {
        out->restart.short_us = int64_t{v} * 1000;
        return true;
    }
    return number_after(text, n, "p2", 1, 65535, &out->p2_ms) ||
           (number_after(text, n, "p2star", 10, 655350, &out->p2star_ms) &&
            out->p2star_ms % 10 == 0);
}

} // namespace ecuio_sim_boot_detail

inline bool ecuio_sim_parse_boot(const char* text, size_t len,
                                 ecuio_sim_boot* out)
{
    size_t at = 0;
    while (at <= len) {
        size_t end = at;
        while (end < len && text[end] != ',') {
            ++end;
        }
        if (!ecuio_sim_boot_detail::word(text + at, end - at, out)) {
            return false;
        }
        at = end + 1;
    }
    out->on = true;
    return true;
}

#endif /* ECUIO_SIM_BOOT_H */
