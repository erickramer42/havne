#ifndef ECUIO_SIM_KLINE_H
#define ECUIO_SIM_KLINE_H

#include "sim_flash.h"
#include "sim_memory.h"
#include "sim_security.h"
#include "sim_types.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

constexpr uint8_t ECUIO_SIM_KLINE_ERASE = 0xE0;
constexpr uint8_t ECUIO_SIM_KLINE_CHECK = 0xE1;
constexpr uint8_t ECUIO_SIM_KLINE_PASSED = 0x00;
constexpr uint8_t ECUIO_SIM_KLINE_FAILED = 0x01;
constexpr uint8_t ECUIO_SIM_KLINE_ID_HARDWARE = 0x91;
constexpr uint8_t ECUIO_SIM_KLINE_ID_SOFTWARE = 0x94;
constexpr uint8_t ECUIO_SIM_KLINE_ID_STATUS = 0x9B;
constexpr uint8_t ECUIO_SIM_KLINE_BLOCK = 0x40;
constexpr uint32_t ECUIO_SIM_KLINE_REPLY_MAX = 256;
constexpr uint8_t ECUIO_SIM_KLINE_NRC_BUSY = 0x21;
constexpr uint8_t ECUIO_SIM_KLINE_NRC_RUNNING = 0x23;
constexpr uint8_t ECUIO_SIM_KLINE_NRC_MODE = 0x80;

struct ecuio_sim_kline_config {
    bool boot = false;
    bool block_counts_sid = false;
    uint8_t block = ECUIO_SIM_KLINE_BLOCK;
    uint32_t erase_polls = 0;
    uint32_t boot_erased = ECUIO_SIM_FLASH_SECTORS;
};

struct ecuio_sim_kline {
    bool on = false;
    ecuio_sim_kline_config config;
    std::vector<uint8_t> code;
    ecuio_sim_sector sectors[ECUIO_SIM_FLASH_SECTORS] = {};
    bool touched[ECUIO_SIM_FLASH_SECTORS] = {};
    ecuio_sim_security security;
    bool programming = false;
    bool running = true;
    bool valid = true;
    uint8_t rate = 0;
    bool downloading = false;
    uint32_t open_from = 0;
    uint32_t cursor = 0;
    uint32_t left = 0;
    uint32_t first_sector = 0;
    uint32_t last_sector = 0;
    bool erasing = false;
    uint32_t erase_at = 0;
    uint32_t polls_left = 0;
    int64_t heard_us = 0;
    bool boot_struck = false;
    uint32_t erases = 0;
    uint32_t downloads = 0;
    uint32_t blocks = 0;
    uint32_t checks = 0;
    uint32_t resets = 0;
};

inline bool ecuio_sim_kline_arm(ecuio_sim_kline& k,
                                const ecuio_sim_kline_config& config)
{
    k = ecuio_sim_kline{};
    k.config = config;
    k.security.strict = true;
    k.running = !config.boot;
    k.valid = !config.boot;
    try {
        k.code.resize(ECUIO_SIM_MEMORY_CODE_BYTES);
    } catch (...) {
        return false;
    }
    k.on = true;
    for (uint32_t i = 0; i < ECUIO_SIM_MEMORY_CODE_BYTES; ++i) {
        k.code[i] = ecuio_sim_memory_fill(ECUIO_SIM_MEMORY_CODE_ADDRESS + i);
    }
    const uint32_t first = config.boot_erased;
    if (config.boot && first < ECUIO_SIM_FLASH_SECTORS) {
        k.sectors[first] = ecuio_sim_sector::erased;
        std::memset(k.code.data() +
                        size_t{first} * ECUIO_SIM_FLASH_SECTOR_BYTES,
                    0xFF, ECUIO_SIM_FLASH_SECTOR_BYTES);
    }
    return true;
}

namespace ecuio_sim_kline_detail {

using ecuio_sim_memory_detail::refuse;

inline uint32_t three(const uint8_t* p)
{
    return (uint32_t{p[0]} << 16) | (uint32_t{p[1]} << 8) | p[2];
}

inline void end_session(ecuio_sim_kline& k)
{
    ecuio_sim_security_lock(k.security);
    k.programming = false;
    k.rate = 0;
    k.downloading = false;
    k.left = 0;
}

inline void restart(ecuio_sim_kline& k)
{
    end_session(k);
    k.erasing = false;
    k.running = k.valid;
}

inline uint32_t gate(const ecuio_sim_kline& k, uint8_t sid, uint8_t* out)
{
    if (!k.programming) {
        return refuse(sid, ECUIO_SIM_KLINE_NRC_MODE, out);
    }
    if (k.security.unlocked == 0) {
        return refuse(sid, ECUIO_SIM_NRC_DENIED, out);
    }
    return 0;
}

inline bool reaches_boot(uint32_t first, uint32_t last)
{
    return first < ECUIO_SIM_FLASH_BOOT_ADDRESS + ECUIO_SIM_FLASH_BOOT_BYTES &&
           ECUIO_SIM_FLASH_BOOT_ADDRESS <= last;
}

inline bool in_code(uint32_t first, uint32_t last)
{
    return first >= ECUIO_SIM_MEMORY_CODE_ADDRESS && first <= last &&
           last - ECUIO_SIM_MEMORY_CODE_ADDRESS < ECUIO_SIM_MEMORY_CODE_BYTES;
}

inline bool named(ecuio_sim_kline& k, uint32_t first, uint32_t last)
{
    if (in_code(first, last)) {
        return true;
    }
    k.boot_struck = k.boot_struck || reaches_boot(first, last);
    return false;
}

inline uint32_t session(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                        uint8_t* out)
{
    if (len < 2 || len > 3) {
        return refuse(0x10, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[1] == 0x81) {
        if (len != 2) {
            return refuse(0x10, ECUIO_SIM_NRC_LENGTH, out);
        }
        end_session(k);
    } else if (req[1] == 0x85) {
        end_session(k);
        k.running = false;
        k.programming = true;
        k.rate = len == 3 ? req[2] : 0;
    } else {
        return refuse(0x10, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    out[0] = 0x50;
    out[1] = req[1];
    return 2;
}

inline uint32_t security(ecuio_sim_kline& k, int64_t now_us, const uint8_t* req,
                         uint32_t len, uint8_t* out)
{
    if (!k.programming) {
        return refuse(0x27, ECUIO_SIM_KLINE_NRC_MODE, out);
    }
    if (len < 2 || req[1] < 1 || req[1] > 2) {
        return refuse(
            0x27, len < 2 ? ECUIO_SIM_NRC_LENGTH : ECUIO_SIM_NRC_SUBFUNCTION,
            out);
    }
    return ecuio_sim_security_answer(k.security, true, k.security.delay_us,
                                     now_us, req, len, out);
}

inline void erase_done(ecuio_sim_kline& k)
{
    const uint32_t i = k.erase_at / ECUIO_SIM_FLASH_SECTOR_BYTES;
    k.sectors[i] = ecuio_sim_sector::erased;
    k.touched[i] = false;
    std::memset(k.code.data() + k.erase_at, 0xFF, ECUIO_SIM_FLASH_SECTOR_BYTES);
}

inline uint32_t erase(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                      uint8_t* out)
{
    if (len != 8) {
        return refuse(0x31, ECUIO_SIM_NRC_LENGTH, out);
    }
    const uint32_t first = three(req + 2);
    const uint32_t last = three(req + 5);
    const bool one = first % ECUIO_SIM_FLASH_SECTOR_BYTES == 0 &&
                     last == first + ECUIO_SIM_FLASH_SECTOR_BYTES - 1;
    if (!named(k, first, last) || !one) {
        return refuse(0x31, ECUIO_SIM_NRC_RANGE, out);
    }
    if (k.downloading) {
        return refuse(0x31, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    const uint32_t at = first - ECUIO_SIM_MEMORY_CODE_ADDRESS;
    ++k.erases;
    k.valid = false;
    k.erase_at = at;
    k.erasing = k.config.erase_polls != 0;
    k.polls_left = k.config.erase_polls;
    if (!k.erasing) {
        erase_done(k);
    }
    out[0] = 0x71;
    out[1] = ECUIO_SIM_KLINE_ERASE;
    return 2;
}

inline uint32_t check(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                      uint8_t* out)
{
    if (len != 12) {
        return refuse(0x31, ECUIO_SIM_NRC_LENGTH, out);
    }
    const uint32_t first = three(req + 2);
    const uint32_t last = three(req + 5);
    if (!named(k, first, last) || first != ECUIO_SIM_MEMORY_CODE_ADDRESS ||
        last !=
            ECUIO_SIM_MEMORY_CODE_ADDRESS + ECUIO_SIM_MEMORY_CODE_BYTES - 1) {
        return refuse(0x31, ECUIO_SIM_NRC_RANGE, out);
    }
    if (k.downloading) {
        return refuse(0x31, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    uint32_t sum = 0;
    for (uint32_t a = first; a <= last; ++a) {
        sum += k.code[a - ECUIO_SIM_MEMORY_CODE_ADDRESS];
    }
    const uint32_t want = (uint32_t{req[8]} << 24) | (uint32_t{req[9]} << 16) |
                          (uint32_t{req[10]} << 8) | req[11];
    bool whole = true;
    for (const ecuio_sim_sector s : k.sectors) {
        whole = whole && s != ecuio_sim_sector::erased;
    }
    ++k.checks;
    k.valid = whole && sum == want;
    out[0] = 0x71;
    out[1] = ECUIO_SIM_KLINE_CHECK;
    out[2] = k.valid ? ECUIO_SIM_KLINE_PASSED : ECUIO_SIM_KLINE_FAILED;
    return 3;
}

inline uint32_t routine(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                        uint8_t* out)
{
    if (len < 2) {
        return refuse(0x31, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[1] != ECUIO_SIM_KLINE_ERASE && req[1] != ECUIO_SIM_KLINE_CHECK) {
        return refuse(0x31, ECUIO_SIM_NRC_RANGE, out);
    }
    if (const uint32_t n = gate(k, 0x31, out)) {
        return n;
    }
    return req[1] == ECUIO_SIM_KLINE_ERASE ? erase(k, req, len, out)
                                           : check(k, req, len, out);
}

inline uint32_t poll(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                     uint8_t* out)
{
    if (len != 2) {
        return refuse(0x33, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (const uint32_t n = gate(k, 0x33, out)) {
        return n;
    }
    if (req[1] != ECUIO_SIM_KLINE_ERASE) {
        return refuse(0x33, ECUIO_SIM_NRC_RANGE, out);
    }
    if (!k.erasing) {
        return refuse(0x33, ECUIO_SIM_NRC_SEQUENCE, out);
    }
    if (k.polls_left != 0) {
        --k.polls_left;
        return refuse(0x33, ECUIO_SIM_KLINE_NRC_RUNNING, out);
    }
    k.erasing = false;
    erase_done(k);
    out[0] = 0x73;
    out[1] = ECUIO_SIM_KLINE_ERASE;
    out[2] = ECUIO_SIM_KLINE_PASSED;
    return 3;
}

inline uint32_t open(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                     uint8_t* out)
{
    if (len != 8) {
        return refuse(0x34, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (const uint32_t n = gate(k, 0x34, out)) {
        return n;
    }
    const uint32_t address = three(req + 1);
    const uint32_t size = three(req + 5);
    if (req[4] != 0x00 || size == 0 || !named(k, address, address + size - 1)) {
        return refuse(0x34, ECUIO_SIM_NRC_RANGE, out);
    }
    if (k.downloading) {
        return refuse(0x34, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    const uint32_t first = (address - ECUIO_SIM_MEMORY_CODE_ADDRESS) /
                           ECUIO_SIM_FLASH_SECTOR_BYTES;
    const uint32_t last = (address + size - 1 - ECUIO_SIM_MEMORY_CODE_ADDRESS) /
                          ECUIO_SIM_FLASH_SECTOR_BYTES;
    for (uint32_t i = first; i <= last; ++i) {
        if (k.sectors[i] != ecuio_sim_sector::erased || k.touched[i]) {
            return refuse(0x34, ECUIO_SIM_NRC_UPLOAD, out);
        }
    }
    k.downloading = true;
    k.open_from = address;
    k.cursor = address;
    k.left = size;
    k.first_sector = first;
    k.last_sector = last;
    ++k.downloads;
    out[0] = 0x74;
    out[1] = k.config.block;
    return 2;
}

inline uint32_t block(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                      uint8_t* out)
{
    if (const uint32_t g = gate(k, 0x36, out)) {
        return g;
    }
    if (!k.downloading) {
        return refuse(0x36, ECUIO_SIM_NRC_SEQUENCE, out);
    }
    const uint32_t n = len - 1;
    const uint32_t most = k.config.block - (k.config.block_counts_sid ? 1 : 0);
    if (n == 0 || n > most || n > k.left) {
        return refuse(0x36, ECUIO_SIM_NRC_LENGTH, out);
    }
    const uint32_t at = k.cursor - ECUIO_SIM_MEMORY_CODE_ADDRESS;
    std::memcpy(k.code.data() + at, req + 1, n);
    k.touched[at / ECUIO_SIM_FLASH_SECTOR_BYTES] = true;
    k.touched[(at + n - 1) / ECUIO_SIM_FLASH_SECTOR_BYTES] = true;
    k.cursor += n;
    k.left -= n;
    ++k.blocks;
    out[0] = 0x76;
    return 1;
}

inline uint32_t finish(ecuio_sim_kline& k, uint32_t len, uint8_t* out)
{
    if (len != 1) {
        return refuse(0x37, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (const uint32_t n = gate(k, 0x37, out)) {
        return n;
    }
    if (!k.downloading || k.left != 0) {
        return refuse(0x37, ECUIO_SIM_NRC_SEQUENCE, out);
    }
    k.downloading = false;
    for (uint32_t i = k.first_sector; i <= k.last_sector; ++i) {
        const uint32_t at =
            ECUIO_SIM_MEMORY_CODE_ADDRESS + i * ECUIO_SIM_FLASH_SECTOR_BYTES;
        if (k.open_from <= at &&
            at + ECUIO_SIM_FLASH_SECTOR_BYTES <= k.cursor) {
            k.sectors[i] = ecuio_sim_sector::written;
        }
    }
    out[0] = 0x77;
    return 1;
}

inline uint32_t read(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                     uint8_t* out)
{
    if (len != 5) {
        return refuse(0x23, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (const uint32_t n = gate(k, 0x23, out)) {
        return n;
    }
    const uint32_t address = three(req + 1);
    const uint32_t size = req[4];
    if (size == 0 || !named(k, address, address + size - 1)) {
        return refuse(0x23, ECUIO_SIM_NRC_RANGE, out);
    }
    if (k.downloading) {
        return refuse(0x23, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    out[0] = 0x63;
    std::memcpy(out + 1,
                k.code.data() + (address - ECUIO_SIM_MEMORY_CODE_ADDRESS),
                size);
    return 1 + size;
}

inline uint32_t reset(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                      uint8_t* out)
{
    if (len != 2) {
        return refuse(0x11, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[1] != 0x01) {
        return refuse(0x11, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    restart(k);
    ++k.resets;
    out[0] = 0x51;
    out[1] = 0x01;
    return 2;
}

inline uint32_t identify(const ecuio_sim_kline& k, const uint8_t* req,
                         uint32_t len, uint8_t* out)
{
    if (len != 2) {
        return refuse(0x1A, ECUIO_SIM_NRC_LENGTH, out);
    }
    out[0] = 0x5A;
    out[1] = req[1];
    switch (req[1]) {
    case ECUIO_SIM_KLINE_ID_HARDWARE:
        std::memcpy(out + 2, ECUIO_SIM_HARDWARE_TEXT, ECUIO_SIM_IDENT_BYTES);
        return 2 + ECUIO_SIM_IDENT_BYTES;
    case ECUIO_SIM_KLINE_ID_SOFTWARE:
        std::memcpy(out + 2, ECUIO_SIM_SOFTWARE_TEXT, ECUIO_SIM_IDENT_BYTES);
        return 2 + ECUIO_SIM_IDENT_BYTES;
    case ECUIO_SIM_KLINE_ID_STATUS:
        out[2] = k.valid ? 1 : 0;
        return 3;
    default:
        return refuse(0x1A, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
}

inline uint32_t application(ecuio_sim_kline& k, const uint8_t* req,
                            uint32_t len, uint8_t* out)
{
    switch (req[0]) {
    case 0x10:
        return len >= 2 && req[1] == 0x85
                   ? session(k, req, len, out)
                   : refuse(0x10, ECUIO_SIM_NRC_NOT_SUPPORTED, out);
    case 0x11:
        return reset(k, req, len, out);
    case 0x1A:
        return identify(k, req, len, out);
    default:
        return refuse(req[0], ECUIO_SIM_NRC_NOT_SUPPORTED, out);
    }
}

}

inline void ecuio_sim_kline_power_cycle(ecuio_sim_kline& k)
{
    ecuio_sim_kline_detail::restart(k);
}

inline uint32_t ecuio_sim_kline_answer(ecuio_sim_kline& k, int64_t now_us,
                                       const uint8_t* req, uint32_t len,
                                       uint8_t* out)
{
    namespace detail = ecuio_sim_kline_detail;
    if (!k.on || len == 0) {
        return 0;
    }
    if (k.programming && !k.erasing && now_us - k.heard_us >= ECUIO_SIM_S3_US) {
        detail::end_session(k);
    }
    k.heard_us = now_us;
    const uint8_t sid = req[0];
    if (sid != 0x27) {
        ecuio_sim_security_between(k.security);
    }
    if (sid == 0x3E) {
        if (len > 2) {
            return detail::refuse(sid, ECUIO_SIM_NRC_LENGTH, out);
        }
        if (len == 2 && req[1] != 0x01 && req[1] != 0x02) {
            return detail::refuse(sid, ECUIO_SIM_NRC_SUBFUNCTION, out);
        }
        if (len == 2 && req[1] == 0x02) {
            return 0;
        }
        out[0] = 0x7E;
        return 1;
    }
    if (k.erasing && sid != 0x33) {
        return detail::refuse(sid, ECUIO_SIM_KLINE_NRC_BUSY, out);
    }
    if (k.running) {
        return detail::application(k, req, len, out);
    }
    switch (sid) {
    case 0x10:
        return detail::session(k, req, len, out);
    case 0x11:
        return detail::reset(k, req, len, out);
    case 0x1A:
        return detail::identify(k, req, len, out);
    case 0x23:
        return detail::read(k, req, len, out);
    case 0x27:
        return detail::security(k, now_us, req, len, out);
    case 0x31:
        return detail::routine(k, req, len, out);
    case 0x33:
        return detail::poll(k, req, len, out);
    case 0x34:
        return detail::open(k, req, len, out);
    case 0x36:
        return detail::block(k, req, len, out);
    case 0x37:
        return detail::finish(k, len, out);
    default:
        return detail::refuse(sid, ECUIO_SIM_NRC_NOT_SUPPORTED, out);
    }
}

#endif
