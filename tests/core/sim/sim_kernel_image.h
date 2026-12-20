#ifndef ECUIO_TESTS_SIM_KERNEL_IMAGE_H
#define ECUIO_TESTS_SIM_KERNEL_IMAGE_H

#include "sim/sim_kernel.h"

#include <cstdint>
#include <cstring>

inline void ecuio_sim_kernel_scramble(uint8_t* d, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) {
        d[i] = static_cast<uint8_t>(d[i] ^ ECUIO_SIM_KERNEL_KEY);
    }
}

inline uint32_t ecuio_sim_kernel_image(uint8_t* out, uint32_t size)
{
    if (size <= ECUIO_SIM_KERNEL_HEAD) {
        return 0;
    }
    std::memcpy(out, ECUIO_SIM_KERNEL_MAGIC, ECUIO_SIM_KERNEL_MAGIC_BYTES);
    uint32_t sum = 0;
    for (uint32_t i = ECUIO_SIM_KERNEL_HEAD; i < size; ++i) {
        out[i] = static_cast<uint8_t>(i * 31u + 7u);
        sum += out[i];
    }
    for (uint32_t i = 0; i < 4; ++i) {
        out[ECUIO_SIM_KERNEL_MAGIC_BYTES + i] =
            static_cast<uint8_t>(sum >> (24 - 8 * i));
    }
    return size;
}

#endif
