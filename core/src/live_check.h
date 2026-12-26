#ifndef ECUIO_LIVE_CHECK_H
#define ECUIO_LIVE_CHECK_H

#include "frame_check.h"

#include "ecuio/conditions.h"
#include "ecuio/core.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

struct ecuio_live_check {
    using detector = ecuio_check::detector<ecuio_check::table_store>;
    static_assert(ecuio_check::table_store::kIds == ECUIO_CHECK_SESSION_IDS,
                  "the table is the ABI's size");
    static constexpr uint32_t kKinds = ECUIO_CHECK_ISOTP + 1;
    static constexpr uint32_t kFindings = 2 * ECUIO_CHECK_SESSION_IDS + 16;
    static_assert(kFindings >= 2 * ECUIO_CHECK_SESSION_IDS + kKinds * 2,
                  "a call settles and opens each ID's drop at most once, "
                  "and each whole-bus kind at most twice");
    static constexpr uint32_t kChanges = 16;

    struct change {
        uint64_t at_us = 0;
        uint32_t kind = 0;
        uint32_t id = 0;
        uint32_t flags = 0;
        uint8_t on = 0;
    };

    ecuio_check_options_t options{};
    std::unique_ptr<detector> found;
    std::vector<ecuio_check_finding_t> findings;
    std::vector<change> changes;
    uint64_t newest_us = 0;
    uint64_t slept_seen = 0;
    uint64_t generation = 0;
    uint32_t finding_count = 0;
    uint32_t change_count = 0;
    uint32_t asks_seen = 0;
    bool isotp = false;
    bool started = false;

    static std::unique_ptr<ecuio_live_check>
    make(const ecuio_check_options_t& options, bool isotp,
         uint64_t min_sweep_us);

    void clear()
    {
        finding_count = 0;
        change_count = 0;
    }

    void frame(const ecuio_frame_t& f, uint64_t slept_us);

    void advance(uint64_t t, uint64_t slept_us);

    void restart(uint64_t t, uint64_t min_sweep_us);

    uint32_t truth() const;
    const uint32_t* ids() const { return last_id_; }
    const uint32_t* flags() const { return last_flags_; }

    size_t bytes() const;

private:
    struct delta {
        uint64_t at_us;
        uint32_t seq;
        uint32_t kind;
        uint32_t id;
        uint32_t flags;
        int32_t step;
    };

    static bool take(const ecuio_check_finding_t& f, uint64_t term_us,
                     void* user);
    void begin(uint64_t t);
    void end();
    void apply(const delta& d);
    void push(uint64_t at_us, uint32_t kind, uint32_t id, uint32_t flags,
              bool on);

    std::vector<delta> deltas_;
    uint64_t until_[kKinds] = {};
    uint32_t delta_count_ = 0;
    uint32_t open_[kKinds] = {};
    uint32_t last_id_[kKinds] = {};
    uint32_t last_flags_[kKinds] = {};
    uint8_t on_[kKinds] = {};
};

struct ecuio_check_published {
    std::atomic<uint64_t> frames{0};
    std::atomic<uint64_t> duration_us{0};
    std::atomic<uint32_t> ids{0};
    std::atomic<uint32_t> flags{0};
    std::atomic<uint64_t> counts[8]{};
    std::atomic<uint64_t> generation{0};

    void put(const ecuio_check_summary_t& s, bool all, uint64_t of);
    ecuio_check_summary_t get(uint64_t current) const;
};

struct ecuio_session_checks {
    bool on = false;
    ecuio_check_options_t options{};
    bool set_terms = false;
    ecuio_check_options_t set_options{};
    bool running = false;
    bool running_isotp = false;
    ecuio_check_options_t running_options{};
    std::atomic<uint64_t> chosen{0};
    ecuio_check_published summary;
    std::atomic<uint64_t> test_slept{0};
};

#endif
