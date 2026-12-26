// File/layer: core/src/core_pick.cpp | C++17, Qt-free, CI-validated headless build
// Testing: UNIT: PickOnlyTest, DefIndexTest, ConditionSessionTest (test_core)

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "session.h"
#include "request/request_engine.h"   /* ECUIO_IDENT_REQUESTS, the names and the VIN */
#include "request/request_setup.h"    /* the unpicked check's interval */
#include "signal/computed.h"        /* a computed pick's leaves, for a focus */
#include "condition_eval.h"
#include "core_checks.h"
#include "condition_file.h" /* the set's bytes and keys, for a recording */
#include "sha256.h"
#include "probes.h"
#include "status_guard.h"
#include "test_hook.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>
#include <memory>
#include <utility>

namespace {

ecuio_focus_scope focus_scope(const ecuio_session_t* session)
{
    ecuio_focus_scope scope;
    scope.set = session->active_signal_set;
    scope.module_rx = session->module_rx.data();
    scope.module_count = static_cast<uint32_t>(session->module_rx.size());
    return scope;
}

/* ecuio_session_test_after_conditions_handover's (internal.h) */
ecuio_seam::hook g_after_conditions_handover;

ecuio_status_t copy_picks(ecuio_session_t* session, const uint16_t* signal_ids,
                          uint32_t count, uint32_t defs,
                          std::vector<uint16_t>& ids,
                          std::vector<uint8_t>& picked,
                          std::vector<uint8_t>& marks)
{
    return ecuio_guard([&] {
        std::vector<uint8_t> seen(count > 0 ? 65536u : 0u, 0);
        for (uint32_t k = 0; k < count; ++k) {
            if (seen[signal_ids[k]] == 0) {
                seen[signal_ids[k]] = 1;
                ids.push_back(signal_ids[k]);
            }
        }
        picked.assign(defs, 0);
        marks.assign(count > 0 ? session->focus.rotation_table() : 0, 0);
        return ECUIO_OK;
    });
}

ecuio_status_t check_focus_args(uint32_t count, uint32_t min_sweep_ms,
                                uint32_t flags)
{
    constexpr uint32_t known = ECUIO_FOCUS_DEFAULT_PICK | ECUIO_FOCUS_NO_ROWS;
    if ((flags & ~known) != 0) {
        ecuio_detail_set("the focus takes no flag 0x%x",
                         static_cast<unsigned>(flags & ~known));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if ((flags & ECUIO_FOCUS_NO_ROWS) != 0 &&
        (flags != ECUIO_FOCUS_NO_ROWS || count > 0 || min_sweep_ms != 0)) {
        ecuio_detail_set("asking no rows takes no signals, no minimum time "
                         "between sweeps and no other flag");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (min_sweep_ms > ECUIO_FOCUS_MIN_SWEEP_MAX_MS) {
        ecuio_detail_set("a minimum time between sweeps is at most %u ms",
                         static_cast<unsigned>(ECUIO_FOCUS_MIN_SWEEP_MAX_MS));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (min_sweep_ms != 0 && count == 0) {
        ecuio_detail_set("a minimum time between sweeps goes with a focus: "
                         "no signals were picked");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if ((flags & ECUIO_FOCUS_DEFAULT_PICK) != 0 && count == 0) {
        ecuio_detail_set("a default pick goes with signals picked: with none, "
                         "set no focus and the whole set is asked");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return ECUIO_OK;
}

} // namespace

void ecuio_focus_no_rows(ecuio_session_t* session)
{
    session->focus.no_rows(focus_scope(session));
    ecuio_record_focus(session);
}

extern "C" {

ecuio_status_t ecuio_session_set_focus(ecuio_session_t* session,
                                       const uint16_t* signal_ids,
                                       uint32_t count)
{
    return ecuio_session_set_focus_with(session, signal_ids, count, 0, 0);
}

ecuio_status_t ecuio_session_set_focus_with(ecuio_session_t* session,
                                            const uint16_t* signal_ids,
                                            uint32_t count,
                                            uint32_t min_sweep_ms,
                                            uint32_t flags)
{
    ecuio_detail_clear();
    if (session == nullptr || (signal_ids == nullptr && count > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const ecuio_status_t args = check_focus_args(count, min_sweep_ms, flags);
    if (args != ECUIO_OK) {
        return args;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    const ecuio_signal_set_t* set = session->active_signal_set;
    const uint32_t defs =
        (set != nullptr && set->defs != nullptr) ? set->count : 0;
    std::vector<uint16_t> ids;
    std::vector<uint8_t> picked;
    std::vector<uint8_t> marks;
    const ecuio_status_t copied =
        copy_picks(session, signal_ids, count, defs, ids, picked, marks);
    if (copied != ECUIO_OK) {
        return copied;
    }
    for (uint32_t k = 0; k < count; ++k) {
        bool found = false;
        for (uint32_t i = 0; i < defs; ++i) {
            if (set->defs[i].id == signal_ids[k]) {
                picked[i] = 1;
                found = true;
            }
        }
        if (!found) {
            ecuio_detail_set("no signal with id %u in profile %s",
                             static_cast<unsigned>(signal_ids[k]),
                             session->info.profile);
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
    }
    if (defs > 0) {
        ecuio_computed_mark_leaves(set, picked.data());
    }
    const ecuio_status_t stored = session->focus.pick(
        focus_scope(session), ids, picked, marks, min_sweep_ms, flags);
    if (stored != ECUIO_OK) {
        return stored;
    }
    ecuio_record_focus(session);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_set_conditions(ecuio_session_t* session,
                                            const ecuio_condition_set_t* set,
                                            const ecuio_signal_file_t* file)
{
    ecuio_detail_clear();
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    const ecuio_signal_set_t* signals = session->active_signal_set;
    if (file != nullptr && ecuio_signal_file_set(file) != signals) {
        ecuio_detail_set("the signal file isn't the one the session decodes "
                         "with");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    std::unique_ptr<ecuio_condition_eval> next;
    std::shared_ptr<const ecuio_condition_record> record;
    std::vector<ecuio_condition_state_t> states;
    std::vector<ecuio_session::condition_read> reads;
    /* The signals the conditions read, for the focus: the evaluator holds
     * only those of the conditions it judges */
    std::vector<uint8_t> watched;
    bool check_terms = false;
    ecuio_check_options_t set_checks{};
    ecuio_check_choice check;
    std::unique_ptr<ecuio_live_check> next_check;
    try {
        if (set != nullptr) {
            next = ecuio_condition_eval::make(set, signals, file, 0,
                                              session->judges_link,
                                              ecuio_check_kinds(session));
            /* A recorder takes this under the locks by pointer, so the
             * hash and the copies are made here */
            auto made = std::make_shared<ecuio_condition_record>();
            made->bytes = set->bytes;
            made->sha256 =
                ecuio_sha256::hex_of(set->bytes.data(), set->bytes.size());
            for (const ecuio_condition_set::condition& c : set->conditions) {
                const bool records =
                    (c.info.uses & ECUIO_CONDITION_USE_RECORD) != 0 &&
                    (c.info.flags & ECUIO_CONDITION_INFO_DISABLED) == 0;
                made->conditions.push_back(
                    {c.key, c.name,
                     (c.info.uses & ECUIO_CONDITION_USE_MARK) != 0, records,
                     c.info.before_us, c.info.after_us});
            }
            record = std::move(made);
            states.reserve(next->conditions.size());
            reads.resize(next->conditions.size());
            for (uint32_t i = 0; i < next->conditions.size(); ++i) {
                states.push_back(next->state_of(i));
                const ecuio_condition_eval::condition& c = next->conditions[i];
                reads[i].any = c.any;
                reads[i].checks = next->has_check(i) ? 1 : 0;
                for (uint32_t k = 0; c.available != 0 && k < c.term_count &&
                                     k < ECUIO_CONDITION_MAX_TERMS;
                     ++k) {
                    const auto& t = next->terms[c.first_term + k];
                    if (t.link != 0 || t.check != 0) {
                        reads[i].sampled =
                            static_cast<uint8_t>(reads[i].sampled | 1u << k);
                    } else {
                        reads[i].ids[k] = next->signals[t.signal].id;
                    }
                    reads[i].count = static_cast<uint8_t>(k + 1);
                }
            }
            if (!next->signals.empty() && signals != nullptr &&
                signals->defs != nullptr) {
                watched.assign(signals->count, 0);
                for (const ecuio_condition_eval::signal& w : next->signals) {
                    for (uint32_t i = 0; i < signals->count; ++i) {
                        if (signals->defs[i].id == w.id) {
                            watched[i] = 1;
                        }
                    }
                }
                ecuio_computed_mark_leaves(signals, watched.data());
            }
        }
        /* The rotation with these signals in it (ADR-0065):
         * judged before anything is handed over, the focus's picks
         * counted while a focus is on. The session's one caller makes
         * no focus call meanwhile. */
        std::vector<uint8_t> marks(session->focus.rotation_table(), 0);
        if (!marks.empty()) {
            const ecuio_status_t fits = session->focus.fits(watched, marks);
            if (fits != ECUIO_OK) {
                return fits;
            }
        }
        check_terms = next != nullptr && !next->check_terms.empty();
        if (set != nullptr) {
            (void)ecuio_condition_set_checks(set, &set_checks);
        }
        check =
            ecuio_check_choose(session, check_terms, set_checks, next_check);
    } catch (const std::bad_alloc&) {
        ecuio_detail_set("out of memory");
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    /* What the worker left behind and what it never took are freed here,
     * outside the lock; the set it holds stays its own */
    std::unique_ptr<ecuio_condition_eval> retired;
    std::unique_ptr<ecuio_condition_eval> untaken;
    std::unique_ptr<ecuio_live_check> check_retired;
    std::unique_ptr<ecuio_live_check> check_untaken;
    {
        /* The recorder's attach takes the link's mutex too, so the check
         * and the handover are one step to it (session.h's lock order) */
        std::lock_guard<std::mutex> attach(session->record_link->m);
        if (session->record_link->active.load() != nullptr) {
            ecuio_detail_set("a recording is under way, and it holds one set "
                             "of conditions for its whole length");
            return ECUIO_ERR_IN_USE;
        }
        if (check.change) {
            session->listeners.hand_over_check(next_check, check_retired,
                                               check_untaken);
        }
        session->listeners.hand_over(next, record, states, reads,
                                     session->condition_states, retired,
                                     untaken);
    }
    session->checks.set_terms = check_terms;
    session->checks.set_options = set_checks;
    if (check.change) {
        ecuio_check_chosen(session, check);
    }
    session->focus.watch(focus_scope(session), watched);
    g_after_conditions_handover.call();
    return ECUIO_OK;
}

#ifdef ECUIO_TEST_SEAMS
void ecuio_session_test_after_conditions_handover(void (*hook)(void* user),
                                                  void* user)
{
    g_after_conditions_handover.set(hook, user);
}
#endif

namespace {

/* One byte per def of the session's set: 1 for a def the session reports
 * it doesn't get (unsupported, absent, its request dropped), or computed
 * from one. On the caller's thread, from the lists as they stand. */
void defs_not_received(const ecuio_session_t* session,
                       std::vector<uint8_t>& gone)
{
    const ecuio_signal_set_t* set = session->active_signal_set;
    gone.clear();
    if (set == nullptr || set->defs == nullptr || set->count == 0) {
        return;
    }
    gone.assign(set->count, 0);
    std::vector<std::pair<uint16_t, uint32_t>> by_id;
    by_id.reserve(set->count);
    for (uint32_t i = 0; i < set->count; ++i) {
        by_id.emplace_back(set->defs[i].id, i);
    }
    std::sort(by_id.begin(), by_id.end());
    const auto mark = [&](const uint16_t* ids, uint32_t n) {
        for (uint32_t k = 0; k < n; ++k) {
            const auto it = std::lower_bound(by_id.begin(), by_id.end(),
                                             std::make_pair(ids[k], 0u));
            if (it != by_id.end() && it->first == ids[k]) {
                gone[it->second] = 1;
            }
        }
    };
    using list_fn = ecuio_status_t (*)(const ecuio_session_t*, uint16_t*,
                                       uint32_t, uint32_t*);
    for (const list_fn list : {&ecuio_session_get_unsupported_signals,
                               &ecuio_session_get_absent_signals}) {
        uint32_t n = 0;
        if (list(session, nullptr, 0, &n) != ECUIO_OK || n == 0) {
            continue;
        }
        std::vector<uint16_t> ids(n);
        uint32_t got = 0;
        if (list(session, ids.data(), n, &got) == ECUIO_OK) {
            mark(ids.data(), std::min(got, n));
        }
    }
    /* A def with a request whose row is gone from the table */
    std::vector<uint8_t> dropped(set->count, 0);
    session->focus.dropped(set, dropped);
    /* A computed def judged over every leaf not received at once, so
     * inputs gone for different reasons count together */
    std::vector<uint8_t> leaves(set->count, 0);
    for (uint32_t i = 0; i < set->count; ++i) {
        leaves[i] = gone[i] != 0 || dropped[i] != 0 ? 1 : 0;
    }
    const auto not_got = [&](uint32_t i) { return leaves[i] != 0; };
    for (uint32_t i = 0; i < set->count; ++i) {
        if (leaves[i] != 0 ||
            ecuio_computed_input_gone(*set, set->defs[i], not_got)) {
            gone[i] = 1;
        }
    }
}

/* ECUIO_CONDITION_WHY_NOT_RECEIVED for each condition whose terms read a
 * def not received and unsampled since the attach: any term (an all can't
 * turn ON), or every term of an ANY */
void mark_not_received(const ecuio_session_t* session,
                       const std::vector<ecuio_session::condition_read>& reads,
                       ecuio_condition_state_t* out, uint32_t n)
{
    std::vector<uint8_t> gone;
    defs_not_received(session, gone);
    const ecuio_signal_set_t* set = session->active_signal_set;
    if (gone.empty()) {
        return;
    }
    const auto received = [&](uint16_t id) {
        for (uint32_t i = 0; i < set->count; ++i) {
            if (set->defs[i].id == id) {
                return gone[i] == 0;
            }
        }
        return true;
    };
    for (uint32_t i = 0; i < n && i < reads.size(); ++i) {
        const ecuio_session::condition_read& r = reads[i];
        if (!ecuio_condition_unsampled(out[i], r)) {
            continue;
        }
        uint32_t missing = 0;
        for (uint32_t k = 0; k < r.count; ++k) {
            const bool sampled = ((r.sampled >> k) & 1u) != 0;
            missing += sampled || received(r.ids[k]) ? 0u : 1u;
        }
        if (r.any != 0 ? missing == r.count : missing > 0) {
            out[i].flags = ECUIO_CONDITION_UNAVAILABLE;
            out[i].why = ECUIO_CONDITION_WHY_NOT_RECEIVED;
        }
    }
}

} // namespace

ecuio_status_t ecuio_session_get_condition_states(
    const ecuio_session_t* session, ecuio_condition_state_t* out,
    uint32_t capacity, uint32_t* out_count)
{
    if (session == nullptr || out_count == nullptr ||
        (out == nullptr && capacity > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    std::vector<ecuio_session::condition_read> reads;
    uint32_t count = 0;
    /* Before start the session has received nothing to judge by */
    bool unjudged = false;
    const bool ran = session->ran.load();
    const bool ids_full =
        (ecuio_check_summary_now(session).flags & ECUIO_CHECK_IDS_FULL) != 0;
    count = session->condition_states.copy(out, capacity, ran, ids_full, reads,
                                           unjudged);
    *out_count = count;
    if (unjudged) {
        try {
            mark_not_received(session, reads, out, std::min(count, capacity));
        } catch (const std::bad_alloc&) {
            return ECUIO_OK; /* the states as copied: none marked yet */
        }
    }
    return ECUIO_OK;
}

} // extern "C"
