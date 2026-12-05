// File/layer: core/src/plugin_operations.cpp | internal, C++17, Qt-free
// Testing: UNIT: PluginOperationTest (test_core), test_c_abi; FUZZ:
//          fuzz_plugin_manifest
//
// The operation tier at load (ADR-0066 section 4, plugin.h): the
// manifest's "operations" read and judged into plans (operation_plan.h),
// and their getters. A plan is data: nothing here sends or runs one.

#include "operation_plan.h"
#include "plugin_loader.h"
#include "sha256.h"

#include <cstring>
#include <memory>
#include <string>
#include <string_view>

namespace ecuio_plugin_loader {

namespace {

using ecuio_operation::ident;
using ecuio_operation::plan;
using ecuio_operation::step;

const Value& required(const Value& in, const char* key, const std::string& what)
{
    const Value* v = in.find(key);
    if (v == nullptr) {
        refuse(in, what + " needs " + q(key));
    }
    return *v;
}

/* For a literal: GCC's -Wdangling-reference flags a temporary string */
const Value& required(const Value& in, const char* key, const char* what)
{
    return required(in, key, std::string(what));
}

/* v's text as whole bytes of upper-case hex, lo to hi of them */
uint64_t hex_of(const Value& v, size_t lo, size_t hi, const std::string& what)
{
    const std::string& t = text_of(v, 2 * lo, 2 * hi, what);
    uint64_t value = 0;
    bool ok = t.size() % 2 == 0;
    for (const char c : t) {
        const int d = (c >= '0' && c <= '9')   ? c - '0'
                      : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                               : -1;
        ok = ok && d >= 0;
        value = value * 16 + static_cast<uint64_t>(d < 0 ? 0 : d);
    }
    if (!ok) {
        refuse(v,
               what + " " + q(t) + " takes pairs of hex digits, 0-9 and A-F");
    }
    return value;
}

int upper_hex(char c)
{
    return (c >= '0' && c <= '9')   ? c - '0'
           : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                    : -1;
}

/* v's text as whole bytes of upper-case hex into out, lo to hi of them */
size_t hex_bytes_of(const Value& v, size_t lo, size_t hi,
                    const std::string& what, uint8_t* out)
{
    const std::string& t = text_of(v, 2 * lo, 2 * hi, what);
    bool ok = t.size() % 2 == 0;
    for (size_t i = 0; ok && i < t.size(); i += 2) {
        const int a = upper_hex(t[i]);
        const int b = upper_hex(t[i + 1]);
        ok = a >= 0 && b >= 0;
        out[i / 2] = static_cast<uint8_t>(a * 16 + b);
    }
    if (!ok) {
        refuse(v,
               what + " " + q(t) + " takes pairs of hex digits, 0-9 and A-F");
    }
    return t.size() / 2;
}

/* An id as the manifest's own: [a-z0-9-], a letter or digit at each end */
const std::string& id_of(const Value& v, const std::string& what)
{
    const std::string& t = text_of(v, 1, 31, what);
    if (!id_ok(t, 31)) {
        refuse(v, what + " " + q(t) +
                      " takes a-z, 0-9 and -, a letter or digit at each end");
    }
    return t;
}

/* The word v holds, one of names; its place plus one */
uint32_t word_of(const Value& v, std::initializer_list<const char*> names,
                 const std::string& what, const char* tail)
{
    const std::string& t = text_of(v, 1, 31, what);
    uint32_t at = 1;
    for (const char* n : names) {
        if (t == n) {
            return at;
        }
        ++at;
    }
    refuse(v, what + " " + q(t) + tail);
}

void read_ident(const Value& list, const conversation& c, plan& out)
{
    expect(list, Type::array, "an operation's ident");
    if (list.items.size() > ECUIO_PLUGIN_MAX_IDENTS) {
        refuse(list, "an operation's ident lists more than " +
                         std::to_string(ECUIO_PLUGIN_MAX_IDENTS));
    }
    for (const Value& v : list.items) {
        expect(v, Type::object, "an identification");
        only_keys(v, {"did", "role", "boot"}, "an identification");
        ident d;
        d.did = static_cast<uint32_t>(
            hex_of(required(v, "did", "an identification"), 2, 2,
                   "an identification's did"));
        d.role = word_of(required(v, "role", "an identification"),
                         {"hardware", "software", "base"},
                         "an identification's role",
                         " isn't one of \"hardware\", \"software\" and "
                         "\"base\"");
        if (const Value* boot = v.find("boot")) {
            if (!out.has_flash) {
                refuse(*boot, "an identification's boot is a flash's");
            }
            expect(*boot, Type::boolean, "an identification's boot");
            d.boot = boot->boolean;
        }
        for (const ident& known : out.idents) {
            if (known.did == d.did) {
                refuse(required(v, "did", "an identification"),
                       "an identification's did is given twice");
            }
        }
        out.idents.push_back(d);
    }
    bool reads = false;
    for (const ecuio_plugin_service_t& s : c.services) {
        reads = reads || s.sid == 0x22;
    }
    if (!out.idents.empty() && !reads) {
        refuse(list, "an operation's ident needs service 22 among the "
                     "conversation's services");
    }
}

step read_step(const Value& v)
{
    expect(v, Type::object, "a step");
    only_keys(v,
              {"step", "name", "session", "address", "bytes", "address_bytes",
               "size_bytes", "chunk", "dfi"},
              "a step");
    step s;
    /* A kind a later Havne runs is refused by its name, so its plan
     * never half-loads here */
    s.kind = word_of(required(v, "step", "a step"), {"read", "upload"}, "step",
                     " isn't one this Havne runs: \"read\" and \"upload\"");
    s.name = id_of(required(v, "name", "a step"), "a step's name");
    const std::string what = "step " + q(s.name);
    s.session = word_of(required(v, "session", what),
                        {"extended", "programming"}, what + "'s session",
                        " isn't one this Havne reads in: \"extended\" and "
                        "\"programming\"") == 1
                    ? ECUIO_STEP_SESSION_EXTENDED
                    : ECUIO_STEP_SESSION_PROGRAMMING;
    s.address = hex_of(required(v, "address", what), 1, 4, what + "'s address");
    s.bytes = static_cast<uint64_t>(whole_of(required(v, "bytes", what), 1,
                                             ECUIO_DUMP_IMAGE_MAX,
                                             what + "'s bytes"));
    s.address_bytes = static_cast<uint8_t>(whole_of(
        required(v, "address_bytes", what), 1, 4, what + "'s address_bytes"));
    s.size_bytes = static_cast<uint8_t>(whole_of(
        required(v, "size_bytes", what), 1, 4, what + "'s size_bytes"));
    const Value* chunk = v.find("chunk");
    const Value* dfi = v.find("dfi");
    if (s.kind == ECUIO_STEP_READ) {
        if (dfi != nullptr) {
            refuse(*dfi, what + " is a read, which takes no \"dfi\"");
        }
        s.chunk = static_cast<uint32_t>(whole_of(required(v, "chunk", what), 1,
                                                 ecuio_operation::kChunkMax,
                                                 what + "'s chunk"));
    } else {
        if (chunk != nullptr) {
            refuse(*chunk, what + " is an upload, which takes no \"chunk\": "
                                  "the module names its block");
        }
        if (dfi != nullptr && hex_of(*dfi, 1, 1, what + "'s dfi") != 0) {
            refuse(*dfi, what + "'s dfi is \"00\": a transformed upload "
                                "isn't the memory a copy holds");
        }
    }
    if (const char* fault = ecuio_operation::step_fault(s)) {
        refuse(v, what + ": " + fault);
    }
    return s;
}

constexpr uint32_t kKeepaliveMinMs = 500;
constexpr uint32_t kKeepaliveMaxMs = 4500;
constexpr int64_t kQuietEveryMaxMs = 1000;
constexpr int64_t kQuietForMaxMs = 30000;
constexpr int64_t kPauseMaxMs = 10000;
constexpr int64_t kEntryWaitMinMs = 25;
constexpr int64_t kRetryMaxMs = 60000;
constexpr int64_t kClosingSettleMaxMs = 60000;

uint32_t ms_of(const Value& v, int64_t lo, int64_t hi, const std::string& what)
{
    return static_cast<uint32_t>(whole_of(v, lo, hi, what));
}

/* One of "functional": a suppressed request to the functional address,
 * 10 82 or 3E 80 alone: no reset in a read, and a physical suppressed
 * request would leave core unable to read the target's reply */
void read_functional(const Value& v, ecuio_operation::kernel& k)
{
    expect(v, Type::object, "a functional request");
    only_keys(v, {"request", "every_ms", "for_ms"}, "a functional request");
    const std::string r =
        text_of(required(v, "request", "a functional request"), 5, 5,
                "a functional request's request");
    const Value* every = v.find("every_ms");
    const Value* span = v.find("for_ms");
    if (r == "10 82" && k.quiet_session == 0 &&
        (every == nullptr) == (span == nullptr)) {
        k.quiet_session = 0x82;
        if (every != nullptr) {
            k.quiet_every_ms =
                ms_of(*every, 1, kQuietEveryMaxMs, "a 10 82's every_ms");
            k.quiet_for_ms =
                ms_of(*span, 1, kQuietForMaxMs, "a 10 82's for_ms");
        }
        return;
    }
    if (r == "3E 80" && every != nullptr && span == nullptr &&
        k.quiet_keepalive == 0) {
        k.quiet_keepalive = 0x80;
        k.keepalive_ms = ms_of(*every, kKeepaliveMinMs, kKeepaliveMaxMs,
                               "a 3E 80's every_ms");
        return;
    }
    refuse(v, "a functional request is \"10 82\", alone or with both "
              "\"every_ms\" and \"for_ms\", or \"3E 80\" with its "
              "\"every_ms\", each once: nothing else goes to every module");
}

void read_kernel(const Value& v, ecuio_operation::kernel& k)
{
    expect(v, Type::object, "the kernel");
    only_keys(v, {"ram", "start", "stays", "functional"}, "the kernel");
    const Value& ram = required(v, "ram", "the kernel");
    expect(ram, Type::object, "the kernel's ram");
    only_keys(ram, {"address", "bytes"}, "the kernel's ram");
    k.ram_address = hex_of(required(ram, "address", "the kernel's ram"), 1, 4,
                           "the kernel's ram address");
    k.ram_bytes = static_cast<uint64_t>(
        whole_of(required(ram, "bytes", "the kernel's ram"), 1,
                 static_cast<int64_t>(ecuio_operation::most_of(4)),
                 "the kernel's ram bytes"));
    const Value& start = required(v, "start", "the kernel");
    expect(start, Type::array, "the kernel's start");
    if (start.items.empty() || start.items.size() > ECUIO_PLUGIN_MAX_STARTS) {
        refuse(start, "the kernel's start lists 1 to " +
                          std::to_string(ECUIO_PLUGIN_MAX_STARTS) +
                          " routines");
    }
    for (const Value& id : start.items) {
        k.starts.push_back(
            static_cast<uint16_t>(hex_of(id, 2, 2, "a start routine")));
    }
    const Value& stays = required(v, "stays", "the kernel");
    expect(stays, Type::boolean, "the kernel's stays");
    k.stays = stays.boolean;
    if (const Value* list = v.find("functional")) {
        expect(*list, Type::array, "the kernel's functional");
        for (const Value& f : list->items) {
            read_functional(f, k);
        }
    }
}

int hex_digit(char c)
{
    return (c >= '0' && c <= '9')   ? c - '0'
           : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                                    : -1;
}

void read_sha(const Value& sha, const std::string& what, uint8_t* out)
{
    const std::string& t = text_of(sha, 64, 64, what + "'s sha256");
    for (size_t i = 0; i < 32; ++i) {
        const int hi = hex_digit(t[2 * i]);
        const int lo = hex_digit(t[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            refuse(sha, what + "'s sha256 takes 64 of 0-9 and a-f");
        }
        out[i] = static_cast<uint8_t>(hi * 16 + lo);
    }
}

void read_flash(const Value& v, ecuio_operation::flash& f)
{
    expect(v, Type::object, "the flash");
    only_keys(
        v, {"erase", "check", "pass", "sectors", "overwrite_safe", "restore"},
        "the flash");
    f.erase = static_cast<uint16_t>(
        hex_of(required(v, "erase", "the flash"), 2, 2, "the flash's erase"));
    f.check = static_cast<uint16_t>(
        hex_of(required(v, "check", "the flash"), 2, 2, "the flash's check"));
    const Value& pass = required(v, "pass", "the flash");
    const uint64_t bytes =
        hex_of(pass, 1, ECUIO_PLUGIN_PASS_MAX, "the flash's pass");
    for (size_t i = pass.text.size() / 2; i > 0; --i) {
        f.pass.push_back(static_cast<uint8_t>(bytes >> (8 * (i - 1))));
    }
    const Value& list = required(v, "sectors", "the flash");
    expect(list, Type::array, "the flash's sectors");
    if (list.items.empty() || list.items.size() > ECUIO_PLUGIN_MAX_SECTORS) {
        refuse(list, "the flash's sectors lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_SECTORS));
    }
    for (const Value& s : list.items) {
        expect(s, Type::object, "a sector");
        only_keys(s, {"address", "bytes"}, "a sector");
        ecuio_operation::sector c;
        c.address = hex_of(required(s, "address", "a sector"), 1, 4,
                           "a sector's address");
        c.bytes = static_cast<uint64_t>(
            whole_of(required(s, "bytes", "a sector"), 1, ECUIO_DUMP_IMAGE_MAX,
                     "a sector's bytes"));
        f.sectors.push_back(c);
    }
    if (const Value* safe = v.find("overwrite_safe")) {
        expect(*safe, Type::boolean, "the flash's overwrite_safe");
        f.overwrite_safe = safe->boolean;
    }
    if (const Value* restore = v.find("restore")) {
        expect(*restore, Type::boolean, "the flash's restore");
        f.restore = restore->boolean;
    }
}

step read_flash_step(const Value& v)
{
    expect(v, Type::object, "a step");
    only_keys(v,
              {"step", "name", "session", "address", "address_bytes",
               "size_bytes", "dfi", "file", "sha256", "bytes"},
              "a flash's step");
    (void)word_of(required(v, "step", "a step"), {"download"}, "step",
                  " isn't one a flash runs: \"download\"");
    step s;
    s.kind = ECUIO_STEP_DOWNLOAD;
    s.session = ECUIO_STEP_SESSION_PROGRAMMING;
    s.name = id_of(required(v, "name", "a step"), "a step's name");
    const std::string what = "step " + q(s.name);
    (void)word_of(required(v, "session", what), {"programming"},
                  what + "'s session", " isn't a flash's: \"programming\"");
    s.address = hex_of(required(v, "address", what), 1, 4, what + "'s address");
    s.address_bytes = static_cast<uint8_t>(whole_of(
        required(v, "address_bytes", what), 1, 4, what + "'s address_bytes"));
    s.size_bytes = static_cast<uint8_t>(whole_of(
        required(v, "size_bytes", what), 1, 4, what + "'s size_bytes"));
    if (const Value* dfi = v.find("dfi")) {
        s.dfi = static_cast<uint8_t>(hex_of(*dfi, 1, 1, what + "'s dfi"));
    }
    const Value* file = v.find("file");
    const Value* bytes = v.find("bytes");
    if (file == nullptr) {
        if (const Value* sha = v.find("sha256")) {
            refuse(*sha, what + " has no file for its sha256");
        }
        s.bytes = static_cast<uint64_t>(whole_of(required(v, "bytes", what), 1,
                                                 ECUIO_DUMP_IMAGE_MAX,
                                                 what + "'s bytes"));
        return s;
    }
    if (bytes != nullptr) {
        refuse(*bytes, what + " has a file, whose length is its bytes");
    }
    s.file = path_of(*file, what + "'s file");
    read_sha(required(v, "sha256", what), what, s.sha256);
    return s;
}

/* A flash's images are its own bins, or, for one that only restores a
 * copy, none */
void judge_images(const Value& steps, const plan& out, const std::string& what)
{
    size_t files = 0;
    for (const step& s : out.steps) {
        files += s.file.empty() ? 0u : 1u;
    }
    if (files != 0 && files != out.steps.size()) {
        refuse(steps, what + "'s downloads each name a file, or none does");
    }
    if (files == 0 && !out.writes.restore) {
        refuse(steps, what + "'s downloads name no file: only a flash that "
                             "restores a copy (\"restore\": true) has none");
    }
}

void read_download(const Value& v, const std::string& what,
                   ecuio_operation::kernel& k)
{
    only_keys(v,
              {"step", "name", "session", "address", "address_bytes",
               "size_bytes", "file", "sha256", "dfi"},
              "a download");
    if (const Value* dfi = v.find("dfi")) {
        k.dfi = static_cast<uint8_t>(hex_of(*dfi, 1, 1, what + "'s dfi"));
    }
    k.address = hex_of(required(v, "address", what), 1, 4, what + "'s address");
    k.address_bytes = static_cast<uint8_t>(whole_of(
        required(v, "address_bytes", what), 1, 4, what + "'s address_bytes"));
    k.size_bytes = static_cast<uint8_t>(whole_of(
        required(v, "size_bytes", what), 1, 4, what + "'s size_bytes"));
    k.file = path_of(required(v, "file", what), what + "'s file");
    read_sha(required(v, "sha256", what), what, k.sha256);
}

/* The helper's two steps, the download then its routine, both in the
 * programming session; false for any other step */
bool read_kernel_step(const Value& v, plan& out, uint32_t at)
{
    expect(v, Type::object, "a step");
    const Value* kind = v.find("step");
    const bool named = kind != nullptr && kind->type == Type::string;
    const bool download = named && kind->text == "download";
    const bool routine = named && kind->text == "routine";
    if (!download && !routine) {
        return false;
    }
    const std::string name =
        id_of(required(v, "name", "a step"), "a step's name");
    const std::string what = "step " + q(name);
    if (!out.has_kernel || at != (download ? 0u : 1u)) {
        refuse(v, what + ": a kernel read's download and its routine are its "
                         "first two steps, and only a kernel read's");
    }
    (void)word_of(required(v, "session", what), {"programming"},
                  what + "'s session", " isn't the helper's: \"programming\"");
    ecuio_operation::kernel& k = out.helper;
    if (download) {
        k.download_name = name;
        read_download(v, what, k);
        return true;
    }
    only_keys(v, {"step", "name", "session", "routine", "option"}, "a routine");
    if (name == k.download_name) {
        refuse(v, what + " is given twice");
    }
    k.routine_name = name;
    k.routine = static_cast<uint16_t>(
        hex_of(required(v, "routine", what), 2, 2, what + "'s routine"));
    if (const Value* option = v.find("option")) {
        k.option_len = static_cast<uint8_t>(hex_bytes_of(
            *option, 1, ECUIO_PLUGIN_MAX_OPTION, what + "'s option", k.option));
    }
    return true;
}

void read_steps(const Value& list, plan& out)
{
    expect(list, Type::array, "an operation's steps");
    if (list.items.empty() || list.items.size() > ECUIO_PLUGIN_MAX_STEPS) {
        refuse(list, "an operation's steps lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_STEPS));
    }
    uint32_t at = 0;
    for (const Value& v : list.items) {
        if (out.has_flash) {
            step s = read_flash_step(v);
            for (const step& known : out.steps) {
                if (known.name == s.name) {
                    refuse(v, "step " + q(s.name) + " is given twice");
                }
            }
            out.steps.push_back(std::move(s));
            continue;
        }
        if (read_kernel_step(v, out, at++)) {
            continue;
        }
        if (out.has_kernel && at <= 2) {
            refuse(v, "a kernel read's first two steps are its download and "
                      "its routine");
        }
        step s = read_step(v);
        if (s.name == out.helper.download_name ||
            s.name == out.helper.routine_name) {
            refuse(v, "step " + q(s.name) + " is given twice");
        }
        for (const step& known : out.steps) {
            if (known.name == s.name) {
                refuse(v, "step " + q(s.name) + " is given twice");
            }
            if (ecuio_operation::overlap(known, s)) {
                refuse(v, "steps " + q(known.name) + " and " + q(s.name) +
                              " overlap in address");
            }
            if (known.session != s.session) {
                refuse(v, "steps " + q(known.name) + " and " + q(s.name) +
                              " are in two sessions: this Havne reads a "
                              "plan's steps in one");
            }
        }
        out.steps.push_back(std::move(s));
    }
    if (ecuio_operation::image_bytes(out) > ECUIO_DUMP_IMAGE_MAX) {
        refuse(list, "an operation's steps add to more than a copy holds: " +
                         std::to_string(ECUIO_DUMP_IMAGE_MAX) + " bytes");
    }
}

/* "ecu" and "level": one of the conversation's ECUs, and a level its
 * security declares there (a dump always needs its unlock) */
void read_target(const Value& op, const conversation& c, plan& out)
{
    const std::string what = "operation " + q(out.id);
    const Value& ecu = required(op, "ecu", what);
    const std::string& id = text_of(ecu, 1, 31, what + "'s ecu");
    bool found = false;
    for (size_t i = 0; i < c.ecus.size() && !found; ++i) {
        if (c.ecus[i].id == id) {
            found = true;
            out.ecu = static_cast<uint32_t>(i);
            out.rx_id = c.ecus[i].rx;
            out.tx_id = c.ecus[i].tx;
        }
    }
    if (!found) {
        refuse(ecu, what + "'s ecu " + q(id) +
                        " isn't one the conversation's ecus lists");
    }
    const Value& level = required(op, "level", what);
    out.level = static_cast<uint8_t>(hex_of(level, 1, 1, what + "'s level"));
    bool declared = false;
    for (const ecuio_plugin_security_level_t& l : c.levels) {
        declared = declared || (l.rx_id == out.rx_id && l.level == out.level);
    }
    if (!declared) {
        refuse(level, what +
                          "'s level isn't one the conversation's security "
                          "declares for ecu " +
                          q(id));
    }
}

void read_leave(const Value& op, plan& out)
{
    static_assert(ECUIO_OPERATION_LEAVE_RESET == 2 &&
                      ECUIO_OPERATION_LEAVE_ROUTINE == 3,
                  "the words' order is the leaves'");
    const std::string what = "operation " + q(out.id);
    const Value* leave = op.find("leave");
    const char* const words =
        " isn't one of \"default\" (10 01), \"reset\" (11 01) and "
        "\"routine\" (the closing routine)";
    if (out.has_flash) {
        if (leave != nullptr &&
            word_of(*leave, {"default", "reset", "routine"}, what + "'s leave",
                    words) != ECUIO_OPERATION_LEAVE_RESET) {
            refuse(*leave, what + " is a flash, which ends with \"reset\" "
                                  "(11 01)");
        }
        out.leave = ECUIO_OPERATION_LEAVE_RESET;
        return;
    }
    if (!ecuio_operation::programming_of(out)) {
        if (leave != nullptr) {
            refuse(*leave, what + "'s steps are in the extended session, "
                                  "which stays after the run: it takes no "
                                  "'leave'");
        }
        return;
    }
    out.leave = leave == nullptr
                    ? ECUIO_OPERATION_LEAVE_DEFAULT
                    : word_of(*leave, {"default", "reset", "routine"},
                              what + "'s leave", words);
}

void judge_routine_leave(const Value& op, const plan& out)
{
    if (out.leave != ECUIO_OPERATION_LEAVE_ROUTINE) {
        return;
    }
    const uint32_t routines = ecuio_operation::closing_routines_of(out);
    if (routines != 1) {
        refuse(*op.find("leave"),
               "operation " + q(out.id) +
                   "'s leave is its closing routine: its closing lists " +
                   (routines == 0 ? "none" : "more than one"));
    }
    if (out.has_kernel && !out.idents.empty()) {
        refuse(*op.find("leave"),
               "operation " + q(out.id) +
                   "'s leave is its closing routine: a kernel read's "
                   "identifiers can't be read again while its module "
                   "restarts");
    }
}

void read_pauses(const Value& op, plan& out)
{
    const std::string what = "operation " + q(out.id);
    if (const Value* wait = op.find("entry_wait_ms")) {
        if (!ecuio_operation::programming_of(out)) {
            refuse(*wait, what + "'s steps are in the extended session, "
                                 "which the engine enters: it takes no "
                                 "\"entry_wait_ms\"");
        }
        out.entry_wait_ms =
            ms_of(*wait, 0, kPauseMaxMs, what + "'s entry_wait_ms");
        if (out.entry_wait_ms != 0 && out.entry_wait_ms < kEntryWaitMinMs) {
            refuse(*wait, what + "'s entry_wait_ms is 0 (one send) or 25 to "
                                 "10000");
        }
    }
    if (const Value* settle = op.find("settle_ms")) {
        if (!out.has_kernel || out.helper.quiet_session == 0) {
            refuse(*settle, what + "'s settle_ms follows its kernel's "
                                   "functional \"10 82\": it names none");
        }
        out.settle_ms = ms_of(*settle, 0, kPauseMaxMs, what + "'s settle_ms");
    }
    if (const Value* settle = op.find("closing_settle_ms")) {
        if (op.find("closing") == nullptr) {
            refuse(*settle, what + "'s closing_settle_ms comes before its "
                                   "closing clears: it lists none");
        }
        out.closing_settle_ms = ms_of(*settle, 0, kClosingSettleMaxMs,
                                      what + "'s closing_settle_ms");
    }
    if (const Value* hold = op.find("closing_hold_ms")) {
        if (op.find("closing") == nullptr ||
            !ecuio_operation::programming_of(out)) {
            refuse(*hold, what + "'s closing_hold_ms follows a programming "
                                 "plan's closing: it has none");
        }
        out.closing_hold_ms =
            ms_of(*hold, 0, kClosingSettleMaxMs, what + "'s closing_hold_ms");
    }
    if (const Value* retry = op.find("retry_ms")) {
        out.retry_ms =
            ms_of(*retry, kEntryWaitMinMs, kRetryMaxMs, what + "'s retry_ms");
    }
    if (const Value* pause = op.find("unlock_pause_ms")) {
        out.unlock_pause_ms =
            ms_of(*pause, 0, kPauseMaxMs, what + "'s unlock_pause_ms");
    }
    if (const Value* pause = op.find("step_pause_ms")) {
        out.step_pause_ms =
            ms_of(*pause, 0, kPauseMaxMs, what + "'s step_pause_ms");
    }
}

size_t request_bytes_of(const Value& v, const std::string& what, uint8_t* out)
{
    const std::string& t =
        text_of(v, 2, 3 * ECUIO_PLUGIN_CLOSING_REQUEST_MAX - 1, what);
    bool ok = t.size() % 3 == 2;
    for (size_t i = 0; ok && i < t.size(); i += 3) {
        const int a = upper_hex(t[i]);
        const int b = upper_hex(t[i + 1]);
        ok = a >= 0 && b >= 0 && (i + 2 == t.size() || t[i + 2] == ' ');
        out[i / 3] = static_cast<uint8_t>(a * 16 + b);
    }
    if (!ok) {
        refuse(v, what + " " + q(t) +
                      " takes bytes of two hex digits, 0-9 and A-F, one "
                      "space between");
    }
    return (t.size() + 1) / 3;
}

ecuio_operation::closing_step read_closing_step(const Value& v,
                                                const std::string& what)
{
    expect(v, Type::object, "a closing step");
    only_keys(v, {"request", "functional", "modules"}, "a closing step");
    ecuio_operation::closing_step c;
    const Value& request = required(v, "request", "a closing step");
    c.len = static_cast<uint8_t>(
        request_bytes_of(request, what + "'s request", c.bytes));
    if (const Value* f = v.find("functional")) {
        expect(*f, Type::boolean, what + "'s functional");
        c.functional = f->boolean;
    }
    const uint8_t* b = c.bytes;
    const bool routine = ecuio_operation::routine_fits(c);
    const bool obd = b[0] == 0x04 && c.len == 1;
    const bool all = b[0] == 0x14 && c.len == 4 && b[1] == 0xFF &&
                     b[2] == 0xFF && b[3] == 0xFF;
    if (!routine && !obd && !all) {
        refuse(request, what + " is \"31 01\" with a routine's two bytes "
                               "(not FF00 or FF01), \"04\" or \"14 FF FF "
                               "FF\"");
    }
    if (routine && c.functional) {
        refuse(v, what + "'s routine goes to the plan's module alone: it "
                         "takes no \"functional\"");
    }
    if (const Value* m = v.find("modules")) {
        if (m->type != Type::string || m->text != "all") {
            refuse(*m, what + "'s modules is \"all\": each of the "
                              "session's modules in turn");
        }
        if (!all || c.functional) {
            refuse(*m, what + "'s \"modules\" goes with a physical \"14 FF "
                              "FF FF\" alone");
        }
        c.modules = true;
    }
    return c;
}

void read_closing(const Value& list, plan& out)
{
    const std::string what = "operation " + q(out.id) + "'s closing";
    expect(list, Type::array, what);
    if (list.items.empty() ||
        list.items.size() > ECUIO_PLUGIN_MAX_CLOSING_STEPS) {
        refuse(list, what + " lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_CLOSING_STEPS) +
                         " steps");
    }
    bool cleared = false;
    bool modules = false;
    bool swept = false;
    for (const Value& v : list.items) {
        const ecuio_operation::closing_step c = read_closing_step(v, what);
        if (c.modules && modules) {
            refuse(v, what + " clears every module once");
        }
        if (swept && c.functional && c.bytes[0] == 0x04) {
            refuse(v, what + "'s functional 04 comes before each module's "
                             "clear");
        }
        modules = modules || c.modules;
        swept = swept || ecuio_operation::sweeps(c);
        if (!ecuio_operation::clears(c) && cleared) {
            refuse(v, what + "'s routine comes before its clears: it goes "
                             "before the leave, they after");
        }
        cleared = cleared || ecuio_operation::clears(c);
        out.closing.push_back(c);
    }
}

plan read_operation(const Value& op, const conversation& c)
{
    expect(op, Type::object, "an operation");
    only_keys(op,
              {"id", "kind", "title", "ecu", "level", "ident", "kernel",
               "flash", "steps", "leave", "entry_wait_ms", "settle_ms",
               "unlock_pause_ms", "step_pause_ms", "retry_ms", "closing",
               "closing_settle_ms", "closing_hold_ms"},
              "an operation");
    plan out;
    out.id = id_of(required(op, "id", "an operation"), "an operation's id");
    const std::string what = "operation " + q(out.id);
    static_assert(ECUIO_OPERATION_KIND_KERNEL_READ == 2 &&
                      ECUIO_OPERATION_KIND_FLASH == 3,
                  "the words' order is the kinds'");
    out.kind = word_of(required(op, "kind", what),
                       {"dump", "kernel_read", "flash"}, what + "'s kind",
                       " isn't one this Havne runs: \"dump\", "
                       "\"kernel_read\" and \"flash\"");
    const Value* kernel = op.find("kernel");
    out.has_kernel = out.kind == ECUIO_OPERATION_KIND_KERNEL_READ;
    if (out.has_kernel) {
        read_kernel(required(op, "kernel", what), out.helper);
    } else if (kernel != nullptr) {
        refuse(*kernel,
               what +
                   (out.kind == ECUIO_OPERATION_KIND_FLASH ? " is a flash"
                                                           : " is a dump") +
                   ", which takes no \"kernel\"");
    }
    const Value* flash = op.find("flash");
    out.has_flash = out.kind == ECUIO_OPERATION_KIND_FLASH;
    if (out.has_flash) {
        read_flash(required(op, "flash", what), out.writes);
    } else if (flash != nullptr) {
        refuse(*flash, what + " isn't a flash, which alone takes \"flash\"");
    }
    out.title =
        plain_of(required(op, "title", what), 1, 63, what + "'s title", false);
    read_target(op, c, out);
    if (const Value* list = op.find("ident")) {
        read_ident(*list, c, out);
    }
    read_steps(required(op, "steps", what), out);
    if (out.has_flash) {
        judge_images(required(op, "steps", what), out, what);
    }
    if (out.has_kernel &&
        (out.helper.routine_name.empty() || out.steps.empty())) {
        refuse(op, what + " is a kernel read: a download, its routine, then "
                          "the ranges the helper reads");
    }
    read_leave(op, out);
    read_pauses(op, out);
    if (const Value* list = op.find("closing")) {
        read_closing(*list, out);
    }
    judge_routine_leave(op, out);
    return out;
}

} // namespace

/* "operations": the tier's group, there exactly when "tiers" lists the
 * tier, which needs format 3 and the conversation tier beside it */
void loader::read_operations(const Value& root, ecuio_plugin& p)
{
    const Value* ops = root.find("operations");
    const bool tier = (p.tiers & ECUIO_PLUGIN_TIER_OPERATION) != 0;
    if (ops != nullptr && p.format < 3) {
        refuse(*ops, "\"operations\" is format 3's: its manifest starts with "
                     "\"havne_plugin\": 3");
    }
    if (ops != nullptr && !tier) {
        refuse(*ops, "\"operations\" is the operation tier's, which "
                     "\"tiers\" doesn't list");
    }
    if (!tier) {
        return;
    }
    if (p.conversation == nullptr) {
        refuse(root, "the operation tier needs the conversation tier: a "
                     "plan names one of its ECUs and its unlock");
    }
    if (ops == nullptr) {
        refuse(root, "the operation tier needs \"operations\": its plans");
    }
    expect(*ops, Type::array, "\"operations\"");
    if (ops->items.empty() || ops->items.size() > ECUIO_PLUGIN_MAX_OPERATIONS) {
        refuse(*ops, "\"operations\" lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_OPERATIONS));
    }
    for (const Value& op : ops->items) {
        plan next = read_operation(op, *p.conversation);
        for (const plan& known : p.operations) {
            if (known.id == next.id) {
                refuse(op, "operation " + q(next.id) + " is given twice");
            }
        }
        p.operations.push_back(std::move(next));
    }
}

constexpr size_t kBinaryMax = size_t{1} << 20;

void loader::read_blob(const Value& file, const std::string& path,
                       const uint8_t* sha256, std::vector<uint8_t>& blob)
{
    const std::string name = "file " + q(path);
    if (packed()) {
        packed_binary(file, path, "bin", &blob);
    } else {
        const char* bytes = nullptr;
        size_t length = 0;
        read_folder_file(file, name, path, &bytes, &length);
        if (length > kBinaryMax) {
            refuse(file, name + " is over 1 MiB");
        }
        total_ += length;
        if (total_ > ECUIO_PLUGIN_PACKAGE_MAX) {
            refuse(file, "the package is over 16 MiB");
        }
        blob.assign(bytes, bytes + length);
    }
    uint8_t have[32];
    ecuio_sha256::hasher h;
    h.add(blob.data(), blob.size());
    h.finish(have);
    if (std::memcmp(have, sha256, sizeof have) != 0) {
        refuse(file, name + " has SHA-256 " + ecuio_sha256::hex(have) +
                         ", and the manifest says " +
                         ecuio_sha256::hex(sha256));
    }
}

void loader::read_blobs(const Value& root, ecuio_plugin& p)
{
    for (size_t i = 0; i < p.operations.size(); ++i) {
        plan& op = p.operations[i];
        const Value& at = root.find("operations")->items[i];
        const Value& steps = *at.find("steps");
        if (op.has_kernel) {
            read_blob(*steps.items[0].find("file"), op.helper.file,
                      op.helper.sha256, op.helper.blob);
        }
        for (size_t s = 0; op.has_flash && !ecuio_operation::restore_only(op) &&
                           s < op.steps.size();
             ++s) {
            step& d = op.steps[s];
            read_blob(*steps.items[s].find("file"), d.file, d.sha256, d.blob);
            d.bytes = d.blob.size();
        }
        const char* fault = op.has_kernel  ? ecuio_operation::kernel_fault(op)
                            : op.has_flash ? ecuio_operation::flash_fault(op)
                                           : nullptr;
        if (fault != nullptr) {
            refuse(at, "operation " + q(op.id) + ": " + fault);
        }
    }
}

} // namespace ecuio_plugin_loader
