#include "did_lines.h"
#include "jsonl.h"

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

int run_dids(const DidsArgs& args)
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
    uint32_t rx = module_count(info) > 0 ? info.rx_ids[0] : 0;
    if (args.has_ecu) {
        if (!module_channel(info, args.ecu, channel)) {
            ecuio_session_destroy(session);
            return ended(out, kExitUsage);
        }
        rx = args.ecu;
    }
    ecuio_did_read_t q{};
    q.channel = channel;
    q.request[0] = 0x22;
    q.length = 1;
    for (const uint16_t did : args.dids) {
        q.request[q.length++] = static_cast<uint8_t>(uint32_t{did} >> 8u);
        q.request[q.length++] = static_cast<uint8_t>(did);
    }
    uint32_t id = 0;
    const ecuio_status_t st = ecuio_session_read_dids(session, &q, &id);
    if (st != ECUIO_OK) {
        write_error(out, st);
        ecuio_session_destroy(session);
        return ended(out, kExitConnect);
    }
    auto a = std::make_unique<ecuio_did_answer_t>();
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(args.timeout_s);
    const bool settled =
        wait_until(deadline, std::chrono::milliseconds(5), [&] {
            return ecuio_session_get_did_answer(session, a.get()) != ECUIO_OK ||
                   a->state != ECUIO_DID_READ_WAITING;
        });
    ecuio_session_destroy(session);
    if (!settled && g_interrupted.load()) {
        return ended_interrupted(out);
    }
    std::vector<char> text(cli::kDidLineBytes);
    cli::Line l(text.data(), text.size());
    cli::did_line(l, rx, q, *a);
    write_line(out, l);
    const bool heard = a->state == ECUIO_DID_READ_ANSWERED ||
                       a->state == ECUIO_DID_READ_REFUSED;
    return ended(out, heard ? kExitOk : kExitFailed);
}

int cmd_dids(int argc, char** argv)
{
    DidsArgs a;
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
            uint32_t did = 0;
            if (!parse_hex(argv[i], 0xFFFF, did)) {
                return refused_value("a DID is two bytes in hex", argv[i]);
            }
            a.dids.push_back(static_cast<uint16_t>(did));
        }
    }
    if (a.uri == nullptr) {
        return refused_usage("dids needs a URI");
    }
    if (a.dids.empty() || a.dids.size() > ECUIO_DID_READ_MAX) {
        std::fprintf(stderr,
                     "havne-cli: dids reads 1 to %u DIDs in one request, "
                     "not %u\n",
                     static_cast<unsigned>(ECUIO_DID_READ_MAX),
                     static_cast<unsigned>(a.dids.size()));
        return kExitUsage;
    }
    return run_dids(a);
}

}
