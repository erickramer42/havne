// File/layer: core/src/operation_session.h | internal, C++17, Qt-free, every
//             platform
// Testing: UNIT: SessionOperationTest (test_core); HARNESS: the transports'
//          operation cases
//
// A session's run of one operation (ecuio/operation.h): what the start
// makes on the caller's thread (core_operation.cpp), what the worker
// steps (request_operation.h), and what crosses between them.
//
//   - The start fills the run while its stage is idle or ended, then arms
//     it: the worker reads nothing of it before that and the caller
//     writes nothing of it after, but the cancel flag.
//   - The worker takes an armed run, steps it, and ends it; it writes the
//     view under the session's support mutex, where the getter reads it.
//   - The sink (operation_sink.h) is made by the start and joined by the
//     next start or the close, never by the worker.
//   - The object is made at the first start and lives until the session
//     is destroyed, so the worker's pointer to it never dangles.

#ifndef ECUIO_OPERATION_SESSION_H
#define ECUIO_OPERATION_SESSION_H

#include "ecuio/operation.h"
#include "ecuio/signals.h"
#include "operation_checks.h"
#include "operation_flash.h"
#include "operation_identity.h"
#include "operation_journal.h"
#include "operation_plan.h"
#include "operation_restore.h"
#include "operation_run.h"
#include "operation_sink.h"
#include "request_talk.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace ecuio_operation {

/* Whose the run is */
constexpr uint8_t kStageIdle = 0;    /* none: the caller's */
constexpr uint8_t kStageArmed = 1;   /* filled: the worker's to take */
constexpr uint8_t kStageRunning = 2; /* the worker's */
constexpr uint8_t kStageEnded = 3;   /* the caller's again */

constexpr uint8_t kGateOpen = 0;
constexpr uint8_t kGateCanceled = 1;
constexpr uint8_t kGatePassed = 2; /* the first erase went: no clean cancel */

/* The worker's wait while a run has no request out: for the ring's room,
 * the session's entry, the unlock's end or the seal */
constexpr int64_t kPollUs = 5000;
/* The longest wait for the plan's session to be entered */
constexpr int64_t kEnterMostUs = 10000000;
constexpr int64_t kP2StarMarginUs = 50000;
/* ISO 14229-2's shortest P2 */
constexpr int64_t kBusyGapUs = 25000;

/* A programming plan's own session: entered by the run's first talk and
 * left by its last */
enum class own_step : uint8_t {
    none,
    entering,
    entered,
    leaving,
    left,
    tried /* the leave still goes */
};

enum class closing_ask : uint8_t {
    none,
    wake,
    look,
    clear,
    read,
    hold,
    beside,
    before,
    after,
    caused,
    reread,
    check
};

enum class closing_next : uint8_t {
    wake,
    woken,
    passive,
    clear,
    read,
    unopened,
    done
};

enum class closing_kind : uint8_t {
    clean,
    codes_left,
    unanswered,
    unread,
    skipped,
    silent_before
};

constexpr uint32_t kClosingCodesKept = 3;
constexpr uint32_t kCodesKept = 16;
constexpr uint32_t kCausedMost = 64;

enum class codes_stage : uint8_t { off, before, live, after, done };

enum class codes_next : uint8_t { before, live, after, clear, check, read, done };

enum class codes_clear : uint8_t {
    none,
    whole,
    busy,
    unanswered,
    unsent,
    refused,
    withdrawn
};

struct module_codes {
    codes_next at = codes_next::before;
    codes_clear clear = codes_clear::none;
    bool before_read = false;
    bool before_silent = false;
    bool before_more = false;
    uint8_t before_n = 0;
    uint8_t asks = 0;
    uint8_t clears = 0;
    uint8_t first = 0;
    uint8_t count = 0;
    uint8_t after_n = 0;
    uint32_t before[kCodesKept] = {};
    uint32_t after[kCodesKept] = {};
    int64_t due_us = 0;
    int64_t read_us = 0;
};

struct module_closing {
    closing_next at = closing_next::wake;
    bool ended = false;
    bool begun = false;
    bool looked = false;
    bool back = false;
    bool up = false;
    bool gone = false;
    bool returned = false;
    bool returned_asked = false;
    bool returned_heard = false;
    uint8_t missed = 0;
    uint8_t polls = 0;
    uint8_t answers = 0;
    uint8_t look_unsent = 0;
    int64_t visit_until_us = 0;
    closing_kind kind = closing_kind::skipped;
    uint8_t clears = 0;
    uint8_t clean = 0;
    uint8_t found = 0;
    uint8_t nrc = 0;
    bool heard = false;
    bool cleared = false;
    bool again = false;
    bool busy = false;
    uint8_t unsent = 0;
    uint32_t codes[kClosingCodesKept] = {};
    int64_t due_us = 0;
};

struct session_run {
    /* The start's, read by the worker once armed */
    const plan* p = nullptr; /* the session's part's, which outlives it */
    std::unique_ptr<dump_sink> sink;
    std::vector<uint8_t> current; /* a flash's copy to judge sectors by */
    std::string current_name;
    uint64_t current_utc = 0;
    ident_expect current_expect;
    restore_source src;
    std::vector<sector> recover_sectors;
    journal_record recover_before; /* put back when the start fails */
    journal_writer journal; /* a flash's */
    uint32_t channel = 0;   /* the plan's module among the session's */
    uint32_t operation = 0; /* its index, for the view */
    uint32_t journal_base = 0; /* the journal's sectors before the run's */
    uint32_t journal_sectors = 0;
    uint32_t attempts = 0;
    uint32_t start_checks = 0; /* the start's warnings (CHECK_*) */
    uint32_t recovery_flags = 0; /* the journal's, for the report */
    bool recover_matched = false;
    std::string recovery_image;
    bool marked = false;    /* an attempt's mark was saved: its word is owed */
    bool write = false;     /* the write class's envelope */
    bool held_awake = false; /* core's keep-awake claim, released at the end */
    bool recover = false;
    bool restore = false;

    std::atomic<uint8_t> stage{kStageIdle};
    std::atomic<bool> cancel{false};
    std::atomic<uint8_t> gate{kGateOpen};

    /* The worker's */
    run r;
    checks k;
    volts v;
    uint32_t volts_asked = 0; /* the battery's want this run waits on */
    int64_t volts_at_us = 0;
    uint32_t volts_step = 0;
    bool checking = false;
    bool word_again = false;
    bool word_late = false;
    uint32_t talk_at = 0;    /* the channel the run's talk is offered on */
    bool out = false;        /* that channel's talk is the run's */
    bool fed = false;        /* its answer reached the machine with its frame */
    bool orphan = false;     /* the machine gave it up: its settle is dropped */
    bool word_given = false; /* the owed word went to the conversation */
    bool closed_sink = false; /* the sink was sealed or abandoned */
    uint8_t sid = 0;          /* the service of the talk that is out */
    uint8_t closing_at = 0;
    uint32_t ends_at = 0;     /* the report's words_ended at the word */
    uint32_t unlocks = 0;     /* attempts that opened the level */
    uint32_t status_logged = 0; /* the helper's starts whose status is logged */
    int64_t began_us = 0;
    int64_t entering_us = 0; /* when the entry was first asked; 0 not yet */
    bool quiet_out = false;  /* the machine's functional request is due */
    bool unlock_paused = false;
    bool step_paused = false;
    bool busy = false;
    bool resend = false;
    bool closing_out = false;
    bool closing_aside = false;
    bool closing_stopped = false;
    bool closing_held = false; /* a flash's end leaves the module held */
    bool closing_hold_done = false;
    bool closing_reading = false;
    bool closing_looked = false;
    bool closing_silent = false;
    bool closing_unrestarted = false;
    bool closing_returned = false;
    bool closing_burst = false;
    bool burst_sent = false; /* the 10 82 written, not only queued */
    uint8_t closing_hold_asked = 0;
    uint8_t closing_hold_answered = 0;
    int64_t closing_left_us = 0;
    int64_t closing_look_from_us = 0;
    int64_t closing_look_due_us = 0;
    int64_t closing_floor_us = 0;
    int64_t closing_hold_from_us = 0;
    int64_t closing_hold_next_us = 0;
    int64_t closing_restarted_us = 0;
    int64_t kept_last_us = 0;
    closing_ask ask = closing_ask::none;
    bool closing_woken = false;
    bool routine_answered = false;
    bool left_by_routine = false;
    bool kept_out = false;
    bool got_read = false;
    uint8_t got_found = 0;
    uint32_t got_codes[kCodesKept] = {};
    uint8_t got_status[kCodesKept] = {};
    module_closing mods[ECUIO_MAX_CHANNELS];
    bool clear_caused = false;
    bool codes_own_silent = false;
    codes_stage codes = codes_stage::off;
    uint8_t codes_n = 0;
    uint32_t codes_over = 0;
    bool codes_unkept = false;
    uint8_t codes_first = 0;
    uint32_t codes_checks = 0;
    int64_t codes_from_us = 0;
    module_codes cmods[ECUIO_MAX_CHANNELS];
    ecuio_operation_code_t codes_list[kCausedMost] = {};
    int64_t quiet_first_us = 0;
    int64_t quiet_next_us = 0;
    int64_t keep_at_us = 0;  /* the next functional 3E 80; 0 none */
    int64_t pause_until_us = 0;
    int64_t word_wait_us = 0;
    int64_t pending_us = 0;
    int64_t entry_first_us = 0;
    int64_t busy_since_us = 0;
    uint32_t flash_len = 0;
    run_request last_q;
    flash_run f;
    own_step own = own_step::none;
    bool own_out = false; /* the talk out is the session's */
    bool journal_closed = false;
    ecuio_talk_result own_end;
    ecuio_talk_result closing_end;
    bool closing_told = true;
    bool identity_judged = false;
    identity verdict = identity::unchecked;
    char identity_words[160] = {};

    /* What the getter reads, under the session's support mutex */
    ecuio_operation_state_t view{};
    ecuio_operation_code_t codes_view[kCausedMost] = {};
};

inline bool flash_whole(const session_run& o)
{
    return o.p != nullptr && o.p->has_flash &&
           o.f.result == flash_end::written && o.journal_closed;
}

inline bool flash_past_floor(const session_run& o)
{
    return o.p != nullptr && o.p->has_flash &&
           (flash_erase_out(o.f) || (o.f.asked && flash_moves_floor(o.f)));
}

inline bool flash_journal_goes_back(const session_run& o)
{
    return o.recover && o.p != nullptr && o.p->has_flash &&
           !flash_erase_out(o.f) && !flash_whole(o);
}

inline bool flash_held_now(const session_run& o)
{
    return o.p != nullptr && o.p->has_flash && !flash_whole(o) &&
           (o.recover || flash_past_floor(o));
}

} // namespace ecuio_operation

struct ecuio_session;

/* core_operation.cpp: the session's deleter for its run */
void ecuio_operation_free(ecuio_operation::session_run* o) noexcept;

/* At close, after the worker has joined: a run not ended ends canceled,
 * the writer is joined and nothing unsealed is kept */
void ecuio_operation_closed(ecuio_session* session) noexcept;

#endif /* ECUIO_OPERATION_SESSION_H */
