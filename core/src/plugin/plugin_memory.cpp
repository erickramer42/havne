#include "memory_map.h"
#include "plugin_loader.h"
#include "plugin_operation_read.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace ecuio_plugin_loader {

namespace {

using ecuio_operation::memory_map;
using ecuio_operation::memory_range;

void read_segment(const Value& v, memory_range& r)
{
    expect(v, Type::object, "a range's segment");
    only_keys(v, {"byte", "at"}, "a segment");
    r.segment = static_cast<uint8_t>(
        hex_of(required(v, "byte", "a segment"), 1, 1, "a segment's byte"));
    r.segment_at = static_cast<uint8_t>(
        word_of(required(v, "at", "a segment"), {"before", "after"},
                "a segment's at", " isn't one of \"before\" and \"after\""));
}

memory_range read_memory_range(const Value& v, bool format4, bool kline)
{
    expect(v, Type::object, "a memory range");
    if (kline) {
        only_keys(v, {"name", "kind", "address", "bytes", "erase_unit", "segment"},
                  "a kwp2000 memory range");
    } else if (format4) {
        only_keys(v, {"name", "kind", "address", "bytes", "erase_unit"},
                  "a format 4 memory range");
    } else {
        only_keys(v, {"kind", "address", "bytes", "erase_unit"},
                  "a memory range");
    }
    static_assert(ECUIO_MEMORY_BOOT == 1 && ECUIO_MEMORY_FLASH == 2 &&
                      ECUIO_MEMORY_RAM == 3,
                  "the words' order is the kinds'");
    memory_range r;
    if (format4) {
        r.name = id_of(required(v, "name", "a memory range"),
                       "a memory range's name");
    }
    r.kind = word_of(required(v, "kind", "a memory range"),
                     {"boot", "flash", "ram"}, "a memory range's kind",
                     " isn't one of \"boot\", \"flash\" and \"ram\"");
    r.address = hex_of(required(v, "address", "a memory range"), 1, 4,
                       "a memory range's address");
    r.bytes = static_cast<uint64_t>(
        whole_of(required(v, "bytes", "a memory range"), 1, 0xFFFFFFFFLL + 1,
                 "a memory range's bytes"));
    const Value* unit = v.find("erase_unit");
    if (r.kind == ECUIO_MEMORY_FLASH) {
        r.erase_unit = static_cast<uint64_t>(
            whole_of(required(v, "erase_unit", "a flash range"), 1,
                     0xFFFFFFFFLL + 1, "a flash range's erase_unit"));
    } else if (unit != nullptr) {
        refuse(*unit, "only a flash range takes an erase_unit");
    }
    if (const Value* segment = v.find("segment")) {
        read_segment(*segment, r);
    }
    return r;
}

void read_shape(const Value& v, const char* what, uint8_t& address_bytes,
                uint8_t& size_bytes)
{
    expect(v, Type::object, what);
    for (const char* key : {"request", "frame"}) {
        if (const Value* stated = v.find(key)) {
            refuse(*stated, std::string(what) +
                                " states no frame: core builds every request "
                                "from the shape and the map's ranges");
        }
    }
    only_keys(v, {"address_bytes", "size_bytes"}, "a shape");
    const Value& a = required(v, "address_bytes", what);
    const Value& s = required(v, "size_bytes", what);
    const int64_t aw = whole_of(a, 0, 255, std::string(what) + "'s address_bytes");
    const int64_t sw = whole_of(s, 0, 255, std::string(what) + "'s size_bytes");
    if (aw < 2 || aw > 4) {
        refuse(a, std::string(what) + "'s address_bytes is 2 to 4");
    }
    if (sw < 1 || sw > 2) {
        refuse(s, std::string(what) + "'s size_bytes is 1 or 2");
    }
    address_bytes = static_cast<uint8_t>(aw);
    size_bytes = static_cast<uint8_t>(sw);
}

void read_kline_shapes(const Value& v, memory_map& m)
{
    for (const char* key : {"erase", "erase_record", "tail", "poll"}) {
        if (const Value* flash = v.find(key)) {
            refuse(*flash, std::string("a kwp2000 map's \"") + key +
                               "\" is a flash's, and this Havne runs no "
                               "kwp2000 flash");
        }
    }
    for (const char* key : {"address_bytes", "size_bytes"}) {
        if (const Value* uds = v.find(key)) {
            refuse(*uds, "a kwp2000 map states its \"read\" and \"upload\" "
                         "shapes, each with its own widths");
        }
    }
    const Value* read = v.find("read");
    const Value* upload = v.find("upload");
    if (read == nullptr && upload == nullptr) {
        refuse(v, "a kwp2000 map states its \"read\" or \"upload\" shape");
    }
    if (read != nullptr) {
        read_shape(*read, "the map's read", m.read_address_bytes,
                   m.read_size_bytes);
    }
    if (upload != nullptr) {
        read_shape(*upload, "the map's upload", m.upload_address_bytes,
                   m.upload_size_bytes);
    }
    m.address_bytes = std::max(m.read_address_bytes, m.upload_address_bytes);
    m.size_bytes = std::max(m.read_size_bytes, m.upload_size_bytes);
}

void read_map_values(const Value& v, memory_map& m)
{
    const Value& values = required(v, "values", "a memory map");
    expect(values, Type::array, "a memory map's values");
    if (values.items.empty() ||
        values.items.size() > ECUIO_PLUGIN_MAX_IDENT_VALUES) {
        refuse(values, "a memory map's values list 1 to " +
                           std::to_string(ECUIO_PLUGIN_MAX_IDENT_VALUES));
    }
    for (const Value& one : values.items) {
        uint8_t bytes[ECUIO_DUMP_IDENT_MAX];
        const size_t n = hex_bytes_of(one, 1, ECUIO_DUMP_IDENT_MAX,
                                      "a memory map's value", bytes);
        m.values.emplace_back(bytes, bytes + n);
    }
}

void read_map_erases(const Value& v, memory_map& m)
{
    const Value& list = required(v, "erase", "a memory map");
    expect(list, Type::array, "a memory map's erase");
    if (list.items.empty() || list.items.size() > ECUIO_PLUGIN_MAX_ERASES) {
        refuse(list, "a memory map's erase lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_ERASES) + " routines");
    }
    for (const Value& one : list.items) {
        const auto id = static_cast<uint16_t>(
            hex_of(one, 2, 2, "a memory map's erase routine"));
        if (ecuio_operation::erase_id(m, id)) {
            refuse(one, "a memory map's erase routine is given twice");
        }
        m.erases.push_back(id);
    }
    if (const Value* record = v.find("erase_record")) {
        m.erase_alfid = word_of(*record, {"alfid", "address_size"},
                                "a memory map's erase_record",
                                " isn't one of \"alfid\" and "
                                "\"address_size\"") == 1;
    }
}

constexpr size_t kMarksMax = 8;
constexpr size_t kMarkValuesMax = 16;
constexpr size_t kMarkBytesMax = 32;

void read_window(const Value& v, memory_map& m)
{
    expect(v, Type::object, "a memory map's file");
    only_keys(v, {"address", "bytes"}, "a memory map's file window");
    m.has_window = true;
    m.window_address = hex_of(required(v, "address", "a memory map's file"), 1,
                              4, "a file window's address");
    m.window_bytes = static_cast<uint64_t>(
        whole_of(required(v, "bytes", "a memory map's file"), 1,
                 ECUIO_DUMP_IMAGE_MAX, "a file window's bytes"));
    if (!ecuio_operation::span_ok(m.window_address, m.window_bytes) ||
        m.window_address + m.window_bytes - 1 >
            ecuio_operation::most_of(m.address_bytes)) {
        refuse(v, "a file window runs past the last of the map's address "
                  "bytes");
    }
}

bool inside_window(const memory_map& m, uint64_t address, size_t bytes)
{
    return address >= m.window_address &&
           address - m.window_address < m.window_bytes &&
           bytes <= m.window_bytes - (address - m.window_address);
}

void read_mark(const Value& v, memory_map& m)
{
    expect(v, Type::object, "a file mark");
    only_keys(v, {"address", "values"}, "a file mark");
    ecuio_operation::file_mark mark;
    mark.address = hex_of(required(v, "address", "a file mark"), 1, 4,
                          "a file mark's address");
    const Value& values = required(v, "values", "a file mark");
    expect(values, Type::array, "a file mark's values");
    if (values.items.empty() || values.items.size() > kMarkValuesMax) {
        refuse(values, "a file mark's values list 1 to " +
                           std::to_string(kMarkValuesMax));
    }
    for (const Value& one : values.items) {
        uint8_t bytes[kMarkBytesMax];
        const size_t n =
            hex_bytes_of(one, 1, kMarkBytesMax, "a file mark's value", bytes);
        if (ecuio_operation::range_holding(m, ECUIO_MEMORY_FLASH, mark.address,
                                           n) == nullptr) {
            refuse(one, "a file mark's value lies outside every flash range "
                        "of its map");
        }
        if (m.has_window && !inside_window(m, mark.address, n)) {
            char at[12];
            std::snprintf(at, sizeof at, "%08llX",
                          static_cast<unsigned long long>(mark.address));
            refuse(one, std::string("the file mark at ") + at +
                            " has a value outside the map's file window");
        }
        mark.values.emplace_back(bytes, bytes + n);
    }
    m.marks.push_back(std::move(mark));
}

void read_map4_extras(const Value& v, memory_map& m, bool kline)
{
    if (!kline) {
        m.address_bytes = static_cast<uint8_t>(
            whole_of(required(v, "address_bytes", "a memory map"), 1, 4,
                     "a memory map's address_bytes"));
        m.size_bytes = static_cast<uint8_t>(
            whole_of(required(v, "size_bytes", "a memory map"), 1, 4,
                     "a memory map's size_bytes"));
    }
    for (size_t i = 0; i < m.ranges.size(); ++i) {
        for (size_t j = 0; j < i; ++j) {
            if (m.ranges[j].name == m.ranges[i].name) {
                refuse(v, "memory map " + q(m.id) + " names range " +
                              q(m.ranges[i].name) + " twice");
            }
        }
        const memory_range& r = m.ranges[i];
        if (r.address + r.bytes - 1 >
            ecuio_operation::most_of(m.address_bytes)) {
            refuse(v, "memory map " + q(m.id) + "'s range " + q(r.name) +
                          " doesn't fit its address_bytes");
        }
    }
    if (const Value* window = v.find("file")) {
        read_window(*window, m);
    }
    if (const Value* marks = v.find("marks")) {
        expect(*marks, Type::array, "a memory map's marks");
        if (marks->items.empty() || marks->items.size() > kMarksMax) {
            refuse(*marks, "a memory map's marks list 1 to " +
                               std::to_string(kMarksMax));
        }
        for (const Value& one : marks->items) {
            read_mark(one, m);
        }
    }
}

memory_map read_map(const Value& v, bool format4, bool kline)
{
    expect(v, Type::object, "a memory map");
    memory_map m;
    if (kline) {
        read_kline_shapes(v, m);
        only_keys(v,
                  {"id", "did", "values", "file", "marks", "ranges", "read",
                   "upload"},
                  "a kwp2000 memory map");
    } else if (format4) {
        only_keys(v,
                  {"id", "did", "values", "erase", "erase_record",
                   "address_bytes", "size_bytes", "file", "marks", "ranges"},
                  "a format 4 memory map");
    } else {
        only_keys(v, {"id", "did", "values", "erase", "erase_record", "ranges"},
                  "a memory map");
    }
    m.id = id_of(required(v, "id", "a memory map"), "a memory map's id");
    const int did_bytes = kline ? 1 : 2;
    m.did = static_cast<uint32_t>(hex_of(required(v, "did", "a memory map"),
                                         did_bytes, did_bytes,
                                         "a memory map's did"));
    read_map_values(v, m);
    if (!kline) {
        read_map_erases(v, m);
    }
    const Value& ranges = required(v, "ranges", "a memory map");
    expect(ranges, Type::array, "a memory map's ranges");
    if (ranges.items.empty() || ranges.items.size() > ECUIO_PLUGIN_MAX_RANGES) {
        refuse(ranges, "a memory map's ranges list 1 to " +
                           std::to_string(ECUIO_PLUGIN_MAX_RANGES));
    }
    for (const Value& r : ranges.items) {
        m.ranges.push_back(read_memory_range(r, format4, kline));
    }
    if (const char* fault = ecuio_operation::map_fault(m)) {
        refuse(v, "memory map " + q(m.id) + ": " + fault);
    }
    if (format4) {
        read_map4_extras(v, m, kline);
    }
    return m;
}

void check_shared_values(const Value& at, const memory_map& m,
                         const std::vector<memory_map>& known)
{
    for (const memory_map& k : known) {
        for (const auto& value : m.values) {
            if (k.did == m.did && std::find(k.values.begin(), k.values.end(),
                                            value) != k.values.end()) {
                refuse(at, "memory maps " + q(k.id) + " and " + q(m.id) +
                               " both list one value of the identifier they "
                               "name");
            }
        }
    }
}

void read_map_list(const Value& root, bool format4, bool kline,
                   std::vector<memory_map>& out)
{
    const Value* list = root.find("memory");
    if (list == nullptr) {
        return;
    }
    expect(*list, Type::array, "\"memory\"");
    if (list->items.empty() || list->items.size() > ECUIO_PLUGIN_MAX_MAPS) {
        refuse(*list, "\"memory\" lists 1 to " +
                          std::to_string(ECUIO_PLUGIN_MAX_MAPS) + " maps");
    }
    for (const Value& v : list->items) {
        memory_map m = read_map(v, format4, kline);
        if (format4) {
            check_shared_values(v, m, out);
        }
        for (const memory_map& known : out) {
            if (known.id == m.id) {
                refuse(v, "memory map " + q(m.id) + " is given twice");
            }
        }
        out.push_back(std::move(m));
    }
}

}

void read_maps(const Value& root, std::vector<memory_map>& out)
{
    read_map_list(root, false, false, out);
}

void read_maps4(const Value& root, std::vector<memory_map>& out, bool kline)
{
    read_map_list(root, true, kline, out);
}

void bind_map(const Value& op, const std::vector<memory_map>& maps,
              ecuio_operation::plan& out)
{
    const std::string what = "operation " + q(out.id);
    const Value* named = op.find("memory");
    if (named == nullptr) {
        if (out.has_flash || out.has_kernel) {
            refuse(op, what + " writes, so it names its memory map: "
                              "\"memory\"");
        }
        return;
    }
    if (!out.has_flash && !out.has_kernel) {
        refuse(*named, what + " is a dump, which writes nothing and names "
                              "no memory map");
    }
    const std::string id = id_of(*named, what + "'s memory");
    const auto at =
        std::find_if(maps.begin(), maps.end(),
                     [&](const memory_map& m) { return m.id == id; });
    if (at == maps.end()) {
        refuse(*named, what + "'s memory " + q(id) +
                           " is none of the manifest's \"memory\"");
    }
    out.has_map = true;
    out.map_index = static_cast<uint32_t>(at - maps.begin());
    out.memory = *at;
    bool bound = false;
    for (ecuio_operation::ident& d : out.idents) {
        if (d.did == at->did) {
            d.values = at->values;
            bound = true;
        }
    }
    if (!bound) {
        refuse(*named, what + " reads no identification of its memory map's "
                              "did: the map holds only for the values it "
                              "lists");
    }
    for (const memory_range& r : at->ranges) {
        if (r.kind == ECUIO_MEMORY_BOOT) {
            out.writes.boot.push_back({r.address, r.bytes});
        }
    }
}

}

namespace {

const ecuio_operation::memory_map* map_at(const ecuio_plugin_t* plugin,
                                          uint32_t map)
{
    return map < plugin->maps.size() ? &plugin->maps[map] : nullptr;
}

}

extern "C" {

ecuio_status_t ecuio_plugin_memory_map_count(const ecuio_plugin_t* plugin,
                                             uint32_t* count)
{
    if (plugin == nullptr || count == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = static_cast<uint32_t>(plugin->maps.size());
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_memory_map(const ecuio_plugin_t* plugin,
                                       uint32_t index,
                                       ecuio_plugin_memory_map_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const ecuio_operation::memory_map* m = map_at(plugin, index);
    if (m == nullptr || out->struct_size < sizeof(ecuio_plugin_memory_map_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_plugin_memory_map_t o{};
    o.struct_size = sizeof o;
    o.flags = m->erase_alfid ? 0u : ECUIO_MEMORY_ERASE_BARE;
    o.did = m->did;
    o.value_count = static_cast<uint32_t>(m->values.size());
    o.range_count = static_cast<uint32_t>(m->ranges.size());
    o.erase_count = static_cast<uint32_t>(m->erases.size());
    ecuio_sf::copy_text(o.id, sizeof o.id, m->id);
    *out = o;
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_memory_range(const ecuio_plugin_t* plugin,
                                         uint32_t map, uint32_t index,
                                         ecuio_plugin_memory_range_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const ecuio_operation::memory_map* m = map_at(plugin, map);
    if (m == nullptr || index >= m->ranges.size() ||
        out->struct_size < sizeof(ecuio_plugin_memory_range_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_operation::memory_range& r = m->ranges[index];
    ecuio_plugin_memory_range_t o{};
    o.struct_size = sizeof o;
    o.kind = r.kind;
    o.address = r.address;
    o.bytes = r.bytes;
    o.erase_unit = r.erase_unit;
    *out = o;
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_memory_erase(const ecuio_plugin_t* plugin,
                                         uint32_t map, uint32_t index,
                                         uint16_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const ecuio_operation::memory_map* m = map_at(plugin, map);
    if (m == nullptr || index >= m->erases.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *out = m->erases[index];
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_memory_value(const ecuio_plugin_t* plugin,
                                         uint32_t map, uint32_t index,
                                         uint8_t* out, size_t capacity,
                                         size_t* count)
{
    if (plugin == nullptr || count == nullptr ||
        (out == nullptr && capacity != 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const ecuio_operation::memory_map* m = map_at(plugin, map);
    if (m == nullptr || index >= m->values.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::vector<uint8_t>& v = m->values[index];
    if (capacity != 0) {
        std::memcpy(out, v.data(), (std::min)(v.size(), capacity));
    }
    *count = v.size();
    return ECUIO_OK;
}
}
