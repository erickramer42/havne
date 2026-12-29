#ifndef ECUIO_SIM_KLINE_FLASH_H
#define ECUIO_SIM_KLINE_FLASH_H

#include "sim_kline_state.h"

#include <cstdint>
#include <cstring>

namespace ecuio_sim_kline_detail {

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
    if (len != 8u + k.config.tail_len) {
        return refuse(0x31, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (std::memcmp(req + 8, k.config.tail, k.config.tail_len) != 0) {
        return refuse(0x31, ECUIO_SIM_NRC_SUBFUNCTION, out);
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
    if (!in_code(first, last) || first != ECUIO_SIM_MEMORY_CODE_ADDRESS ||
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

}

#endif
