#include "confirm_lines.h"
#include "dump_lines.h"
#include "operation_run.h"
#include "operation_words.h"
#include "write_lines.h"

#include "commands.h"
#include "profile_source.h"
#include "session_lines.h"
#include "common.h"

#include "ecuio/core.h"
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

constexpr int kNotStarted = -2;

ecuio_module_recovery_t recovery_of(const ecuio_session_t* session,
                                    uint32_t channel)
{
    ecuio_module_recovery_t r{};
    r.struct_size = sizeof r;
    if (ecuio_session_get_module_recovery(session, channel, &r) != ECUIO_OK) {
        r = ecuio_module_recovery_t{};
    }
    return r;
}

bool arm_journal(Output& out, ecuio_session_t* session, const WriteArgs& a)
{
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(a.backups), ec);
    const ecuio_status_t st =
        ecuio_session_journal_folder(session, a.backups.c_str());
    if (st != ECUIO_OK) {
        write_error(out, st, ecuio_last_error_detail());
        return false;
    }
    return true;
}

void show_recoveries(Output& out, const ecuio_session_t* session,
                     uint32_t channels)
{
    for (uint32_t c = 0; c < channels; ++c) {
        const ecuio_module_recovery_t r = recovery_of(session, c);
        ecuio_channel_decl_t d{};
        if (r.state == ECUIO_RECOVERY_NONE ||
            ecuio_session_get_module(session, c, &d) != ECUIO_OK) {
            continue;
        }
        char buf[cli::kWriteLineBytes];
        cli::Line l(buf, sizeof buf);
        cli::recovery_line(l, d.rx_id, r);
        write_line(out, l);
        std::fprintf(stderr, "havne-cli: module 0x%03X: %s\n", d.rx_id,
                     r.words);
    }
}

int judge_hold(Output& out, const ecuio_session_t* session, const WriteArgs& a,
               uint32_t channel)
{
    const ecuio_module_recovery_t r = recovery_of(session, channel);
    const bool held = cli::recovery_holds(r.state);
    if (a.kind == cli::WriteKind::recover && !held) {
        write_error(out, ECUIO_ERR_INVALID_ARGUMENT,
                    "no journal in the backups folder says this module was "
                    "left part-written: there is nothing to recover");
        return kExitConnect;
    }
    if (a.kind != cli::WriteKind::recover && held) {
        write_error(out, ECUIO_ERR_IN_USE, r.words);
        std::fprintf(stderr, "havne-cli: recover the module first: havne-cli "
                             "recover <uri> --plugin <pkg>\n");
        return kExitConnect;
    }
    return -1;
}

cli::Confirm confirm_of(cli::WriteKind k)
{
    switch (k) {
    case cli::WriteKind::restore:
        return cli::Confirm::restore_copy;
    case cli::WriteKind::restore_raw:
        return cli::Confirm::restore_file;
    default:
        return cli::Confirm::flash;
    }
}

void show_confirmation(Output& out, const ecuio_session_t* session,
                       const WriteArgs& a, uint32_t channel)
{
    ecuio_plugin_operation_t o;
    ecuio_channel_conversation_t c{};
    ecuio_session_get_channel_conversation(session, channel, &c);
    const uint32_t attempts = plan_at(a.index, &o) ? o.unlock_sessions : 0u;
    for (const cli::ConfirmLine& line :
         cli::confirm_lines(confirm_of(a.kind), attempts, c.failed)) {
        BigLine b(cli::kWriteLineBytes +
                  cli::Line::string_bytes(line.words.c_str()));
        cli::confirm_warning_line(b.line, line.key, line.words);
        write_line(out, b.line);
        std::fprintf(stderr, "havne-cli: %s\n", line.words.c_str());
    }
    out.flush();
}

ecuio_status_t start_once(ecuio_session_t* session, const WriteArgs& a)
{
    ecuio_operation_request_t r{};
    r.struct_size = sizeof r;
    r.operation = a.index;
    r.flags = ECUIO_OPERATION_MAY_UNLOCK |
              (a.parked ? ECUIO_OPERATION_PARKED : 0u) |
              (a.battery ? ECUIO_OPERATION_BATTERY_SUPPORT : 0u);
    const char* folder = a.backups.c_str();
    switch (a.kind) {
    case cli::WriteKind::flash:
        return ecuio_session_operation_start_from(session, &r, folder,
                                                  a.current);
    case cli::WriteKind::recover:
        r.flags |= ECUIO_OPERATION_RECOVER;
        return ecuio_session_operation_start_from(session, &r, folder, nullptr);
    case cli::WriteKind::restore_raw:
        r.flags |= ECUIO_OPERATION_RAW_IMAGE;
        return ecuio_session_operation_restore(session, &r, folder, a.raw,
                                               a.current);
    default:
        return ecuio_session_operation_restore(session, &r, folder, a.copy,
                                               a.current);
    }
}

int start_write(Output& out, ecuio_session_t* session, const WriteArgs& a)
{
    const auto until =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(env_ms("HAVNE_CLI_CONNECT_MS", kTalkingMs));
    ecuio_status_t st = start_once(session, a);
    if (st == ECUIO_ERR_TOO_SOON) {
        std::fprintf(stderr, "havne-cli: waiting for the module's identity\n");
    }
    while (st == ECUIO_ERR_TOO_SOON && !g_interrupted.load() &&
           std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        st = start_once(session, a);
    }
    if (st == ECUIO_OK) {
        return -1;
    }
    if (st == ECUIO_ERR_TOO_SOON && g_interrupted.load()) {
        return kNotStarted;
    }
    const std::string why = ecuio_last_error_detail();
    write_error(out, st, why.c_str());
    std::fprintf(stderr, "havne-cli: the %s wasn't started: %s\n",
                 cli::write_kind_word(a.kind), why.c_str());
    return st == ECUIO_ERR_CONSENT_REQUIRED ? kExitUsage : kExitConnect;
}

void say_end(const WriteArgs& a, const ecuio_operation_state_t& s,
             const ecuio_module_recovery_t& r)
{
    const char* kind = cli::write_kind_word(a.kind);
    if (cli::recovery_holds(r.state)) {
        std::fprintf(stderr,
                     "havne-cli: the %s ended (%s): %s. Recover the module "
                     "before the vehicle is driven: havne-cli recover <uri> "
                     "--plugin <pkg>\n",
                     kind, cli::dump_end_word(s.end), r.words);
    } else if (cli::write_ended_whole(a.kind, s.end)) {
        std::fprintf(stderr,
                     "havne-cli: %s: every sector written and the "
                     "module's check passed\n",
                     a.kind == cli::WriteKind::recover ? "recovered"
                                                       : "written");
    } else {
        std::fprintf(stderr, "havne-cli: the %s ended (%s): %s\n", kind,
                     cli::dump_end_word(s.end), s.words);
    }
}

int finish_write(Output& out, const ecuio_session_t* session,
                 const ecuio_operation_state_t& s, const WriteArgs& a,
                 uint32_t channel)
{
    const ecuio_module_recovery_t r = recovery_of(session, channel);
    char buf[cli::kWriteLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::write_end_line(l, a.kind, s, r.state);
    write_line(out, l);
    say_end(a, s, r);
    char end[256];
    cli::Line e(end, sizeof end);
    e.raw("{\"type\":\"end\"");
    e.key("reason");
    const char* w = cli::dump_end_word(s.end);
    e.string(w, std::strlen(w));
    e.ch('}');
    write_line(out, e);
    if (cli::recovery_holds(r.state)) {
        return kExitPartWritten;
    }
    return cli::write_ended_whole(a.kind, s.end) ? kExitOk : kExitNotWritten;
}

int begin_write(Output& out, ecuio_session_t* session, const WriteArgs& a,
                uint32_t channels, uint32_t* channel)
{
    if (!arm_store(out, session, a) ||
        !plan_channel(out, session, a.index, channels, channel) ||
        !arm_journal(out, session, a)) {
        return kExitConnect;
    }
    const ecuio_status_t st = ecuio_session_start(session);
    if (st != ECUIO_OK) {
        write_error(out, st, ecuio_last_error_detail());
        return kExitConnect;
    }
    show_recoveries(out, session, channels);
    return judge_hold(out, session, a, *channel);
}

int run_write_plan(Output& out, ecuio_session_t* session, const WriteArgs& a,
                   uint32_t channels)
{
    uint32_t channel = 0;
    const int begun = begin_write(out, session, a, channels, &channel);
    if (begun >= 0) {
        return begun;
    }
    const bool talking = await_talking(out, session, channel);
    if (cancel_at("start")) {
        g_interrupted.store(true);
    }
    if (!talking && !g_interrupted.load()) {
        return kExitConnect;
    }
    if (!g_interrupted.load()) {
        show_confirmation(out, session, a, channel);
    }
    const int refused =
        g_interrupted.load() ? kNotStarted : start_write(out, session, a);
    if (refused == kNotStarted) {
        ecuio_operation_state_t s{};
        s.end = ECUIO_OPERATION_END_CANCELED;
        cli::dump_set_words(s, "interrupted before the run began: nothing "
                               "was asked of the module");
        return finish_write(out, session, s, a, channel);
    }
    if (refused >= 0) {
        return refused;
    }
    if (cancel_at("run")) {
        g_interrupted.store(true);
    }
    const ecuio_operation_state_t s = follow(out, session, a.index);
    return finish_write(out, session, s, a, channel);
}

} // namespace

int run_write(const WriteArgs& a)
{
    Output out;
    ecuio_session_t* session = nullptr;
    std::string detail;
    const ecuio_status_t st = create_consented(out, a.uri, &session, &detail,
                                               /*start_first=*/true);
    if (st != ECUIO_OK && consent_refused_exit() >= 0) {
        return consent_refused_exit();
    }
    write_start(out);
    if (st != ECUIO_OK) {
        write_error(out, st, detail.c_str());
        return ended(out, kExitConnect);
    }
    ecuio_session_info_t info;
    std::memset(&info, 0, sizeof info);
    ecuio_session_get_info(session, &info);
    write_session(out, session, info);
    write_plan(out, a.index);
    out.flush();
    install_handlers();
    const int code = run_write_plan(out, session, a, module_count(info));
    ecuio_session_destroy(session);
#ifdef _WIN32
    g_done.store(true);
#endif
    return ended(out, code);
}

} // namespace cmd
