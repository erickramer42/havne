#include "session_focus.h"
#include "error_detail.h"
#include "request/request_setup.h"
#include <cstring>

void ecuio_session_focus::set_maps(bool requests, bool pick_only,
                                   std::vector<uint32_t>& rows,
                                   std::vector<uint8_t>& askable,
                                   std::vector<uint8_t>& unasked,
                                   uint32_t table)
{
    ecuio_sync::lock l(m_);
    requests_ = requests;
    pick_only_ = pick_only;
    rows_.swap(rows);
    askable_.swap(askable);
    unasked_.swap(unasked);
    table_ = table;
}

bool ecuio_session_focus::requests() const
{
    ecuio_sync::lock l(m_);
    return requests_;
}

bool ecuio_session_focus::pick_only() const
{
    ecuio_sync::lock l(m_);
    return pick_only_;
}

size_t ecuio_session_focus::rotation_table() const
{
    ecuio_sync::lock l(m_);
    return table_ > ECUIO_PROFILE_MAX_REQUESTS ? table_ : 0;
}

uint32_t ecuio_session_focus::rotation_rows(const std::vector<uint8_t>& a,
                                            const std::vector<uint8_t>& b,
                                            std::vector<uint8_t>& marks) const
{
    uint32_t rows = 0;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const uint32_t row = rows_[i];
        const bool marked =
            (i < a.size() && a[i] != 0) || (i < b.size() && b[i] != 0);
        if (marked && row < marks.size() && marks[row] == 0) {
            marks[row] = 1;
            ++rows;
        }
    }
    return rows;
}

void ecuio_session_focus::store_modules(const ecuio_focus_scope& scope)
{
    const ecuio_signal_set_t* set = scope.set;
    const size_t defs =
        (set != nullptr && set->defs != nullptr) ? set->count : 0;
    const auto bytes = [defs](const std::vector<uint8_t>& v) {
        return v.size() >= defs && defs > 0 ? v.data() : nullptr;
    };
    const ecuio_modules_read m =
        ecuio_modules_wanted(set, scope.module_rx, scope.module_count,
                             ids_.data(), static_cast<uint32_t>(ids_.size()),
                             bytes(defs_), bytes(condition_defs_), defs);
    modules_ = m.mask;
    module_count_ = m.count;
    for (uint32_t k = 0; k < m.count; ++k) {
        module_order_[k] = m.order[k];
    }
}

ecuio_status_t ecuio_session_focus::pick(const ecuio_focus_scope& scope,
                                         std::vector<uint16_t>& ids,
                                         std::vector<uint8_t>& picked,
                                         std::vector<uint8_t>& marks,
                                         uint32_t min_sweep_ms, uint32_t flags)
{
    {
        ecuio_sync::lock l(m_);
        if (!ids.empty() && requests_) {
            bool asks = false;
            for (size_t i = 0;
                 i < picked.size() && i < askable_.size() && !asks; ++i) {
                asks = picked[i] != 0 && askable_[i] != 0;
            }
            if (!asks) {
                ecuio_detail_set("the focus leaves nothing to request: none "
                                 "of the picked signals is asked on this "
                                 "session");
                return ECUIO_ERR_INVALID_ARGUMENT;
            }
        }
        if (!marks.empty()) {
            const uint32_t rows = rotation_rows(picked, condition_defs_, marks);
            if (rows > ECUIO_PROFILE_MAX_REQUESTS) {
                ecuio_detail_set(
                    "the picked signals, with the attached conditions', ask "
                    "%u requests: a session asks %u at a time",
                    static_cast<unsigned>(rows),
                    static_cast<unsigned>(ECUIO_PROFILE_MAX_REQUESTS));
                return ECUIO_ERR_INVALID_ARGUMENT;
            }
        }
        ids_.swap(ids);
        defs_.swap(picked);
        min_sweep_ms_ = min_sweep_ms;
        flags_ = flags;
        store_modules(scope);
    }
    min_sweep_now_.store(min_sweep_ms, std::memory_order_relaxed);
    asks_.fetch_add(1, std::memory_order_relaxed);
    generation_.fetch_add(1);
    return ECUIO_OK;
}

void ecuio_session_focus::no_rows(const ecuio_focus_scope& scope)
{
    {
        ecuio_sync::lock l(m_);
        ids_.clear();
        defs_.clear();
        min_sweep_ms_ = 0;
        flags_ = ECUIO_FOCUS_NO_ROWS;
        store_modules(scope);
    }
    min_sweep_now_.store(0, std::memory_order_relaxed);
    asks_.fetch_add(1, std::memory_order_relaxed);
    generation_.fetch_add(1);
}

ecuio_status_t ecuio_session_focus::fits(const std::vector<uint8_t>& watched,
                                         std::vector<uint8_t>& marks) const
{
    static const std::vector<uint8_t> none;
    ecuio_sync::lock l(m_);
    const uint32_t rows =
        rotation_rows(ids_.empty() ? none : defs_, watched, marks);
    if (rows > ECUIO_PROFILE_MAX_REQUESTS) {
        ecuio_detail_set("the conditions' signals, with the focus's, ask %u "
                         "requests: a session asks %u at a time",
                         static_cast<unsigned>(rows),
                         static_cast<unsigned>(ECUIO_PROFILE_MAX_REQUESTS));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return ECUIO_OK;
}

void ecuio_session_focus::watch(const ecuio_focus_scope& scope,
                                std::vector<uint8_t>& watched)
{
    ecuio_sync::lock l(m_);
    const bool moved = watched != condition_defs_;
    condition_defs_.swap(watched);
    store_modules(scope);
    if (moved && (!ids_.empty() || pick_only_)) {
        asks_.fetch_add(1, std::memory_order_relaxed);
        generation_.fetch_add(1);
    }
}

bool ecuio_session_focus::watching() const
{
    ecuio_sync::lock l(m_);
    for (const uint8_t w : condition_defs_) {
        if (w != 0) {
            return true;
        }
    }
    return false;
}

void ecuio_session_focus::unasked_locked(const ecuio_signal_set_t* set,
                                         const ecuio_request_engine& e)
{
    ecuio_focus_unasked(set, e, rows_.data(), unasked_.data(), unasked_.size());
}

void ecuio_session_focus::table_moved(const ecuio_focus_scope& scope,
                                      const ecuio_request_engine& e,
                                      uint32_t seen_rows, bool unasked)
{
    ecuio_sync::lock l(m_);
    ecuio_focus_resolve(scope.set, e, scope.module_rx, scope.module_count,
                        rows_.data(), rows_.size(), seen_rows);
    ecuio_focus_askable(e, rows_.data(), askable_.data(), askable_.size());
    if (unasked) {
        unasked_locked(scope.set, e);
    }
    asks_.fetch_add(1, std::memory_order_relaxed);
}

bool ecuio_session_focus::keep(uint8_t* keep, uint32_t count, bool pick_only,
                               bool& no_rows, int64_t& min_sweep_us) const
{
    ecuio_sync::lock l(m_);
    const bool picks = !ids_.empty();
    no_rows = (flags_ & ECUIO_FOCUS_NO_ROWS) != 0;
    const bool focused = picks || pick_only || no_rows;
    min_sweep_us = int64_t{min_sweep_ms_} * 1000;
    for (size_t i = 0; focused && !no_rows && i < rows_.size(); ++i) {
        const bool kept =
            (picks && i < defs_.size() && defs_[i] != 0) ||
            (i < condition_defs_.size() && condition_defs_[i] != 0);
        if (kept && rows_[i] < count) {
            keep[rows_[i]] = 1;
        }
    }
    return focused;
}

void ecuio_session_focus::unasked(const ecuio_signal_set_t* set,
                                  const ecuio_request_engine& e)
{
    ecuio_sync::lock l(m_);
    unasked_locked(set, e);
}

uint32_t ecuio_session_focus::modules(bool pick_only, uint8_t* order,
                                      uint32_t& count) const
{
    ecuio_sync::lock l(m_);
    const bool whole = ids_.empty() && !pick_only;
    count = whole ? 0u : module_count_;
    for (uint32_t k = 0; k < count && k < ECUIO_MAX_CHANNELS; ++k) {
        order[k] = module_order_[k];
    }
    return whole ? UINT32_MAX : modules_;
}

uint32_t ecuio_session_focus::unasked_ids(const ecuio_signal_set_t* set,
                                          uint16_t* ids,
                                          uint32_t capacity) const
{
    uint32_t count = 0;
    ecuio_sync::lock l(m_);
    for (uint32_t i = 0; i < set->count && i < unasked_.size(); ++i) {
        if (unasked_[i] != 0) {
            if (count < capacity) {
                ids[count] = set->defs[i].id;
            }
            ++count;
        }
    }
    return count;
}

void ecuio_session_focus::dropped(const ecuio_signal_set_t* set,
                                  std::vector<uint8_t>& dropped) const
{
    ecuio_sync::lock l(m_);
    for (uint32_t i = 0; requests_ && i < set->count && i < askable_.size() &&
                         i < dropped.size();
         ++i) {
        uint8_t req[3] = {};
        uint8_t len = 0;
        dropped[i] = askable_[i] == 0 && ecuio_engine_request_for_def(
                                             &set->defs[i], req, &len)
                         ? 1
                         : 0;
    }
}

ecuio_focus_named ecuio_session_focus::named_locked() const
{
    ecuio_focus_named f;
    f.ids = ids_;
    f.pick = (flags_ & ECUIO_FOCUS_DEFAULT_PICK) != 0;
    f.no_rows = (flags_ & ECUIO_FOCUS_NO_ROWS) != 0;
    f.min_sweep_ms = requests_ ? min_sweep_ms_ : 0;
    return f;
}

ecuio_focus_named ecuio_session_focus::named() const
{
    ecuio_sync::lock l(m_);
    return named_locked();
}

bool ecuio_session_focus::rename(ecuio_focus_named& last,
                                 ecuio_focus_named& now) const
{
    ecuio_sync::lock l(m_);
    now = named_locked();
    if (now == last) {
        return false;
    }
    last = now;
    return true;
}
