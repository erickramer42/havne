// File/layer: core/src/operation/operation_session.h | internal, C++17, Qt-free, every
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
#include "memory_gate.h"
#include "operation_checks.h"
#include "operation_flash.h"
#include "operation_identity.h"
#include "operation_journal.h"
#include "operation_plan.h"
#include "operation_restore.h"
#include "operation_run.h"
#include "operation_sink.h"
#include "request/request_talk.h"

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
// trap: the cancel the worker heeds is a bit of the gate's byte, set by the cancel's one compare-exchange and never beside kGatePassed: a cancel can't land on a later run past its erase
constexpr uint8_t kGateAsked = 4;
constexpr uint8_t kGateStopped = kGateCanceled | kGateAsked;
constexpr uint8_t kGateUnasked = 0xFF ^ kGateAsked;

// trap: kStartAsked is a cancel the run being armed takes; kStartArming is that run's stage about to be told, and a cancel waits for it
// trap: kStartFlashAsked is a session end's query: only a run whose plan has a flash takes it, and a full ask replaces it
enum start_state : uint8_t {
    kStartNone,
    kStartUnderWay,
    kStartAsked,
    kStartArming,
    kStartFlashAsked
};

struct start_mark {
    std::atomic<uint8_t>& mark;
    explicit start_mark(std::atomic<uint8_t>& of) : mark(of)
    {
        mark.store(kStartUnderWay);
    }
    start_mark(const start_mark&) = delete;
    start_mark& operator=(const start_mark&) = delete;
    ~start_mark()
    {
        mark.store(kStartNone);
    }
};

// trap: the arming's one exchange on the mark: a full ask stops any plan, a query's only a plan with a flash
inline bool start_asked(std::atomic<uint8_t>& start, bool has_flash)
{
    const uint8_t mark = start.exchange(kStartArming);
    return mark == kStartAsked || (mark == kStartFlashAsked && has_flash);
}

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
    beside,
    keyoff,
    keyoff_clear,
    before,
    after,
    caused,
    reread
};

constexpr uint32_t kCodesKept = 16;
constexpr uint32_t kCausedMost = 64;

enum class keyoff_step : uint8_t { none, asking, off, done };

enum class codes_stage : uint8_t { off, before, live, after, done };

enum class codes_next : uint8_t { before, live, after, clear, read, done };

enum class codes_clear : uint8_t { none, whole, refused, unknown };

struct module_codes {
    codes_next at = codes_next::before;
    codes_clear clear = codes_clear::none;
    bool before_read = false;
    bool before_silent = false;
    bool before_more = false;
    bool after_read = false;
    bool again = false;
    bool plan_cleared = false;
    uint8_t before_n = 0;
    uint8_t count = 0;
    uint32_t before[kCodesKept] = {};
    int64_t due_us = 0;
};

struct module_closing {
    bool returned = false;
    bool returned_asked = false;
    bool returned_heard = false;
    int64_t visit_until_us = 0;
    int64_t due_us = 0;
};

struct session_run {
    /* The start's, read by the worker once armed */
    const plan* p = nullptr; /* the session's part's, which outlives it */
    std::unique_ptr<dump_sink> sink;
    std::vector<sector> recover_sectors;
    std::string recovery_image;
    std::string journal_key;
    journal_began began;
    ident_expect current_expect;
    journal_record recover_before; /* put back when the start fails */
    restore_source src;
    journal_writer journal; /* a flash's */
    uint32_t channel = 0;   /* the plan's module among the session's */
    uint32_t operation = 0; /* its index, for the view */
    uint32_t journal_base = 0; /* the journal's sectors before the run's */
    uint32_t journal_sectors = 0;
    uint32_t attempts = 0;
    uint32_t start_checks = 0; /* the start's warnings (CHECK_*) */
    uint32_t recovery_flags = 0; /* the journal's, for the report */
    uint32_t candidate = UINT32_MAX;
    uint32_t candidate_channel = 0;
    uint32_t before_operation = UINT32_MAX;
    bool reflash_other = false;
    bool bind_answered = false;
    bool same_car = false;
    bool recover_matched = false;
    bool unplaced = false;
    bool marked = false;    /* an attempt's mark was saved: its word is owed */
    bool write = false;     /* the write class's envelope */
    bool held_awake = false; /* core's keep-awake claim, released at the end */
    bool recover = false;
    bool restore = false;
    bool raw_file = false;

    std::atomic<uint8_t> stage{kStageIdle};
    std::atomic<uint8_t> gate{kGateOpen};
    // trap: p->has_flash for another thread: p itself is the start's until the stage is told
    std::atomic<bool> flash_plan{false};

    /* The worker's */
    int64_t volts_at_us = 0;
    int64_t began_us = 0;
    int64_t entering_us = 0;
    int64_t closing_left_us = 0;
    int64_t closing_due_us = 0;
    int64_t closing_restarted_us = 0;
    int64_t functional_sent_us = 0;
    bool clear_by_codes = false;
    int64_t codes_from_us = 0;
    int64_t quiet_first_us = 0;
    int64_t quiet_next_us = 0;
    int64_t keep_at_us = 0;
    int64_t pause_until_us = 0;
    int64_t word_wait_us = 0;
    int64_t pending_us = 0;
    int64_t slowest_us = 0;
    int64_t entry_first_us = 0;
    int64_t busy_since_us = 0;
    run_request last_q;
    module_closing mods[ECUIO_MAX_CHANNELS];
    module_codes cmods[ECUIO_MAX_CHANNELS];
    flash_run f;
    run r;
    uint32_t volts_asked = 0; /* the battery's want this run waits on */
    uint32_t volts_step = 0;
    uint32_t talk_at = 0;
    uint32_t ends_at = 0;
    uint32_t unlocks = 0;
    uint32_t status_logged = 0;
    uint32_t codes_over = 0;
    uint32_t codes_checks = 0;
    uint32_t flash_len = 0;
    volts v;
    checks k;
    uint32_t got_codes[kCodesKept] = {};
    ecuio_operation_code_t codes_list[kCausedMost] = {};
    bool checking = false;
    bool word_again = false;
    bool word_late = false;
    bool out = false;        /* that channel's talk is the run's */
    bool fed = false;        /* its answer reached the machine with its frame */
    bool orphan = false;     /* the machine gave it up: its settle is dropped */
    bool word_given = false; /* the owed word went to the conversation */
    bool closed_sink = false; /* the sink was sealed or abandoned */
    uint8_t sid = 0;          /* the service of the talk that is out */
    uint8_t closing_at = 0;
    bool quiet_out = false;  /* the machine's functional request is due */
    bool unlock_paused = false;
    bool step_paused = false;
    bool busy = false;
    bool resend = false;
    bool timing_logged = false;
    bool delay_waited = false;
    bool closing_out = false;
    bool closing_aside = false;
    bool closing_stopped = false;
    bool closing_held = false; /* a flash's end leaves the module held */
    bool closing_silent = false;
    bool closing_returned = false;
    bool closing_freeing = false;
    bool closing_freed = false;
    bool burst_sent = false; /* the 10 82 written, not only queued */
    closing_ask ask = closing_ask::none;
    keyoff_step keyoff = keyoff_step::none;
    uint8_t keyoff_each = 0;
    uint8_t keyoff_silent = 0;
    bool keyoff_heard = false;
    bool keyoff_routine_out = false;
    uint32_t keyoff_rx = 0;
    bool closing_woken = false;
    bool closing_restarting = false;
    bool closing_need_quiet = false;
    bool closing_quiet_seen = false;
    bool closing_heard = false;
    bool closing_unseen = false;
    bool closing_routine_ran = false;
    bool kept_out = false;
    bool got_read = false;
    uint8_t got_found = 0;
    bool clear_caused = false;
    bool codes_own_silent = false;
    bool codes_again = false;
    codes_stage codes = codes_stage::off;
    uint8_t codes_n = 0;
    bool codes_unkept = false;
    bool codes_withheld = false;
    uint8_t codes_first = 0;
    own_step own = own_step::none;
    bool own_out = false; /* the talk out is the session's */
    bool own_aside = false;
    bool journal_closed = false;
    bool closing_told = true;
    bool identity_judged = false;
    helper_gate hg;
    identity verdict = identity::unchecked;
    bool unlisted = false;
    ecuio_talk_result own_end;
    ecuio_talk_result closing_end;
    uint8_t got_status[kCodesKept] = {};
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

inline bool cancel_asked(const session_run& o)
{
    return (o.gate.load(std::memory_order_relaxed) & kGateAsked) != 0;
}

inline bool refuses_cancel(const session_run& o)
{
    const uint8_t stage = o.stage.load(std::memory_order_acquire);
    return (stage == kStageArmed || stage == kStageRunning) &&
           o.gate.load(std::memory_order_acquire) == kGatePassed;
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

// trap: a session end's stop (host_end_hold.cpp): asked, it stops only a run whose plan has a flash; taken, every run; ECUIO_ERR_IN_USE past the first erase either way
ecuio_status_t ecuio_operation_end_asked(ecuio_session* session, bool taken);

#endif /* ECUIO_OPERATION_SESSION_H */
