#ifndef ECUIO_MOCK_MONITORS_H
#define ECUIO_MOCK_MONITORS_H

#include <cstdint>
#include <cstring>

struct ecuio_mock_monitor_test {
    uint8_t tid;
    uint8_t uas;
    uint16_t value;
    uint16_t min;
    uint16_t max;
};

struct ecuio_mock_monitor {
    uint8_t mid;
    uint8_t count;
    ecuio_mock_monitor_test tests[2];
};

constexpr ecuio_mock_monitor ECUIO_MOCK_MONITORS[] = {
    {0x01, 2, {{0x01, 0x0B, 450, 0, 800}, {0x02, 0x0B, 300, 100, 600}}},
    {0x21, 1, {{0x01, 0x2F, 5000, 0, 3000}}},
    {0x39, 1, {{0x01, 0x3A, 0x0100, 0, 0x0200}}},
    {0xA1, 1, {{0x01, 0x81, 0xFFFE, 0xFFF6, 0x000A}}},
};

constexpr uint32_t ECUIO_MOCK_MONITOR_REPLY_MAX = 1 + 2 * 9;

inline uint32_t ecuio_mock_monitor_refuse(uint8_t nrc, uint8_t* out)
{
    out[0] = 0x7F;
    out[1] = 0x06;
    out[2] = nrc;
    return 3;
}

inline uint32_t ecuio_mock_monitor_bitmap(uint8_t base, uint8_t* out)
{
    uint32_t bits = 0;
    for (const ecuio_mock_monitor& m : ECUIO_MOCK_MONITORS) {
        if (m.mid > base && m.mid <= base + 0x1Fu) {
            bits |= 1u << (32u - (m.mid - base));
        } else if (m.mid > base + 0x20u) {
            bits |= 1u;
        }
    }
    out[0] = 0x46;
    out[1] = base;
    for (uint32_t k = 0; k < 4; ++k) {
        out[2 + k] = static_cast<uint8_t>(bits >> (24u - 8u * k));
    }
    return 6;
}

inline uint32_t ecuio_mock_monitor_reply(const uint8_t* q, uint32_t len,
                                         uint8_t* out)
{
    if (len != 2 || q[0] != 0x06) {
        return ecuio_mock_monitor_refuse(0x13, out);
    }
    if ((q[1] & 0x1Fu) == 0) {
        return ecuio_mock_monitor_bitmap(q[1], out);
    }
    for (const ecuio_mock_monitor& m : ECUIO_MOCK_MONITORS) {
        if (m.mid != q[1]) {
            continue;
        }
        uint32_t n = 0;
        out[n++] = 0x46;
        for (uint32_t k = 0; k < m.count; ++k) {
            const ecuio_mock_monitor_test& t = m.tests[k];
            const uint16_t words[3] = {t.value, t.min, t.max};
            out[n++] = m.mid;
            out[n++] = t.tid;
            out[n++] = t.uas;
            for (const uint16_t w : words) {
                out[n++] = static_cast<uint8_t>(w >> 8);
                out[n++] = static_cast<uint8_t>(w);
            }
        }
        return n;
    }
    return ecuio_mock_monitor_refuse(0x31, out);
}

#endif
