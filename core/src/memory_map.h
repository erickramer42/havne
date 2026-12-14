#ifndef ECUIO_MEMORY_MAP_H
#define ECUIO_MEMORY_MAP_H

#include "operation_plan.h"

#include <cstdint>

namespace ecuio_operation {

inline bool span_ok(uint64_t address, uint64_t bytes)
{
    return bytes != 0 && address <= most_of(4) &&
           bytes - 1 <= most_of(4) - address;
}

inline bool meets(const memory_range& a, uint64_t address, uint64_t bytes)
{
    return a.address < address + bytes && address < a.address + a.bytes;
}

inline const memory_range* range_holding(const memory_map& m, uint32_t kind,
                                         uint64_t address, uint64_t bytes)
{
    if (!span_ok(address, bytes)) {
        return nullptr;
    }
    for (const memory_range& r : m.ranges) {
        if (r.kind == kind && address >= r.address &&
            address - r.address < r.bytes &&
            bytes <= r.bytes - (address - r.address)) {
            return &r;
        }
    }
    return nullptr;
}

inline bool whole_units(const memory_range& r, uint64_t address, uint64_t bytes)
{
    return r.erase_unit != 0 && (address - r.address) % r.erase_unit == 0 &&
           bytes % r.erase_unit == 0;
}

inline bool sector_in_map(const memory_map& m, uint64_t address, uint64_t bytes)
{
    const memory_range* r =
        range_holding(m, ECUIO_MEMORY_FLASH, address, bytes);
    return r != nullptr && whole_units(*r, address, bytes);
}

inline bool erase_id(const memory_map& m, uint16_t id)
{
    for (const uint16_t e : m.erases) {
        if (e == id) {
            return true;
        }
    }
    return false;
}

inline const char* range_fault(const memory_range& r)
{
    if (!span_ok(r.address, r.bytes)) {
        return "a range is empty or runs past the last of 4 address bytes";
    }
    if (r.kind != ECUIO_MEMORY_FLASH) {
        return r.erase_unit == 0 ? nullptr
                                 : "only a flash range takes an erase_unit";
    }
    if (r.erase_unit == 0 || r.address % r.erase_unit != 0 ||
        r.bytes % r.erase_unit != 0) {
        return "a flash range's bounds are whole erase units";
    }
    return nullptr;
}

static_assert(ECUIO_PLUGIN_MAX_BOOT == 4, "map_fault's words name the bound");

inline const char* map_fault(const memory_map& m)
{
    uint32_t boot = 0;
    for (size_t i = 0; i < m.ranges.size(); ++i) {
        const memory_range& r = m.ranges[i];
        if (const char* f = range_fault(r)) {
            return f;
        }
        boot += r.kind == ECUIO_MEMORY_BOOT ? 1u : 0u;
        for (size_t j = 0; j < i; ++j) {
            const memory_range& o = m.ranges[j];
            if (!meets(o, r.address, r.bytes)) {
                continue;
            }
            return (o.kind == ECUIO_MEMORY_BOOT) !=
                           (r.kind == ECUIO_MEMORY_BOOT)
                       ? "a boot range meets a flash or ram range"
                       : "two ranges share an address";
        }
    }
    if (boot > ECUIO_PLUGIN_MAX_BOOT) {
        return "it declares more than 4 boot ranges";
    }
    return boot != 0 ? nullptr : "it declares no boot range";
}

inline const char* closing_map_fault(const plan& p,
                                     const std::vector<memory_map>& maps)
{
    for (const closing_step& c : p.closing) {
        const uint16_t id = static_cast<uint16_t>(c.bytes[2] << 8 | c.bytes[3]);
        for (const memory_map& m : maps) {
            if (c.len >= 4 && c.bytes[0] == 0x31 && erase_id(m, id)) {
                return "its closing routine is one of the manifest's erase "
                       "routines";
            }
        }
    }
    return nullptr;
}

inline const char* kernel_map_fault(const plan& p, const memory_map& m)
{
    const kernel& k = p.helper;
    if (range_holding(m, ECUIO_MEMORY_RAM, k.ram_address, k.ram_bytes) ==
        nullptr) {
        return "its kernel's ram isn't inside one of its map's ram ranges";
    }
    for (const uint16_t id : k.starts) {
        if (erase_id(m, id)) {
            return "a start routine of its kernel is one of its map's erase "
                   "routines";
        }
    }
    return nullptr;
}

inline const char* flash_map_fault(const plan& p, const memory_map& m)
{
    const flash& f = p.writes;
    if (!erase_id(m, f.erase)) {
        return "its erase isn't one of its map's erase routines";
    }
    if (erase_id(m, f.check)) {
        return "its check is one of its map's erase routines";
    }
    for (const sector& c : f.sectors) {
        if (!sector_in_map(m, c.address, c.bytes)) {
            return "a sector isn't whole erase units of one of its map's "
                   "flash ranges";
        }
    }
    return nullptr;
}

inline const char* plan_map_fault(const plan& p)
{
    if (!p.has_map) {
        return p.has_flash || p.has_kernel ? "it names no memory map" : nullptr;
    }
    const memory_map& m = p.memory;
    const char* fault = p.has_kernel ? kernel_map_fault(p, m) : nullptr;
    for (const uint16_t id : p.helper.starts) {
        if (fault == nullptr && p.has_flash && p.has_kernel &&
            id == p.writes.check) {
            fault = "a start routine of its kernel is its check";
        }
    }
    return fault == nullptr && p.has_flash ? flash_map_fault(p, m) : fault;
}

inline bool sectors_in_map(const plan& p, const sector* list, uint32_t n)
{
    if (!p.has_map) {
        return false;
    }
    for (uint32_t i = 0; i < n; ++i) {
        bool declared = false;
        for (const sector& d : p.writes.sectors) {
            declared = declared || (d.address == list[i].address &&
                                    d.bytes == list[i].bytes);
        }
        if (!declared ||
            !sector_in_map(p.memory, list[i].address, list[i].bytes)) {
            return false;
        }
    }
    return true;
}

}

#endif
