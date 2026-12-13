#include "did_lines.h"
#include "jsonl.h"

#include "commands.h"
#include "common.h"
#include "session_lines.h"

#include "ecuio/core.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace cmd {

namespace {

constexpr uint64_t kMaxDidTimeoutS = 3600;

bool parse_hex_did(const char* text, uint32_t max, uint32_t& out)
{
    if (text == nullptr || *text == '\0' || *text == '-' || *text == '+') {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long v = std::strtoul(text, &end, 16);
    if (errno != 0 || *end != '\0' || v > max) {
        return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
}

int usage_error(const char* fmt, const char* what)
{
    std::fprintf(stderr, fmt, what);
    return kExitUsage;
}

}

int run_dids(const DidsArgs& args)
{
    Output out;
    write_start(out);
    ecuio_session_t* session = nullptr;
    ecuio_session_info_t info;
    if (!open_started(out, args.uri, &session, &info)) {
        return ended(out, kExitConnect);
    }
    uint32_t channel = 0;
    uint32_t rx = module_count(info) > 0 ? info.rx_ids[0] : 0;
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
    while (ecuio_session_get_did_answer(session, a.get()) == ECUIO_OK &&
           a->state == ECUIO_DID_READ_WAITING) {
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
        if ((o == "--ecu" || o == "--timeout") && i + 1 < argc) {
            const char* v = argv[++i];
            uint64_t s = 0;
            if (o == "--ecu") {
                a.has_ecu = parse_hex_did(v, 0x1FFFFFFF, a.ecu);
                if (!a.has_ecu) {
                    return usage_error(
                        "havne-cli: --ecu takes a CAN ID in hex, not '%s'\n",
                        v);
                }
            } else if (!parse_count(v, s) || s == 0 || s > kMaxDidTimeoutS) {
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
            uint32_t did = 0;
            if (!parse_hex_did(argv[i], 0xFFFF, did)) {
                return usage_error(
                    "havne-cli: a DID is two bytes in hex, not '%s'\n",
                    argv[i]);
            }
            a.dids.push_back(static_cast<uint16_t>(did));
        }
    }
    if (a.uri == nullptr) {
        std::fprintf(stderr, "havne-cli: dids needs a URI\n");
        usage(stderr);
        return kExitUsage;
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
