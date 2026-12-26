#include "jsonl.h"
#include "monitor_lines.h"

#include "command_args.h"
#include "commands.h"
#include "common.h"
#include "session_lines.h"

#include "ecuio/core.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace cmd {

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
    if (args.has_ecu && !module_channel(info, args.ecu, channel)) {
        ecuio_session_destroy(session);
        return ended(out, kExitUsage);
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
    const bool settled =
        wait_until(deadline, std::chrono::milliseconds(5), [&] {
            return ecuio_session_get_monitors(session, r.get()) != ECUIO_OK ||
                   r->state == ECUIO_MONITOR_READ_DONE;
        });
    ecuio_session_destroy(session);
    if (!settled && g_interrupted.load()) {
        return ended_interrupted(out);
    }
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
        if (o == "--ecu" && i + 1 < argc) {
            a.has_ecu = parse_ecu(argv[++i], a.ecu);
            if (!a.has_ecu) {
                return kExitUsage;
            }
        } else if (o == "--timeout" && i + 1 < argc) {
            if (!parse_timeout(argv[++i], a.timeout_s)) {
                return kExitUsage;
            }
        } else if (o.rfind("--", 0) == 0) {
            return unexpected_word(argv[i]);
        } else if (a.uri == nullptr) {
            a.uri = argv[i];
        } else {
            return refused_value("monitors takes one URI", argv[i]);
        }
    }
    if (a.uri == nullptr) {
        return refused_usage("monitors needs a URI");
    }
    return run_monitors(a);
}

}
