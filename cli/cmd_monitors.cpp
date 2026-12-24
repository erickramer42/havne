#include "jsonl.h"
#include "monitor_lines.h"

#include "commands.h"
#include "common.h"
#include "session_lines.h"

#include "ecuio/core.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace cmd {

namespace {

constexpr uint64_t kMaxMonitorTimeoutS = 3600;

int usage_error(const char* fmt, const char* what)
{
    std::fprintf(stderr, fmt, what);
    return kExitUsage;
}

}

int run_monitors(const MonitorsArgs& args)
{
    Output out;
    write_start(out);
    ecuio_session_t* session = nullptr;
    ecuio_session_info_t info;
    bool no_module = false;
    if (!open_started(out, args.uri, &session, &info,
                      args.has_ecu ? &args.ecu : nullptr, &no_module)) {
        return ended(out, no_module ? kExitUsage : kExitConnect);
    }
    uint32_t channel = 0;
    if (args.has_ecu) {
        bool found = false;
        for (uint32_t c = 0; c < module_count(info) && !found; ++c) {
            found = info.rx_ids[c] == args.ecu;
            channel = c;
        }
        if (!found) {
            std::fprintf(stderr, "havne-cli: no module answers at 0x%X\n",
                         static_cast<unsigned>(args.ecu));
            ecuio_session_destroy(session);
            return ended(out, kExitUsage);
        }
    }
    uint32_t id = 0;
    const ecuio_status_t st =
        ecuio_session_read_monitors(session, channel, &id);
    if (st != ECUIO_OK) {
        write_error(out, st);
        ecuio_session_destroy(session);
        return ended(out, kExitConnect);
    }
    auto r = std::make_unique<ecuio_monitor_report_t>();
    r->struct_size = sizeof *r;
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(args.timeout_s);
    while (ecuio_session_get_monitors(session, r.get()) == ECUIO_OK &&
           r->state != ECUIO_MONITOR_READ_DONE) {
        if (g_interrupted.load()) {
            ecuio_session_destroy(session);
            return ended_interrupted(out);
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    ecuio_session_destroy(session);
    std::vector<char> text(cli::kMonitorLineBytes);
    const uint32_t rx = module_count(info) > channel ? info.rx_ids[channel] : 0;
    for (uint32_t k = 0; k < r->count; ++k) {
        cli::Line l(text.data(), text.size());
        cli::monitor_line(l, rx, r->read_id, r->tests[k]);
        write_line(out, l);
    }
    cli::Line l(text.data(), text.size());
    cli::monitors_line(l, rx, *r);
    write_line(out, l);
    const bool read =
        r->state == ECUIO_MONITOR_READ_DONE && r->outcome == ECUIO_MONITOR_OK;
    return ended(out, read ? kExitOk : kExitFailed);
}

int cmd_monitors(int argc, char** argv)
{
    MonitorsArgs a;
    for (int i = 2; i < argc; ++i) {
        const std::string o = argv[i];
        if ((o == "--ecu" || o == "--timeout") && i + 1 < argc) {
            const char* v = argv[++i];
            uint64_t s = 0;
            if (o == "--ecu") {
                a.has_ecu = parse_hex(v, 0x1FFFFFFF, a.ecu);
                if (!a.has_ecu) {
                    return usage_error(
                        "havne-cli: --ecu takes a CAN ID in hex, not '%s'\n",
                        v);
                }
            } else if (!parse_count(v, s) || s == 0 ||
                       s > kMaxMonitorTimeoutS) {
                return usage_error(
                    "havne-cli: --timeout takes seconds (1 to 3600), not "
                    "'%s'\n",
                    v);
            } else {
                a.timeout_s = s;
            }
        } else if (o.rfind("--", 0) == 0) {
            std::fprintf(stderr, "havne-cli: unexpected '%s'\n", argv[i]);
            usage(stderr);
            return kExitUsage;
        } else if (a.uri == nullptr) {
            a.uri = argv[i];
        } else {
            return usage_error("havne-cli: monitors takes one URI, not '%s'\n",
                               argv[i]);
        }
    }
    if (a.uri == nullptr) {
        std::fprintf(stderr, "havne-cli: monitors needs a URI\n");
        usage(stderr);
        return kExitUsage;
    }
    return run_monitors(a);
}

}
