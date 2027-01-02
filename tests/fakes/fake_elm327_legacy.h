#ifndef ECUIO_TESTS_FAKE_ELM327_LEGACY_H
#define ECUIO_TESTS_FAKE_ELM327_LEGACY_H

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace fake_elm327 {

constexpr uint8_t kLegacyEngine = 0x10;

inline bool legacy_bus(char p)
{
    return p >= '1' && p <= '5';
}

inline bool legacy_kline(char p)
{
    return p >= '3' && p <= '5';
}

inline uint8_t legacy_check(char p, const uint8_t* b, size_t n)
{
    if (legacy_kline(p)) {
        unsigned sum = 0;
        for (size_t i = 0; i < n; ++i) {
            sum += b[i];
        }
        return static_cast<uint8_t>(sum & 0xFFu);
    }
    unsigned crc = 0xFFu;
    for (size_t i = 0; i < n; ++i) {
        for (int bit = 7; bit >= 0; --bit) {
            const unsigned in = (b[i] >> bit) & 1u;
            const unsigned top = (crc >> 7) & 1u;
            crc = (crc << 1) & 0xFFu;
            if ((in ^ top) != 0) {
                crc ^= 0x1Du;
            }
        }
    }
    return static_cast<uint8_t>(~crc & 0xFFu);
}

struct legacy_line {
    uint8_t b[16] = {};
    size_t n = 0;
};

inline legacy_line legacy_frame(char p, uint8_t source, const uint8_t* d,
                                size_t len)
{
    legacy_line l;
    if (p == '1') {
        l.b[l.n++] = 0x41;
        l.b[l.n++] = 0x6B;
    } else if (legacy_kline(p) && p != '3') {
        l.b[l.n++] = static_cast<uint8_t>(0x80u | len);
        l.b[l.n++] = 0xF1;
    } else {
        l.b[l.n++] = 0x48;
        l.b[l.n++] = 0x6B;
    }
    l.b[l.n++] = source;
    memcpy(l.b + l.n, d, len);
    l.n += len;
    l.b[l.n] = legacy_check(p, l.b, l.n);
    ++l.n;
    return l;
}

inline const char* legacy_text(const legacy_line& l, bool headers, bool spaces,
                               char (&text)[64])
{
    size_t n = 0;
    const size_t from = headers ? 0 : 3;
    const size_t to = headers ? l.n : l.n - 1;
    for (size_t i = from; i < to; ++i) {
        n += static_cast<size_t>(
            snprintf(text + n, sizeof(text) - n,
                     spaces && i + 1 < to ? "%02X " : "%02X", l.b[i]));
    }
    text[n] = '\0';
    return text;
}

template <typename Knobs, typename Read>
size_t legacy_second(Knobs& k, uint32_t& fours, const uint8_t* req,
                     size_t len, unsigned char* out, Read&& read)
{
    if (k.second == 0 || (k.second_after != 0 &&
                          (len < 2 || ((req[0] << 8) | req[1]) !=
                                          int{k.second_after}))) {
        return 0;
    }
    k.second_after = 0;
    if (len != 1 || req[0] != 0x04) {
        return read(out);
    }
    ++fours;
    out[0] = k.second_04 == '4' ? 0x44 : 0x7F;
    out[1] = 0x04;
    out[2] = 0x22;
    return k.second_04 == '4' ? 1 : k.second_04 == 'F' ? 3 : 0;
}

template <typename Out>
bool legacy_monitors(char p, uint8_t tid, bool filler, bool cut, Out&& out)
{
    const auto line = [&](std::initializer_list<uint8_t> d) {
        uint8_t b[8] = {};
        size_t n = 0;
        for (const uint8_t v : d) {
            b[n++] = v;
        }
        out(legacy_frame(p, kLegacyEngine, b, n));
    };
    switch (tid) {
    case 0x00:
        if (filler) {
            line({0x46, 0x00, 0xFF, 0xC0, 0x00, 0x00, 0x00});
        } else {
            line({0x46, 0x00, 0xC0, 0x00, 0x00, 0x00});
        }
        return true;
    case 0x01:
        line({0x46, 0x01, 0x01, 0x01, 0x00, 0x02, 0x00});
        line({0x46, 0x01, 0x81, 0x01, 0x00, 0x00, 0x80});
        return true;
    case 0x02:
        line({0x46, 0x02, 0x82, 0x00, 0x10, 0x00, 0x20});
        if (cut) {
            line({0x46, 0x02, 0x83, 0x00, 0x10, 0x00});
        }
        return true;
    default:
        return false;
    }
}

template <typename Out>
bool legacy_reply(char p, uint8_t source, const uint8_t* m, size_t len,
                  Out&& out)
{
    const uint8_t sid = m[0];
    if ((sid == 0x43 || sid == 0x47 || sid == 0x4A) && len >= 2) {
        const size_t codes = (len - 2) / 2;
        size_t i = 0;
        do {
            uint8_t d[7] = {sid};
            for (size_t k = 0; k < 3 && i < codes; ++k, ++i) {
                d[1 + 2 * k] = m[2 + 2 * i];
                d[2 + 2 * k] = m[3 + 2 * i];
            }
            out(legacy_frame(p, source, d, sizeof d));
        } while (i < codes);
        return true;
    }
    if (sid == 0x49 && len > 3 &&
        (m[1] == 0x02 || m[1] == 0x04 || m[1] == 0x06 || m[1] == 0x0A)) {
        uint8_t data[64] = {};
        const size_t given = len - 3 < 60 ? len - 3 : 60;
        const size_t pad = m[1] == 0x02 ? (4 - given % 4) % 4 : 0;
        memcpy(data + pad, m + 3, given);
        uint8_t seq = 1;
        for (size_t i = 0; i < pad + given; i += 4, ++seq) {
            uint8_t d[7] = {0x49, m[1], seq};
            memcpy(d + 3, data + i, 4);
            out(legacy_frame(p, source, d, sizeof d));
        }
        return true;
    }
    if (len > 7) {
        return false;
    }
    out(legacy_frame(p, source, m, len));
    return true;
}

}

#endif
