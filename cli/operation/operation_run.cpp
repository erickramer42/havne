#include "confirm_lines.h"
#include "conversation_lines.h"
#include "dump_lines.h"
#include "operation_lines.h"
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
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace cmd {

namespace {

constexpr char kParkedWords[] =
    "confirm the vehicle is parked first: ignition on, not Ready; engine off "
    "by the key, not by start-stop; in P or neutral with the parking brake "
    "on";

constexpr char kBatteryWords[] =
    "connect a battery charger or power supply first, set to its "
    "power-supply mode: a write needs steady power from start to end";

const char* conversation_word(uint32_t state)
{
    switch (state) {
    case ECUIO_CONVERSATION_NONE:
        return "no plugin code runs on this link (a simulated one runs none)";
    case ECUIO_CONVERSATION_DECLINED:
        return "its begin declined";
    case ECUIO_CONVERSATION_FAULTED:
        return "a fault ended it";
    case ECUIO_CONVERSATION_ENDED:
        return "the session closed";
    default:
        return "it didn't begin in time";
    }
}

std::string step_name(uint32_t index, uint32_t step)
{
    ecuio_plugin_operation_step_t s{};
    s.struct_size = sizeof s;
    if (ecuio_plugin_operation_step(g_plugin, index, step, &s) != ECUIO_OK) {
        return "";
    }
    return std::string(s.name, strnlen(s.name, sizeof s.name));
}

uint8_t helper_dfi(uint32_t index)
{
    ecuio_plugin_operation_step_t s{};
    s.struct_size = sizeof s;
    if (ecuio_plugin_operation_step(g_plugin, index, 0, &s) != ECUIO_OK ||
        s.kind != ECUIO_STEP_DOWNLOAD) {
        return 0;
    }
    return s.dfi;
}

struct Watch {
    uint32_t index = 0;
    uint32_t phase = ECUIO_OPERATION_PHASE_NONE;
    uint32_t step = UINT32_MAX;
    uint32_t pass = UINT32_MAX;
    uint32_t warned = 0;
    bool write = false;
    bool canceled = false;
    bool past_floor = false;
    bool held_on = false;
    bool said_whole = false;
    bool shown_erasing = false;
    bool shown_writing = false;
    bool said_erase = false;
    bool said_ignition_off = false;
    std::chrono::steady_clock::time_point next_progress{};
};

void say_erase(const ecuio_operation_state_t& s, Watch* w)
{
    if (!w->write || w->said_erase || s.end != ECUIO_OPERATION_END_NONE ||
        (s.phase != ECUIO_OPERATION_PHASE_ERASING &&
         s.phase != ECUIO_OPERATION_PHASE_WRITING && !cli::write_past_floor(s))) {
        return;
    }
    w->said_erase = true;
    std::fprintf(stderr, "havne-cli: %s\n", cli::kNoInterruptWords);
}

void show_warnings(Output& out, const ecuio_operation_state_t& s, Watch* w)
{
    for (const cli::DumpWarning& d : cli::kDumpWarnings) {
        if ((s.checks & d.bit) == 0 || (w->warned & d.bit) != 0 ||
            cli::dump_bit_is_phase(d.bit)) {
            continue;
        }
        w->warned |= d.bit;
        const std::string words =
            cli::dump_warning_words(d.bit, s, helper_dfi(w->index), w->write);
        char buf[cli::kDumpLineBytes];
        cli::Line l(buf, sizeof buf);
        cli::warning_line(l, d.word, words);
        write_line(out, l);
        std::fprintf(stderr, "havne-cli: %s\n", words.c_str());
    }
}

void show_caused(Output& out, const ecuio_session_t* session,
                 const ecuio_operation_state_t& s)
{
    for (uint32_t i = 0; i < s.codes; ++i) {
        ecuio_operation_code_t c{};
        c.struct_size = sizeof c;
        if (ecuio_session_get_operation_code(session, i, &c) != ECUIO_OK) {
            return;
        }
        char buf[cli::kDumpLineBytes];
        cli::Line l(buf, sizeof buf);
        cli::caused_line(l, c);
        write_line(out, l);
    }
}

void show_phase(Output& out, const ecuio_operation_state_t& s, Watch* w);

void show_skipped(Output& out, const ecuio_operation_state_t& s, Watch* w)
{
    const struct {
        uint32_t phase;
        uint32_t bit;
        bool Watch::*shown;
    } rows[] = {
        {ECUIO_OPERATION_PHASE_ERASING, ECUIO_OPERATION_CHECK_ERASED,
         &Watch::shown_erasing},
        {ECUIO_OPERATION_PHASE_WRITING, ECUIO_OPERATION_CHECK_WROTE,
         &Watch::shown_writing}};
    for (const auto& r : rows) {
        if (s.phase != r.phase && (s.checks & r.bit) != 0 && !(w->*r.shown)) {
            ecuio_operation_state_t missed = s;
            missed.phase = r.phase;
            show_phase(out, missed, w);
        }
    }
}

void show_phase(Output& out, const ecuio_operation_state_t& s, Watch* w)
{
    if (s.phase == ECUIO_OPERATION_PHASE_ERASING) {
        w->shown_erasing = true;
    } else if (s.phase == ECUIO_OPERATION_PHASE_WRITING) {
        w->shown_writing = true;
    }
    if (s.phase == w->phase && s.step == w->step && s.pass == w->pass) {
        return;
    }
    w->phase = s.phase;
    w->step = s.step;
    w->pass = s.pass;
    const bool ranged = s.phase == ECUIO_OPERATION_PHASE_READING;
    const std::string name = ranged ? step_name(w->index, s.step) : "";
    char buf[cli::kDumpLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::phase_line(l, s, name.c_str());
    write_line(out, l);
    if (ranged) {
        std::fprintf(stderr, "havne-cli: %s '%s'\n",
                     cli::dump_phase_word(s.phase), name.c_str());
    } else if (s.phase == ECUIO_OPERATION_PHASE_IGNITION_OFF) {
        if (!w->said_ignition_off) {
            w->said_ignition_off = true;
            std::fprintf(stderr, "havne-cli: %s\n", cli::kIgnitionOffWords);
        }
    } else if (s.phase != ECUIO_OPERATION_PHASE_DONE) {
        std::fprintf(stderr, "havne-cli: %s\n", cli::dump_phase_word(s.phase));
    }
}

void show_progress(Output& out, const ecuio_operation_state_t& s, Watch* w)
{
    const auto now = std::chrono::steady_clock::now();
    if (now < w->next_progress || s.bytes_total == 0 ||
        s.phase == ECUIO_OPERATION_PHASE_DONE) {
        return;
    }
    w->next_progress = now + std::chrono::seconds(1);
    char buf[cli::kDumpLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::progress_line(l, s);
    write_line(out, l);
    if (s.phase == ECUIO_OPERATION_PHASE_IGNITION_OFF) {
        return;
    }
    if (s.waiting_ms > 0) {
        std::fprintf(stderr, "havne-cli: the module is still working (%u s)\n",
                     (s.waiting_ms + 999u) / 1000u);
    } else if (s.sectors != 0) {
        std::fprintf(stderr, "havne-cli: %u%%, %u of %u sectors\n",
                     cli::dump_percent(s), s.sectors_done, s.sectors);
    } else {
        std::fprintf(stderr, "havne-cli: %u%%\n", cli::dump_percent(s));
    }
}

bool asked(const ecuio_operation_state_t& s, const Watch& w)
{
    return s.phase == ECUIO_OPERATION_PHASE_IGNITION_OFF &&
           w.phase == ECUIO_OPERATION_PHASE_IGNITION_OFF;
}

const char* question_words(const ecuio_operation_state_t& s, const Watch& w,
                           bool stopped)
{
    if (!w.write) {
        return stopped ? cli::kIgnitionOffStopReadWords
                       : cli::kIgnitionOffHeldReadWords;
    }
    if ((s.checks & ECUIO_OPERATION_CHECK_WROTE) != 0) {
        return stopped ? cli::kIgnitionOffStopWords
                       : cli::kIgnitionOffHeldWords;
    }
    return stopped ? cli::kIgnitionOffStopUnwrittenWords
                   : cli::kIgnitionOffHeldUnwrittenWords;
}

void take_interrupt(ecuio_session_t* session, const ecuio_operation_state_t& s,
                    Watch* w)
{
    w->past_floor =
        w->past_floor ||
        (w->write && (cli::write_past_floor(s) ||
                      s.phase == ECUIO_OPERATION_PHASE_IGNITION_OFF));
    if (!g_interrupted.load() || w->said_whole) {
        return;
    }
    if (asked(s, *w)) {
        w->said_whole = true;
        const bool stopped =
            ecuio_session_operation_cancel_clean(session) == ECUIO_OK;
        w->canceled = w->canceled || stopped;
        std::fprintf(stderr, "havne-cli: %s\n", question_words(s, *w, stopped));
        return;
    }
    if (w->canceled) {
        return;
    }
    w->past_floor = w->past_floor || ecuio_session_operation_cancel_clean(
                                         session) == ECUIO_ERR_IN_USE;
    if (w->past_floor) {
        if (!w->held_on) {
            w->held_on = true;
            std::fprintf(stderr, "havne-cli: %s\n", cli::kPastFloorWords);
        }
        if (w->write) {
            g_interrupted.store(false);
        }
        return;
    }
    w->canceled = true;
    g_interrupted.store(false);
    std::fprintf(stderr, w->write ? "havne-cli: stopping once the request "
                                    "that is out has ended\n"
                                  : "havne-cli: stopping: the module's "
                                    "session is left first\n");
}

bool plan_dumps(const ecuio_plugin_operation_t& o)
{
    return o.kind == ECUIO_OPERATION_KIND_DUMP ||
           o.kind == ECUIO_OPERATION_KIND_KERNEL_READ;
}

} // namespace

int dump_usage(const char* words)
{
    std::fprintf(stderr, "havne-cli: %s\n", words);
    return kExitUsage;
}

bool plan_at(uint32_t i, ecuio_plugin_operation_t* o)
{
    *o = ecuio_plugin_operation_t{};
    o->struct_size = sizeof *o;
    return ecuio_plugin_operation(g_plugin, i, o) == ECUIO_OK;
}

bool plan_loads_kernel(uint32_t i)
{
    ecuio_plugin_operation_t o;
    return plan_at(i, &o) && o.kind == ECUIO_OPERATION_KIND_KERNEL_READ;
}

int pick_plan(OperationArgs* a)
{
    uint32_t count = 0;
    if (!(plugin_info(g_plugin).tiers & ECUIO_PLUGIN_TIER_OPERATION) ||
        ecuio_plugin_operation_count(g_plugin, &count) != ECUIO_OK) {
        count = 0;
    }
    std::string ids;
    uint32_t dumps = 0;
    for (uint32_t i = 0; i < count; ++i) {
        ecuio_plugin_operation_t o;
        if (!plan_at(i, &o)) {
            continue;
        }
        const bool named =
            a->operation != nullptr && std::strcmp(a->operation, o.id) == 0;
        if (named && !plan_dumps(o)) {
            std::fprintf(stderr,
                         "havne-cli: plan '%s' is a flash: dump runs dump "
                         "plans only; flash, restore and recover run it\n",
                         a->operation);
            return kExitUsage;
        }
        if (!plan_dumps(o)) {
            continue;
        }
        if (named || (a->operation == nullptr && dumps == 0)) {
            a->index = i;
        }
        if (named) {
            return -1;
        }
        ids += (ids.empty() ? "" : ", ") + std::string(o.id);
        ++dumps;
    }
    if (dumps == 0) {
        return dump_usage("the plugin declares no dump plan (the operation "
                          "tier; plugins check lists its plans)");
    }
    if (a->operation == nullptr && dumps == 1) {
        return -1;
    }
    if (a->operation != nullptr) {
        std::fprintf(stderr,
                     "havne-cli: the plugin declares no dump plan '%s': %s\n",
                     a->operation, ids.c_str());
    } else {
        std::fprintf(stderr,
                     "havne-cli: the plugin declares %u dump plans: name one "
                     "with --operation (%s)\n",
                     dumps, ids.c_str());
    }
    return kExitUsage;
}

bool stdin_is_terminal()
{
#ifdef HAVNE_CLI_TEST_SEAMS
    if (cli::env_utf8("HAVNE_CLI_ASK_TERMINAL") == "1") {
        return true;
    }
#endif
#ifdef _WIN32
    DWORD mode = 0;
    return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

bool said_yes(const char* asked)
{
    std::fprintf(stderr, "%s", asked);
    std::fflush(stderr);
    char line[16] = {};
    if (std::fgets(line, sizeof line, stdin) != nullptr &&
        cli::dump_said_yes(line)) {
        return true;
    }
    std::fprintf(stderr, "havne-cli: not confirmed: nothing was asked of the "
                         "module\n");
    return false;
}

uint32_t closing_confirm(const OperationArgs& a)
{
    return cli::plan_closing(g_plugin, a.index) |
           (a.clear_caused ? ECUIO_CONFIRM_CLEAR_CAUSED : 0u);
}

uint32_t run_flags(const OperationArgs& a)
{
    const bool clears = (closing_confirm(a) & kClearBits) != 0;
    return ECUIO_OPERATION_MAY_UNLOCK |
           (a.parked ? ECUIO_OPERATION_PARKED : 0u) |
           (a.battery ? ECUIO_OPERATION_BATTERY_SUPPORT : 0u) |
           (a.yes && clears ? ECUIO_OPERATION_MAY_CLEAR : 0u) |
           (a.yes && a.clear_caused ? ECUIO_OPERATION_MAY_CLEAR_CAUSED : 0u);
}

int check_run_words(const OperationArgs& a, bool write)
{
    const bool parked = a.parked || !write;
    if (stdin_is_terminal() || (parked && a.yes)) {
        return -1;
    }
    if (!parked) {
        std::fprintf(stderr, "havne-cli: %s, then give --parked\n",
                     kParkedWords);
    }
    if (!a.yes) {
        const bool clears = (closing_confirm(a) &
                             (kClearBits | ECUIO_CONFIRM_CLEAR_CAUSED)) != 0;
        std::fprintf(stderr,
                     "havne-cli: the run shows its confirmation lines once "
                     "the module talks%s: give --yes to accept them\n",
                     clears ? ", the clear of trouble codes the run ends "
                              "with among them"
                            : "");
    }
    return kExitUsage;
}

void write_run_lines(Output& out, const ecuio_session_t* session,
                     const OperationArgs& a, uint32_t channel,
                     cli::Confirm kind)
{
    ecuio_plugin_operation_t o;
    ecuio_channel_conversation_t c{};
    ecuio_session_get_channel_conversation(session, channel, &c);
    const uint32_t attempts = plan_at(a.index, &o) ? o.unlock_sessions : 0u;
    write_confirm(out, cli::confirm_lines(kind, attempts, c.failed,
                                          closing_confirm(a)));
}

bool ask_run(OperationArgs* a, bool write)
{
    const bool flash = write && !plan_loads_kernel(a->index);
    const bool battery = !flash || a->battery;
    if ((a->parked || !write) && a->yes) {
        return true;
    }
    if (write && !a->parked) {
        std::fprintf(stderr, "havne-cli: %s.\n", kParkedWords);
    }
    if (!battery) {
        std::fprintf(stderr, "havne-cli: %s.\n", kBatteryWords);
    }
    if (!said_yes("Type yes to go on: ")) {
        return false;
    }
    a->parked = a->parked || write;
    a->battery = a->battery || flash;
    a->yes = true;
    return true;
}

void write_confirm(Output& out, const std::vector<cli::ConfirmLine>& lines)
{
    std::string risks;
    std::string behind;
    for (const cli::ConfirmLine& line : lines) {
        BigLine b(cli::kWriteLineBytes +
                  cli::Line::string_bytes(line.words.c_str()));
        cli::confirm_line(b.line, line.key, line.words);
        write_line(out, b.line);
        if (line.behind) {
            behind += (behind.empty() ? "" : ", ") + line.key;
        } else if (line.key == "what-risks") {
            risks = line.words;
        } else {
            std::fprintf(stderr, "havne-cli: %s\n", line.words.c_str());
        }
    }
    if (!behind.empty()) {
        std::fprintf(stderr,
                     "havne-cli: %s Their confirm lines on standard output: "
                     "%s.\n",
                     risks.c_str(), behind.c_str());
    }
}

void write_plan(Output& out, uint32_t index)
{
    ecuio_plugin_conversation_t c{};
    c.struct_size = sizeof c;
    ecuio_plugin_operation_t o;
    if (ecuio_plugin_conversation(g_plugin, &c) != ECUIO_OK ||
        !plan_at(index, &o)) {
        return;
    }
    BigLine b(cli::kOperationLineBytes);
    cli::operation_line(b.line, 0, g_plugin, index, o, c.ecu_count);
    write_line(out, b.line);
}

bool arm_store(Output& out, ecuio_session_t* session, const OperationArgs& a)
{
    const std::string path = a.security_store != nullptr
                                 ? a.security_store
                                 : cli::settings_file("security.json");
    if (path.empty()) {
        write_error(out, ECUIO_ERR_INVALID_ARGUMENT,
                    "no settings folder is known: name the security store "
                    "with --security-store");
        return false;
    }
    if (a.security_store == nullptr) {
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::u8path(cli::settings_home()), ec);
    }
    const ecuio_status_t st =
        ecuio_session_security_store(session, path.c_str(), a.vehicle);
    if (st != ECUIO_OK) {
        write_error(out, st);
        return false;
    }
    return true;
}

bool plan_channel(Output& out, ecuio_session_t* session, uint32_t index,
                  uint32_t channels, uint32_t* channel)
{
    ecuio_plugin_operation_t o;
    if (plan_at(index, &o)) {
        for (uint32_t c = 0; c < channels; ++c) {
            ecuio_channel_decl_t d{};
            if (ecuio_session_get_module(session, c, &d) == ECUIO_OK &&
                d.rx_id == o.rx_id) {
                *channel = c;
                return true;
            }
        }
    }
    write_error(out, ECUIO_ERR_INVALID_ARGUMENT,
                "the plan's module isn't one of the session's: the URI's "
                "profile names the plugin's variant");
    return false;
}

bool await_talking(Output& out, ecuio_session_t* session, uint32_t channel)
{
    const auto until =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(env_ms("HAVNE_CLI_CONNECT_MS", kTalkingMs));
    ecuio_channel_conversation_t r{};
    while (!g_interrupted.load()) {
        r = ecuio_channel_conversation_t{};
        ecuio_session_get_channel_conversation(session, channel, &r);
        const bool over = r.state == ECUIO_CONVERSATION_NONE ||
                          r.state == ECUIO_CONVERSATION_DECLINED ||
                          r.state == ECUIO_CONVERSATION_FAULTED ||
                          r.state == ECUIO_CONVERSATION_ENDED;
        if (r.state == ECUIO_CONVERSATION_TALKING || over ||
            std::chrono::steady_clock::now() >= until) {
            break;
        }
        std::this_thread::sleep_for(kPoll);
    }
    if (r.state != ECUIO_CONVERSATION_NONE) {
        char buf[512];
        cli::Line l(buf, sizeof buf);
        cli::conversation_line(l, r);
        write_line(out, l);
    }
    if (r.state == ECUIO_CONVERSATION_TALKING || g_interrupted.load()) {
        return r.state == ECUIO_CONVERSATION_TALKING;
    }
    std::string why = "the plugin's code isn't talking to the plan's "
                      "module: ";
    why += conversation_word(r.state);
    write_error(out, ECUIO_ERR_INVALID_ARGUMENT, why.c_str());
    return false;
}

bool cancel_at(const char* where)
{
    const std::string at =
        "," + cli::env_utf8("HAVNE_CLI_DUMP_CANCEL_AT") + ",";
    return at.find("," + std::string(where) + ",") != std::string::npos;
}

namespace {

// trap: ASKED never clears, so an end after the first shows only as PENDING rising again: both edges count
bool session_end_asked(const ecuio_session_t* session)
{
    static uint32_t heeded = 0;
    uint32_t hold = 0;
    if (ecuio_session_get_end_hold(session, &hold) != ECUIO_OK) {
        return false;
    }
    const uint32_t ends =
        hold & (ECUIO_END_HOLD_ASKED | ECUIO_END_HOLD_PENDING);
    const bool risen = (ends & ~heeded) != 0;
    heeded = ends;
    return risen;
}

// trap: core stops the question at the query itself, so it may be gone before the next poll: the words are still owed
void say_question_stopped(const ecuio_session_t* session,
                          const ecuio_operation_state_t& s, Watch* w)
{
    if (!w->said_whole && session_end_asked(session)) {
        w->said_whole = true;
        std::fprintf(stderr, "havne-cli: %s\n", question_words(s, *w, true));
    }
}

}

void heed_session_end(const ecuio_session_t* session)
{
    if (session_end_asked(session)) {
        g_interrupted.store(true);
    }
}

ecuio_operation_state_t follow(Output& out, ecuio_session_t* session,
                               uint32_t index)
{
    Watch w;
    w.index = index;
    ecuio_plugin_operation_t o;
    w.write = plan_at(index, &o) && o.kind == ECUIO_OPERATION_KIND_FLASH;
    ecuio_operation_state_t s{};
    for (;;) {
        s = ecuio_operation_state_t{};
        s.struct_size = sizeof s;
        ecuio_session_get_operation(session, &s);
        if (cancel_at(cli::dump_phase_word(s.phase)) &&
            (s.phase != ECUIO_OPERATION_PHASE_IGNITION_OFF ||
             w.phase == s.phase)) {
            g_interrupted.store(true);
        }
        if (w.phase == ECUIO_OPERATION_PHASE_IGNITION_OFF &&
            (s.phase != w.phase || s.end != ECUIO_OPERATION_END_NONE)) {
            say_question_stopped(session, s, &w);
        } else if (s.end == ECUIO_OPERATION_END_NONE) {
            heed_session_end(session);
        }
        take_interrupt(session, s, &w);
        show_warnings(out, s, &w);
        show_skipped(out, s, &w);
        say_erase(s, &w);
        show_phase(out, s, &w);
        show_progress(out, s, &w);
        out.flush();
        if (s.phase == ECUIO_OPERATION_PHASE_DONE ||
            s.end != ECUIO_OPERATION_END_NONE) {
            show_caused(out, session, s);
            if (w.canceled) {
                g_interrupted.store(true);
            }
            return s;
        }
        std::this_thread::sleep_for(kPoll);
    }
}

int run_operation(const OperationArgs& a, const PlanRun& plan)
{
    Output out;
    ecuio_session_t* session = nullptr;
    std::string detail;
    const ecuio_status_t st =
        create_consented(out, a.uri, &session, &detail, /*start_first=*/true,
                         JournalHold{!a.backups.empty(), a.backups});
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
    (void)ecuio_session_set_focus_with(session, nullptr, 0, 0,
                                       ECUIO_FOCUS_NO_ROWS);
    install_handlers();
    ecuio_plugin_operation_t planned;
    if (plan_at(a.index, &planned) &&
        planned.kind == ECUIO_OPERATION_KIND_FLASH) {
        (void)ecuio_session_hold_end(session, cli::kEndHoldTitle,
                                     cli::kEndHoldWords);
    }
    const int code = plan(out, session, module_count(info));
    ecuio_session_destroy(session);
#ifdef _WIN32
    g_done.store(true);
#endif
    return ended(out, code);
}

} // namespace cmd
