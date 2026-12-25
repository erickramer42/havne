#ifndef ECUIO_TESTS_FAKE_ELM327_FRAMES_H
#define ECUIO_TESTS_FAKE_ELM327_FRAMES_H

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fake_elm327 {

template <typename Emit>
void consecutive_frames(const uint8_t* m, size_t len, uint32_t from,
                        Emit&& emit)
{
    uint8_t f[8];
    size_t i = 6;
    uint8_t seq = 1;
    for (uint32_t cf = 1; i < len;
         ++cf, seq = static_cast<uint8_t>((seq + 1) & 0x0F)) {
        const size_t take = (len - i < 7) ? len - i : 7;
        if (cf >= from) {
            memset(f, 0xAA, sizeof(f));
            f[0] = static_cast<uint8_t>(0x20 | seq);
            memcpy(f + 1, m + i, take);
            emit(f);
        }
        i += take;
    }
}

}

#endif
