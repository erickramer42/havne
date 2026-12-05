// File/layer: cli/cmd_small.cpp | havne-cli, clear (ADR-0038), vin, dtc and devices
// Testing: UNIT: CliGoldenTest, CliClearRunTest, CliUsageTest (ctest);
//          CliClearTest, CliVinTest, CliDtcTest, CliCanTest (test_cli)
//
// Public headers only: what any program linking core can do.

#include "can_line.h"
#include "clear_run.h"
#include "module_clear_run.h"
#include "diagnostics_line.h"
#include "dump_lines.h"
#include "operation_run.h"
#include "vin_line.h"
#include "jsonl.h"

#include "commands.h"
#include "session_lines.h"
#include "common.h"

#include "ecuio/core.h"
#include "ecuio/j2534.h"
#include "ecuio/serial.h"
#include "ecuio/socketcan.h"
#include "ecuio/vin.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace cmd {

namespace {

// How long clear waits for each step: the reports read, each clear's
// outcome, the read after it
constexpr auto kClearWait = std::chrono::seconds(30);

void say_no_engine_speed(ecuio_session_t* session, bool uds)
{
    uint32_t engine = 0;
    bool wide = false;
    ecuio_channel_decl_t m{};
    for (uint32_t c = 0; ecuio_session_get_module(session, c, &m) == ECUIO_OK;
         ++c) {
        wide = wide || m.rx_id > 0x7FFu;
        const bool functional = m.tx_id == 0x7DFu || m.tx_id == 0x18DB33F1u;
        if (engine == 0 && !functional &&
            (m.rx_id == ECUIO_OBD2_ECU_ARB_ID ||
             m.rx_id == ECUIO_OBD2_ECU_ARB_ID_29BIT)) {
            engine = m.rx_id;
        }
    }
    if (engine != 0) {
        std::fprintf(stderr,
                     "havne-cli: the engine ECU (0x%X) gave no engine speed, "
                     "so nothing was sent: turn the ignition on and clear "
                     "again, or pass --engine-running to clear without it\n",
                     static_cast<unsigned>(engine));
    } else if (uds) {
        std::fprintf(stderr,
                     "havne-cli: no engine speed came, so nothing was sent: "
                     "turn the ignition on and add the engine ECU to the URI "
                     "(did=%X:<DID>), or pass --engine-running to clear "
                     "without it\n",
                     static_cast<unsigned>(wide ? ECUIO_OBD2_ECU_ARB_ID_29BIT
                                                : ECUIO_OBD2_ECU_ARB_ID));
    } else {
        std::fprintf(stderr, "havne-cli: no engine ECU answered, so nothing "
                             "was sent: pass --engine-running to clear "
                             "without an engine speed\n");
    }
}

int clear_ended(Output& out, ecuio_session_t* session,
                const cli::ClearResult& r, bool uds)
{
    if (r.no_engine_speed) {
        say_no_engine_speed(session, uds);
    }
    ecuio_session_destroy(session);
    if (out.failed) {
        return ended(out, kExitOk);
    }
    char buf[256];
    cli::Line l(buf, sizeof buf);
    cli::clear_end_line(l, r);
    write_line(out, l);
    out.flush();
    if (!out.ok()) {
        return kExitFailed;
    }
    return std::strcmp(r.reason, "cleared") == 0 ? kExitOk : kExitFailed;
}

} // namespace

// The machine's CAN interfaces (ecuio/socketcan.h); none off Linux
std::vector<ecuio_can_interface_t> can_interfaces()
{
    std::vector<ecuio_can_interface_t> list;
    uint32_t count = 0;
    if (ecuio_can_interfaces(nullptr, 0, &count) == ECUIO_OK && count) {
        list.resize(count);
        if (ecuio_can_interfaces(list.data(), count, &count) != ECUIO_OK) {
            count = 0;
        }
        list.resize(count < list.size() ? count : list.size());
    }
    return list;
}

// Clearing trouble codes (ADR-0038's appendix of 2026-11-06): start,
// session, every ECU's diagnostics line before any clear is asked, a
// clear line per ECU, the read after, end. Exit 0 when every ECU answered
// 44, 1 otherwise (each clear line says why).
int run_clear_command(const char* uri, uint32_t flags)
{
    Output out;
    write_start(out);
    ecuio_session_t* session = nullptr;
    ecuio_session_info_t info;
    if (!open_started(out, uri, &session, &info, true)) {
        return ended(out, kExitConnect);
    }
    const uint32_t channels = module_count(info);
    cli::ClearIo io;
    io.write = [&out](cli::Line& l) { write_line(out, l); };
    io.flush = [&out] {
        out.flush();
        return !out.failed;
    };
    io.stop = [] { return g_interrupted.load(); };
    const cli::ClearResult r =
        cli::run_clear(session, channels, flags, io, kClearWait);
    return clear_ended(out, session, r, false);
}

namespace {

void say_group(uint32_t group)
{
    if (group == ECUIO_MODULE_CLEAR_ALL) {
        std::fprintf(stderr, "group FF FF FF, every code");
    } else {
        std::fprintf(stderr, "the codes of group %02X %02X %02X",
                     static_cast<unsigned>((group >> 16) & 0xFF),
                     static_cast<unsigned>((group >> 8) & 0xFF),
                     static_cast<unsigned>(group & 0xFF));
    }
}

bool confirm_module_clear(const std::vector<uint32_t>& rx, uint32_t group,
                          bool yes)
{
    for (const uint32_t id : rx) {
        std::fprintf(stderr,
                     "havne-cli: clears module 0x%X's own trouble "
                     "codes by UDS 14 (",
                     static_cast<unsigned>(id));
        say_group(group);
        std::fprintf(stderr, ")\n");
    }
    std::fprintf(stderr, "havne-cli: its freeze frames and snapshots go and "
                         "its readiness monitors start over; the read after "
                         "shows what remains.\n");
    if (yes) {
        return true;
    }
    std::fprintf(stderr, "Type yes to clear: ");
    std::fflush(stderr);
    char line[16] = {};
    if (std::fgets(line, sizeof line, stdin) != nullptr &&
        cli::dump_said_yes(line)) {
        return true;
    }
    std::fprintf(stderr, "havne-cli: not confirmed: nothing was cleared\n");
    return false;
}

} // namespace

int run_module_clear_command(const ModuleClearArgs& args)
{
    Output out;
    write_start(out);
    ecuio_session_t* session = nullptr;
    ecuio_session_info_t info;
    if (!open_started(out, args.uri, &session, &info, true)) {
        return ended(out, kExitConnect);
    }
    std::vector<uint32_t> channels;
    const uint32_t count = module_count(info);
    for (uint32_t c = 0; c < count; ++c) {
        ecuio_channel_decl_t m{};
        if (ecuio_session_get_module(session, c, &m) != ECUIO_OK) {
            continue;
        }
        const bool functional = m.tx_id == 0x7DFu || m.tx_id == 0x18DB33F1u;
        const bool named = args.ecus.empty()
                               ? !functional
                               : std::find(args.ecus.begin(), args.ecus.end(),
                                           m.rx_id) != args.ecus.end();
        if (named) {
            channels.push_back(c);
        }
    }
    if (channels.size() < (args.ecus.empty() ? 1u : args.ecus.size())) {
        std::fprintf(stderr, "havne-cli: a module named by --ecu isn't one "
                             "of the session's\n");
        ecuio_session_destroy(session);
        return ended(out, kExitUsage);
    }
    cli::ModuleClearIo io;
    io.write = [&out](cli::Line& l) { write_line(out, l); };
    io.flush = [&out] {
        out.flush();
        return !out.failed;
    };
    io.stop = [] { return g_interrupted.load(); };
    io.confirm = [&args](const std::vector<uint32_t>& rx) {
        return confirm_module_clear(rx, args.group, args.yes);
    };
    const cli::ClearResult r = cli::run_module_clear(
        session, channels, args.group, args.flags, io, kClearWait);
    return clear_ended(out, session, r, true);
}

// A typed VIN's decode (ADR-0043), offline: spaces dropped and upper
// case, as Settings' lookup takes it; not a VIN is a usage error
int run_vin(const char* typed)
{
    std::string vin;
    for (const char* p = typed; *p != '\0'; ++p) {
        if (*p != ' ') {
            vin += (*p >= 'a' && *p <= 'z') ? static_cast<char>(*p - 'a' + 'A')
                                            : *p;
        }
    }
    ecuio_vin_info_t info;
    if (ecuio_vin_decode(vin.c_str(), 0, &info) != ECUIO_OK) {
        std::fprintf(stderr,
                     "havne-cli: not a VIN: 49 CFR 565 takes 17 digits and "
                     "capital letters, never I, O or Q\n");
        return kExitUsage;
    }
    Output out;
    write_start(out);
    char buf[512];
    cli::Line l(buf, sizeof buf);
    cli::vin_line(l, vin.c_str(), ecuio_latest_model_year());
    write_line(out, l);
    return ended(out, kExitOk);
}

// A typed trouble code's title (ADR-0044), as Diagnostics' lookup takes
// it: spaces dropped and upper case; not a code is a usage error
int run_dtc(const char* typed)
{
    std::string text;
    for (const char* p = typed; *p != '\0'; ++p) {
        if (*p != ' ') {
            text += (*p >= 'a' && *p <= 'z') ? static_cast<char>(*p - 'a' + 'A')
                                             : *p;
        }
    }
    uint16_t code = 0;
    if (ecuio_dtc_parse(text.c_str(), &code) != ECUIO_OK) {
        std::fprintf(stderr, "havne-cli: not a trouble code: a letter P, C, B "
                             "or U, then four hex digits, the first 0-3\n");
        return kExitUsage;
    }
    Output out;
    write_start(out);
    char buf[512];
    cli::Line l(buf, sizeof buf);
    cli::dtc_line(l, code);
    write_line(out, l);
    return ended(out, kExitOk);
}

int run_devices()
{
    Output out;
    write_start(out);
    uint32_t count = 0;
    std::vector<ecuio_serial_port_t> ports;
    if (ecuio_serial_ports(nullptr, 0, &count) == ECUIO_OK && count) {
        ports.resize(count);
        ecuio_serial_ports(ports.data(), count, &count);
        if (count < ports.size()) {
            ports.resize(count);
        }
    } else {
        count = 0;
    }
    for (const ecuio_serial_port_t& p : ports) {
        char buf[1024];
        cli::Line l(buf, sizeof buf);
        l.raw("{\"type\":\"port\"");
        l.key("name");
        l.string(p.name, sizeof p.name);
        l.key("device");
        l.string(p.device, sizeof p.device);
        l.key("uri");
        const std::string uri = std::string("elm327://") + p.name;
        l.string(uri.c_str(), SIZE_MAX);
        l.ch('}');
        write_line(out, l);
    }
    ecuio_j2534_device_t* devices = nullptr;
    uint32_t device_count = 0;
    if (ecuio_j2534_discover_devices(&devices, &device_count) == ECUIO_OK) {
        for (uint32_t i = 0; i < device_count; ++i) {
            const ecuio_j2534_device_t& d = devices[i];
            char buf[2048];
            cli::Line l(buf, sizeof buf);
            l.raw("{\"type\":\"j2534\"");
            l.key("name");
            l.string(d.vendor_name, sizeof d.vendor_name);
            l.key("dll");
            l.string(d.dll_path, sizeof d.dll_path);
            l.key("arch");
            l.string(d.reserved[0] == ECUIO_DLL_ARCH_X86   ? "x86"
                     : d.reserved[0] == ECUIO_DLL_ARCH_X64 ? "x64"
                                                           : "unknown",
                     SIZE_MAX);
            l.key("uri");
            const std::string uri = std::string("j2534://") + d.vendor_name;
            l.string(uri.c_str(), SIZE_MAX);
            l.ch('}');
            write_line(out, l);
        }
    }
    ecuio_j2534_free_devices(devices);
    for (const ecuio_can_interface_t& c : can_interfaces()) {
        char buf[512];
        cli::Line l(buf, sizeof buf);
        cli::can_line(l, c);
        write_line(out, l);
    }
    out.flush();
    return ended(out, kExitOk);
}

namespace {

// -1: neither option; else 0 taken or the exit code
int clear_value(const std::string& a, const char* v, ModuleClearArgs& m)
{
    if (a != "--ecu" && a != "--group") {
        return -1;
    }
    const bool ecu = a == "--ecu";
    char* end = nullptr;
    const bool signed_text =
        v == nullptr || *v == '\0' || *v == '-' || *v == '+';
    const unsigned long n = signed_text ? 0 : std::strtoul(v, &end, 16);
    if (end == nullptr || *end != '\0' ||
        n > (ecu ? 0x1FFFFFFFul : 0xFFFFFFul) || (ecu && n == 0)) {
        std::fprintf(stderr, "havne-cli: %s takes %s in hex, not '%s'\n",
                     a.c_str(), ecu ? "a module's reply ID" : "a 3-byte group",
                     v == nullptr ? "" : v);
        return kExitUsage;
    }
    if (ecu) {
        const auto rx = static_cast<uint32_t>(n);
        if (std::find(m.ecus.begin(), m.ecus.end(), rx) == m.ecus.end()) {
            m.ecus.push_back(rx);
        }
    } else {
        m.group = static_cast<uint32_t>(n);
    }
    return 0;
}

// -1 to go on, else the exit code
int check_clear_args(const char* uri, bool uds, bool own, bool yes,
                     bool running, bool moving)
{
    if (uri == nullptr) {
        std::fprintf(stderr, "havne-cli: clear needs a URI\n");
        usage(stderr);
        return kExitUsage;
    }
    if (own && !uds) {
        std::fprintf(stderr, "havne-cli: --ecu and --group name a module's "
                             "own clear: give --uds\n");
        return kExitUsage;
    }
    if (!yes && (!uds || !stdin_is_terminal())) {
        std::fprintf(stderr, "havne-cli: clear erases the ECUs' trouble codes, "
                             "freeze frame and readiness: it needs --yes\n");
        return kExitUsage;
    }
    if (moving && !running) {
        std::fprintf(stderr, "havne-cli: --moving is a word on top of "
                             "--engine-running's\n");
        return kExitUsage;
    }
    return -1;
}

} // namespace

int cmd_clear(int argc, char** argv)
{
    const char* uri = nullptr;
    bool yes = false;
    bool running = false;
    bool moving = false;
    bool uds = false;
    bool own = false;
    ModuleClearArgs m;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        const int v = clear_value(a, i + 1 < argc ? argv[i + 1] : nullptr, m);
        if (v > 0) {
            return v;
        }
        if (v == 0) {
            ++i;
            own = true;
        } else if (a == "--uds") {
            uds = true;
        } else if (a == "--yes") {
            yes = true;
        } else if (a == "--engine-running") {
            running = true;
        } else if (a == "--moving") {
            moving = true;
        } else if (a.rfind("--", 0) == 0 || uri != nullptr) {
            std::fprintf(stderr, "havne-cli: unexpected '%s'\n", argv[i]);
            usage(stderr);
            return kExitUsage;
        } else {
            uri = argv[i];
        }
    }
    const int rc = check_clear_args(uri, uds, own, yes, running, moving);
    if (rc >= 0) {
        return rc;
    }
    const uint32_t flags = (running ? ECUIO_CLEAR_ALLOW_RUNNING : 0u) |
                           (moving ? ECUIO_CLEAR_ALLOW_MOVING : 0u);
    if (!uds) {
        return run_clear_command(uri, flags);
    }
    m.uri = uri;
    m.yes = yes;
    m.flags = flags;
    return run_module_clear_command(m);
}

} // namespace cmd
