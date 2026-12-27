#include "core_checks.h"

#include "core_callbacks.h"
#include "error_detail.h"
#include "pull_queue.h"
#include "session.h"

#include "ecuio/internal.h"

#include <cstring>
#include <new>

namespace {

constexpr uint64_t kSleepUs = 1000000;

bool same_options(const ecuio_check_options_t& a,
                  const ecuio_check_options_t& b)
{
    return std::memcmp(&a, &b, sizeof a) == 0;
}

bool options_ok(const ecuio_check_options_t& o)
{
    bool reserved = false;
    for (uint64_t r : o.reserved) {
        reserved = reserved || r != 0;
    }
    return o.flags == 0 && !reserved &&
           (o.rate_drop_x100 == 0 || o.rate_drop_x100 > 100);
}

uint64_t slept_since(ecuio_session* session, ecuio_live_check& c, uint64_t t)
{
    if (c.started && t < c.newest_us + kSleepUs) {
        return 0;
    }
    const uint64_t now =
        ecuio_clock_slept_us() +
        session->checks.test_slept.load(std::memory_order_relaxed);
    const uint64_t rise = now > c.slept_seen ? now - c.slept_seen : 0;
    c.slept_seen = (std::max)(now, c.slept_seen);
    return c.started && rise >= kSleepUs ? rise : 0;
}

void asks_moved(ecuio_session* session, ecuio_live_check& c, uint64_t t)
{
    const uint32_t asks = session->focus.asks();
    if (asks != c.asks_seen) {
        c.asks_seen = asks;
        c.restart(t, session->focus.min_sweep_us());
    }
}

void feed(ecuio_live_check& c, ecuio_condition_eval* conditions,
          uint32_t& calls)
{
    if (conditions == nullptr || conditions->check_kinds == 0) {
        return;
    }
    for (uint32_t i = 0; i < c.change_count; ++i) {
        const ecuio_live_check::change& ch = c.changes[i];
        if ((conditions->check_kinds & (1u << ch.kind)) == 0) {
            continue;
        }
        if (calls == ecuio_condition_eval::kCheckCalls) {
            ++conditions->dropped;
            continue;
        }
        ++calls;
        conditions->judge_check(ch.at_us, ch.kind, ch.on != 0, ch.id, ch.flags);
    }
}

}

uint32_t ecuio_check_kinds(const ecuio_session* session)
{
    uint32_t kinds = 1u << ECUIO_CHECK_GAP | 1u << ECUIO_CHECK_RATE_DROP |
                     1u << ECUIO_CHECK_LATE_ID | 1u << ECUIO_CHECK_OVERFLOW;
    if (session->wire_frames) {
        kinds |= 1u << ECUIO_CHECK_ISOTP;
    }
    return kinds;
}

ecuio_check_choice ecuio_check_choose(ecuio_session* session, bool terms,
                                      const ecuio_check_options_t& set_checks,
                                      std::unique_ptr<ecuio_live_check>& next)
{
    ecuio_check_choice c;
    c.running = terms || session->checks.on;
    c.options = terms ? set_checks : session->checks.options;
    c.isotp = session->wire_frames;
    const ecuio_session_checks& now = session->checks;
    c.change = c.running != now.running ||
               (c.running && (!same_options(c.options, now.running_options) ||
                              c.isotp != now.running_isotp));
    c.generation = now.chosen.load() + 1;
    if (c.change && c.running) {
        next = ecuio_live_check::make(c.options, c.isotp,
                                      session->focus.min_sweep_us());
        next->asks_seen = session->focus.asks();
        next->generation = c.generation;
    }
    return c;
}

void ecuio_check_chosen(ecuio_session* session, const ecuio_check_choice& c)
{
    ecuio_session_checks& now = session->checks;
    now.running = c.running;
    now.running_options = c.running ? c.options : ecuio_check_options_t{};
    now.running_isotp = c.running && c.isotp;
    now.chosen.store(c.generation);
}

ecuio_check_summary_t ecuio_check_summary_now(const ecuio_session* session)
{
    return session->checks.summary.get(session->checks.chosen.load());
}

void ecuio_check_frame(ecuio_session* session, ecuio_live_check& check,
                       ecuio_condition_eval* conditions,
                       const ecuio_frame_t& frame)
{
    check.clear();
    uint32_t calls = 0;
    asks_moved(session, check, frame.timestamp_us);
    feed(check, conditions, calls);
    check.frame(frame, slept_since(session, check, frame.timestamp_us));
    feed(check, conditions, calls);
    session->checks.summary.put(check.found->summary(), true, check.generation);
}

void ecuio_check_link(ecuio_session* session, ecuio_live_check& check,
                      ecuio_condition_eval* conditions, uint64_t t)
{
    check.clear();
    uint32_t calls = 0;
    check.advance(t, slept_since(session, check, t));
    feed(check, conditions, calls);
    session->checks.summary.put(check.found->summary(), true, check.generation);
}

void ecuio_check_seed(ecuio_condition_eval& conditions,
                      const ecuio_live_check* check)
{
    static_assert(ecuio_live_check::kKinds == ecuio_condition_eval::kCheckKinds,
                  "a seed is indexed by the evaluator's kinds");
    static const uint32_t none[ecuio_live_check::kKinds] = {};
    conditions.set_checks(check != nullptr ? check->truth() : 0u,
                          check != nullptr ? check->ids() : none,
                          check != nullptr ? check->flags() : none);
}

void ecuio_check_deliver(ecuio_session* session, ecuio_live_check& check)
{
    if (check.finding_count == 0) {
        return;
    }
    const ecuio_check_finding_t* found = check.findings.data();
    snapshot_of<ecuio_checks_callback_t> calls;
    if (session->listeners.take_check_callbacks(calls)) {
        for (size_t i = 0; i < calls.size(); ++i) {
            calls[i].first(found, check.finding_count, calls[i].second);
        }
    }
    for (uint32_t i = 0; i < session->queue_count; ++i) {
        ecuio_queue_link& q = *session->queues[i];
        if (q.kind == ECUIO_QUEUE_CHECKS) {
            if (ecuio_queue_t* queue = ecuio_queue_pin(q)) {
                ecuio_queue_put_checks(queue, found, check.finding_count);
                ecuio_queue_unpin(q);
            }
        }
    }
}

extern "C" {

ecuio_status_t ecuio_session_set_checks(ecuio_session_t* session,
                                        const ecuio_check_options_t* options)
{
    ecuio_detail_clear();
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if (options != nullptr && !options_ok(*options)) {
        ecuio_detail_set("the check's options: flags and reserved are zero, "
                         "and a rate drop is more than 100");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_session_checks& checks = session->checks;
    const bool was_on = checks.on;
    const ecuio_check_options_t was = checks.options;
    checks.on = options != nullptr;
    checks.options = options != nullptr ? *options : ecuio_check_options_t{};
    std::unique_ptr<ecuio_live_check> next;
    ecuio_check_choice choice;
    try {
        choice = ecuio_check_choose(session, checks.set_terms,
                                    checks.set_options, next);
    } catch (const std::bad_alloc&) {
        checks.on = was_on;
        checks.options = was;
        ecuio_detail_set("out of memory");
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    if (choice.change) {
        std::unique_ptr<ecuio_live_check> retired;
        std::unique_ptr<ecuio_live_check> untaken;
        session->listeners.hand_over_check(next, retired, untaken);
        ecuio_check_chosen(session, choice);
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_register_checks_callback(ecuio_session_t* session,
                                              ecuio_checks_callback_t callback,
                                              void* user_data)
{
    if (session == nullptr || callback == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    return session->listeners.add(callback, user_data);
}

ecuio_status_t ecuio_unregister_checks_callback(
    ecuio_session_t* session, ecuio_checks_callback_t callback, void* user_data)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    session->listeners.remove(callback, user_data);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_check_summary(const ecuio_session_t* session,
                                               ecuio_check_summary_t* out)
{
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out = ecuio_check_summary_now(session);
    return ECUIO_OK;
}

#ifdef ECUIO_TEST_SEAMS
void ecuio_session_test_add_slept(ecuio_session_t* session, uint64_t us)
{
    session->checks.test_slept.fetch_add(us);
}
#endif
}
