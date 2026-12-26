#ifndef ECUIO_SESSION_LISTENERS_H
#define ECUIO_SESSION_LISTENERS_H

#include "ecuio/conditions.h"
#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "condition_eval.h"
#include "live_check.h"
#include "thread_annotations.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

struct ecuio_condition_record;

struct ecuio_condition_read {
    uint16_t ids[ECUIO_CONDITION_MAX_TERMS] = {};
    uint8_t count = 0;
    uint8_t any = 0;
    uint8_t sampled = 0;
    uint8_t checks = 0;
};
static_assert(ECUIO_CONDITION_MAX_TERMS <= 8,
              "ecuio_condition_read's sampled holds a bit per term");

inline bool ecuio_condition_unsampled(const ecuio_condition_state_t& s,
                                      const ecuio_condition_read& r)
{
    return (s.flags & ECUIO_CONDITION_UNAVAILABLE) == 0 && r.count != 0 &&
           r.sampled != (1u << r.count) - 1u;
}

class ecuio_condition_states
{
public:
    void publish(uint32_t generation,
                 std::vector<ecuio_condition_state_t>& states,
                 std::vector<ecuio_condition_read>& reads) ECUIO_EXCLUDES(m_);
    void put_changed(const ecuio_condition_eval& conditions, uint32_t changed)
        ECUIO_EXCLUDES(m_);
    void put_sampled(const ecuio_condition_eval& conditions) ECUIO_EXCLUDES(m_);
    uint32_t copy(ecuio_condition_state_t* out, uint32_t capacity, bool ran,
                  bool ids_full,
                  std::vector<ecuio_condition_read>& unjudged_reads,
                  bool& unjudged) const ECUIO_EXCLUDES(m_);

private:
    mutable ecuio_sync::mutex m_;
    std::vector<ecuio_condition_state_t> states_ ECUIO_GUARDED_BY(m_);
    std::vector<ecuio_condition_read> reads_ ECUIO_GUARDED_BY(m_);
    uint32_t generation_ ECUIO_GUARDED_BY(m_) = 0;
};

class ecuio_session_listeners
{
public:
    template <typename Callback>
    using list = std::vector<std::pair<Callback, void*>>;

    ecuio_status_t add(ecuio_frame_callback_t cb, void* user)
        ECUIO_EXCLUDES(m_);
    ecuio_status_t add(ecuio_values_callback_t cb, void* user)
        ECUIO_EXCLUDES(m_);
    ecuio_status_t add(ecuio_conditions_callback_t cb, void* user)
        ECUIO_EXCLUDES(m_);
    ecuio_status_t add(ecuio_checks_callback_t cb, void* user)
        ECUIO_EXCLUDES(m_);
    void remove(ecuio_frame_callback_t cb, void* user) ECUIO_EXCLUDES(m_);
    void remove(ecuio_values_callback_t cb, void* user) ECUIO_EXCLUDES(m_);
    void remove(ecuio_conditions_callback_t cb, void* user) ECUIO_EXCLUDES(m_);
    void remove(ecuio_checks_callback_t cb, void* user) ECUIO_EXCLUDES(m_);
    void clear_frames_and_values() ECUIO_EXCLUDES(m_);

    template <typename Frames, typename Values>
    ecuio_condition_eval* take_for_frame(Frames& frames, bool& frames_taken,
                                         Values& values, bool& values_taken,
                                         bool& took, ecuio_live_check*& check,
                                         bool& check_took) ECUIO_EXCLUDES(m_)
    {
        ecuio_sync::lock l(m_);
        frames_taken = frames.take(frames_);
        values_taken = values.take(values_);
        took = take_conditions();
        check_took = take_check();
        check = check_.get();
        return conditions_.get();
    }

    template <typename Changes>
    bool take_condition_callbacks(Changes& changes) ECUIO_EXCLUDES(m_)
    {
        ecuio_sync::lock l(m_);
        return changes.take(condition_callbacks_);
    }

    template <typename Findings>
    bool take_check_callbacks(Findings& findings) ECUIO_EXCLUDES(m_)
    {
        ecuio_sync::lock l(m_);
        return findings.take(check_callbacks_);
    }

    ecuio_condition_eval* take_for_link(ecuio_live_check*& check, bool& took,
                                        bool& check_took) ECUIO_EXCLUDES(m_);

    void hand_over(std::unique_ptr<ecuio_condition_eval>& next,
                   std::shared_ptr<const ecuio_condition_record>& record,
                   std::vector<ecuio_condition_state_t>& states,
                   std::vector<ecuio_condition_read>& reads,
                   ecuio_condition_states& published,
                   std::unique_ptr<ecuio_condition_eval>& retired,
                   std::unique_ptr<ecuio_condition_eval>& untaken)
        ECUIO_EXCLUDES(m_);

    void hand_over_check(std::unique_ptr<ecuio_live_check>& next,
                         std::unique_ptr<ecuio_live_check>& retired,
                         std::unique_ptr<ecuio_live_check>& untaken)
        ECUIO_EXCLUDES(m_);

    std::shared_ptr<const ecuio_condition_record>
    record(uint32_t& generation) const ECUIO_EXCLUDES(m_);

    bool waiting() const { return waiting_.load(std::memory_order_relaxed); }

private:
    bool take_conditions() ECUIO_REQUIRES(m_);
    bool take_check() ECUIO_REQUIRES(m_);

    mutable ecuio_sync::mutex m_;
    list<ecuio_frame_callback_t> frames_ ECUIO_GUARDED_BY(m_);
    list<ecuio_values_callback_t> values_ ECUIO_GUARDED_BY(m_);
    list<ecuio_conditions_callback_t> condition_callbacks_ ECUIO_GUARDED_BY(m_);
    list<ecuio_checks_callback_t> check_callbacks_ ECUIO_GUARDED_BY(m_);
    std::unique_ptr<ecuio_condition_eval> conditions_ ECUIO_GUARDED_BY(m_);
    std::unique_ptr<ecuio_condition_eval> pending_ ECUIO_GUARDED_BY(m_);
    std::unique_ptr<ecuio_condition_eval> retired_ ECUIO_GUARDED_BY(m_);
    bool swap_ ECUIO_GUARDED_BY(m_) = false;
    std::unique_ptr<ecuio_live_check> check_ ECUIO_GUARDED_BY(m_);
    std::unique_ptr<ecuio_live_check> check_pending_ ECUIO_GUARDED_BY(m_);
    std::unique_ptr<ecuio_live_check> check_retired_ ECUIO_GUARDED_BY(m_);
    bool check_swap_ ECUIO_GUARDED_BY(m_) = false;
    uint32_t generation_ ECUIO_GUARDED_BY(m_) = 0;
    std::shared_ptr<const ecuio_condition_record> record_ ECUIO_GUARDED_BY(m_);
    std::atomic<bool> waiting_{false};
};

#endif
