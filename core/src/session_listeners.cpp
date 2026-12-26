#include "session_listeners.h"
#include "core_callbacks.h"
#include <new>

void ecuio_condition_states::publish(
    uint32_t generation, std::vector<ecuio_condition_state_t>& states,
    std::vector<ecuio_condition_read>& reads)
{
    ecuio_sync::lock l(m_);
    states_.swap(states);
    reads_.swap(reads);
    generation_ = generation;
}

void ecuio_condition_states::put_changed(const ecuio_condition_eval& conditions,
                                         uint32_t changed)
{
    const ecuio_condition_event_t* events = conditions.events.data();
    ecuio_sync::lock l(m_);
    if (generation_ != conditions.generation) {
        return;
    }
    for (uint32_t i = 0; i < changed; ++i) {
        states_[events[i].condition] = conditions.state_of(events[i].condition);
    }
}

void ecuio_condition_states::put_sampled(const ecuio_condition_eval& conditions)
{
    ecuio_sync::lock l(m_);
    if (generation_ != conditions.generation) {
        return;
    }
    for (uint32_t i = 0; i < reads_.size() && i < conditions.conditions.size();
         ++i) {
        reads_[i].sampled = conditions.sampled_terms(i);
    }
}

uint32_t ecuio_condition_states::copy(
    ecuio_condition_state_t* out, uint32_t capacity, bool ran, bool ids_full,
    std::vector<ecuio_condition_read>& unjudged_reads, bool& unjudged) const
{
    ecuio_sync::lock l(m_);
    const uint32_t count = static_cast<uint32_t>(states_.size());
    unjudged = false;
    for (uint32_t i = 0; i < count && i < capacity; ++i) {
        out[i] = states_[i];
        if (ids_full && i < reads_.size() && reads_[i].checks != 0 &&
            (out[i].flags & ECUIO_CONDITION_UNAVAILABLE) == 0) {
            out[i].flags |= ECUIO_CONDITION_IDS_FULL;
        }
        unjudged = unjudged || (ran && i < reads_.size() &&
                                ecuio_condition_unsampled(out[i], reads_[i]));
    }
    try {
        if (unjudged) {
            unjudged_reads = reads_;
        }
    } catch (const std::bad_alloc&) {
        unjudged = false;
    }
    return count;
}

ecuio_status_t ecuio_session_listeners::add(ecuio_frame_callback_t cb,
                                            void* user)
{
    ecuio_sync::lock l(m_);
    return add_callback(frames_, cb, user);
}

ecuio_status_t ecuio_session_listeners::add(ecuio_values_callback_t cb,
                                            void* user)
{
    ecuio_sync::lock l(m_);
    return add_callback(values_, cb, user);
}

ecuio_status_t ecuio_session_listeners::add(ecuio_conditions_callback_t cb,
                                            void* user)
{
    ecuio_sync::lock l(m_);
    return add_callback(condition_callbacks_, cb, user);
}

ecuio_status_t ecuio_session_listeners::add(ecuio_checks_callback_t cb,
                                            void* user)
{
    ecuio_sync::lock l(m_);
    return add_callback(check_callbacks_, cb, user);
}

void ecuio_session_listeners::remove(ecuio_frame_callback_t cb, void* user)
{
    ecuio_sync::lock l(m_);
    remove_callback(frames_, cb, user);
}

void ecuio_session_listeners::remove(ecuio_values_callback_t cb, void* user)
{
    ecuio_sync::lock l(m_);
    remove_callback(values_, cb, user);
}

void ecuio_session_listeners::remove(ecuio_conditions_callback_t cb, void* user)
{
    ecuio_sync::lock l(m_);
    remove_callback(condition_callbacks_, cb, user);
}

void ecuio_session_listeners::remove(ecuio_checks_callback_t cb, void* user)
{
    ecuio_sync::lock l(m_);
    remove_callback(check_callbacks_, cb, user);
}

void ecuio_session_listeners::clear_frames_and_values()
{
    ecuio_sync::lock l(m_);
    frames_.clear();
    values_.clear();
}

bool ecuio_session_listeners::take_conditions()
{
    if (!swap_) {
        return false;
    }
    retired_.swap(conditions_);
    conditions_.swap(pending_);
    swap_ = false;
    waiting_.store(false);
    return true;
}

bool ecuio_session_listeners::take_check()
{
    if (!check_swap_) {
        return false;
    }
    check_retired_.swap(check_);
    check_.swap(check_pending_);
    check_swap_ = false;
    return true;
}

ecuio_condition_eval*
ecuio_session_listeners::take_for_link(ecuio_live_check*& check, bool& took,
                                       bool& check_took)
{
    ecuio_sync::lock l(m_);
    took = take_conditions();
    check_took = take_check();
    check = check_.get();
    return conditions_.get();
}

void ecuio_session_listeners::hand_over_check(
    std::unique_ptr<ecuio_live_check>& next,
    std::unique_ptr<ecuio_live_check>& retired,
    std::unique_ptr<ecuio_live_check>& untaken)
{
    ecuio_sync::lock l(m_);
    retired = std::move(check_retired_);
    untaken = std::move(check_pending_);
    check_pending_ = std::move(next);
    check_swap_ = true;
}

void ecuio_session_listeners::hand_over(
    std::unique_ptr<ecuio_condition_eval>& next,
    std::shared_ptr<const ecuio_condition_record>& record,
    std::vector<ecuio_condition_state_t>& states,
    std::vector<ecuio_condition_read>& reads, ecuio_condition_states& published,
    std::unique_ptr<ecuio_condition_eval>& retired,
    std::unique_ptr<ecuio_condition_eval>& untaken)
{
    ecuio_sync::lock l(m_);
    const uint32_t generation = ++generation_;
    if (next != nullptr) {
        next->generation = generation;
    }
    for (ecuio_condition_state_t& s : states) {
        s.generation = generation;
    }
    published.publish(generation, states, reads);
    record_.swap(record);
    retired = std::move(retired_);
    untaken = std::move(pending_);
    pending_ = std::move(next);
    swap_ = true;
    waiting_.store(true);
}

std::shared_ptr<const ecuio_condition_record>
ecuio_session_listeners::record(uint32_t& generation) const
{
    ecuio_sync::lock l(m_);
    generation = generation_;
    return record_;
}
