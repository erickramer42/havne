#ifndef ECUIO_SIM_KLINE_READ_H
#define ECUIO_SIM_KLINE_READ_H

#include "sim_kline_state.h"

#include <cstdint>
#include <cstring>

namespace ecuio_sim_kline_detail {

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

#endif
