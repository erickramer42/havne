#ifndef ECUIO_SIGNAL_LABELS_H
#define ECUIO_SIGNAL_LABELS_H

#include "pid_support.h"

#include <cstdio>
#include <cstring>
#include <string>

constexpr uint8_t ECUIO_LABEL_NONE = 0;
constexpr uint8_t ECUIO_LABEL_PID13 = 1;
constexpr uint8_t ECUIO_LABEL_PID1D = 2;

constexpr uint32_t ECUIO_LABEL_MAX = 32;

inline uint8_t ecuio_label_layout(uint8_t have)
{
    return have == 1u ? ECUIO_LABEL_PID13
                      : have == 2u ? ECUIO_LABEL_PID1D : ECUIO_LABEL_NONE;
}

inline int ecuio_label_position(const ecuio_signal_def_t& d)
{
    if (!ecuio_service01_keyed(d)) {
        return -1;
    }
    const unsigned pid = d.mux_key & 0xFFu;
    const unsigned tens = pid >> 4;
    const unsigned low = pid & 0x0Fu;
    return (tens >= 1 && tens <= 3 && low >= 4 && low <= 0x0B)
               ? static_cast<int>(low - 4u)
               : -1;
}

inline bool ecuio_label_sensor(uint8_t layout, uint8_t mask, int position,
                               unsigned* bank, unsigned* sensor)
{
    if (layout == ECUIO_LABEL_NONE || position < 0) {
        return false;
    }
    int seen = 0;
    for (unsigned bit = 0; bit < 8; ++bit) {
        if ((mask & (1u << bit)) == 0) {
            continue;
        }
        if (seen++ == position) {
            const unsigned per_bank = layout == ECUIO_LABEL_PID13 ? 4u : 2u;
            *bank = bit / per_bank + 1u;
            *sensor = bit % per_bank + 1u;
            return true;
        }
    }
    return false;
}

inline bool ecuio_label_make(const char* name, int position, uint8_t layout,
                             uint8_t mask, char (&out)[ECUIO_LABEL_MAX])
{
    unsigned bank = 0;
    unsigned sensor = 0;
    if (!ecuio_label_sensor(layout, mask, position, &bank, &sensor)) {
        return false;
    }
    static const char kHead[] = "O2 S";
    if (std::strncmp(name, kHead, sizeof kHead - 1) != 0 ||
        name[sizeof kHead - 1] < '1' || name[sizeof kHead - 1] > '9') {
        return false;
    }
    const int n = std::snprintf(out, sizeof out, "O2 B%uS%u%s", bank, sensor,
                                name + sizeof kHead);
    return n > 0 && static_cast<size_t>(n) < sizeof out;
}

inline bool ecuio_label_of(const ecuio_signal_def_t& d, uint8_t layout,
                           uint8_t mask, char (&out)[ECUIO_LABEL_MAX])
{
    return ecuio_label_make(d.name, ecuio_label_position(d), layout, mask,
                            out);
}

#endif
