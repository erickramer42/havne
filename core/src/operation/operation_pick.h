#ifndef ECUIO_OPERATION_PICK_H
#define ECUIO_OPERATION_PICK_H

#include "operation_plan.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ecuio_operation {

inline uint64_t file_bytes_of(const plan& p)
{
    return p.memory.has_window ? p.memory.window_bytes : image_bytes(p);
}

inline bool mark_offset(const plan& p, uint64_t address, uint64_t bytes,
                        uint64_t* at)
{
    const memory_map& m = p.memory;
    if (m.has_window) {
        if (address < m.window_address ||
            address - m.window_address > m.window_bytes ||
            bytes > m.window_bytes - (address - m.window_address)) {
            return false;
        }
        *at = address - m.window_address;
        return true;
    }
    uint64_t before = 0;
    for (const step& s : p.steps) {
        if (address >= s.address && address - s.address < s.bytes &&
            bytes <= s.bytes - (address - s.address)) {
            *at = before + (address - s.address);
            return true;
        }
        before += s.bytes;
    }
    return false;
}

inline bool mark_holds(const plan& p, const file_mark& k,
                       const std::vector<uint8_t>& file)
{
    for (const std::vector<uint8_t>& v : k.values) {
        uint64_t at = 0;
        if (mark_offset(p, k.address, v.size(), &at) &&
            at + v.size() <= file.size() &&
            std::memcmp(file.data() + at, v.data(), v.size()) == 0) {
            return true;
        }
    }
    return false;
}

inline const char* file_fault(const plan& p, const std::vector<uint8_t>& file)
{
    if (file.size() != file_bytes_of(p)) {
        return p.memory.has_window ? "its size isn't the map's file window"
                                   : "its size isn't the plan's regions end "
                                     "to end";
    }
    for (const file_mark& k : p.memory.marks) {
        if (!mark_holds(p, k, file)) {
            return "a mark of the map holds none of its values";
        }
    }
    return nullptr;
}

constexpr size_t kNoMap = static_cast<size_t>(-1);

struct pick {
    size_t map = kNoMap;
    std::string words;
};

inline pick pick_map(const std::vector<std::vector<plan>>& picks, size_t at,
                     const std::vector<uint8_t>& file)
{
    pick out;
    if (picks.empty() || at >= picks[0].size()) {
        out.words = "the plugin lists no such flash to pick a map for, and "
                    "nothing was sent";
        return out;
    }
    std::string held;
    std::string refused;
    size_t count = 0;
    bool marked = false;
    for (const std::vector<plan>& each : picks) {
        marked = marked || !each[at].memory.marks.empty();
    }
    for (size_t m = 0; m < picks.size(); ++m) {
        const plan& p = picks[m][at];
        const char* fault =
            marked && p.memory.marks.empty()
                ? "it states no marks beside a map that does, so no file "
                  "tells it from the others"
                : file_fault(p, file);
        const std::string id = "'" + p.memory.id + "'";
        if (fault == nullptr) {
            held += (held.empty() ? "" : ", ") + id;
            out.map = m;
            ++count;
        } else {
            refused += (refused.empty() ? "" : "; ") + id + ": " + fault;
        }
    }
    if (count == 1) {
        return out;
    }
    out.map = kNoMap;
    out.words = count == 0
                    ? "the file matches no memory map of the plugin, and "
                      "nothing was sent (" +
                          refused + ")"
                    : "the file matches several memory maps, " + held +
                          ": a map's marks must tell them apart, and "
                          "nothing was sent";
    return out;
}

}

#endif
