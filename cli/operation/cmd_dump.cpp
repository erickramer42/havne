#include "confirm_lines.h"
#include "dump_lines.h"
#include "operation_run.h"
#include "operation_words.h"
#include "settings_home.h"

#include "commands.h"
#include "profile_source.h"
#include "session_lines.h"
#include "common.h"

#include "ecuio/core.h"
#include "ecuio/dump.h"
#include "ecuio/operation.h"
#include "ecuio/plugin.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

namespace cmd {

namespace {

struct DumpOption {
    const char* name;
    const char* words;
    const char* DumpArgs::* field;
};

constexpr DumpOption kDumpOptions[] = {
    {"--plugin", "--plugin takes one package", &DumpArgs::plugin},
    {"--out", "--out takes one folder", &DumpArgs::out},
    {"--operation", "--operation takes one plan's id", &DumpArgs::operation},
    {"--security-store", "--security-store takes one file",
     &DumpArgs::security_store},
    {"--vehicle", "--vehicle takes one label", &DumpArgs::vehicle},
};

constexpr auto kSettleEvery = std::chrono::milliseconds(250);
constexpr int kNotStarted = -2;

const DumpOption* option_of(const char* word)
{
    for (const DumpOption& o : kDumpOptions) {
        if (std::strcmp(word, o.name) == 0) {
            return &o;
        }
    }
    return nullptr;
}

int read_dump(int argc, char** argv, DumpArgs* a)
{
    for (int i = 2; i < argc; ++i) {
        const char* w = argv[i];
        bool* flag = std::strcmp(w, "--parked") == 0         ? &a->parked
                     : std::strcmp(w, "--yes") == 0          ? &a->yes
                     : std::strcmp(w, "--clear-caused") == 0 ? &a->clear_caused
                                                             : nullptr;
        if (flag != nullptr) {
            if (*flag) {
                std::fprintf(stderr, "havne-cli: %s is given once\n", w);
                return kExitUsage;
            }
            *flag = true;
            continue;
        }
        if (const DumpOption* o = option_of(w)) {
            const char*& to = a->*(o->field);
            if (to != nullptr || i + 1 >= argc || argv[i + 1][0] == '\0') {
                return dump_usage(o->words);
            }
            to = argv[++i];
            continue;
        }
        if (std::strncmp(w, "--", 2) == 0 || a->uri != nullptr) {
            std::fprintf(stderr, "havne-cli: unexpected '%s'\n", w);
            usage(stderr);
            return kExitUsage;
        }
        a->uri = w;
    }
    if (a->uri == nullptr) {
        return dump_usage("dump needs a URI");
    }
    if (a->plugin == nullptr) {
        return dump_usage("dump needs the plugin whose plan it runs: "
                          "--plugin <pkg>");
    }
    if (a->out == nullptr) {
        const std::string home = cli::settings_home();
        if (home.empty()) {
            return dump_usage("no settings folder is known: name the folder "
                              "its copy is kept in with --out <folder>");
        }
        a->out_default = home + "/backups";
        a->out = a->out_default.c_str();
    }
    return -1;
}

int start_plan(Output& out, ecuio_session_t* session, const DumpArgs& a)
{
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(a.out), ec);
    ecuio_operation_request_t r{};
    r.struct_size = sizeof r;
    r.operation = a.index;
    r.flags = run_flags(a);
    const auto until =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(env_ms("HAVNE_CLI_CONNECT_MS", kTalkingMs));
    ecuio_status_t st = ecuio_session_operation_start(session, &r, a.out);
    if (st == ECUIO_ERR_TOO_SOON) {
        std::fprintf(stderr, "havne-cli: waiting for the module's identity\n");
    }
    while (st == ECUIO_ERR_TOO_SOON && !g_interrupted.load() &&
           std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(kSettleEvery);
        st = ecuio_session_operation_start(session, &r, a.out);
    }
    if (st == ECUIO_OK) {
        return -1;
    }
    if (st == ECUIO_ERR_TOO_SOON && g_interrupted.load()) {
        return kNotStarted;
    }
    const std::string why = ecuio_last_error_detail();
    write_error(out, st, why.c_str());
    std::fprintf(stderr, "havne-cli: the dump wasn't started: %s\n",
                 why.c_str());
    return cli::dump_start_is_usage(st) ? kExitUsage : kExitConnect;
}

bool verify_copy(const std::string& path)
{
    ecuio_dump_t* d = nullptr;
    if (ecuio_dump_open(path.c_str(), &d) != ECUIO_OK) {
        return false;
    }
    char name[ECUIO_DUMP_NAME_MAX] = {};
    const bool ok =
        ecuio_dump_verify(d, nullptr, nullptr, name, sizeof name) == ECUIO_OK;
    ecuio_dump_close(d);
    return ok;
}

int finish(Output& out, const ecuio_operation_state_t& s, const DumpArgs& a)
{
    const bool saved = s.end == ECUIO_OPERATION_END_SAVED;
    std::string path;
    int verified = -1;
    if (saved) {
        path =
            (std::filesystem::u8path(a.out) / std::filesystem::u8path(s.name))
                .u8string();
        verified = verify_copy(path) ? 1 : 0;
    }
    BigLine b(cli::kDumpLineBytes + cli::Line::string_bytes(path.c_str()));
    cli::dump_line(b.line, s, path, verified);
    write_line(out, b.line);
    if (saved) {
        std::fprintf(stderr, "havne-cli: the copy is kept%s: %s\n",
                     verified == 1 ? " and reads back whole"
                                   : ", but doesn't read back whole",
                     std::filesystem::u8path(path).generic_u8string().c_str());
        if (verified == 1) {
            std::fprintf(stderr,
                         "havne-cli: to put it back: havne-cli restore %s "
                         "--plugin %s %s%s%s\n",
                         a.uri, a.plugin, s.name,
                         a.out_default.empty() ? " --folder " : "",
                         a.out_default.empty() ? a.out : "");
        }
        if (s.words[0] != '\0') {
            std::fprintf(stderr, "havne-cli: %s\n", s.words);
        }
    } else {
        const char* note = cli::dump_end_note(s);
        std::fprintf(stderr, "havne-cli: the dump ended (%s): %s\n",
                     cli::dump_end_word(s.end),
                     note != nullptr ? note : s.words);
    }
    char buf[256];
    cli::Line l(buf, sizeof buf);
    l.raw("{\"type\":\"end\"");
    l.key("reason");
    const char* w = cli::dump_end_word(s.end);
    l.string(w, std::strlen(w));
    l.ch('}');
    write_line(out, l);
    if (!saved) {
        return kExitNoCopy;
    }
    return verified == 1 ? kExitOk : kExitFailed;
}

int run_started(Output& out, ecuio_session_t* session, DumpArgs& a,
                uint32_t channel)
{
    const bool talking = await_talking(out, session, channel);
    if (cancel_at("start")) {
        g_interrupted.store(true);
    }
    if (!talking && !g_interrupted.load()) {
        return kExitConnect;
    }
    if (!g_interrupted.load()) {
        write_run_lines(out, session, a, channel, cli::Confirm::dump);
        out.flush();
        if (!ask_run(&a, plan_loads_kernel(a.index))) {
            return kExitUsage;
        }
    }
    const int refused =
        g_interrupted.load() ? kNotStarted : start_plan(out, session, a);
    if (refused == kNotStarted) {
        ecuio_operation_state_t s{};
        s.end = ECUIO_OPERATION_END_CANCELED;
        cli::dump_set_words(s, "interrupted before the run began: nothing "
                               "was asked of the module");
        return finish(out, s, a);
    }
    if (refused >= 0) {
        return refused;
    }
    if (cancel_at("run")) {
        g_interrupted.store(true);
    }
    const ecuio_operation_state_t s = follow(out, session, a.index);
    return finish(out, s, a);
}

int run_plan(Output& out, ecuio_session_t* session, DumpArgs& a,
             uint32_t channels)
{
    uint32_t channel = 0;
    if (!arm_store(out, session, a) ||
        !plan_channel(out, session, a.index, channels, &channel)) {
        return kExitConnect;
    }
    const ecuio_status_t st = ecuio_session_start(session);
    if (st != ECUIO_OK) {
        write_error(out, st, ecuio_last_error_detail());
        return kExitConnect;
    }
    const int rc = run_started(out, session, a, channel);
    await_unfinished_flashes(session);
    return rc;
}

} // namespace

int run_dump(const DumpArgs& args)
{
    DumpArgs a = args;
    return run_operation(
        a, [&a](Output& out, ecuio_session_t* session, uint32_t channels) {
            return run_plan(out, session, a, channels);
        });
}

int cmd_dump(int argc, char** argv)
{
    DumpArgs a;
    if (!take_consent_store(argc, argv, &a.consent_store)) {
        usage(stderr);
        return kExitUsage;
    }
    int rc = read_dump(argc, argv, &a);
    if (rc >= 0) {
        return rc;
    }
    rc = use_plugin(a.plugin, a.uri);
    if (rc >= 0) {
        return rc;
    }
    rc = pick_plan(&a);
    if (rc >= 0) {
        return rc;
    }
    rc = need_consent(a.uri, a.plugin, a.consent_store);
    if (rc >= 0) {
        return rc;
    }
    rc = check_run_words(a, plan_loads_kernel(a.index));
    if (rc >= 0) {
        return rc;
    }
    return run_dump(a);
}

} // namespace cmd
