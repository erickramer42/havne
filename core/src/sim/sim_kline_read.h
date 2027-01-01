#ifndef ECUIO_SIM_KLINE_READ_H
#define ECUIO_SIM_KLINE_READ_H

#include "sim_kline_state.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace ecuio_sim_kline_detail {

inline bool transferring(const ecuio_sim_kline& k)
{
    return k.downloading || k.uploading;
}

inline uint32_t wide(const uint8_t* p, uint32_t n)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < n; ++i) {
        v = (v << 8) | p[i];
    }
    return v;
}

inline uint32_t read(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                     uint8_t* out)
{
    const ecuio_sim_kline_shape& shape = k.config.read;
    const uint32_t segment =
        shape.segment == ecuio_sim_kline_segment::none ? 0 : 1;
    if (len != 1u + segment + shape.address_bytes + shape.size_bytes) {
        return refuse(0x23, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (!(k.config.default_reads && k.running)) {
        if (const uint32_t n = read_gate(k, 0x23, out)) {
            return n;
        }
    }
    const uint8_t* at = req + 1;
    uint32_t high = 0;
    if (shape.segment == ecuio_sim_kline_segment::before) {
        high = *at++;
    }
    uint32_t address = wide(at, shape.address_bytes);
    at += shape.address_bytes;
    if (shape.segment == ecuio_sim_kline_segment::after) {
        high = *at++;
    }
    const uint32_t size = wide(at, shape.size_bytes);
    if (shape.address_bytes == 4 && high != 0) {
        return refuse(0x23, ECUIO_SIM_NRC_RANGE, out);
    }
    if (shape.address_bytes < 4) {
        address |= high << (8 * shape.address_bytes);
    }
    if (size >= ECUIO_SIM_KLINE_REPLY_MAX) {
        return refuse(0x23, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (size == 0 || address > UINT32_MAX - (size - 1) ||
        !in_code(address, address + size - 1)) {
        return refuse(0x23, ECUIO_SIM_NRC_RANGE, out);
    }
    if (transferring(k)) {
        return refuse(0x23, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    out[0] = 0x63;
    std::memcpy(out + 1,
                k.code.data() + (address - ECUIO_SIM_MEMORY_CODE_ADDRESS),
                size);
    return 1 + size;
}

inline uint32_t upload_open(ecuio_sim_kline& k, const uint8_t* req,
                            uint32_t len, uint8_t* out)
{
    if (len != 8) {
        return refuse(0x35, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (const uint32_t n = read_gate(k, 0x35, out)) {
        return n;
    }
    const uint32_t address = three(req + 1);
    const uint32_t size = three(req + 5);
    if (req[4] != 0x00 || size == 0 || !in_code(address, address + size - 1)) {
        return refuse(0x35, ECUIO_SIM_NRC_RANGE, out);
    }
    if (transferring(k)) {
        return refuse(0x35, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    k.uploading = true;
    k.up_cursor = address;
    k.up_left = size;
    k.upload_held = true;
    ++k.uploads;
    out[0] = 0x75;
    out[1] = k.config.block;
    return 2;
}

inline uint32_t upload_block(ecuio_sim_kline& k, uint32_t len, uint8_t* out)
{
    if (const uint32_t g = read_gate(k, 0x36, out)) {
        return g;
    }
    if (!k.uploading || k.up_left == 0) {
        return refuse(0x36, ECUIO_SIM_NRC_SEQUENCE, out);
    }
    if (len != 1) {
        return refuse(0x36, ECUIO_SIM_NRC_LENGTH, out);
    }
    const uint32_t most = k.config.block - (k.config.block_counts_sid ? 1 : 0);
    const uint32_t n = most < k.up_left ? most : k.up_left;
    out[0] = 0x76;
    std::memcpy(out + 1,
                k.code.data() + (k.up_cursor - ECUIO_SIM_MEMORY_CODE_ADDRESS),
                n);
    k.up_cursor += n;
    k.up_left -= n;
    return 1 + n;
}

inline uint32_t upload_finish(ecuio_sim_kline& k, uint32_t len, uint8_t* out)
{
    if (len != 1) {
        return refuse(0x37, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (const uint32_t n = read_gate(k, 0x37, out)) {
        return n;
    }
    if (!k.uploading) {
        return refuse(0x37, ECUIO_SIM_NRC_SEQUENCE, out);
    }
    k.uploading = false;
    k.upload_held = k.up_left != 0;
    k.up_left = 0;
    out[0] = 0x77;
    return 1;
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
        out[2] = static_cast<uint8_t>(
            (k.valid ? 1 : 0) |
            (k.upload_held ? ECUIO_SIM_KLINE_STATUS_UPLOAD : 0));
        return 3;
    default:
        return refuse(0x1A, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
}

inline uint8_t byte_of(float v)
{
    return static_cast<uint8_t>(
        std::lround(std::fmin(std::fmax(v, 0.0f), 255.0f)));
}

inline bool record(const ecuio_sim_kline& k, bool common, uint16_t id,
                   uint8_t* data)
{
    static const ecuio_mock::DriveCycle rest{};
    const ecuio_mock::DriveCycle& car =
        k.config.car != nullptr ? *k.config.car : rest;
    const bool engine = common ? id == ECUIO_SIM_KLINE_CID_ENGINE
                               : id == ECUIO_SIM_KLINE_LID_ENGINE;
    const bool air =
        common ? id == ECUIO_SIM_KLINE_CID_AIR : id == ECUIO_SIM_KLINE_LID_AIR;
    if (engine) {
        const long rpm =
            std::lround(std::fmin(std::fmax(car.rpm, 0.0f), 65535.0f));
        data[0] = static_cast<uint8_t>(rpm >> 8);
        data[1] = static_cast<uint8_t>(rpm);
        data[2] = byte_of(car.coolant_c + 40.0f);
        data[3] = byte_of(car.speed_kmh);
        return true;
    }
    if (air) {
        data[0] = byte_of(car.throttle_pct * 2.55f);
        data[1] = byte_of(car.load_pct * 2.55f);
        data[2] = byte_of(car.iat_c + 40.0f);
        data[3] = byte_of(car.battery_v * 10.0f);
        return true;
    }
    return false;
}

inline uint32_t dynamic_read(const ecuio_sim_kline& k, uint8_t* out)
{
    if (k.entry_count == 0) {
        return refuse(0x21, ECUIO_SIM_NRC_RANGE, out);
    }
    out[0] = 0x61;
    out[1] = k.config.dynamic_id;
    uint32_t n = 2;
    for (uint32_t i = 0; i < k.entry_count; ++i) {
        const ecuio_sim_kline_entry& e = k.entries[i];
        uint8_t data[ECUIO_SIM_KLINE_RECORD_BYTES];
        record(k, e.common, e.id, data);
        std::memcpy(out + n, data + (e.at - 1), e.size);
        n += e.size;
    }
    return n;
}

inline uint32_t local(const ecuio_sim_kline& k, const uint8_t* req,
                      uint32_t len, uint8_t* out)
{
    if (len != 2) {
        return refuse(0x21, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[1] == k.config.dynamic_id) {
        return dynamic_read(k, out);
    }
    if (!record(k, false, req[1], out + 2)) {
        return refuse(0x21, ECUIO_SIM_NRC_RANGE, out);
    }
    out[0] = 0x61;
    out[1] = req[1];
    return 2 + ECUIO_SIM_KLINE_RECORD_BYTES;
}

inline uint32_t common(const ecuio_sim_kline& k, const uint8_t* req,
                       uint32_t len, uint8_t* out)
{
    if (len != 3) {
        return refuse(0x22, ECUIO_SIM_NRC_LENGTH, out);
    }
    const auto id = static_cast<uint16_t>((req[1] << 8) | req[2]);
    if (!record(k, true, id, out + 3)) {
        return refuse(0x22, ECUIO_SIM_NRC_RANGE, out);
    }
    out[0] = 0x62;
    out[1] = req[1];
    out[2] = req[2];
    return 3 + ECUIO_SIM_KLINE_RECORD_BYTES;
}

inline uint32_t define(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                       uint8_t* out)
{
    if (len < 3) {
        return refuse(0x2C, ECUIO_SIM_NRC_LENGTH, out);
    }
    const uint8_t mode = req[2];
    if (mode != 0x01 && mode != 0x02 && mode != 0x04) {
        return refuse(0x2C, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    const uint32_t want = mode == 0x04 ? 3u : mode == 0x01 ? 7u : 8u;
    if (len != want) {
        return refuse(0x2C, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[1] != k.config.dynamic_id) {
        return refuse(0x2C, ECUIO_SIM_NRC_RANGE, out);
    }
    out[0] = 0x6C;
    out[1] = req[1];
    if (mode == 0x04) {
        k.entry_count = 0;
        k.dynamic_len = 0;
        return 2;
    }
    const bool common = mode == 0x02;
    ecuio_sim_kline_entry e{};
    e.common = common;
    e.id = common ? static_cast<uint16_t>((req[5] << 8) | req[6]) : req[5];
    e.at = req[len - 1];
    e.size = req[4];
    uint8_t data[ECUIO_SIM_KLINE_RECORD_BYTES];
    const bool fits = e.at != 0 && e.size != 0 &&
                      e.at - 1u + e.size <= ECUIO_SIM_KLINE_RECORD_BYTES;
    if (!record(k, common, e.id, data) || !fits ||
        req[3] != k.dynamic_len + 1u ||
        k.entry_count == ECUIO_SIM_KLINE_ENTRIES_MAX) {
        return refuse(0x2C, ECUIO_SIM_NRC_RANGE, out);
    }
    k.entries[k.entry_count++] = e;
    k.dynamic_len = static_cast<uint8_t>(k.dynamic_len + e.size);
    return 2;
}

inline uint32_t application_session(ecuio_sim_kline& k, const uint8_t* req,
                                    uint32_t len, uint8_t* out)
{
    if (len < 2 || len > 3) {
        return refuse(0x10, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[1] == ECUIO_SIM_KLINE_PROGRAMMING) {
        if (engine_running(k)) {
            return refuse(0x10, ECUIO_SIM_NRC_CONDITIONS, out);
        }
        if (k.config.signin.on && !k.signed_in) {
            return refuse(0x10, ECUIO_SIM_NRC_DENIED, out);
        }
        return session(k, req, len, out);
    }
    if (req[1] != ECUIO_SIM_KLINE_DEFAULT &&
        req[1] != k.config.development) {
        return refuse(0x10, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    return enter(k, req, len, out);
}

}

#endif
