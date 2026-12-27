#ifndef ECUIO_SESSION_FOCUS_H
#define ECUIO_SESSION_FOCUS_H

#include "ecuio/core.h"
#include "ecuio/signals.h"
#include "thread_annotations.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

struct ecuio_request_engine;

struct ecuio_focus_named {
    std::vector<uint16_t> ids;
    bool pick = false;
    bool no_rows = false;
    uint32_t min_sweep_ms = 0;

    bool operator==(const ecuio_focus_named& o) const
    {
        return ids == o.ids && pick == o.pick && no_rows == o.no_rows &&
               min_sweep_ms == o.min_sweep_ms;
    }
};

struct ecuio_focus_scope {
    const ecuio_signal_set_t* set = nullptr;
    const uint32_t* module_rx = nullptr;
    uint32_t module_count = 0;
};

class ecuio_session_focus
{
public:
    void set_maps(bool requests, bool pick_only, std::vector<uint32_t>& rows,
                  std::vector<uint8_t>& askable, std::vector<uint8_t>& unasked,
                  uint32_t table) ECUIO_EXCLUDES(m_);
    bool requests() const ECUIO_EXCLUDES(m_);
    bool pick_only() const ECUIO_EXCLUDES(m_);
    size_t rotation_table() const ECUIO_EXCLUDES(m_);

    ecuio_status_t pick(const ecuio_focus_scope& scope,
                        std::vector<uint16_t>& ids,
                        std::vector<uint8_t>& picked,
                        std::vector<uint8_t>& marks, uint32_t min_sweep_ms,
                        uint32_t flags) ECUIO_EXCLUDES(m_);
    void no_rows(const ecuio_focus_scope& scope) ECUIO_EXCLUDES(m_);
    ecuio_status_t fits(const std::vector<uint8_t>& watched,
                        std::vector<uint8_t>& marks) const ECUIO_EXCLUDES(m_);
    void watch(const ecuio_focus_scope& scope, std::vector<uint8_t>& watched)
        ECUIO_EXCLUDES(m_);
    uint32_t generation() const { return generation_.load(); }
    uint32_t asks() const { return asks_.load(std::memory_order_relaxed); }
    uint64_t min_sweep_us() const
    {
        return uint64_t{min_sweep_now_.load(std::memory_order_relaxed)} * 1000;
    }
    bool watching() const ECUIO_EXCLUDES(m_);

    void table_moved(const ecuio_focus_scope& scope,
                     const ecuio_request_engine& e, uint32_t seen_rows,
                     bool unasked) ECUIO_EXCLUDES(m_);
    bool keep(uint8_t* keep, uint32_t count, bool pick_only, bool& no_rows,
              int64_t& min_sweep_us) const ECUIO_EXCLUDES(m_);
    void unasked(const ecuio_signal_set_t* set, const ecuio_request_engine& e)
        ECUIO_EXCLUDES(m_);
    uint32_t modules(bool pick_only, uint8_t* order, uint32_t& count) const
        ECUIO_EXCLUDES(m_);

    uint32_t unasked_ids(const ecuio_signal_set_t* set, uint16_t* ids,
                         uint32_t capacity) const ECUIO_EXCLUDES(m_);
    void dropped(const ecuio_signal_set_t* set,
                 std::vector<uint8_t>& dropped) const ECUIO_EXCLUDES(m_);
    ecuio_focus_named named() const ECUIO_EXCLUDES(m_);
    bool rename(ecuio_focus_named& last, ecuio_focus_named& now) const
        ECUIO_EXCLUDES(m_);

private:
    uint32_t rotation_rows(const std::vector<uint8_t>& a,
                           const std::vector<uint8_t>& b,
                           std::vector<uint8_t>& marks) const
        ECUIO_REQUIRES(m_);
    void store_modules(const ecuio_focus_scope& scope) ECUIO_REQUIRES(m_);
    void unasked_locked(const ecuio_signal_set_t* set,
                        const ecuio_request_engine& e) ECUIO_REQUIRES(m_);
    ecuio_focus_named named_locked() const ECUIO_REQUIRES(m_);

    mutable ecuio_sync::mutex m_;
    std::vector<uint16_t> ids_ ECUIO_GUARDED_BY(m_);
    std::vector<uint8_t> defs_ ECUIO_GUARDED_BY(m_);
    std::vector<uint8_t> condition_defs_ ECUIO_GUARDED_BY(m_);
    uint32_t min_sweep_ms_ ECUIO_GUARDED_BY(m_) = 0;
    uint32_t flags_ ECUIO_GUARDED_BY(m_) = 0;
    bool requests_ ECUIO_GUARDED_BY(m_) = false;
    std::vector<uint8_t> askable_ ECUIO_GUARDED_BY(m_);
    std::vector<uint32_t> rows_ ECUIO_GUARDED_BY(m_);
    bool pick_only_ ECUIO_GUARDED_BY(m_) = false;
    uint32_t table_ ECUIO_GUARDED_BY(m_) = 0;
    std::vector<uint8_t> unasked_ ECUIO_GUARDED_BY(m_);
    uint32_t modules_ ECUIO_GUARDED_BY(m_) = 0;
    uint8_t module_order_[ECUIO_MAX_CHANNELS] ECUIO_GUARDED_BY(m_) = {};
    uint32_t module_count_ ECUIO_GUARDED_BY(m_) = 0;
    std::atomic<uint32_t> generation_{0};
    std::atomic<uint32_t> asks_{0};
    std::atomic<uint32_t> min_sweep_now_{0};
};

#endif
