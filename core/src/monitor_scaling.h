#ifndef ECUIO_MONITOR_SCALING_H
#define ECUIO_MONITOR_SCALING_H

#include <cstdint>

struct ecuio_monitor_uas {
    uint8_t id;
    bool is_signed;
    double scale;
    double offset;
    const char* unit;
};

constexpr ecuio_monitor_uas ECUIO_MONITOR_UAS[] = {
    {0x01, false, 1, 0, ""},
    {0x02, false, 0.1, 0, ""},
    {0x03, false, 0.01, 0, ""},
    {0x04, false, 0.001, 0, ""},
    {0x05, false, 0.0000305, 0, ""},
    {0x06, false, 0.000305, 0, ""},
    {0x07, false, 0.25, 0, "rpm"},
    {0x08, false, 0.01, 0, "km/h"},
    {0x09, false, 1, 0, "km/h"},
    {0x0A, false, 0.122, 0, "mV"},
    {0x0B, false, 0.001, 0, "V"},
    {0x0C, false, 0.01, 0, "V"},
    {0x0D, false, 0.00390625, 0, "mA"},
    {0x0E, false, 0.001, 0, "A"},
    {0x0F, false, 0.01, 0, "A"},
    {0x10, false, 1, 0, "ms"},
    {0x11, false, 100, 0, "ms"},
    {0x12, false, 1, 0, "s"},
    {0x13, false, 1, 0, "mOhm"},
    {0x14, false, 1, 0, "Ohm"},
    {0x15, false, 1, 0, "kOhm"},
    {0x16, false, 0.1, -40, "degC"},
    {0x17, false, 0.01, 0, "kPa"},
    {0x18, false, 0.0117, 0, "kPa"},
    {0x19, false, 0.079, 0, "kPa"},
    {0x1A, false, 1, 0, "kPa"},
    {0x1B, false, 10, 0, "kPa"},
    {0x1C, false, 0.01, 0, "deg"},
    {0x1D, false, 0.5, 0, "deg"},
    {0x1E, false, 0.0000305, 0, ""},
    {0x1F, false, 0.05, 0, ""},
    {0x20, false, 0.00390625, 0, ""},
    {0x21, false, 1, 0, "mHz"},
    {0x22, false, 1, 0, "Hz"},
    {0x23, false, 1, 0, "kHz"},
    {0x24, false, 1, 0, ""},
    {0x25, false, 1, 0, "km"},
    {0x26, false, 0.1, 0, "mV/ms"},
    {0x27, false, 0.01, 0, "g/s"},
    {0x28, false, 1, 0, "g/s"},
    {0x29, false, 0.25, 0, "Pa/s"},
    {0x2A, false, 0.001, 0, "kg/h"},
    {0x2C, false, 0.01, 0, "g/cyl"},
    {0x2D, false, 0.01, 0, "mg/stroke"},
    {0x2F, false, 0.01, 0, "%"},
    {0x30, false, 0.001526, 0, "%"},
    {0x31, false, 0.001, 0, "L"},
    {0x32, false, 0.0000305, 0, "inch"},
    {0x33, false, 0.00024414, 0, ""},
    {0x34, false, 1, 0, "min"},
    {0x35, false, 10, 0, "ms"},
    {0x36, false, 0.01, 0, "g"},
    {0x37, false, 0.1, 0, "g"},
    {0x38, false, 1, 0, "g"},
    {0x39, false, 0.01, -327.68, "%"},
    {0x81, true, 1, 0, ""},
    {0x82, true, 0.1, 0, ""},
    {0x83, true, 0.01, 0, ""},
    {0x84, true, 0.001, 0, ""},
    {0x85, true, 0.0000305, 0, ""},
    {0x86, true, 0.000305, 0, ""},
    {0x8A, true, 0.122, 0, "mV"},
    {0x8B, true, 0.001, 0, "V"},
    {0x8C, true, 0.01, 0, "V"},
    {0x8D, true, 0.00390625, 0, "mA"},
    {0x8E, true, 0.001, 0, "A"},
    {0x90, true, 1, 0, "ms"},
    {0x96, true, 0.1, 0, "degC"},
    {0x9C, true, 0.01, 0, "deg"},
    {0x9D, true, 0.5, 0, "deg"},
    {0xA8, true, 1, 0, "g/s"},
    {0xA9, true, 0.25, 0, "Pa/s"},
    {0xAF, true, 0.01, 0, "%"},
    {0xB0, true, 0.003052, 0, "%"},
    {0xB1, true, 2, 0, "mV/s"},
    {0xFD, true, 0.001, 0, "kPa"},
    {0xFE, true, 0.25, 0, "Pa"},
};

inline const ecuio_monitor_uas* ecuio_monitor_uas_find(uint8_t id)
{
    for (const ecuio_monitor_uas& u : ECUIO_MONITOR_UAS) {
        if (u.id == id) {
            return &u;
        }
    }
    return nullptr;
}

#endif
