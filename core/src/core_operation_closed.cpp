// File/layer: core/src/core_operation_closed.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SessionRecoveryTest, SessionOperationTest (test_core)
//
// The close's end of a run: what a session that closes under one tells,
// by whether the flash passed its floor, was written whole, or never began.

#include "ecuio/operation.h"
#include "ecuio/internal.h"
#include "error_detail.h"
#include "operation/operation_session.h"
#include "recording/recorder.h"
#include "recovery_open.h"
#include "session.h"
#include "test_hook.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

namespace {

using ecuio_operation::session_run;
using ecuio_operation::sink_state;

ecuio_seam::hook g_cancel_taken;

ecuio_status_t cancel_run(ecuio_session_t* session, bool flash_only);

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
    const char* checked = ecuio_operation::flash_checked_words(o.f);
    if (o.journal.failed()) {
        std::snprintf(out, cap,
                      "the %s was written%s, but %.60s: the journal still "
                      "says writing",
                      what, checked, o.journal.words());
        return;
    }
    std::snprintf(out, cap,
                  "the %s was written%s; the session closed before its leave "
                  "and closing steps ended",
                  what, checked);
}

} // namespace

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
    if (live && ecuio_operation::flash_journal_goes_back(*o)) {
        o->journal.post_before();
    }
    o->journal.settle();
    o->journal.close(live && flash && !past_floor && !o->recover);
    o->src = ecuio_operation::restore_source{};
    if (!live) {
        return;
    }
    if (past_floor) {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        ecuio_recovery_ran(s, o->channel, o->journal_key, o->began);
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

ecuio_status_t ecuio_session_operation_cancel(ecuio_session_t* session)
{
    return ecuio_session_operation_cancel_clean(session);
}

ecuio_status_t ecuio_session_operation_cancel_clean(ecuio_session_t* session)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    ecuio_detail_clear();
    return cancel_run(session, false);
}

#ifdef ECUIO_TEST_SEAMS
void ecuio_test_operation_cancel_taken(void (*hook)(void* user), void* user)
{
    g_cancel_taken.set(hook, user);
}
#endif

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
    out->checks &= ~ECUIO_OPERATION_CHECK_PAST_FLOOR;
    if (o != nullptr && ecuio_operation::refuses_cancel(*o)) {
        out->checks |= ECUIO_OPERATION_CHECK_PAST_FLOOR;
    }
    out->struct_size = sizeof *out;
    return ECUIO_OK;
}

}

namespace {

// trap: the gate's exchange is the cancel's last step: a store after it could land on the next run, past its erase
ecuio_status_t cancel_run(ecuio_session_t* session, bool flash_only)
{
    session_run* o = nullptr;
    for (;;) {
        // trap: the start's mark is asked before the stage is read: a start that armed between the two shows in the stage
        // trap: a query (flash_only) asks the mark for a flash alone, and arm() drops that for a read; a full ask also replaces a query's, and its second exchange leaves the mark's latest state in `mark` for the wait below
        uint8_t mark = ecuio_operation::kStartUnderWay;
        session->operation_start.compare_exchange_strong(
            mark, flash_only ? ecuio_operation::kStartFlashAsked
                             : ecuio_operation::kStartAsked);
        if (!flash_only) {
            mark = ecuio_operation::kStartFlashAsked;
            session->operation_start.compare_exchange_strong(
                mark, ecuio_operation::kStartAsked);
        }
        o = session->operation_live.load(std::memory_order_acquire);
        const uint8_t stage = o == nullptr
                                  ? ecuio_operation::kStageIdle
                                  : o->stage.load(std::memory_order_acquire);
        if (stage == ecuio_operation::kStageArmed ||
            stage == ecuio_operation::kStageRunning) {
            break;
        }
        if (mark != ecuio_operation::kStartArming) {
            return ECUIO_OK;
        }
        std::this_thread::yield();
    }
    if (flash_only && !o->flash_plan.load(std::memory_order_acquire)) {
        return ECUIO_OK;
    }
    uint8_t gate = o->gate.load(std::memory_order_acquire);
    do {
        if (gate == ecuio_operation::kGatePassed) {
            ecuio_detail_set("the flash's first erase has gone: a cancel now "
                             "would leave the module part-written");
            return ECUIO_ERR_IN_USE;
        }
    } while (!o->gate.compare_exchange_weak(gate,
                                            ecuio_operation::kGateStopped));
    g_cancel_taken.call();
    return ECUIO_OK;
}

}

ecuio_status_t ecuio_operation_end_asked(ecuio_session* session, bool taken)
{
    return cancel_run(session, !taken);
}
