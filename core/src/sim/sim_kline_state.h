#ifndef ECUIO_SIM_KLINE_STATE_H
#define ECUIO_SIM_KLINE_STATE_H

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
constexpr uint8_t ECUIO_SIM_KLINE_DEFAULT = 0x81;
constexpr uint8_t ECUIO_SIM_KLINE_PROGRAMMING = 0x85;
constexpr uint8_t ECUIO_SIM_KLINE_DEVELOPMENT = 0x86;
constexpr uint8_t ECUIO_SIM_KLINE_STATUS_UPLOAD = 0x02;
constexpr uint8_t ECUIO_SIM_KLINE_LID_ENGINE = 0x01;
constexpr uint8_t ECUIO_SIM_KLINE_LID_AIR = 0x02;
constexpr uint32_t ECUIO_SIM_KLINE_TAIL_MAX = 4;
constexpr uint32_t ECUIO_SIM_KLINE_INIT_BAUD = 10400;
constexpr uint32_t ECUIO_SIM_KLINE_CODES_MAX = 8;
constexpr uint32_t ECUIO_SIM_KLINE_FROZEN_BYTES = 4;
constexpr uint32_t ECUIO_SIM_KLINE_RECORD_BYTES = 4;
constexpr uint32_t ECUIO_SIM_KLINE_ENTRIES_MAX = 8;
constexpr uint8_t ECUIO_SIM_KLINE_DYNAMIC_ID = 0xF0;
constexpr uint16_t ECUIO_SIM_KLINE_CID_ENGINE = 0x1001;
constexpr uint16_t ECUIO_SIM_KLINE_CID_AIR = 0x1002;
constexpr uint16_t ECUIO_SIM_KLINE_ALL_CODES = 0xFF00;
constexpr uint32_t ECUIO_SIM_KLINE_PREFIX_MAX = 16;
constexpr uint32_t ECUIO_SIM_KLINE_NONCE_BYTES = 4;
constexpr uint32_t ECUIO_SIM_KLINE_RANDOM_BYTES = 8;
constexpr uint32_t ECUIO_SIM_KLINE_SIGNIN_OUT_BYTES = 8;
constexpr uint8_t ECUIO_SIM_KLINE_TIMING_BYTES = 5;

constexpr int64_t ECUIO_SIM_KLINE_TIMING_UNIT_US[ECUIO_SIM_KLINE_TIMING_BYTES] =
    {500, 25000, 500, 250000, 500};
constexpr uint8_t ECUIO_SIM_KLINE_TIMING_DEFAULT[ECUIO_SIM_KLINE_TIMING_BYTES] =
    {0x32, 0x02, 0x6E, 0x14, 0x0A};
constexpr uint8_t ECUIO_SIM_KLINE_TIMING_P2MAX_MOST = 0xF0;

struct ecuio_sim_kline_rate {
    uint8_t byte;
    uint32_t baud;
};

constexpr ecuio_sim_kline_rate ECUIO_SIM_KLINE_RATES[] = {
    {0x01, 9600},   {0x02, 19200},  {0x03, 38400},
    {0x04, 57600},  {0x05, 115200}, {0x06, ECUIO_SIM_KLINE_INIT_BAUD},
};

enum class ecuio_sim_kline_segment : uint8_t { none, before, after };

struct ecuio_sim_kline_shape {
    uint8_t address_bytes = 3;
    uint8_t size_bytes = 1;
    ecuio_sim_kline_segment segment = ecuio_sim_kline_segment::none;
};

struct ecuio_sim_kline_code {
    uint16_t dtc = 0;
    uint8_t status = 0;
    uint8_t frozen[ECUIO_SIM_KLINE_FROZEN_BYTES] = {};
};

struct ecuio_sim_kline_signin_config {
    bool on = false;
    uint8_t identity = ECUIO_SIM_KLINE_ID_SOFTWARE;
    uint8_t request = 0xA0;
    uint8_t answer = 0xA1;
    uint8_t prefix[ECUIO_SIM_KLINE_PREFIX_MAX] = {0x53, 0x49};
    uint8_t prefix_len = 2;
    int64_t window_us = 2000000;
    int64_t delay_us = ECUIO_SIM_SECURITY_DELAY_US;
};

inline uint32_t ecuio_sim_kline_baud(uint8_t rate)
{
    if (rate == 0) {
        return ECUIO_SIM_KLINE_INIT_BAUD;
    }
    for (const ecuio_sim_kline_rate& r : ECUIO_SIM_KLINE_RATES) {
        if (r.byte == rate) {
            return r.baud;
        }
    }
    return 0;
}

struct ecuio_sim_kline_config {
    bool boot = false;
    bool block_counts_sid = false;
    uint8_t block = ECUIO_SIM_KLINE_BLOCK;
    uint32_t erase_polls = 0;
    uint32_t boot_erased = ECUIO_SIM_FLASH_SECTORS;
    uint8_t development = ECUIO_SIM_KLINE_DEVELOPMENT;
    uint8_t tail[ECUIO_SIM_KLINE_TAIL_MAX] = {};
    uint8_t tail_len = 0;
    const ecuio_mock::DriveCycle* car = nullptr;
    bool default_reads = false;
    ecuio_sim_kline_shape read;
    uint8_t dynamic_id = ECUIO_SIM_KLINE_DYNAMIC_ID;
    ecuio_sim_kline_code codes[ECUIO_SIM_KLINE_CODES_MAX] = {};
    uint8_t code_count = 0;
    ecuio_sim_kline_signin_config signin;
};

struct ecuio_sim_kline_entry {
    bool common;
    uint16_t id;
    uint8_t at;
    uint8_t size;
};

struct ecuio_sim_kline {
    bool on = false;
    ecuio_sim_kline_config config;
    std::vector<uint8_t> code;
    ecuio_sim_sector sectors[ECUIO_SIM_FLASH_SECTORS] = {};
    bool touched[ECUIO_SIM_FLASH_SECTORS] = {};
    ecuio_sim_security security;
    bool programming = false;
    bool developing = false;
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
    bool uploading = false;
    uint32_t up_cursor = 0;
    uint32_t up_left = 0;
    bool upload_held = false;
    uint32_t uploads = 0;
    uint8_t timing[ECUIO_SIM_KLINE_TIMING_BYTES] = {
        ECUIO_SIM_KLINE_TIMING_DEFAULT[0], ECUIO_SIM_KLINE_TIMING_DEFAULT[1],
        ECUIO_SIM_KLINE_TIMING_DEFAULT[2], ECUIO_SIM_KLINE_TIMING_DEFAULT[3],
        ECUIO_SIM_KLINE_TIMING_DEFAULT[4]};
    ecuio_sim_kline_code codes[ECUIO_SIM_KLINE_CODES_MAX] = {};
    uint8_t code_count = 0;
    uint32_t clears = 0;
    ecuio_sim_kline_entry entries[ECUIO_SIM_KLINE_ENTRIES_MAX] = {};
    uint8_t entry_count = 0;
    uint8_t dynamic_len = 0;
    bool challenged = false;
    int64_t challenged_us = 0;
    uint8_t nonce[ECUIO_SIM_KLINE_NONCE_BYTES] = {};
    uint8_t random[ECUIO_SIM_KLINE_RANDOM_BYTES] = {};
    uint64_t random_state = 0;
    bool signed_in = false;
    uint8_t signin_wrong = 0;
    bool signin_delayed = false;
    int64_t signin_until_us = 0;
    uint32_t signins = 0;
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
    const uint32_t sid_bytes = config.block_counts_sid ? 1 : 0;
    if (config.block <= sid_bytes || config.tail_len > ECUIO_SIM_KLINE_TAIL_MAX) {
        return false;
    }
    const ecuio_sim_kline_shape& shape = config.read;
    const ecuio_sim_kline_signin_config& signin = config.signin;
    if (shape.address_bytes < 2 || shape.address_bytes > 4 ||
        shape.size_bytes < 1 || shape.size_bytes > 2 ||
        config.code_count > ECUIO_SIM_KLINE_CODES_MAX ||
        signin.prefix_len > ECUIO_SIM_KLINE_PREFIX_MAX ||
        signin.request == signin.answer) {
        return false;
    }
    k.config = config;
    for (uint32_t i = 0; i < config.code_count; ++i) {
        k.codes[i] = config.codes[i];
    }
    k.code_count = config.code_count;
    k.random_state = 0x9E3779B97F4A7C15ull;
    k.security.strict = true;
    k.running = !config.boot;
    k.valid = !config.boot;
    try {
        k.code.resize(ECUIO_SIM_MEMORY_CODE_BYTES);
    } catch (...) {
        return k.on;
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
    k.developing = false;
    k.rate = 0;
    k.downloading = false;
    k.left = 0;
    k.uploading = false;
    k.up_left = 0;
    std::memcpy(k.timing, ECUIO_SIM_KLINE_TIMING_DEFAULT, sizeof k.timing);
    k.entry_count = 0;
    k.dynamic_len = 0;
    k.challenged = false;
    k.signed_in = false;
}

inline bool in_session(const ecuio_sim_kline& k)
{
    return k.programming || k.developing;
}

inline bool engine_running(const ecuio_sim_kline& k)
{
    return k.config.car != nullptr && k.config.car->running;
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

inline uint32_t read_gate(const ecuio_sim_kline& k, uint8_t sid, uint8_t* out)
{
    if (!in_session(k)) {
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

inline uint32_t enter(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                      uint8_t* out)
{
    if (len == 3 && ecuio_sim_kline_baud(req[2]) == 0) {
        return refuse(0x10, ECUIO_SIM_NRC_RANGE, out);
    }
    end_session(k);
    if (req[1] == ECUIO_SIM_KLINE_PROGRAMMING) {
        k.running = false;
        k.programming = true;
    }
    k.developing = req[1] != ECUIO_SIM_KLINE_DEFAULT && !k.programming;
    k.rate = len == 3 ? req[2] : 0;
    out[0] = 0x50;
    out[1] = req[1];
    return 2;
}

inline uint32_t session(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                        uint8_t* out)
{
    if (len < 2 || len > 3) {
        return refuse(0x10, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[1] != ECUIO_SIM_KLINE_DEFAULT &&
        req[1] != ECUIO_SIM_KLINE_PROGRAMMING) {
        return refuse(0x10, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    return enter(k, req, len, out);
}

inline uint32_t timing(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                       uint8_t* out)
{
    if (len < 2) {
        return refuse(0x83, ECUIO_SIM_NRC_LENGTH, out);
    }
    const uint8_t sub = req[1];
    if (sub != 0x01 && sub != 0x02 && sub != 0x03) {
        return refuse(0x83, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    const uint32_t want = sub == 0x03 ? 2u + ECUIO_SIM_KLINE_TIMING_BYTES : 2u;
    if (len != want) {
        return refuse(0x83, ECUIO_SIM_NRC_LENGTH, out);
    }
    out[0] = 0xC3;
    out[1] = sub;
    if (sub == 0x02) {
        std::memcpy(out + 2, k.timing, ECUIO_SIM_KLINE_TIMING_BYTES);
        return 2u + ECUIO_SIM_KLINE_TIMING_BYTES;
    }
    const uint8_t* t = sub == 0x03 ? req + 2 : ECUIO_SIM_KLINE_TIMING_DEFAULT;
    const auto us = [t](uint32_t i) {
        return t[i] * ECUIO_SIM_KLINE_TIMING_UNIT_US[i];
    };
    if (t[1] == 0 || t[1] > ECUIO_SIM_KLINE_TIMING_P2MAX_MOST || t[3] == 0 ||
        us(0) >= us(1)) {
        return refuse(0x83, ECUIO_SIM_NRC_RANGE, out);
    }
    std::memcpy(k.timing, t, ECUIO_SIM_KLINE_TIMING_BYTES);
    return 2;
}

inline uint32_t security(ecuio_sim_kline& k, int64_t now_us, const uint8_t* req,
                         uint32_t len, uint8_t* out)
{
    if (!in_session(k)) {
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

}

#endif
