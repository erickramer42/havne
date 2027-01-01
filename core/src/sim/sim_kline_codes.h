#ifndef ECUIO_SIM_KLINE_CODES_H
#define ECUIO_SIM_KLINE_CODES_H

#include "sim_kline_state.h"

#include <cstdint>
#include <cstring>

namespace ecuio_sim_kline_detail {

inline bool all_codes(const uint8_t* group)
{
    return ((group[0] << 8) | group[1]) == ECUIO_SIM_KLINE_ALL_CODES;
}

inline uint32_t codes_by_status(const ecuio_sim_kline& k, const uint8_t* req,
                                uint32_t len, uint8_t* out)
{
    if (len != 4) {
        return refuse(0x18, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (!all_codes(req + 2)) {
        return refuse(0x18, ECUIO_SIM_NRC_RANGE, out);
    }
    out[0] = 0x58;
    uint32_t n = 2;
    uint8_t count = 0;
    for (uint32_t i = 0; i < k.code_count; ++i) {
        const ecuio_sim_kline_code& c = k.codes[i];
        if ((c.status & req[1]) == 0) {
            continue;
        }
        out[n++] = static_cast<uint8_t>(c.dtc >> 8);
        out[n++] = static_cast<uint8_t>(c.dtc);
        out[n++] = c.status;
        ++count;
    }
    out[1] = count;
    return n;
}

inline uint32_t codes_only(const ecuio_sim_kline& k, const uint8_t* req,
                           uint32_t len, uint8_t* out)
{
    if (len != 3) {
        return refuse(0x13, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (!all_codes(req + 1)) {
        return refuse(0x13, ECUIO_SIM_NRC_RANGE, out);
    }
    out[0] = 0x53;
    out[1] = k.code_count;
    uint32_t n = 2;
    for (uint32_t i = 0; i < k.code_count; ++i) {
        out[n++] = static_cast<uint8_t>(k.codes[i].dtc >> 8);
        out[n++] = static_cast<uint8_t>(k.codes[i].dtc);
    }
    return n;
}

inline uint32_t code_status(const ecuio_sim_kline& k, const uint8_t* req,
                            uint32_t len, uint8_t* out)
{
    if (len != 3) {
        return refuse(0x17, ECUIO_SIM_NRC_LENGTH, out);
    }
    const auto dtc = static_cast<uint16_t>((req[1] << 8) | req[2]);
    out[0] = 0x57;
    out[1] = 0;
    for (uint32_t i = 0; i < k.code_count; ++i) {
        if (k.codes[i].dtc == dtc) {
            out[1] = 1;
            out[2] = req[1];
            out[3] = req[2];
            out[4] = k.codes[i].status;
            return 5;
        }
    }
    return 2;
}

inline uint32_t freeze_frame(const ecuio_sim_kline& k, const uint8_t* req,
                             uint32_t len, uint8_t* out)
{
    if (len != 3) {
        return refuse(0x12, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (req[2] != 0x00) {
        return refuse(0x12, ECUIO_SIM_NRC_SUBFUNCTION, out);
    }
    if (req[1] >= k.code_count) {
        return refuse(0x12, ECUIO_SIM_NRC_RANGE, out);
    }
    const ecuio_sim_kline_code& c = k.codes[req[1]];
    out[0] = 0x52;
    out[1] = req[1];
    out[2] = static_cast<uint8_t>(c.dtc >> 8);
    out[3] = static_cast<uint8_t>(c.dtc);
    std::memcpy(out + 4, c.frozen, ECUIO_SIM_KLINE_FROZEN_BYTES);
    return 4 + ECUIO_SIM_KLINE_FROZEN_BYTES;
}

inline uint32_t clear(ecuio_sim_kline& k, const uint8_t* req, uint32_t len,
                      uint8_t* out)
{
    if (len != 3) {
        return refuse(0x14, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (!all_codes(req + 1)) {
        return refuse(0x14, ECUIO_SIM_NRC_RANGE, out);
    }
    k.code_count = 0;
    ++k.clears;
    out[0] = 0x54;
    out[1] = req[1];
    out[2] = req[2];
    return 3;
}

}

#endif
