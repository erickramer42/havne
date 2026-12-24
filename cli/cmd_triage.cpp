
#include "triage_lines.h"

#include "commands.h"
#include "common.h"
#include "plugins/plugin_lines.h"
#include "profile_source.h"
#include "recording_signals.h"
#include "session_lines.h"
#include "signals/signal_file_lines.h"

#include "ecuio/core.h"
#include "ecuio/plugin.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

namespace cmd {

namespace {

using clock = std::chrono::steady_clock;

constexpr uint64_t kMaxTimeoutS = 3600;

bool wait_until(clock::time_point deadline, const std::function<bool()>& done)
{
    while (!done()) {
        if (g_interrupted.load() || clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return true;
}

void read_module(ecuio_session_t* s, uint32_t c, uint64_t timeout_s,
                 clock::time_point identity_by, cli::TriageModule& m)
{
    const auto by = clock::now() + std::chrono::seconds(timeout_s);
    wait_until(identity_by, [&] {
        return cli::triage_identity_done(
            ecuio_session_get_channel_identity(s, c, &m.identity), m.identity);
    });
    wait_until(by, [&] {
        return ecuio_session_get_channel_diagnostics(s, c, &m.diagnostics) !=
                   ECUIO_OK ||
               (m.diagnostics.flags & ECUIO_DIAG_ASKED) == 0 ||
               (m.diagnostics.flags & ECUIO_DIAG_COMPLETE) != 0;
    });
    uint32_t read_id = 0;
    if (ecuio_session_read_module_codes(s, c, 0, &read_id) == ECUIO_OK) {
        wait_until(clock::now() + std::chrono::seconds(timeout_s), [&] {
            return ecuio_session_get_module_codes(s, c, &m.codes) ==
                       ECUIO_OK &&
                   (m.codes.flags & ECUIO_MODULE_CODES_COMPLETE) != 0 &&
                   m.codes.read_id >= read_id;
        });
    }
    (void)ecuio_session_get_channel_support(s, c, &m.support);
}

void probe_module(ecuio_session_t* s, uint32_t c, uint64_t timeout_s,
                  cli::TriageModule& m)
{
    const auto by = clock::now() + std::chrono::seconds(timeout_s);
    auto a = std::make_unique<ecuio_did_answer_t>();
    if (!wait_until(by, [&] {
            return ecuio_session_get_did_answer(s, a.get()) != ECUIO_OK ||
                   a->state != ECUIO_DID_READ_WAITING;
        })) {
        return;
    }
    uint32_t id = 0;
    if (ecuio_session_probe_module(s, c, &id) != ECUIO_OK) {
        return;
    }
    wait_until(by, [&] {
        return ecuio_session_get_did_answer(s, a.get()) == ECUIO_OK &&
               a->read_id == id && a->state != ECUIO_DID_READ_WAITING;
    });
    if (a->read_id == id && a->state != ECUIO_DID_READ_WAITING) {
        m.probe = a->state;
        m.probe_nrc = static_cast<uint8_t>(a->nrc);
    }
}

std::vector<cli::TriageExpected> expected_of(const ecuio_plugin_t* p)
{
    std::vector<cli::TriageExpected> out;
    uint32_t count = 0;
    if (p == nullptr || ecuio_plugin_expected_count(p, &count) != ECUIO_OK) {
        return out;
    }
    for (uint32_t i = 0; i < count; ++i) {
        ecuio_plugin_expected_t e{};
        e.struct_size = sizeof e;
        if (ecuio_plugin_expected(p, i, &e) == ECUIO_OK) {
            out.push_back({e.id, e.rx_id});
        }
    }
    return out;
}
}

int run_triage(const TriageArgs& args)
{
    const char* uri = args.uri;
    std::string opened;
    if (args.plugin != nullptr) {
        const int rc = use_plugin(args.plugin, uri);
        if (rc >= 0) {
            return rc;
        }
        std::string selected;
        if (!cli::uri_profile(uri, &selected)) {
            opened = cli::with_profile(
                uri, cli::plugin_profile(plugin_info(g_plugin).id,
                                         variant_of(g_plugin, 0).c_str()));
            uri = opened.c_str();
        }
    }
    Output out;
    if (args.text) {
        out.dest = stderr;
    } else {
        write_start(out);
    }
    ecuio_session_t* session = nullptr;
    ecuio_session_info_t info;
    if (!open_started(out, uri, &session, &info)) {
        return ended(out, kExitConnect);
    }
    const uint32_t count = module_count(info);
    std::vector<cli::TriageModule> modules(count);
    const auto identity_by = clock::now() + std::chrono::seconds(args.timeout_s);
    for (uint32_t c = 0; c < count && !g_interrupted.load(); ++c) {
        read_module(session, c, args.timeout_s, identity_by, modules[c]);
        cli::TriageModule& m = modules[c];
        m.rx_id = m.identity.rx_id != 0   ? m.identity.rx_id
                  : m.support.rx_id != 0  ? m.support.rx_id
                  : c < ECUIO_SESSION_INFO_MAX_CHANNELS ? info.rx_ids[c]
                                                        : 0;
    }
    for (uint32_t c = 0; c < count && !g_interrupted.load(); ++c) {
        if (cli::triage_judge(modules[c], {}).state !=
            cli::TriageState::answering) {
            probe_module(session, c, args.timeout_s, modules[c]);
        }
    }
    ecuio_session_destroy(session);
    if (g_interrupted.load()) {
        return ended_interrupted(out);
    }
    const std::vector<cli::TriageGap> gaps =
        cli::triage_gaps(expected_of(g_plugin), modules);
    if (args.text) {
        const std::string t =
            cli::triage_text(modules) + cli::triage_gaps_text(gaps);
        Output text_out;
        text_out.write(t.data(), t.size());
        const int rc = ended(text_out, kExitOk);
        return rc == kExitOk ? ended(out, kExitOk) : rc;
    }
    const std::vector<cli::TriageLost> lost = cli::triage_lost(modules);
    std::vector<char> text(cli::kTriageLineBytes);
    for (const cli::TriageModule& m : modules) {
        cli::Line l(text.data(), text.size());
        cli::triage_line(l, m, cli::triage_judge(m, lost));
        write_line(out, l);
    }
    for (const cli::TriageGap& g : gaps) {
        cli::Line l(text.data(), text.size());
        cli::triage_gap_line(l, g);
        write_line(out, l);
    }
    return ended(out, kExitOk);
}

int cmd_triage(int argc, char** argv)
{
    TriageArgs a;
    for (int i = 2; i < argc; ++i) {
        const std::string o = argv[i];
        uint64_t s = 0;
        if (o == "--timeout" && i + 1 < argc) {
            const char* v = argv[++i];
            if (!parse_count(v, s) || s == 0 || s > kMaxTimeoutS) {
                std::fprintf(stderr,
                             "havne-cli: --timeout takes seconds (1 to %llu), "
                             "not '%s'\n",
                             static_cast<unsigned long long>(kMaxTimeoutS), v);
                return kExitUsage;
            }
            a.timeout_s = s;
        } else if (o == "--text") {
            a.text = true;
        } else if (o == "--plugin") {
            if (i + 1 >= argc || argv[i + 1][0] == '\0' ||
                a.plugin != nullptr) {
                std::fprintf(stderr, "havne-cli: --plugin takes one package\n");
                usage(stderr);
                return kExitUsage;
            }
            a.plugin = argv[++i];
        } else if (o.rfind("--", 0) == 0 || a.uri != nullptr) {
            std::fprintf(stderr, "havne-cli: unexpected '%s'\n", argv[i]);
            usage(stderr);
            return kExitUsage;
        } else {
            a.uri = argv[i];
        }
    }
    if (a.uri == nullptr) {
        std::fprintf(stderr, "havne-cli: triage needs a URI\n");
        usage(stderr);
        return kExitUsage;
    }
    return run_triage(a);
}

}
