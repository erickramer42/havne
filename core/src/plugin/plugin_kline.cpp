#include "hex.h"
#include "json_build.h"
#include "kwp2_ceiling.h"
#include "kwp3_ceiling.h"
#include "memory_map.h"
#include "plugin_kline.h"
#include "plugin_loader.h"
#include "plugin_operation_read.h"

#include <algorithm>
#include <string>
#include <vector>

namespace ecuio_plugin_loader {

namespace {

using ecuio_operation::memory_map;
using ecuio_operation::plan;
using ecuio_operation::step;

const char kNoFlash[] = "this Havne runs no kwp2000 flash";

uint8_t byte_of(const Value& v, const std::string& what)
{
    return static_cast<uint8_t>(hex_of(v, 1, 1, what));
}

void read_rate(const Value& at, const char* byte_key, const char* rate_key,
               const std::string& what, bool rides, uint8_t& byte,
               uint32_t& rate)
{
    const Value* b = at.find(byte_key);
    const Value* r = at.find(rate_key);
    if (b == nullptr && r == nullptr) {
        return;
    }
    if (!rides) {
        refuse(b != nullptr ? *b : *r,
               what + "'s rate byte rides a session: it states \"session\"");
    }
    if (r == nullptr) {
        refuse(*b, what + ": a rate byte needs its \"rate\", the bit/s it "
                          "means");
    }
    if (b == nullptr) {
        refuse(*r, what + ": a rate needs its \"rate_byte\"");
    }
    byte = byte_of(*b, what + "'s " + byte_key);
    const int64_t bits = whole_of(*r, 0, INT32_MAX, what + "'s " + rate_key);
    if (bits < ecuio_kline::kRateMin || bits > ecuio_kline::kRateMax) {
        refuse(*r, what + "'s rate is 1200 to 250000 bit/s");
    }
    rate = static_cast<uint32_t>(bits);
}

void read_engine(const Value& v, const std::string& id, kline_ecu& e)
{
    const std::string what = "ecu " + q(id) + "'s engine_speed";
    expect(v, Type::object, what);
    only_keys(v, {"service", "id", "offset", "bytes"}, "an engine_speed");
    const Value& service = required(v, "service", what);
    const std::string& s = text_of(service, 1, 2, what + "'s service");
    if (s != "21" && s != "22") {
        refuse(service, what + "'s service isn't one of \"21\" and \"22\": "
                               "core never sends 01 0C on a maker link");
    }
    e.engine_service = s == "21" ? 0x21 : 0x22;
    const size_t width = e.engine_service == 0x21 ? 1 : 2;
    e.engine_id = static_cast<uint16_t>(
        hex_of(required(v, "id", what), width, width, what + "'s id"));
    e.engine_offset = static_cast<uint8_t>(
        whole_of(required(v, "offset", what), 0, 253, what + "'s offset"));
    e.engine_bytes = static_cast<uint8_t>(
        whole_of(required(v, "bytes", what), 1, 4, what + "'s bytes"));
    if (e.engine_offset + e.engine_bytes > ecuio_kline::kRoomWithLength) {
        refuse(v, what + " reads past an answer's room");
    }
    e.has_engine = true;
}

void read_codes(const Value& v, const std::string& id, kline_ecu& e)
{
    const std::string what = "ecu " + q(id) + "'s codes";
    expect(v, Type::object, what);
    for (const char* key : {"service", "request", "groups"}) {
        if (const Value* stated = v.find(key)) {
            refuse(*stated, what + " state fields alone: core builds both "
                                   "requests (the 18 and the 14) from one "
                                   "status byte and one group");
        }
    }
    only_keys(v, {"status", "group", "width"}, "the codes");
    e.codes_status = byte_of(required(v, "status", what), what + "' status");
    e.codes_group = static_cast<uint16_t>(
        hex_of(required(v, "group", what), 2, 2, what + "' group"));
    e.codes_width = static_cast<uint8_t>(
        whole_of(required(v, "width", what), 2, 4, "the codes' width"));
    e.has_codes = true;
}

kline_ecu read_ecu(const Value& v)
{
    expect(v, Type::object, "an ECU");
    kline_ecu e;
    e.id = text_of(required(v, "id", "a kwp2000 ECU"), 1, 31, "an ECU's id");
    const std::string what = "ecu " + q(e.id);
    for (const char* key : {"rx", "tx"}) {
        if (const Value* can = v.find(key)) {
            refuse(*can, what + " is a kwp2000 module, which states "
                                "\"address\", never \"rx\" or \"tx\"");
        }
    }
    for (const char* key :
         {"header", "parity", "check", "checksum", "format_byte"}) {
        if (const Value* envelope = v.find(key)) {
            refuse(*envelope, what + ": core fixes the envelope: an ECU picks "
                                     "a \"framing\" word, never a header, a "
                                     "parity or a check byte");
        }
    }
    if (const Value* signin = v.find("signin")) {
        refuse(*signin, what + ": this Havne reads no sign-in yet: it comes "
                               "with the sign-in's own keys and budget");
    }
    only_keys(v,
              {"id", "name", "reads", "address", "framing", "session",
               "rate_byte", "rate", "engine_speed", "codes", "dynamic_id"},
              "a kwp2000 ECU");
    e.address = ecuio_sf::kline_address_of(
        required(v, "address", "a kwp2000 ECU"), e.id);
    if (const Value* framing = v.find("framing")) {
        e.framing = word_of(*framing, {"iso14230", "kwp2000_star"},
                            what + "'s framing",
                            " isn't one of \"iso14230\" and \"kwp2000_star\"");
    }
    const Value* session = v.find("session");
    if (session != nullptr) {
        e.session = byte_of(*session, what + "'s session");
        if (!ecuio_kwp_session_byte_ok(e.session)) {
            refuse(*session, what + "'s session " + session->text +
                                 " isn't a session byte an ECU states: 81 is "
                                 "the default session core enters, 85 a "
                                 "plan's");
        }
    }
    read_rate(v, "rate_byte", "rate", what, session != nullptr, e.rate_byte,
              e.rate);
    if (const Value* engine = v.find("engine_speed")) {
        read_engine(*engine, e.id, e);
    }
    if (const Value* codes = v.find("codes")) {
        read_codes(*codes, e.id, e);
    }
    if (const Value* dynamic = v.find("dynamic_id")) {
        e.dynamic_id = byte_of(*dynamic, what + "'s dynamic_id");
        e.has_dynamic_id = true;
    }
    return e;
}

Value signal_part(const Value& v)
{
    Value out = ecuio_json::empty_of(Type::object);
    for (const char* key : {"id", "address", "name", "reads"}) {
        if (const Value* given = v.find(key)) {
            ecuio_json::add(out, key, *given);
        }
    }
    return out;
}

void refuse_flash(const Value& op, const std::string& what)
{
    for (const char* key : {"flash", "kernel", "held_init", "erase_record",
                            "tail", "poll"}) {
        if (const Value* v = op.find(key)) {
            refuse(*v, what + "'s \"" + key + "\" is a flash's, and " +
                           kNoFlash);
        }
    }
    const Value& kind = required(op, "kind", what);
    if (kind.type == Type::string &&
        (kind.text == "flash" || kind.text == "kernel_read")) {
        refuse(kind, what + " is a " + kind.text + ", and " + kNoFlash);
    }
    const Value* init = op.find("init");
    if (init != nullptr && init->type == Type::string &&
        init->text == "held") {
        refuse(*init, what + " holds its init, which is a flash's, and " +
                          kNoFlash);
    }
    for (const char* key : {"closing", "closing_settle_ms", "closing_hold_ms"}) {
        if (const Value* v = op.find(key)) {
            refuse(*v, what + ": core alone closes a kwp2000 run: its codes "
                              "and their clear are core's");
        }
    }
    if (const Value* ident = op.find("ident")) {
        refuse(*ident, what + " reads its 1A identifier from the map: a "
                              "kwp2000 dump states no \"ident\"");
    }
    if (const Value* chunk = op.find("chunk")) {
        refuse(*chunk, what + " states its \"block\", the bytes a block asks, "
                              "never a \"chunk\"");
    }
    if (const Value* memory = op.find("memory")) {
        refuse(*memory, "a format 4 operation names regions, never a memory "
                        "map: the identifier the module answers picks it");
    }
}

void read_init(const Value& op, const kline_ecu& e, plan& out)
{
    const std::string what = "operation " + q(out.id);
    const Value& init = required(op, "init", what);
    const std::string& t = text_of(init, 1, 16, what + "'s init");
    const char* const words =
        " isn't one of \"fast\", \"5baud:<address>\" and \"none\"";
    if (t == "fast") {
        out.kline.init = ecuio_kline::kInitFast;
    } else if (t == "none") {
        out.kline.init = ecuio_kline::kInitNone;
    } else if (t.size() == 8 && t.compare(0, 6, "5baud:") == 0 &&
               ecuio_hex::value(t[6], true) >= 0 &&
               ecuio_hex::value(t[7], true) >= 0) {
        out.kline.init = ecuio_kline::kInit5Baud;
        out.kline.init_address =
            static_cast<uint8_t>(ecuio_hex::value(t[6], true) * 16 +
                                 ecuio_hex::value(t[7], true));
        if (out.kline.init_address != e.address) {
            refuse(init, what + "'s 5baud address isn't the ECU's: the init "
                                "goes to the plan's module alone");
        }
    } else {
        refuse(init, what + "'s init " + q(t) + words);
    }
    const Value* header = op.find("header");
    if (out.kline.init != ecuio_kline::kInitNone) {
        if (header != nullptr) {
            refuse(*header, what + ": the init's key bytes set the header "
                                   "form, so it states no \"header\"");
        }
        return;
    }
    if (header == nullptr) {
        refuse(init, what + "'s init \"none\" needs its \"header\": "
                            "\"length_byte\" or \"no_length_byte\"");
    }
    out.kline.header =
        word_of(*header, {"length_byte", "no_length_byte"}, what + "'s header",
                " isn't one of \"length_byte\" and \"no_length_byte\"") == 1
            ? ecuio_kline::kHeaderLength
            : ecuio_kline::kHeaderNoLength;
}

void read_timing(const Value& v, const std::string& what, plan& out)
{
    expect(v, Type::object, what + "'s timing");
    only_keys(v, {"p2min", "p2max", "p3min", "p3max", "p4min", "restore"},
              "the timing");
    const char* const names[] = {"p2min", "p2max", "p3min", "p3max", "p4min"};
    static_assert(sizeof names / sizeof names[0] == kKwpTimingBytes,
                  "83 03 states five bytes");
    for (size_t i = 0; i < kKwpTimingBytes; ++i) {
        out.kline.timing[i] =
            byte_of(required(v, names[i], what + "'s timing"),
                    "the timing's " + std::string(names[i]));
    }
    if (const Value* restore = v.find("restore")) {
        expect(*restore, Type::boolean, "the timing's restore");
        out.kline.timing_restore = restore->boolean;
    }
    const uint32_t p3max_ms = out.kline.timing[3] * ecuio_kline::kP3maxStepMs;
    if ((out.kline.timing[3] == 0xFF || p3max_ms > ecuio_kline::kP3maxCapMs) &&
        !out.kline.timing_restore) {
        refuse(*v.find("p3max"),
               what + "'s P3max is over core's cap of 20 s: the plan states "
                      "\"restore\" (83 01) before its leave");
    }
    out.kline.has_timing = true;
}

void read_leave(const Value& op, const std::string& what, plan& out)
{
    if (const Value* leave = op.find("leave")) {
        const uint32_t w =
            word_of(*leave, {"reset", "default", "none"}, what + "'s leave",
                    " isn't one of \"reset\", \"default\" and \"none\"");
        out.kline.leave = w == 1   ? ecuio_kline::kLeaveReset
                          : w == 2 ? ecuio_kline::kLeaveDefault
                                   : ecuio_kline::kLeaveNone;
    }
    const Value* byte = op.find("leave_rate_byte");
    const Value* rate = op.find("leave_rate");
    if ((byte != nullptr || rate != nullptr) &&
        out.kline.leave != ecuio_kline::kLeaveDefault) {
        refuse(byte != nullptr ? *byte : *rate,
               what + ": a leave's rate byte rides \"default\" (10 81)");
    }
    read_rate(op, "leave_rate_byte", "leave_rate", what, true,
              out.kline.leave_rate_byte, out.kline.leave_rate);
}

void read_block(const Value& op, const std::string& what, plan& out)
{
    const uint32_t room = out.kline.header == ecuio_kline::kHeaderNoLength
                              ? ecuio_kline::kRoomWithoutLength
                              : ecuio_kline::kRoomWithLength;
    out.kline.block = room;
    if (const Value* block = op.find("block")) {
        const int64_t n = whole_of(*block, 0, INT32_MAX, what + "'s block");
        if (n < 1 || n > room) {
            refuse(*block, what + "'s block is 1 to " + std::to_string(room) +
                               ", the room of its header form");
        }
        out.kline.block = static_cast<uint32_t>(n);
    }
}

void read_kline_close(const Value& op, const kline_ecu& e,
                      const std::string& what, plan& out)
{
    const Value* close = op.find("close");
    if (close == nullptr) {
        return;
    }
    const std::string& word = text_of(*close, 1, 31, what + "'s close");
    if (word != "ignition_off") {
        refuse(*close, what + "'s close " + q(word) +
                           " isn't one this Havne runs: \"ignition_off\"");
    }
    if (!e.has_codes) {
        refuse(*close, what + "'s \"ignition_off\" close clears by core's "
                              "14, which needs the ECU's \"codes\"");
    }
    out.close_ignition_off = true;
}

struct regions {
    std::vector<std::string> names;
    uint32_t method = ECUIO_STEP_READ;
};

plan read_plan(const Value& op, const conversation& c, const kline_ecu& e,
               const std::vector<memory_map>& maps, regions& r)
{
    expect(op, Type::object, "an operation");
    const Value& id = required(op, "id", "an operation");
    plan out;
    out.id = id_of(id, "an operation's id");
    const std::string what = "operation " + q(out.id);
    refuse_flash(op, what);
    only_keys(op,
              {"id", "kind", "title", "level", "regions", "method", "init",
               "header", "session", "rate_byte", "rate", "timing", "leave",
               "leave_rate_byte", "leave_rate", "block", "close"},
              "a kwp2000 operation");
    word_of(required(op, "kind", what), {"dump"}, what + "'s kind",
            " isn't one a kwp2000 plugin runs: \"dump\"");
    out.kind = ECUIO_OPERATION_KIND_DUMP;
    out.title =
        plain_of(required(op, "title", what), 1, 63, what + "'s title", false);
    out.ecu = 0;
    out.rx_id = c.ecus[0].rx;
    out.tx_id = c.ecus[0].tx;
    const Value& level = required(op, "level", what);
    out.level = byte_of(level, what + "'s level");
    if (std::none_of(c.levels.begin(), c.levels.end(), [&](const auto& l) {
            return l.level == out.level;
        })) {
        refuse(level, what + "'s level isn't one the conversation's security "
                             "declares");
    }
    const Value& list = required(op, "regions", what);
    expect(list, Type::array, what + "'s regions");
    if (list.items.empty() || list.items.size() > ECUIO_PLUGIN_MAX_STEPS) {
        refuse(list, what + "'s regions lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_STEPS));
    }
    for (const Value& v : list.items) {
        const std::string name = id_of(v, what + "'s region");
        if (std::find(r.names.begin(), r.names.end(), name) != r.names.end()) {
            refuse(v, what + " names region " + q(name) + " twice");
        }
        r.names.push_back(name);
    }
    r.method =
        word_of(required(op, "method", what), {"read", "upload"},
                what + "'s method", " isn't one of \"read\" and \"upload\"");
    read_init(op, e, out);
    const Value* session = op.find("session");
    if (session != nullptr) {
        out.kline.session = byte_of(*session, what + "'s session");
        if (out.kline.session != kKwpPlanSession &&
            (e.session == 0 || out.kline.session != e.session)) {
            refuse(*session, what + "'s session " + session->text +
                                 " is a second session byte: a plan takes "
                                 "85 or the ECU's own");
        }
    }
    read_rate(op, "rate_byte", "rate", what, session != nullptr,
              out.kline.rate_byte, out.kline.rate);
    if (const Value* timing = op.find("timing")) {
        read_timing(*timing, what, out);
    }
    read_leave(op, what, out);
    read_block(op, what, out);
    read_kline_close(op, e, what, out);
    return out;
}

bool in_window(const memory_map& m, uint64_t address, uint64_t bytes)
{
    return !m.has_window ||
           (address >= m.window_address &&
            address - m.window_address <= m.window_bytes &&
            bytes <= m.window_bytes - (address - m.window_address));
}

void lower(const Value& op, const memory_map& m, uint32_t index,
           const regions& r, plan& out)
{
    const std::string what = "operation " + q(out.id) + ", memory map " +
                             q(m.id);
    const bool read = r.method == ECUIO_STEP_READ;
    const uint8_t address_bytes =
        read ? m.read_address_bytes : m.upload_address_bytes;
    const uint8_t size_bytes = read ? m.read_size_bytes : m.upload_size_bytes;
    if (address_bytes == 0) {
        refuse(*op.find("method"),
               what + ": the map states no \"" + (read ? "read" : "upload") +
                   "\" shape for the plan's method");
    }
    out.steps.clear();
    out.has_map = true;
    out.map_index = index;
    out.memory = m;
    for (const std::string& name : r.names) {
        const auto found =
            std::find_if(m.ranges.begin(), m.ranges.end(),
                         [&](const auto& g) { return g.name == name; });
        if (found == m.ranges.end()) {
            refuse(op, what + ": region " + q(name) + " isn't a range of it");
        }
        if (!in_window(m, found->address, found->bytes)) {
            refuse(op, what + ": a region lies outside the map's file window");
        }
        step s;
        s.kind = r.method;
        s.session = out.kline.session == kKwpPlanSession
                        ? ECUIO_STEP_SESSION_PROGRAMMING
                        : ECUIO_STEP_SESSION_EXTENDED;
        s.name = name;
        s.address = found->address;
        s.bytes = found->bytes;
        s.chunk = read ? out.kline.block : 0;
        s.address_bytes = address_bytes;
        s.size_bytes = size_bytes;
        if (const char* fault = ecuio_operation::step_fault(s)) {
            refuse(op, what + ": region " + q(name) + ": " + fault);
        }
        out.steps.push_back(std::move(s));
    }
    if (ecuio_operation::image_bytes(out) > ECUIO_DUMP_IMAGE_MAX) {
        refuse(op, what + ": its regions add to more than a copy holds");
    }
    if (const char* fault = ecuio_operation::plan_map_fault(out)) {
        refuse(op, what + ": " + fault);
    }
}

}

void loader::read_kline_ecus(const Value& root, ecuio_plugin& p)
{
    kline_ = p.protocol == ECUIO_PLUGIN_PROTOCOL_KWP2000;
    const Value* ecus = root.find("ecus");
    if (ecus == nullptr || ecus->type != Type::array) {
        return;
    }
    kline_ecus_ = ecuio_json::empty_of(Type::array);
    for (const Value& e : ecus->items) {
        const Value* address =
            e.type == Type::object ? e.find("address") : nullptr;
        if (!kline_) {
            if (address != nullptr) {
                refuse(*address, "\"address\" names a K-line module, and "
                                 "only a kwp2000 plugin's ECU states it");
            }
            continue;
        }
        p.kline_ecus.push_back(read_ecu(e));
        kline_ecus_.items.push_back(signal_part(e));
    }
    if (const Value* expected = root.find("expected"); kline_ && expected) {
        refuse(*expected, "this Havne asks no K-line module whether it "
                          "answers yet: a kwp2000 plugin states no "
                          "\"expected\"");
    }
}

void loader::read_kline_operations(const Value& root, ecuio_plugin& p)
{
    const Value& ops = *root.find("operations");
    read_maps4(root, p.maps, true);
    if (p.maps.empty()) {
        refuse(ops, "\"operations\" needs \"memory\": the maps its plans' "
                    "regions are named in");
    }
    ecuio_least::raise(p.least, ecuio_least::kMemoryMap);
    const auto target =
        std::find_if(p.kline_ecus.begin(), p.kline_ecus.end(),
                     [&](const kline_ecu& e) { return e.id == target_.id; });
    p.lowered.assign(p.maps.size(), {});
    for (const Value& op : ops.items) {
        regions r;
        const plan base = read_plan(op, *p.conversation, *target, p.maps, r);
        for (const plan& known : p.lowered[0]) {
            if (known.id == base.id) {
                refuse(op, "operation " + q(base.id) + " is given twice");
            }
        }
        if (base.close_ignition_off) {
            ecuio_least::raise(p.least, ecuio_least::kCloseIgnitionOff);
        }
        for (size_t i = 0; i < p.maps.size(); ++i) {
            plan lowered = base;
            lower(op, p.maps[i], static_cast<uint32_t>(i), r, lowered);
            p.lowered[i].push_back(std::move(lowered));
        }
    }
}

}
