#include "memory_map.h"
#include "plugin_loader.h"
#include "plugin_operation_read.h"
#include "sha256.h"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ecuio_plugin_loader {

namespace {

using ecuio_operation::memory_map;
using ecuio_operation::memory_range;
using ecuio_operation::plan;
using ecuio_operation::step;

static_assert(ECUIO_PLUGIN_PROTOCOL_UDS == 1 &&
                  ECUIO_PLUGIN_PROTOCOL_KWP2000 == 2,
              "the words' order is the protocols'");
static_assert(ECUIO_STEP_READ == 1 && ECUIO_STEP_UPLOAD == 2,
              "the words' order is the kinds'");

struct spec {
    std::vector<std::string> regions;
    uint32_t method = ECUIO_STEP_READ;
    uint32_t chunk = 0;
    uint32_t session = ECUIO_STEP_SESSION_EXTENDED;
    uint8_t dfi = 0;
};

using blob_reader = std::function<const helper_file&(
    const Value& at, const std::string& path, const Value* sha)>;

const memory_range* region_of(const memory_map& m, const std::string& name)
{
    for (const memory_range& r : m.ranges) {
        if (r.name == name) {
            return &r;
        }
    }
    return nullptr;
}

bool in_window(const memory_map& m, const memory_range& r)
{
    return !m.has_window ||
           (r.address >= m.window_address &&
            r.address - m.window_address <= m.window_bytes &&
            r.bytes <= m.window_bytes - (r.address - m.window_address));
}

step region_step(const memory_map& m, const memory_range& r, const spec& s)
{
    step out;
    out.kind = s.method;
    out.session = s.session;
    out.name = r.name;
    out.address = r.address;
    out.bytes = r.bytes;
    out.chunk = s.chunk;
    out.address_bytes = m.address_bytes;
    out.size_bytes = m.size_bytes;
    out.dfi = s.dfi;
    return out;
}

void lower_flash(const Value& at, const memory_map& m, const spec& s, plan& out)
{
    uint64_t end = 0;
    for (const std::string& name : s.regions) {
        const memory_range& r = *region_of(m, name);
        if (r.kind != ECUIO_MEMORY_FLASH) {
            refuse(at, "region " + q(name) + " of memory map " + q(m.id) +
                           " isn't a flash range: a flash writes flash "
                           "regions");
        }
        if (!out.steps.empty() && r.address < end) {
            refuse(at, "a flash's regions are in the order of their "
                       "addresses, none sharing one");
        }
        end = r.address + r.bytes;
        step d = region_step(m, r, s);
        d.kind = ECUIO_STEP_DOWNLOAD;
        d.session = ECUIO_STEP_SESSION_PROGRAMMING;
        out.steps.push_back(std::move(d));
        out.writes.sectors.push_back({r.address, r.bytes});
    }
    for (const memory_range& r : m.ranges) {
        if (r.kind == ECUIO_MEMORY_BOOT) {
            out.writes.boot.push_back({r.address, r.bytes});
        }
    }
}

void bind_idents(const Value& at, const memory_map& m, plan& out)
{
    bool bound = false;
    for (ecuio_operation::ident& d : out.idents) {
        d.values.clear();
        if (d.did == m.did) {
            d.values = m.values;
            bound = true;
        }
    }
    if (!bound && (out.has_flash || out.has_kernel)) {
        refuse(at, "operation " + q(out.id) +
                       " reads no identification of memory map " + q(m.id) +
                       "'s did: the map holds only for the values it lists");
    }
}

void lower_for(const Value& at, const memory_map& m, uint32_t index,
               const spec& s, plan& out)
{
    out.steps.clear();
    out.writes.sectors.clear();
    out.writes.boot.clear();
    out.has_map = true;
    out.map_index = index;
    out.memory = m;
    bind_idents(at, m, out);
    if (out.has_kernel) {
        out.helper.address = out.helper.ram_address;
        out.helper.address_bytes = m.address_bytes;
        out.helper.size_bytes = m.size_bytes;
    }
    if (out.has_flash) {
        lower_flash(at, m, s, out);
        return;
    }
    for (const std::string& name : s.regions) {
        const step st = region_step(m, *region_of(m, name), s);
        if (const char* fault = ecuio_operation::step_fault(st)) {
            refuse(at, "region " + q(name) + " of memory map " + q(m.id) +
                           ": " + fault);
        }
        out.steps.push_back(st);
    }
}

void judge(const Value& at, const memory_map& m,
           const std::vector<memory_map>& maps, const spec& s, const plan& out)
{
    const char* fault = nullptr;
    for (const std::string& name : s.regions) {
        if (!in_window(m, *region_of(m, name))) {
            fault = "a region lies outside the map's file window";
        }
    }
    if (ecuio_operation::image_bytes(out) > ECUIO_DUMP_IMAGE_MAX) {
        fault = "its regions add to more than a copy holds";
    }
    if (fault == nullptr && out.has_kernel) {
        fault = ecuio_operation::kernel_fault(out);
    }
    if (fault == nullptr && out.has_flash) {
        fault = ecuio_operation::flash_fault(out);
    }
    fault = fault != nullptr ? fault : ecuio_operation::plan_map_fault(out);
    fault = fault != nullptr ? fault
                             : ecuio_operation::closing_map_fault(out, maps);
    if (fault != nullptr) {
        refuse(at, "operation " + q(out.id) + ", memory map " + q(m.id) + ": " +
                       fault);
    }
}

void read_flash4(const Value& v, plan& out, spec& s)
{
    expect(v, Type::object, "the flash");
    only_keys(v, {"erase", "check", "pass", "dfi", "overwrite_safe"},
              "a format 4 flash");
    out.writes.erase = 0xFF00;
    if (const Value* erase = v.find("erase")) {
        out.writes.erase =
            static_cast<uint16_t>(hex_of(*erase, 2, 2, "the flash's erase"));
    }
    const Value* check = v.find("check");
    if (check == nullptr) {
        refuse(v,
               "the flash declares its check routine and has no default: add "
               "\"check\", four hex digits, the routine that answers the "
               "pass bytes");
    }
    out.writes.check =
        static_cast<uint16_t>(hex_of(*check, 2, 2, "the flash's check"));
    const Value& pass = required(v, "pass", "the flash");
    const uint64_t bytes =
        hex_of(pass, 1, ECUIO_PLUGIN_PASS_MAX, "the flash's pass");
    for (size_t i = pass.text.size() / 2; i > 0; --i) {
        out.writes.pass.push_back(static_cast<uint8_t>(bytes >> (8 * (i - 1))));
    }
    if (const Value* dfi = v.find("dfi")) {
        s.dfi = static_cast<uint8_t>(hex_of(*dfi, 1, 1, "the flash's dfi"));
    }
    if (const Value* safe = v.find("overwrite_safe")) {
        expect(*safe, Type::boolean, "the flash's overwrite_safe");
        out.writes.overwrite_safe = safe->boolean;
    }
}

void read_helper(const Value& v, plan& out, const blob_reader& blob)
{
    ecuio_operation::kernel& k = out.helper;
    read_kernel(v, k, true);
    if (out.has_flash && !k.stays) {
        refuse(*v.find("stays"),
               "operation " + q(out.id) +
                   " is a flash, whose helper stays for every sector: its "
                   "kernel's \"stays\" is true");
    }
    k.routine = static_cast<uint16_t>(hex_of(
        required(v, "routine", "the kernel"), 2, 2, "the kernel's routine"));
    if (const Value* option = v.find("option")) {
        k.option_len = static_cast<uint8_t>(
            hex_bytes_of(*option, 1, ECUIO_PLUGIN_MAX_OPTION,
                         "the kernel's option", k.option));
    }
    if (const Value* dfi = v.find("dfi")) {
        k.dfi = static_cast<uint8_t>(hex_of(*dfi, 1, 1, "the kernel's dfi"));
    }
    const Value& file = required(v, "file", "the kernel");
    k.file = path_of(file, "the kernel's file");
    const helper_file& h = blob(file, k.file, v.find("sha256"));
    k.blob = h.blob;
    ecuio_sha256::hasher hash;
    hash.add(k.blob.data(), k.blob.size());
    hash.finish(k.sha256);
    k.download_name = "helper-download";
    k.routine_name = "helper-routine";
}

void read_regions(const Value& op, const std::vector<memory_map>& maps,
                  const plan& out, spec& s)
{
    const std::string what = "operation " + q(out.id);
    const Value& list = required(op, "regions", what);
    expect(list, Type::array, what + "'s regions");
    const size_t most =
        std::min<size_t>(ECUIO_PLUGIN_MAX_SECTORS, ECUIO_PLUGIN_MAX_STEPS);
    if (list.items.empty() || list.items.size() > most) {
        refuse(list, what + "'s regions lists 1 to " + std::to_string(most));
    }
    for (const Value& v : list.items) {
        const std::string name = id_of(v, what + "'s region");
        if (std::find(s.regions.begin(), s.regions.end(), name) !=
            s.regions.end()) {
            refuse(v, what + " names region " + q(name) + " twice");
        }
        if (out.has_kernel && (name == out.helper.download_name ||
                               name == out.helper.routine_name)) {
            refuse(v, what + " names region " + q(name) +
                          ", which is also a step of its helper: a step is "
                          "given twice");
        }
        for (const memory_map& m : maps) {
            if (region_of(m, name) == nullptr) {
                refuse(v, what + "'s region " + q(name) +
                              " isn't a range of memory map " + q(m.id));
            }
        }
        s.regions.push_back(name);
    }
}

void read_method(const Value& op, plan& out, spec& s)
{
    const std::string what = "operation " + q(out.id);
    if (out.has_flash) {
        for (const char* key : {"method", "chunk", "session"}) {
            if (const Value* v = op.find(key)) {
                refuse(*v,
                       what + " is a flash, whose downloads take no " + q(key));
            }
        }
        return;
    }
    s.method =
        word_of(required(op, "method", what), {"read", "upload"},
                what + "'s method", " isn't one of \"read\" and \"upload\"");
    const Value* chunk = op.find("chunk");
    if (s.method == ECUIO_STEP_READ) {
        s.chunk = static_cast<uint32_t>(whole_of(required(op, "chunk", what), 1,
                                                 ecuio_operation::kChunkMax,
                                                 what + "'s chunk"));
    } else if (chunk != nullptr) {
        refuse(*chunk, what + " is an upload, which takes no \"chunk\": the "
                              "module names its block");
    }
    const Value* session = op.find("session");
    if (out.has_kernel) {
        if (session != nullptr) {
            refuse(*session, what + " is a kernel read, which runs in the "
                                    "programming session");
        }
        s.session = ECUIO_STEP_SESSION_PROGRAMMING;
    } else if (session != nullptr) {
        s.session =
            word_of(*session, {"extended", "programming"}, what + "'s session",
                    " isn't one of \"extended\" and \"programming\"") == 1
                ? ECUIO_STEP_SESSION_EXTENDED
                : ECUIO_STEP_SESSION_PROGRAMMING;
    }
}

void read_level(const Value& op, const conversation& c, plan& out)
{
    const std::string what = "operation " + q(out.id);
    out.ecu = 0;
    out.rx_id = c.ecus[0].rx;
    out.tx_id = c.ecus[0].tx;
    const Value& level = required(op, "level", what);
    out.level = static_cast<uint8_t>(hex_of(level, 1, 1, what + "'s level"));
    bool declared = false;
    for (const ecuio_plugin_security_level_t& l : c.levels) {
        declared = declared || l.level == out.level;
    }
    if (!declared) {
        refuse(level, what + "'s level isn't one the conversation's security "
                             "declares");
    }
}

void read_kind(const Value& op, plan& out, spec& s, const blob_reader& blob)
{
    static_assert(ECUIO_OPERATION_KIND_KERNEL_READ == 2 &&
                      ECUIO_OPERATION_KIND_FLASH == 3,
                  "the words' order is the kinds'");
    const std::string what = "operation " + q(out.id);
    out.kind = word_of(required(op, "kind", what),
                       {"dump", "kernel_read", "flash"}, what + "'s kind",
                       " isn't one this Havne runs: \"dump\", "
                       "\"kernel_read\" and \"flash\"");
    const Value* kernel = op.find("kernel");
    const Value* flash = op.find("flash");
    out.has_flash = out.kind == ECUIO_OPERATION_KIND_FLASH;
    out.has_kernel = out.kind == ECUIO_OPERATION_KIND_KERNEL_READ ||
                     (out.has_flash && kernel != nullptr);
    if (out.has_kernel) {
        read_helper(required(op, "kernel", what), out, blob);
    } else if (kernel != nullptr) {
        refuse(*kernel, what + " is a dump, which takes no \"kernel\"");
    }
    if (out.has_flash) {
        read_flash4(required(op, "flash", what), out, s);
    } else if (flash != nullptr) {
        refuse(*flash, what + " isn't a flash, which alone takes \"flash\"");
    }
}

plan read_operation4(const Value& op, const conversation& c,
                     const std::vector<conversation_ecu>& ecus,
                     const std::vector<memory_map>& maps,
                     const blob_reader& blob, spec& s)
{
    expect(op, Type::object, "an operation");
    if (const Value* memory = op.find("memory")) {
        refuse(*memory, "a format 4 operation names regions, never a memory "
                        "map: the identifier the module answers picks it");
    }
    only_keys(op,
              {"id",
               "kind",
               "title",
               "level",
               "ident",
               "kernel",
               "flash",
               "regions",
               "method",
               "chunk",
               "session",
               "leave",
               "entry_wait_ms",
               "settle_ms",
               "unlock_pause_ms",
               "step_pause_ms",
               "retry_ms",
               "closing",
               "closing_settle_ms",
               "closing_hold_ms",
               "close"},
              "a format 4 operation");
    plan out;
    out.id = id_of(required(op, "id", "an operation"), "an operation's id");
    const std::string what = "operation " + q(out.id);
    read_kind(op, out, s, blob);
    out.title =
        plain_of(required(op, "title", what), 1, 63, what + "'s title", false);
    read_level(op, c, out);
    if (const Value* list = op.find("ident")) {
        read_ident(*list, c, out, true);
    }
    read_regions(op, maps, out, s);
    read_method(op, out, s);
    lower_for(op, maps[0], 0, s, out);
    read_plan_timing(op, out);
    read_close(op, out);
    if (const Value* list = op.find("closing")) {
        read_closing(*list, ecus, out);
    }
    return out;
}

Value* member_of(Value& v, const char* key)
{
    for (Member& m : v.members) {
        if (m.key == key) {
            return &m.value;
        }
    }
    return nullptr;
}

// trap: sha256 is hashed last wherever it sits: folder and packed agree
void sha_last(Value& v, const std::string& hex)
{
    const auto at =
        std::find_if(v.members.begin(), v.members.end(),
                     [](const Member& m) { return m.key == "sha256"; });
    Member m;
    if (at != v.members.end()) {
        m = std::move(*at);
        v.members.erase(at);
    } else if (hex.empty()) {
        return;
    } else {
        m.key = "sha256";
        m.value.type = Type::string;
        m.value.text = hex;
    }
    v.members.push_back(std::move(m));
}

}

void loader::list_flashes(ecuio_plugin& p)
{
    p.picks.assign(p.maps.size(), {});
    for (size_t k = 0; k < p.lowered[0].size(); ++k) {
        if (!p.lowered[0][k].has_flash) {
            continue;
        }
        for (size_t m = 0; m < p.maps.size(); ++m) {
            p.picks[m].push_back(p.lowered[m][k]);
            p.picks[m].back().by_file = true;
        }
        plan listed = p.lowered[0][k];
        listed.by_file = true;
        listed.has_map = false;
        listed.map_index = 0;
        listed.memory = memory_map{};
        listed.has_kernel = false;
        listed.helper = ecuio_operation::kernel{};
        listed.steps.clear();
        listed.writes.sectors.clear();
        listed.writes.boot.clear();
        for (ecuio_operation::ident& d : listed.idents) {
            d.values.clear();
        }
        p.operations.push_back(std::move(listed));
    }
}

void loader::read_family(const Value& root, ecuio_plugin& p)
{
    const Value& protocol = required(root, "protocol", "the manifest");
    p.protocol = word_of(protocol, {"uds", "kwp2000"}, "\"protocol\"",
                         " isn't one of \"uds\" and \"kwp2000\"");
    if (p.protocol == ECUIO_PLUGIN_PROTOCOL_KWP2000) {
        refuse(protocol, "this Havne runs no kwp2000 plan");
    }
    const Value* conversation = root.find("conversation");
    const Value* operations = root.find("operations");
    p.tiers = ECUIO_PLUGIN_TIER_DATA;
    p.tiers |= conversation != nullptr ? ECUIO_PLUGIN_TIER_CONVERSATION : 0u;
    p.tiers |= operations != nullptr ? ECUIO_PLUGIN_TIER_OPERATION : 0u;
    if (operations != nullptr && conversation == nullptr) {
        refuse(*operations, "\"operations\" needs \"conversation\": a plan "
                            "names the level its key module computes for");
    }
    if (const Value* memory = root.find("memory");
        memory != nullptr && operations == nullptr) {
        refuse(*memory, "\"memory\" is the operation tier's, which a manifest "
                        "without \"operations\" doesn't hold");
    }
}

void loader::read_target(const Value& root)
{
    const Value& target = required(root, "target", "the manifest");
    const std::string& id = text_of(target, 1, 31, "\"target\"");
    const Value* ecus = root.find("ecus");
    const Value* found = nullptr;
    if (ecus != nullptr && ecus->type == Type::array) {
        for (const Value& d : ecus->items) {
            const Value* did = d.type == Type::object ? d.find("id") : nullptr;
            if (did != nullptr && did->type == Type::string &&
                did->text == id && d.find("rx") != nullptr) {
                found = &d;
            }
        }
    }
    if (found == nullptr) {
        refuse(target, "\"target\" " + q(id) + " isn't one \"ecus\" lists");
    }
    target_.id = id;
    ecuio_sf::ecu_addresses(*found, &target_.rx, &target_.tx);
}

const helper_file& loader::helper_at(const Value& file, const std::string& path,
                                     const Value* sha, ecuio_plugin& p)
{
    std::string want;
    uint8_t named[32] = {};
    if (sha != nullptr) {
        want = text_of(*sha, 64, 64, "the kernel's sha256");
        for (size_t i = 0; i < want.size(); ++i) {
            const char ch = want[i];
            const bool digit = ch >= '0' && ch <= '9';
            if (!digit && !(ch >= 'a' && ch <= 'f')) {
                refuse(*sha, "the kernel's sha256 takes 64 of 0-9 and a-f");
            }
            const int v = digit ? ch - '0' : ch - 'a' + 10;
            named[i / 2] = static_cast<uint8_t>(named[i / 2] * 16 + v);
        }
    } else if (packed()) {
        refuse(file, "a packed plugin's kernel needs its \"sha256\": the "
                     "helper's, 64 hex digits");
    }
    auto found =
        std::find_if(p.helpers.begin(), p.helpers.end(),
                     [&](const helper_file& h) { return h.path == path; });
    if (found == p.helpers.end()) {
        helper_file h;
        h.path = path;
        read_blob(file, path, sha != nullptr ? named : nullptr, h.blob);
        p.helpers.push_back(std::move(h));
        found = p.helpers.end() - 1;
    }
    uint8_t digest[32];
    ecuio_sha256::hasher hash;
    hash.add(found->blob.data(), found->blob.size());
    hash.finish(digest);
    const std::string have = ecuio_sha256::hex(digest);
    if (sha == nullptr) {
        helper_sha_filled_.emplace_back(path, have);
    } else if (have != want) {
        refuse(*sha, "file " + q(path) + " has SHA-256 " + have +
                         ", and the manifest says " + want);
    }
    return *found;
}

void loader::fill_hashes(Value& manifest) const
{
    Value* conversation = member_of(manifest, "conversation");
    Value* code =
        conversation != nullptr ? member_of(*conversation, "code") : nullptr;
    if (code != nullptr) {
        sha_last(*code, code_sha_filled_);
    }
    Value* operations = member_of(manifest, "operations");
    if (operations == nullptr) {
        return;
    }
    for (Value& op : operations->items) {
        Value* kernel = member_of(op, "kernel");
        Value* file = kernel != nullptr ? member_of(*kernel, "file") : nullptr;
        std::string hex;
        for (const auto& filled : helper_sha_filled_) {
            if (file != nullptr && filled.first == file->text) {
                hex = filled.second;
            }
        }
        if (kernel != nullptr) {
            sha_last(*kernel, hex);
        }
    }
}

void loader::read_operations4(const Value& root, ecuio_plugin& p)
{
    const Value* ops = root.find("operations");
    if (ops == nullptr) {
        return;
    }
    expect(*ops, Type::array, "\"operations\"");
    if (ops->items.empty() || ops->items.size() > ECUIO_PLUGIN_MAX_OPERATIONS) {
        refuse(*ops, "\"operations\" lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_OPERATIONS));
    }
    read_maps4(root, p.maps);
    if (p.maps.empty()) {
        refuse(*ops, "\"operations\" needs \"memory\": the maps its plans' "
                     "regions are named in");
    }
    ecuio_least::raise(p.least, ecuio_least::kMemoryMap);
    const std::vector<conversation_ecu> ecus = manifest_ecus(root);
    const blob_reader blob = [&](const Value& at, const std::string& path,
                                 const Value* sha) -> const helper_file& {
        return helper_at(at, path, sha, p);
    };
    p.lowered.assign(p.maps.size(), {});
    for (const Value& op : ops->items) {
        spec s;
        const plan base =
            read_operation4(op, *p.conversation, ecus, p.maps, blob, s);
        for (const auto& known : p.lowered[0]) {
            if (known.id == base.id) {
                refuse(op, "operation " + q(base.id) + " is given twice");
            }
        }
        if (base.close_ignition_off) {
            ecuio_least::raise(p.least, ecuio_least::kCloseIgnitionOff);
        }
        for (size_t i = 0; i < p.maps.size(); ++i) {
            plan lowered = base;
            if (i > 0) {
                lower_for(op, p.maps[i], static_cast<uint32_t>(i), s, lowered);
            }
            judge(op, p.maps[i], p.maps, s, lowered);
            p.lowered[i].push_back(std::move(lowered));
        }
    }
    list_flashes(p);
}

}
