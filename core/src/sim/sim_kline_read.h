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

inline uint32_t read(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                     uint8_t* out)
{
    if (len != 5) {
        return refuse(0x23, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (const uint32_t n = read_gate(k, 0x23, out)) {
        return n;
    }
    const uint32_t address = three(req + 1);
    const uint32_t size = req[4];
    if (size == 0 || !in_code(address, address + size - 1)) {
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

inline uint32_t local(const ecuio_sim_kline& k, const uint8_t* req,
                      uint32_t len, uint8_t* out)
{
    if (len != 2) {
        return refuse(0x21, ECUIO_SIM_NRC_LENGTH, out);
    }
    static const ecuio_mock::DriveCycle rest{};
    const ecuio_mock::DriveCycle& car =
        k.config.car != nullptr ? *k.config.car : rest;
    out[0] = 0x61;
    out[1] = req[1];
    switch (req[1]) {
    case ECUIO_SIM_KLINE_LID_ENGINE: {
        const long rpm =
            std::lround(std::fmin(std::fmax(car.rpm, 0.0f), 65535.0f));
        out[2] = static_cast<uint8_t>(rpm >> 8);
        out[3] = static_cast<uint8_t>(rpm);
        out[4] = byte_of(car.coolant_c + 40.0f);
        out[5] = byte_of(car.speed_kmh);
        return 6;
    }
    case ECUIO_SIM_KLINE_LID_AIR:
        out[2] = byte_of(car.throttle_pct * 2.55f);
        out[3] = byte_of(car.load_pct * 2.55f);
        out[4] = byte_of(car.iat_c + 40.0f);
        out[5] = byte_of(car.battery_v * 10.0f);
        return 6;
    default:
        return refuse(0x21, ECUIO_SIM_NRC_RANGE, out);
    }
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
        return session(k, req, len, out);
    }
    if (req[1] != ECUIO_SIM_KLINE_DEFAULT &&
        req[1] != k.config.development) {
        return refuse(0x10, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    if (len != 2) {
        return refuse(0x10, ECUIO_SIM_NRC_LENGTH, out);
    }
    end_session(k);
    k.developing = req[1] != ECUIO_SIM_KLINE_DEFAULT;
    out[0] = 0x50;
    out[1] = req[1];
    return 2;
}

inline uint32_t application(ecuio_sim_kline& k, int64_t now_us,
                            const uint8_t* req, uint32_t len, uint8_t* out)
{
    switch (req[0]) {
    case 0x10:
        return application_session(k, req, len, out);
    case 0x11:
        return reset(k, req, len, out);
    case 0x1A:
        return identify(k, req, len, out);
    case 0x21:
        return local(k, req, len, out);
    case 0x23:
        return read(k, req, len, out);
    case 0x27:
        return security(k, now_us, req, len, out);
    case 0x35:
        return upload_open(k, req, len, out);
    case 0x36:
        return upload_block(k, len, out);
    case 0x37:
        return upload_finish(k, len, out);
    default:
        return refuse(req[0], ECUIO_SIM_NRC_NOT_SUPPORTED, out);
    }
}

}

#endif
