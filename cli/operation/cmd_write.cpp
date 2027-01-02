#include "confirm_lines.h"
#include "dump_lines.h"
#include "operation_run.h"
#include "operation_words.h"
#include "settings_home.h"
#include "write_lines.h"

#include "commands.h"
#include "profile_source.h"
#include "session_lines.h"
#include "common.h"

#include "ecuio/core.h"
#include "ecuio/operation.h"
#include "ecuio/plugin.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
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
                     uint32_t channels, uint32_t channel)
{
    await_unfinished_flashes(session, channel);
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
    }
}

cli::RunImage run_image(const WriteArgs& a)
{
    cli::RunImage n;
    if (a.images.size() != 1) {
        return n;
    }
    n.image = cli::lower_hex(a.images[0]);
    if (a.kind == cli::WriteKind::restore && a.copy != nullptr) {
        n.copy = a.copy;
    }
    const char* file = a.kind == cli::WriteKind::restore_raw  ? a.raw
                       : a.kind == cli::WriteKind::flash_file ? a.file
                                                              : nullptr;
    if (file != nullptr) {
        n.file = cli::shell_word(file);
    }
    return n;
}

std::string module_named(const ecuio_session_t* session, uint32_t channel,
                         const ecuio_module_recovery_t& r)
{
    ecuio_channel_decl_t d{};
    if (ecuio_session_get_module(session, channel, &d) != ECUIO_OK) {
        return "";
    }
    char id[32];
    std::snprintf(id, sizeof id, "module 0x%03X: ", d.rx_id);
    return id + std::string(r.words, strnlen(r.words, sizeof r.words)) + "; ";
}

void say_held(const ecuio_session_t* session, const WriteArgs& a,
              uint32_t channel, bool by_flash = false, bool named = false)
{
    const ecuio_module_recovery_t r = recovery_of(session, channel);
    if (cli::recovery_holds(r.state)) {
        std::fprintf(
            stderr,
            "havne-cli: %sthe module stays part-written: recover it "
            "before the vehicle is driven: %s\n",
            named ? "" : module_named(session, channel, r).c_str(),
            (by_flash ? cli::flash_over_command(r, a.head, run_image(a))
                      : cli::recover_command(r, a.head, run_image(a)))
                .c_str());
    }
}

bool restoring(cli::WriteKind k)
{
    return k == cli::WriteKind::restore || k == cli::WriteKind::restore_raw;
}

bool candidate_at(const ecuio_session_t* session, uint32_t channel,
                  uint32_t index, ecuio_recovery_candidate_t* k)
{
    *k = ecuio_recovery_candidate_t{};
    k->struct_size = sizeof *k;
    return ecuio_session_get_recovery_candidate(session, channel, index, k) ==
           ECUIO_OK;
}

std::string journal_of(const ecuio_recovery_candidate_t& k)
{
    return std::string(k.journal, strnlen(k.journal, sizeof k.journal));
}

bool candidate_named(const ecuio_session_t* session, uint32_t channel,
                     const char* name, uint32_t* index)
{
    ecuio_recovery_candidate_t k;
    for (uint32_t i = 0; candidate_at(session, channel, i, &k); ++i) {
        if (journal_of(k) == name) {
            *index = i;
            return true;
        }
    }
    return false;
}

void show_candidates(Output& out, const ecuio_session_t* session,
                     const WriteArgs& a, uint32_t channel)
{
    ecuio_channel_decl_t d{};
    ecuio_recovery_candidate_t k;
    if (ecuio_session_get_module(session, channel, &d) != ECUIO_OK ||
        !candidate_at(session, channel, 0, &k)) {
        return;
    }
    for (uint32_t i = 0; candidate_at(session, channel, i, &k); ++i) {
        char buf[cli::kWriteLineBytes];
        cli::Line l(buf, sizeof buf);
        cli::candidate_line(l, d.rx_id, k);
        write_line(out, l);
        std::fprintf(stderr,
                     "havne-cli: 0x%03X: candidate journal, %u of %u sectors "
                     "written; if it is this car's: havne-cli recover %s "
                     "--journal %s%s\n",
                     d.rx_id, k.recovery.sectors_written, k.recovery.sectors,
                     a.head.c_str(), journal_of(k).c_str(),
                     k.pins == 0 ? " --same-car" : "");
    }
}

struct Begun {
    uint32_t channel = 0;
    bool recovering = false;
    uint32_t pick = UINT32_MAX;
    bool by_flash = false;
    bool named = false;
};

int judge_hold(Output& out, const ecuio_session_t* session, const WriteArgs& a,
               Begun* b)
{
    const ecuio_module_recovery_t r = recovery_of(session, b->channel);
    const bool held = cli::recovery_holds(r.state);
    b->recovering = held && restoring(a.kind);
    if (a.journal != nullptr) {
        if (candidate_named(session, b->channel, a.journal, &b->pick)) {
            return -1;
        }
        write_error(out, ECUIO_ERR_INVALID_ARGUMENT,
                    "--journal names no candidate of this module: a "
                    "candidate is listed only while the car's VIN is unread");
        show_candidates(out, session, a, b->channel);
        say_held(session, a, b->channel);
        return kExitConnect;
    }
    if (r.state == ECUIO_RECOVERY_UNREADABLE) {
        write_error(out, ECUIO_ERR_IN_USE, r.words);
        ecuio_channel_decl_t d{};
        char on[32] = "";
        if (ecuio_session_get_module(session, b->channel, &d) == ECUIO_OK) {
            std::snprintf(on, sizeof on, " on module 0x%03X", d.rx_id);
        }
        std::fprintf(stderr, "havne-cli: the %s wasn't started%s\n",
                     cli::write_kind_word(a.kind), on);
        say_held(session, a, b->channel, false, true);
        return kExitConnect;
    }
    if (held && (a.kind == cli::WriteKind::flash ||
                 a.kind == cli::WriteKind::flash_file)) {
        std::fprintf(stderr,
                     "havne-cli: %sthe flash goes on as that unfinished "
                     "flash's recovery, writing the image named\n",
                     module_named(session, b->channel, r).c_str());
        b->named = true;
    }
    ecuio_recovery_candidate_t k;
    if (a.kind == cli::WriteKind::recover && !held &&
        !candidate_at(session, b->channel, 0, &k)) {
        write_refusal(out, ECUIO_ERR_INVALID_ARGUMENT,
                      "no journal in the backups folder says this module was "
                      "left part-written: there is nothing to recover");
        return kExitConnect;
    }
    return -1;
}

void show_picked(const ecuio_session_t* session, const WriteArgs& a,
                 uint32_t channel)
{
    uint32_t pick = 0;
    ecuio_recovery_candidate_t k;
    if (a.journal == nullptr ||
        !candidate_named(session, channel, a.journal, &pick) ||
        !candidate_at(session, channel, pick, &k)) {
        return;
    }
    char when[32] = "an unknown time";
    const std::time_t t = static_cast<std::time_t>(k.utc);
    std::tm tm{};
#if defined(_WIN32)
    const bool got = gmtime_s(&tm, &t) == 0;
#else
    const bool got = gmtime_r(&t, &tm) != nullptr;
#endif
    if (got && k.utc > 0) {
        (void)std::strftime(when, sizeof when, "%Y-%m-%d %H:%M UTC", &tm);
    }
    const auto or_none = [](const char* v) { return v[0] != '\0' ? v : "none"; };
    std::fprintf(stderr,
                 "havne-cli: the journal picked: car %s, begun %s, part %s, "
                 "hardware %s, ECU %s, file %s: compare them with the "
                 "module's label\n",
                 k.vin[0] != '\0' ? k.vin : "with its VIN unrecorded", when,
                 or_none(k.part), or_none(k.hardware), or_none(k.ecu_name),
                 k.file[0] != '\0' ? k.file : "the plan's image");
}

void name_same_car(const WriteArgs& a, const char* why)
{
    if (a.journal != nullptr && !a.same_car &&
        std::strstr(why, "confirm this is its car") != nullptr) {
        std::fprintf(stderr,
                     "havne-cli: if it is this car's: havne-cli recover %s "
                     "--journal %s --same-car\n",
                     a.head.c_str(), a.journal);
    }
}

bool confirm_write(Output& out, const ecuio_session_t* session, WriteArgs& a,
                   uint32_t channel, bool recovering)
{
    show_picked(session, a, channel);
    write_run_lines(out, session, a, channel,
                    cli::confirm_of(a.kind, recovering));
    if (a.same_car) {
        write_confirm(out, {cli::ConfirmLine{
                               "same-car",
                               "--same-car: you confirm this is the car the "
                               "flash began on, so a journal begun with its "
                               "VIN unread is recovered by the journal's ids; "
                               "a pinned id the module answers otherwise still "
                               "stops the run",
                               false, false, ""}});
    }
    out.flush();
    return ask_run(&a, true);
}

ecuio_status_t start_once(ecuio_session_t* session, const WriteArgs& a,
                          bool recovering, uint32_t pick)
{
    ecuio_operation_request_t r{};
    r.struct_size = sizeof r;
    r.operation = a.index;
    r.flags = run_flags(a) | (recovering ? ECUIO_OPERATION_RECOVER : 0u) |
              (a.same_car ? ECUIO_OPERATION_SAME_CAR : 0u);
    if (pick != UINT32_MAX) {
        r.flags |= ECUIO_OPERATION_RECOVER_CANDIDATE;
        r.candidate = pick;
    }
    const char* folder = a.backups.c_str();
    switch (a.kind) {
    case cli::WriteKind::flash:
        r.flags |= (a.own ? ECUIO_OPERATION_OWN_RESTORE : 0u) |
                   (a.own_file != nullptr ? ECUIO_OPERATION_RAW_IMAGE : 0u);
        return ecuio_session_operation_start_from(session, &r, folder,
                                                  a.own_file);
    case cli::WriteKind::flash_file:
        r.flags |= a.own ? ECUIO_OPERATION_OWN_RESTORE : 0u;
        return ecuio_session_operation_flash_file(
            session, &r, folder, a.file, cli::lower_hex(a.images[0]).c_str(),
            a.own_file, a.own_file != nullptr ? a.own_sha.c_str() : nullptr);
    case cli::WriteKind::recover:
        r.flags |= ECUIO_OPERATION_RECOVER;
        return ecuio_session_operation_start_from(session, &r, folder, nullptr);
    case cli::WriteKind::restore_raw:
        return ecuio_session_operation_flash_file(
            session, &r, folder, a.raw, cli::lower_hex(a.images[0]).c_str(),
            nullptr, nullptr);
    default:
        return ecuio_session_operation_restore(session, &r, folder, a.copy,
                                               nullptr);
    }
}

bool files_unchanged(Output& out, const WriteArgs& a)
{
    const bool file = a.kind == cli::WriteKind::flash_file;
    const bool raw = a.kind == cli::WriteKind::restore_raw || file;
    const char* path = file ? a.file : raw ? a.raw : a.own_file;
    if (path == nullptr || (!raw && a.kind != cli::WriteKind::flash)) {
        return true;
    }
    std::string hex;
    std::string why;
    if (file_sha256(path, &hex, &why) &&
        hex == (raw ? cli::lower_hex(a.images[0]) : a.own_sha)) {
        return true;
    }
    const char* words =
        file  ? "the file --file names changed after its --image was "
                "checked: nothing was asked of the module"
        : raw ? "the file --raw names changed after its --image was checked: "
                "nothing was asked of the module"
              : "your restore file changed after it was read: nothing was "
                "asked of the module";
    write_error(out, ECUIO_ERR_INVALID_ARGUMENT, words);
    std::fprintf(stderr, "havne-cli: %s\n", words);
    return false;
}

int start_write(Output& out, ecuio_session_t* session, const WriteArgs& a,
                Begun& b)
{
    const auto until =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(env_ms("HAVNE_CLI_CONNECT_MS", kTalkingMs));
    ecuio_status_t st = ECUIO_ERR_TOO_SOON;
    for (bool waited = false;; waited = true) {
        if (!files_unchanged(out, a)) {
            return kExitConnect;
        }
        st = start_once(session, a, b.recovering, b.pick);
        if (st != ECUIO_ERR_TOO_SOON || g_interrupted.load() ||
            std::chrono::steady_clock::now() >= until) {
            break;
        }
        if (!waited) {
            std::fprintf(stderr,
                         "havne-cli: waiting for the module's identity\n");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (st == ECUIO_OK) {
        return -1;
    }
    if (st == ECUIO_ERR_TOO_SOON && g_interrupted.load()) {
        return kNotStarted;
    }
    const std::string why = ecuio_last_error_detail();
    b.by_flash = cli::flash_over_refused(a.kind, why);
    write_error(out, st, why.c_str());
    std::fprintf(stderr, "havne-cli: the %s wasn't started: %s\n",
                 cli::write_kind_word(a.kind), why.c_str());
    name_same_car(a, why.c_str());
    if (a.kind == cli::WriteKind::recover && b.pick == UINT32_MAX) {
        show_candidates(out, session, a, b.channel);
    }
    return cli::dump_start_is_usage(st) ? kExitUsage : kExitConnect;
}

bool end_holds(uint32_t end)
{
    return end == ECUIO_OPERATION_END_RECOVERY_NEEDED ||
           end == ECUIO_OPERATION_END_CHECK_FAILED;
}

ecuio_module_recovery_t ended_recovery(const ecuio_session_t* session,
                                       const ecuio_operation_state_t& s,
                                       const WriteArgs& a, uint32_t channel)
{
    ecuio_module_recovery_t r = recovery_of(session, channel);
    uint32_t pick = 0;
    ecuio_recovery_candidate_t k;
    if (a.journal != nullptr && end_holds(s.end) &&
        candidate_named(session, channel, a.journal, &pick) &&
        candidate_at(session, channel, pick, &k)) {
        r = k.recovery;
    }
    if (end_holds(s.end) && !cli::recovery_holds(r.state)) {
        r.state = ECUIO_RECOVERY_NEEDED;
    }
    return r;
}

std::string recover_named(const WriteArgs& a, const ecuio_operation_state_t& s,
                          const ecuio_module_recovery_t& r)
{
    if (cli::flash_over_named(a.kind, s.end, r.sectors)) {
        return cli::flash_over_command(r, a.head, run_image(a));
    }
    std::string c = cli::recover_command(r, a.head, run_image(a));
    if (a.journal != nullptr && r.state == ECUIO_RECOVERY_NEEDED &&
        (r.flags & ECUIO_RECOVERY_RESTORE) == 0) {
        c += " --journal ";
        c += a.journal;
    }
    return c;
}

void say_end(const WriteArgs& a, const ecuio_operation_state_t& s,
             const ecuio_module_recovery_t& r)
{
    const char* kind = cli::write_kind_word(a.kind);
    if (cli::recovery_holds(r.state)) {
        std::fprintf(stderr, "havne-cli: the %s ended (%s): %s: %s\n", kind,
                     cli::dump_end_word(s.end),
                     s.words[0] != '\0' ? s.words : r.words,
                     recover_named(a, s, r).c_str());
    } else if (cli::write_ended_whole(a.kind, s.end)) {
        std::fprintf(stderr, "havne-cli: %s\n",
                     cli::write_whole_words(s.end, s.checks).c_str());
        if (s.words[0] != '\0') {
            std::fprintf(stderr, "havne-cli: %s\n", s.words);
        }
    } else {
        std::fprintf(stderr, "havne-cli: the %s ended (%s): %s\n", kind,
                     cli::dump_end_word(s.end), s.words);
        if (s.end == ECUIO_OPERATION_END_IDENTITY_UNMATCHED) {
            name_same_car(a, s.words);
        }
    }
}

int finish_write(Output& out, const ecuio_session_t* session,
                 const ecuio_operation_state_t& s, const WriteArgs& a,
                 uint32_t channel)
{
    const ecuio_module_recovery_t r = ended_recovery(session, s, a, channel);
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
                uint32_t channels, Begun* b)
{
    if (!arm_store(out, session, a) ||
        !plan_channel(out, session, a.index, channels, &b->channel) ||
        !arm_journal(out, session, a)) {
        return kExitConnect;
    }
    const ecuio_status_t st = ecuio_session_start(session);
    if (st != ECUIO_OK) {
        write_error(out, st, ecuio_last_error_detail());
        return kExitConnect;
    }
    show_recoveries(out, session, channels, b->channel);
    return judge_hold(out, session, a, b);
}

int run_write_plan(Output& out, ecuio_session_t* session, WriteArgs& a,
                   uint32_t channels)
{
    Begun b;
    const int begun = begin_write(out, session, a, channels, &b);
    if (begun >= 0) {
        return begun;
    }
    const uint32_t channel = b.channel;
    const bool talking = await_talking(out, session, channel);
    if (cancel_at("start")) {
        g_interrupted.store(true);
    }
    if (!talking && !g_interrupted.load()) {
        say_held(session, a, channel, false, b.named);
        return kExitConnect;
    }
    if (!g_interrupted.load() && !files_unchanged(out, a)) {
        say_held(session, a, channel, false, b.named);
        return kExitConnect;
    }
    if (!g_interrupted.load() &&
        !confirm_write(out, session, a, channel, b.recovering)) {
        say_held(session, a, channel, false, b.named);
        return kExitUsage;
    }
    heed_session_end(session);
    const int refused = g_interrupted.load()
                            ? kNotStarted
                            : start_write(out, session, a, b);
    if (refused >= 0) {
        say_held(session, a, channel, b.by_flash, b.named);
    }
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
    std::fprintf(stderr, "havne-cli: %s\n", cli::kRunStartWords);
    if (cancel_at("run")) {
        g_interrupted.store(true);
    }
    const ecuio_operation_state_t s = follow(out, session, a.index);
    return finish_write(out, session, s, a, channel);
}

} // namespace

int run_write(const WriteArgs& args)
{
    WriteArgs a = args;
    cli::RunGiven g;
    g.uri = args.uri;
    g.plugin = args.plugin;
    g.operation = args.operation;
    g.folder = args.folder;
    g.consent_store = args.consent_store;
    g.security_store = args.security_store;
    g.vehicle = args.vehicle;
    g.parked = args.parked;
    g.battery = args.battery;
    g.keep_codes = args.keep_codes;
    g.yes = args.yes;
    a.head = cli::run_head(g);
    return run_operation(
        a, [&a](Output& out, ecuio_session_t* session, uint32_t channels) {
            return run_write_plan(out, session, a, channels);
        });
}

} // namespace cmd
