// File/layer: core/src/core_operation.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SessionOperationTest (test_core); HARNESS: the transports'
//          operation cases
//
// The three public calls of a run (ecuio/operation.h) and the close's
// end of one. The start is the caller's thread's half
// (operation_session.h): every check that needs no request, the copy's
// unfinished file and its writer, an owed unlock's mark, then the run
// armed for the worker (request_operation.h). What can fail comes before
// what stays: the file before the mark, the mark before the arming, and
// the arming neither fails nor allocates.

#include "ecuio/operation.h"
#include "ecuio/internal.h"
#include "ecuio/version.h"
#include "clear_busy.h"
#include "consent_gate.h"
#include "conversation_bind.h"
#include "error_detail.h"
#include "host_awake.h"
#include "host_power.h"
#include "operation_flash_start.h"
#include "operation_identity.h"
#include "operation_session.h"
#include "recorder.h"
#include "request_engine_ident.h"
#include "part_written.h"
#include "session.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>

namespace {

using ecuio_operation::dump_sink;
using ecuio_operation::plan;
using ecuio_operation::session_run;
using ecuio_operation::sink_state;

std::atomic<bool> g_write_class{false};

constexpr char kClosedWords[] =
    "the session closed before the read ended: nothing was kept";
constexpr char kClosedFlashWords[] =
    "the session closed after the flash began writing: recover the module "
    "before it runs";
constexpr char kClosedRecoveryWords[] =
    "the session closed before the recovery began writing: the module is "
    "still part-written";
constexpr char kClosedUnwrittenWords[] =
    "the session closed before the flash began writing: nothing was written";

uint32_t closed_written_end(const session_run& o)
{
    return o.recover ? ECUIO_OPERATION_END_RECOVERED
                     : ECUIO_OPERATION_END_WRITTEN;
}

void closed_written_words(const session_run& o, char* out, size_t cap)
{
    const char* what = o.recover ? "recovery" : "flash";
    if (o.journal.failed()) {
        std::snprintf(out, cap,
                      "the %s was written and checked, but %.60s: the "
                      "journal still says writing",
                      what, o.journal.words());
        return;
    }
    std::snprintf(out, cap,
                  "the %s was written and checked; the session closed before "
                  "its leave and closing steps ended",
                  what);
}

int64_t utc_now()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

/* The bytes of a step's first request: 23 <ALFID> <address> <size>, an
 * upload's 35 <dfi> <ALFID> <address> <size> */
uint32_t request_bytes(const ecuio_operation::step& s)
{
    return (s.kind == ECUIO_STEP_UPLOAD ? 3u : 2u) + s.address_bytes +
           s.size_bytes;
}

/* Whether every request of the plan fits the adapter's bound, or the
 * refusal */
ecuio_status_t fits(const plan& p, uint32_t bound)
{
    for (const ecuio_operation::step& s : p.steps) {
        if (request_bytes(s) > bound) {
            ecuio_detail_set("step \"%s\" is asked in %u bytes: it doesn't "
                             "fit one request on this adapter (%u bytes)",
                             s.name.c_str(), request_bytes(s), bound);
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
    }
    return ECUIO_OK;
}

/* The URI's scheme, the letters and digits before its colon */
std::string scheme_of(const std::string& uri)
{
    std::string out;
    for (const char c : uri) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
            break;
        }
        out += c;
    }
    return out;
}

/* text's printable ASCII, for a record's plain text */
std::string plain(const char* text)
{
    std::string out;
    for (; *text != '\0'; ++text) {
        if (*text >= 0x20 && *text < 0x7F) {
            out += *text;
        }
    }
    return out;
}

/* The copy's record as far as the start knows it: its second, the
 * module, the plugin and the transport. The sink fills the rest. */
ecuio_dump_file::record record_for(const ecuio_session_t* s,
                                   const ecuio_conversation_part& part,
                                   const plan& p)
{
    ecuio_dump_file::record r;
    r.utc = utc_now();
    r.core = ECUIO_VERSION_STRING;
    r.rx_id = p.rx_id;
    r.tx_id = p.tx_id;
    r.vin = ecuio_operation::car_vin_of(s).text;
    r.plugin_id = part.plugin_id;
    r.plugin_version = part.plugin_version;
    r.operation = p.id;
    std::memcpy(r.module_sha256, part.sha256, sizeof r.module_sha256);
    std::memcpy(r.fingerprint, part.fingerprint, sizeof r.fingerprint);
    r.scheme = scheme_of(s->uri);
    r.firmware = plain(s->info.firmware_version);
    return r;
}

ecuio_status_t refuse(ecuio_status_t status, const char* words)
{
    ecuio_detail_set("%s", words);
    return status;
}

/* The request by itself */
ecuio_status_t judge_request(const ecuio_operation_request_t& q, bool restore)
{
    if (q.struct_size < sizeof q) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the request's struct_size is smaller than the struct");
    }
    if ((q.flags & ~(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_PARKED |
                     ECUIO_OPERATION_BATTERY_SUPPORT | ECUIO_OPERATION_RECOVER |
                     ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_OWN_RESTORE |
                     ECUIO_OPERATION_MAY_CLEAR |
                     ECUIO_OPERATION_MAY_CLEAR_CAUSED)) != 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the request sets a flag this Havne doesn't know");
    }
    for (const uint32_t word : q.reserved) {
        if (word != 0) {
            return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                          "the request's reserved words are zero");
        }
    }
    const bool own = (q.flags & ECUIO_OPERATION_OWN_RESTORE) != 0;
    if ((q.flags & ECUIO_OPERATION_RAW_IMAGE) != 0 && !restore && !own) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "only a restore, or a flash on your own restore file, "
                      "takes a raw image");
    }
    if (own && (restore || (q.flags & ECUIO_OPERATION_RECOVER) != 0)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "only a flash runs on your own restore");
    }
    return ECUIO_OK;
}

/* The plan the request names and the session channel of its module:
 * what the session and its plugin say, before anything of the bind */
ecuio_status_t find_plan(const ecuio_session_t* s,
                         const ecuio_operation_request_t& q, const plan** out,
                         uint32_t* channel)
{
    if (!s->started) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "a run starts on a started session");
    }
    const ecuio_conversation_part* part = s->conversation.get();
    if (part == nullptr || part->operations.empty()) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the session's plugin declares no operation");
    }
    if (q.operation >= part->operations.size()) {
        ecuio_detail_set("the session's plugin declares %u operations: "
                         "there is no operation %u",
                         static_cast<unsigned>(part->operations.size()),
                         q.operation);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if ((s->info.flags & ECUIO_SESSION_INFO_REQUESTS) == 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "this session asks nothing: a run needs a transport "
                      "that sends requests");
    }
    const plan& p = part->operations[q.operation];
    for (uint32_t c = 0; c < s->module_rx.size(); ++c) {
        if (s->module_rx[c] == p.rx_id && s->module_tx[c] == p.tx_id) {
            *out = &p;
            *channel = c;
            return ECUIO_OK;
        }
    }
    return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                  "the operation's module isn't one this session talks to");
}

/* Whether a kernel read's download and start fit the adapter's writes */
ecuio_status_t helper_fits(const plan& p, uint32_t write_bound)
{
    const ecuio_operation::kernel& k = p.helper;
    const uint32_t opening = 3u + k.address_bytes + k.size_bytes;
    const uint32_t start = 4u + k.option_len;
    const uint32_t need = opening > start ? opening : start;
    if (p.has_kernel && write_bound < need) {
        ecuio_detail_set("the helper's %s is asked in %u bytes: this adapter "
                         "carries no write that long",
                         opening >= start ? "download" : "start", need);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return ECUIO_OK;
}

/* A plan's closing steps: their shape, the clear's confirmation, and
 * a clear sent to every module only where it can go */
ecuio_status_t judge_closing(const ecuio_session_t* s, const plan& p,
                             uint32_t flags)
{
    for (const ecuio_operation::closing_step& c : p.closing) {
        if (!ecuio_operation::clears(c) && !ecuio_operation::routine_fits(c)) {
            return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                          "the plan's closing routine is 31 01 and two bytes, "
                          "never the erase or the check");
        }
    }
    const uint32_t clear = ecuio_operation::clear_confirm_of(p);
    const bool every = (clear & ECUIO_CONFIRM_CLEAR_EVERY) != 0;
    if (every && scheme_of(s->uri) == "elm327") {
        return refuse(ECUIO_ERR_NOT_IMPLEMENTED,
                      "the plan ends by clearing every module's codes, a "
                      "functional request this ELM327 run doesn't send");
    }
    if (every && s->part_written.load() != 0) {
        return refuse(ECUIO_ERR_IN_USE,
                      "a module was left part-written: a clear sent to every "
                      "module would reach it; reconnect to recover it");
    }
    if (clear != 0 && (flags & ECUIO_OPERATION_MAY_CLEAR) == 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      every ? "the plan ends by clearing every module's "
                              "trouble codes: confirm the clear first"
                      : (clear & ECUIO_CONFIRM_CLEAR_MODULES) != 0
                          ? "the plan ends by clearing each of the session's "
                            "modules' trouble codes: confirm the clear first"
                          : "the plan ends by clearing the module's trouble "
                            "codes: confirm the clear first");
    }
    return ECUIO_OK;
}

/* A write-class run's link: J2534, or SocketCAN on no car's bus */
ecuio_status_t judge_link(const ecuio_session_t* s)
{
    const std::string scheme = scheme_of(s->uri);
    if (scheme == "elm327") {
        return refuse(ECUIO_ERR_NOT_IMPLEMENTED,
                      "this plan writes to the module, which needs a J2534 "
                      "adapter: an ELM327 sends no request longer than a "
                      "frame");
    }
    if (scheme == "socketcan" && !s->no_car_bus) {
        return refuse(ECUIO_ERR_NOT_IMPLEMENTED,
                      "this plan writes to the module, which Havne does over "
                      "J2534 only: SocketCAN runs it on vcan alone");
    }
    return ECUIO_OK;
}

ecuio_status_t judge_gates(const ecuio_session_t* s, uint32_t channel,
                           const ecuio_bound_channel* b, uint32_t flags,
                           const plan& p, bool write)
{
    const ecuio_status_t link = write ? judge_link(s) : ECUIO_OK;
    if (link != ECUIO_OK) {
        return link;
    }
    /* A kernel read writes only to RAM: the flash's gates aren't its */
    const bool flash = write && !p.has_kernel;
    if (b == nullptr && ecuio_session_channel_wants_consent(s, channel)) {
        return refuse(ECUIO_ERR_CONSENT_REQUIRED,
                      "no consent was given to the plugin whose code talks "
                      "on this channel");
    }
    if (b == nullptr) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "no plugin's code talks to the operation's module in "
                      "this session");
    }
    if (!ecuio_plugin_code_may_run(s)) {
        return refuse(ECUIO_ERR_CONSENT_REQUIRED,
                      "no consent was given to the plugin whose plan this is");
    }
    if ((flags & ECUIO_OPERATION_PARKED) == 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "confirm the vehicle is parked first: ignition on, not "
                      "Ready; engine off by the key, not by start-stop; in P "
                      "or neutral with the parking brake on");
    }
    if (const ecuio_status_t c = judge_closing(s, p, flags); c != ECUIO_OK) {
        return c;
    }
    if (flash && (flags & ECUIO_OPERATION_BATTERY_SUPPORT) == 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "connect battery support (a charger in its "
                      "power-supply mode) and confirm it first");
    }
    if (flash && !s->battery.source) {
        return refuse(ECUIO_ERR_NOT_IMPLEMENTED,
                      "this adapter reads no battery voltage: a write needs "
                      "one");
    }
    const session_run* o = s->operation.get();
    const uint8_t stage =
        o == nullptr ? ecuio_operation::kStageIdle : o->stage.load();
    if (stage == ecuio_operation::kStageArmed ||
        stage == ecuio_operation::kStageRunning) {
        return refuse(ECUIO_ERR_IN_USE, "a run is under way in this session");
    }
    return ECUIO_OK;
}

/* The host's half of the envelope, last before the copy's file: its power
 * and core's keep-awake hold. A read-class run is warned of either in
 * *checks; a write stops on a hold refused or the host's battery under
 * host_power::kWriteStopPercent. */
ecuio_status_t take_envelope(ecuio_session_t* s, bool write, uint32_t* checks,
                             bool* held)
{
    *checks = 0;
    *held = false;
    const host_power::reading power = host_power::read();
    if (write && host_power::write_stops(power)) {
        ecuio_detail_set("plug the computer in: it runs on its battery at "
                         "%d%%",
                         power.percent);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (host_power::off_mains(power)) {
        *checks |= ECUIO_OPERATION_CHECK_ON_BATTERY;
    }
    const ecuio_status_t st = ecuio_awake_core_hold(s, true);
    if (st == ECUIO_OK) {
        *held = true;
        return ECUIO_OK;
    }
    if (write) {
        return st;
    }
    ecuio_detail_clear();
    *checks |= ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE;
    return ECUIO_OK;
}

/* Core's keep-awake claim, given back unless the run is armed with it */
struct awake_claim {
    ecuio_session_t* s;
    bool on;
    awake_claim(const awake_claim&) = delete;
    awake_claim& operator=(const awake_claim&) = delete;
    ~awake_claim()
    {
        if (on) {
            (void)ecuio_awake_core_hold(s, false);
        }
    }
};

/* The run armed for the worker: nothing here fails or allocates */
void arm(ecuio_session_t* s, session_run& o, const plan& p,
         std::unique_ptr<dump_sink> sink, uint32_t channel, uint32_t index,
         bool marked, bool write, uint32_t checks, bool held)
{
    o.write = write;
    o.start_checks = checks;
    o.held_awake = held;
    o.p = &p;
    o.sink = std::move(sink);
    o.channel = channel;
    o.operation = index;
    o.marked = marked;
    o.cancel.store(false);
    o.gate.store(ecuio_operation::kGateOpen);
    o.r = ecuio_operation::run{};
    o.out = o.fed = o.orphan = o.word_given = o.closed_sink = false;
    o.word_again = o.word_late = false;
    o.word_wait_us = 0;
    o.closing_at = 0;
    o.closing_out = o.closing_aside = o.closing_stopped = false;
    o.closing_held = false;
    o.closing_told = true;
    o.closing_reading = false;
    o.closing_hold_asked = o.closing_hold_answered = 0;
    o.closing_visit_until_us = 0;
    o.closing_left_us = 0;
    o.closing_burst = false;
    o.closing_floor_us = 0;
    o.closing_hold_from_us = o.closing_hold_next_us = 0;
    o.closing_hold_done = false;
    o.ask = ecuio_operation::closing_ask::none;
    o.closing_woken = o.closing_looked = o.closing_silent = false;
    o.closing_look_from_us = o.closing_look_due_us = 0;
    for (ecuio_operation::module_closing& m : o.mods) {
        m = ecuio_operation::module_closing{};
    }
    o.codes = ecuio_operation::codes_stage::before;
    o.codes_n = 0;
    o.codes_over = 0;
    o.codes_unkept = false;
    o.codes_first = static_cast<uint8_t>(channel);
    o.codes_checks = 0;
    o.codes_from_us = 0;
    o.codes_own_silent = false;
    for (ecuio_operation::module_codes& m : o.cmods) {
        m = ecuio_operation::module_codes{};
    }
    o.checking = false;
    o.status_logged = 0;
    o.talk_at = channel;
    o.sid = 0;
    o.ends_at = 0;
    o.unlocks = 0;
    o.began_us = 0;
    o.entering_us = 0;
    {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        const uint32_t generation = o.view.generation + 1;
        o.view = ecuio_operation_state_t{};
        o.view.generation = generation;
        o.view.operation = index;
        o.view.phase = ECUIO_OPERATION_PHASE_CHECKING;
        o.view.bytes_total =
            p.has_flash ? o.f.written : ecuio_operation::image_bytes(p);
        o.view.sectors = static_cast<uint16_t>(p.has_flash ? o.f.chosen : 0);
    }
    o.stage.store(ecuio_operation::kStageArmed, std::memory_order_release);
}

/* Whether the plan's level is open, as the start sees it, and a run
 * that would need the unlock without it allowed refused. The worker
 * judges the level again once the session is entered: a level it finds
 * open costs no attempt, marked or not. Entering the programming session
 * locks every level. */
ecuio_status_t judge_level(const plan& p,
                           const ecuio_conversation_report& report,
                           uint32_t flags, bool* open)
{
    const bool programming = ecuio_operation::programming_of(p);
    *open = !programming && report.level == p.level &&
            (report.unlock == ecuio_unlock_state::unlocked ||
             report.unlock == ecuio_unlock_state::already_unlocked);
    if ((flags & ECUIO_OPERATION_MAY_UNLOCK) != 0 || *open) {
        return ECUIO_OK;
    }
    if (programming) {
        ecuio_detail_set("level %02X is unlocked in the programming session "
                         "the run enters: start it with the unlock allowed",
                         p.level);
    } else {
        ecuio_detail_set("unlock level %02X first, or start the run with "
                         "the unlock allowed",
                         p.level);
    }
    return ECUIO_ERR_INVALID_ARGUMENT;
}

/* A flash's own start: the transport's writes, the copy its sectors are
 * judged by, the journal; nothing sent and no sink */
ecuio_status_t start_flash(ecuio_session_t* s, session_run& o, const plan& p,
                           const ecuio_bound_channel& b, const char* folder,
                           const char* copy, uint32_t flags)
{
    ecuio_status_t st = ecuio_operation::flash_fits(p, b.write_bound.load());
    if (st != ECUIO_OK) {
        return st;
    }
    o.current.clear();
    o.current_expect = ecuio_operation::ident_expect{};
    o.identity_judged = false;
    o.verdict = ecuio_operation::identity::unchecked;
    o.identity_words[0] = 0;
    const bool own_file = !o.restore && copy != nullptr &&
                          (flags & ECUIO_OPERATION_OWN_RESTORE) != 0 &&
                          (flags & ECUIO_OPERATION_RAW_IMAGE) != 0;
    ecuio_operation::own_file own;
    own.confirmed = (flags & ECUIO_OPERATION_OWN_RESTORE) != 0;
    if (own_file) {
        ecuio_operation::restore_source file;
        st = ecuio_operation::raw_open(p, copy, "your restore file", &file);
        if (st != ECUIO_OK) {
            return st;
        }
        own.sha256 = file.name;
        own.path = file.path;
    } else if (copy != nullptr) {
        st = ecuio_operation::flash_copy_judged(s, o, p, folder, copy);
        if (st != ECUIO_OK) {
            return st;
        }
    }
    uint32_t sectors = 0;
    uint64_t bytes = 0;
    st = ecuio_operation::flash_journal(
        s, o, p, folder, own_file ? nullptr : copy, own, &sectors, &bytes);
    o.f = ecuio_operation::flash_run{};
    o.f.chosen = sectors;
    o.f.written = bytes;
    return st;
}

ecuio_status_t start_recovery(ecuio_session_t* s, session_run& o, const plan& p,
                              const ecuio_bound_channel& b, const char* folder)
{
    ecuio_status_t st = ecuio_operation::flash_fits(p, b.write_bound.load());
    if (st != ECUIO_OK) {
        return st;
    }
    o.current.clear();
    o.current_expect = ecuio_operation::ident_expect{};
    o.identity_judged = false;
    o.identity_words[0] = 0;
    uint32_t sectors = 0;
    uint64_t bytes = 0;
    st = ecuio_operation::flash_recovery_journal(s, o, p, folder, &sectors,
                                                 &bytes);
    o.f = ecuio_operation::flash_run{};
    o.f.chosen = sectors;
    o.f.written = bytes;
    return st;
}

/* The run's file before anything is sent: a dump's copy, a flash's
 * journal */
ecuio_status_t open_files(ecuio_session_t* s, session_run& o, const plan& p,
                          const ecuio_bound_channel& b, const char* folder,
                          const char* copy, uint32_t flags,
                          std::unique_ptr<dump_sink>* sink)
{
    o.journal.close(false);
    o.recover = false;
    if (p.has_flash && (flags & ECUIO_OPERATION_RECOVER) != 0) {
        return start_recovery(s, o, p, b, folder);
    }
    if (p.has_flash) {
        return start_flash(s, o, p, b, folder, copy, flags);
    }
    *sink = std::make_unique<dump_sink>();
    std::string why;
    const ecuio_status_t st =
        (*sink)->open(p, folder, record_for(s, *s->conversation, p), &why);
    if (st == ECUIO_ERR_LOAD_FAILED) {
        ecuio_detail_set("%s", why.c_str());
    }
    return st;
}

std::string folder_key(const std::string& folder)
{
    std::string k;
    for (const char c : folder) {
        const char d = c == '\\' ? '/' : c;
#ifdef _WIN32
        k += d >= 'A' && d <= 'Z' ? static_cast<char>(d - 'A' + 'a') : d;
#else
        k += d;
#endif
    }
    while (k.size() > 1 && k.back() == '/') {
        k.pop_back();
    }
    return k;
}

/* Only a recovery starts on a held module, and only as a flash's; a
 * session that names its journal folder flashes in it alone, or its hold
 * would miss the journal */
ecuio_status_t judge_hold(const ecuio_session_t* s, const plan& p,
                          uint32_t channel, bool recover, const char* copy,
                          const char* folder, bool restore)
{
    if (ecuio_operation::restore_only(p) && !restore) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "this plan carries no image: it only restores a copy");
    }
    if (p.has_flash && !s->journal_folder.empty() &&
        folder_key(s->journal_folder) != folder_key(folder)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "this session keeps its flash journals in another "
                      "folder: flash and recover in that one");
    }
    if (recover && (!p.has_flash || copy != nullptr)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "a recovery is a flash's, with no copy");
    }
    if (!recover && ecuio_module_part_written(s, channel)) {
        return ecuio_refuse_part_written(s, channel);
    }
    return ECUIO_OK;
}

/* The attempt's mark; a recovery's attempt is counted only with it, so a
 * refused mark puts the journal back as it was */
ecuio_status_t mark_word(ecuio_session_t* s, session_run& o, const plan& p,
                         ecuio_bound_channel& b, uint32_t channel)
{
    const ecuio_status_t st =
        ecuio_session_unlock_mark(s, b, channel, p.level, nullptr);
    if (st == ECUIO_OK || !o.recover) {
        if (st != ECUIO_OK) {
            o.journal.close(p.has_flash);
        }
        return st;
    }
    o.journal.close_as(o.recover_before);
    o.attempts = o.recover_before.head.recoveries;
    return st;
}

ecuio_status_t open_run(ecuio_session_t* s, session_run& o, const plan& p,
                        ecuio_bound_channel& b, uint32_t channel,
                        const char* folder, const char* copy, uint32_t flags,
                        bool open, std::unique_ptr<dump_sink>* sink)
{
    ecuio_status_t st = ECUIO_OK;
    try {
        st = open_files(s, o, p, b, folder, copy, flags, sink);
        st = st == ECUIO_OK && !open ? mark_word(s, o, p, b, channel) : st;
    } catch (...) {
        o.src = ecuio_operation::restore_source{};
        if (o.recover) {
            o.journal.close_as(o.recover_before);
        } else {
            o.journal.close(p.has_flash);
        }
        throw;
    }
    if (st != ECUIO_OK) {
        o.src = ecuio_operation::restore_source{};
    }
    return st;
}

/* The module talking, its requests fitting the adapter, its level open or
 * the unlock allowed */
ecuio_status_t judge_module(ecuio_session_t* s, const plan& p,
                            ecuio_bound_channel& b, uint32_t channel,
                            uint32_t flags, bool* open)
{
    ecuio_conversation_report report;
    {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        report = b.published;
    }
    if (report.state != ecuio_conversation_state::talking) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the module's code isn't talking on this channel");
    }
    ecuio_status_t st = p.has_flash ? ECUIO_OK : fits(p, b.talk_bound.load());
    st = st == ECUIO_OK ? helper_fits(p, b.write_bound.load()) : st;
    st = st == ECUIO_OK ? judge_level(p, report, flags, open) : st;
    if (st == ECUIO_OK && (flags & ECUIO_OPERATION_RECOVER) != 0 && !*open) {
        st = ecuio_session_unlock_judge(s, b, channel, p.level, nullptr);
    }
    return st;
}

/* A restore's image, judged before anything is sent; none for a flash */
ecuio_status_t open_source(const ecuio_session_t* s, const plan& p,
                           uint32_t flags, const char* folder,
                           const char* image,
                           ecuio_operation::restore_source* src)
{
    if (image == nullptr) {
        return ECUIO_OK;
    }
    const bool raw = (flags & ECUIO_OPERATION_RAW_IMAGE) != 0;
    const bool recover = (flags & ECUIO_OPERATION_RECOVER) != 0;
    if (raw && recover && image[0] == 0) {
        src->journal_file = true;
        return ECUIO_OK;
    }
    const ecuio_status_t st = ecuio_operation::restore_open(
        *s->conversation, p, folder, image, raw, recover, src);
    return st == ECUIO_OK
               ? ecuio_operation::restore_identity(s, p, recover, src)
               : st;
}

session_run* run_of(ecuio_session_t* s)
{
    session_run* o = s->operation.get();
    if (o == nullptr) {
        s->operation.reset(new session_run());
        o = s->operation.get();
        s->operation_live.store(o, std::memory_order_release);
    } else if (o->sink != nullptr) {
        o->sink->close(); /* the run before: its writer joined */
    }
    return o;
}

ecuio_status_t start(ecuio_session_t* s, const ecuio_operation_request_t& q,
                     const char* folder, const char* copy,
                     const char* image = nullptr)
{
    const plan* p = nullptr;
    uint32_t channel = 0;
    const bool restore = image != nullptr;
    ecuio_status_t st = judge_request(q, restore);
    st = st == ECUIO_OK ? find_plan(s, q, &p, &channel) : st;
    if (st != ECUIO_OK) {
        return st;
    }
    const bool recover = (q.flags & ECUIO_OPERATION_RECOVER) != 0;
    st = judge_hold(s, *p, channel, recover, copy, folder, restore);
    st = st == ECUIO_OK
             ? ecuio_operation::flash_source_judged(*p, q.flags, copy, restore)
             : st;
    if (st != ECUIO_OK) {
        return st;
    }
    ecuio_bound_channel* b = ecuio_bound_channel_of(s, channel);
    const bool write = g_write_class.load() || ecuio_operation::class_of(*p) ==
                                                   ECUIO_OPERATION_CLASS_WRITE;
    st = judge_gates(s, channel, b, q.flags, *p, write);
    if (st != ECUIO_OK) {
        return st;
    }
    if (copy != nullptr && !p->has_flash) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "only a flash is judged against a copy");
    }
    const ecuio_clear_hold clears(s);
    if (!clears.taken) {
        return refuse(ECUIO_ERR_IN_USE,
                      "a clear of trouble codes is under way in this session");
    }
    bool open = false;
    st = judge_module(s, *p, *b, channel, q.flags, &open);
    ecuio_operation::restore_source src;
    st = st == ECUIO_OK ? open_source(s, *p, q.flags, folder, image, &src) : st;
    if (st != ECUIO_OK) {
        return st;
    }
    uint32_t checks = 0;
    bool held = false;
    st = take_envelope(s, write && !p->has_kernel, &checks, &held);
    if (st != ECUIO_OK) {
        return st;
    }
    checks |= src.checks | ((q.flags & ECUIO_OPERATION_OWN_RESTORE) != 0
                                ? ECUIO_OPERATION_CHECK_OWN_RESTORE
                                : 0u);
    awake_claim claim{s, held};
    session_run* o = run_of(s);
    o->restore = restore;
    o->src = std::move(src);
    std::unique_ptr<dump_sink> sink;
    st = open_run(s, *o, *p, *b, channel, folder, copy, q.flags, open, &sink);
    if (st != ECUIO_OK) {
        return st;
    }
    checks |= o->src.checks;
    if (recover && channel < ECUIO_MAX_CHANNELS) {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        s->recovery[channel].attempts = o->attempts;
    }
    claim.on = false;
    o->clear_caused = (q.flags & ECUIO_OPERATION_MAY_CLEAR_CAUSED) != 0;
    arm(s, *o, *p, std::move(sink), channel, q.operation, !open, write, checks,
        held);
    return ECUIO_OK;
}

} // namespace

void ecuio_operation_free(ecuio_operation::session_run* o) noexcept
{
    delete o;
}

void ecuio_operation_closed(ecuio_session* s) noexcept
{
    session_run* o = s->operation.get();
    if (o == nullptr) {
        return;
    }
    /* Joined before the end is told: a seal under way may still place */
    if (o->sink != nullptr) {
        o->sink->close();
    }
    const uint8_t stage = o->stage.load();
    const bool live = stage == ecuio_operation::kStageArmed ||
                      stage == ecuio_operation::kStageRunning;
    const bool flash = o->p != nullptr && o->p->has_flash;
    const bool past_floor = ecuio_operation::flash_past_floor(*o);
    if (o->recover && live && flash && !past_floor) {
        o->journal.post_before();
    }
    o->journal.close(live && flash && !past_floor && !o->recover);
    o->src = ecuio_operation::restore_source{};
    if (!live) {
        return;
    }
    const bool saved =
        o->sink != nullptr && o->sink->state() == sink_state::saved;
    const bool written = ecuio_operation::flash_whole(*o);
    const uint32_t end = saved        ? ECUIO_OPERATION_END_SAVED
                         : written    ? closed_written_end(*o)
                         : past_floor ? ECUIO_OPERATION_END_RECOVERY_NEEDED
                                      : ECUIO_OPERATION_END_CANCELED;
    /* An armed run never began: it has no start line to end */
    if (stage == ecuio_operation::kStageRunning) {
        ecuio_record_operation(s->record_link.get(), o->p->id.c_str(),
                               o->p->rx_id, ecuio_operation::image_bytes(*o->p),
                               end);
    }
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    ecuio_operation_state_t& v = o->view;
    v.phase = ECUIO_OPERATION_PHASE_DONE;
    v.pass = 0;
    v.end = end;
    if (saved) {
        std::memcpy(v.name, o->sink->name(), sizeof v.name);
    } else if (written) {
        closed_written_words(*o, v.words, sizeof v.words);
    } else if (past_floor) {
        std::memcpy(v.words, kClosedFlashWords, sizeof kClosedFlashWords);
    } else if (flash && o->recover) {
        std::memcpy(v.words, kClosedRecoveryWords, sizeof kClosedRecoveryWords);
    } else if (flash) {
        std::memcpy(v.words, kClosedUnwrittenWords,
                    sizeof kClosedUnwrittenWords);
    } else {
        std::memcpy(v.words, kClosedWords, sizeof kClosedWords);
    }
    o->stage.store(ecuio_operation::kStageEnded);
}

extern "C" {

void ecuio_test_operation_write_class(int on)
{
    g_write_class.store(on != 0);
}

ecuio_status_t
ecuio_session_operation_start(ecuio_session_t* session,
                              const ecuio_operation_request_t* request,
                              const char* folder_utf8)
{
    ecuio_detail_clear();
    if (session == nullptr || request == nullptr || folder_utf8 == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    /* the whole call, so a second caller or close's release waits */
    const std::lock_guard<std::mutex> calls(session->conversation_mutex);
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    try {
        return start(session, *request, folder_utf8, nullptr);
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
}

ecuio_status_t ecuio_session_operation_start_from(
    ecuio_session_t* session, const ecuio_operation_request_t* request,
    const char* folder_utf8, const char* copy_utf8)
{
    ecuio_detail_clear();
    if (session == nullptr || request == nullptr || folder_utf8 == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const std::lock_guard<std::mutex> calls(session->conversation_mutex);
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    try {
        return start(session, *request, folder_utf8, copy_utf8);
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
}

ecuio_status_t ecuio_session_operation_restore(
    ecuio_session_t* session, const ecuio_operation_request_t* request,
    const char* folder_utf8, const char* image_utf8, const char* current_utf8)
{
    ecuio_detail_clear();
    if (session == nullptr || request == nullptr || folder_utf8 == nullptr ||
        image_utf8 == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const std::lock_guard<std::mutex> calls(session->conversation_mutex);
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    try {
        return start(session, *request, folder_utf8, current_utf8, image_utf8);
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
}

ecuio_status_t ecuio_session_operation_cancel(ecuio_session_t* session)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    session_run* o = session->operation_live.load(std::memory_order_acquire);
    if (o != nullptr) {
        const uint8_t stage = o->stage.load(std::memory_order_acquire);
        if (stage == ecuio_operation::kStageArmed ||
            stage == ecuio_operation::kStageRunning) {
            o->cancel.store(true, std::memory_order_relaxed);
        }
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_operation_cancel_clean(ecuio_session_t* session)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    ecuio_detail_clear();
    session_run* o = session->operation_live.load(std::memory_order_acquire);
    if (o == nullptr) {
        return ECUIO_OK;
    }
    const uint8_t stage = o->stage.load(std::memory_order_acquire);
    if (stage != ecuio_operation::kStageArmed &&
        stage != ecuio_operation::kStageRunning) {
        return ECUIO_OK;
    }
    uint8_t gate = ecuio_operation::kGateOpen;
    if (!o->gate.compare_exchange_strong(gate,
                                         ecuio_operation::kGateCanceled) &&
        gate == ecuio_operation::kGatePassed) {
        ecuio_detail_set("the flash's first erase has gone: a cancel now "
                         "would leave the module part-written");
        return ECUIO_ERR_IN_USE;
    }
    o->cancel.store(true, std::memory_order_relaxed);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_operation(const ecuio_session_t* session,
                                           ecuio_operation_state_t* out)
{
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out->struct_size < sizeof *out) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const session_run* o =
        session->operation_live.load(std::memory_order_acquire);
    if (o == nullptr) {
        *out = ecuio_operation_state_t{};
    } else {
        const std::lock_guard<std::mutex> lock(session->support_mutex);
        *out = o->view;
    }
    out->struct_size = sizeof *out;
    return ECUIO_OK;
}

} // extern "C"
