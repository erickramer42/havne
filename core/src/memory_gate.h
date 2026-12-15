#ifndef ECUIO_MEMORY_GATE_H
#define ECUIO_MEMORY_GATE_H

#include "memory_map.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ecuio_operation {

struct helper_gate {
    bool open = false;
    bool loaded = false;
    uint8_t asked = 0;
    uint8_t counter = 0;
    uint32_t asked_len = 0;
    uint64_t acked = 0;
    uint64_t whole = 0;
    uint64_t block_most = 0;
};

inline uint64_t wire_number(const uint8_t* at, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) {
        v = v << 8 | at[i];
    }
    return v;
}

inline bool helper_open_ok(const plan& p, const uint8_t* pdu, uint32_t len)
{
    const kernel& k = p.helper;
    if (!p.has_kernel || len < 3 || pdu[1] != k.dfi) {
        return false;
    }
    const unsigned a = pdu[2] & 0x0Fu;
    const unsigned n = pdu[2] >> 4;
    if (a != k.address_bytes || n != k.size_bytes || len != 3u + a + n) {
        return false;
    }
    const uint64_t address = wire_number(pdu + 3, a);
    const uint64_t bytes = wire_number(pdu + 3 + a, n);
    return address == k.address && bytes == k.blob.size() &&
           address >= k.ram_address && bytes <= k.ram_bytes &&
           address - k.ram_address <= k.ram_bytes - bytes &&
           range_holding(p.memory, ECUIO_MEMORY_RAM, address, bytes) != nullptr;
}

inline bool helper_wire_ok(helper_gate& g, const plan& p, const uint8_t* pdu,
                           uint32_t len, bool closing)
{
    switch (pdu[0]) {
    case 0x34:
        return !g.open && helper_open_ok(p, pdu, len);
    case 0x36:
        if (!g.open) {
            return len == 2;
        }
        return len >= 3 && pdu[1] == g.counter && len <= g.block_most &&
               g.acked + (len - 2) <= p.helper.blob.size() &&
               std::memcmp(pdu + 2, p.helper.blob.data() + g.acked, len - 2) ==
                   0;
    case 0x37:
        return len == 1 &&
               (!g.open || closing || g.acked == p.helper.blob.size());
    default:
        return true;
    }
}

inline bool helper_start(const plan& p, const uint8_t* pdu, uint32_t len)
{
    if (len < 4 || pdu[0] != 0x31 || pdu[1] != 0x01) {
        return false;
    }
    const uint16_t id = static_cast<uint16_t>(pdu[2] << 8 | pdu[3]);
    for (const uint16_t start : p.helper.starts) {
        if (start == id) {
            return true;
        }
    }
    return false;
}

inline bool helper_asks(const plan& p, const uint8_t* pdu, uint32_t len)
{
    return pdu[0] == 0x34 || pdu[0] == 0x36 || pdu[0] == 0x37 ||
           helper_start(p, pdu, len);
}

inline bool wire_ok(helper_gate& g, const plan& p, const uint8_t* pdu,
                    uint32_t len, bool closing = false, bool past_floor = false)
{
    if (len < 1 || pdu[0] == 0x3D) {
        return false;
    }
    if (past_floor && helper_asks(p, pdu, len)) {
        return false;
    }
    if (len >= 4 && pdu[0] == 0x31 &&
        erase_id(p.memory, static_cast<uint16_t>(pdu[2] << 8 | pdu[3]))) {
        return false;
    }
    if (helper_start(p, pdu, len) && !g.loaded) {
        return false;
    }
    if (!helper_wire_ok(g, p, pdu, len, closing)) {
        return false;
    }
    if (pdu[0] == 0x10 || pdu[0] == 0x11 || pdu[0] == 0x34) {
        g.loaded = false;
    }
    if (pdu[0] == 0x34) {
        g.whole = p.helper.blob.size();
    }
    const bool download =
        pdu[0] == 0x34 || (g.open && (pdu[0] == 0x36 || pdu[0] == 0x37));
    g.asked = download ? pdu[0] : uint8_t{0};
    g.asked_len = len;
    return true;
}

inline void wire_answered(helper_gate& g, const uint8_t* d, size_t n)
{
    const uint8_t was = g.asked;
    if (was == 0 || n < 1 || d[0] != static_cast<uint8_t>(was + 0x40)) {
        return;
    }
    g.asked = 0;
    if (was == 0x34) {
        const unsigned sized = n >= 2 ? d[1] >> 4 : 0;
        if (sized < 1 || sized > 4 || n != 2u + sized) {
            return;
        }
        g.block_most = wire_number(d + 2, sized);
        g.open = true;
        g.acked = 0;
        g.counter = 1;
    } else if (was == 0x36 && n == 2 && d[1] == g.counter) {
        g.acked += g.asked_len - 2;
        ++g.counter;
    } else if (was == 0x37) {
        g.loaded = g.acked == g.whole;
        g.open = false;
    }
}

}

#endif
