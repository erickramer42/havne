#ifndef ECUIO_FRAME_CHECK_H
#define ECUIO_FRAME_CHECK_H

#include "ecuio/core.h"
#include "ecuio/recording.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace ecuio_check {

constexpr uint64_t kGapUs = ECUIO_CHECK_DEFAULT_GAP_US;
constexpr uint32_t kRateDropX100 = ECUIO_CHECK_DEFAULT_RATE_DROP_X100;
constexpr uint64_t kSettleUs = ECUIO_CHECK_DEFAULT_SETTLE_US;
constexpr uint64_t kNever = UINT64_MAX;
constexpr uint64_t kJudgedAfter = 16;
constexpr uint64_t kDropFloorUs = 100000;

class p2_median
{
public:
    void add(double x)
    {
        if (count_ < 5) {
            q_[count_++] = x;
            std::sort(q_, q_ + count_);
            if (count_ == 5) {
                for (int i = 0; i < 5; ++i) {
                    n_[i] = i;
                    want_[i] = 2.0 * i * kP;
                }
            }
            return;
        }
        ++count_;
        int k = 0;
        if (x < q_[0]) {
            q_[0] = x;
        } else if (x >= q_[4]) {
            q_[4] = x;
            k = 3;
        } else {
            while (k < 3 && x >= q_[k + 1]) {
                ++k;
            }
        }
        for (int i = k + 1; i < 5; ++i) {
            ++n_[i];
        }
        static const double step[5] = {0, kP / 2, kP, (1 + kP) / 2, 1};
        for (int i = 0; i < 5; ++i) {
            want_[i] += step[i];
        }
        for (int i = 1; i <= 3; ++i) {
            const double d = want_[i] - n_[i];
            if ((d >= 1 && n_[i + 1] - n_[i] > 1) ||
                (d <= -1 && n_[i - 1] - n_[i] < -1)) {
                const int s = d > 0 ? 1 : -1;
                const double p = parabolic(i, s);
                if (q_[i - 1] < p && p < q_[i + 1]) {
                    q_[i] = p;
                } else {
                    q_[i] += s * (q_[i + s] - q_[i]) / (n_[i + s] - n_[i]);
                }
                n_[i] += s;
            }
        }
    }

    double value() const
    {
        if (count_ == 0) {
            return 0;
        }
        if (count_ < 5) {
            return count_ % 2 == 1 ? q_[count_ / 2]
                                   : (q_[count_ / 2 - 1] + q_[count_ / 2]) / 2;
        }
        return q_[2];
    }

    uint64_t count() const { return count_; }

private:
    static constexpr double kP = 0.5;

    double parabolic(int i, int s) const
    {
        const double a = n_[i] - n_[i - 1];
        const double b = n_[i + 1] - n_[i];
        return q_[i] + s / (n_[i + 1] - n_[i - 1]) *
                           ((a + s) * (q_[i + 1] - q_[i]) / b +
                            (b - s) * (q_[i] - q_[i - 1]) / a);
    }

    double q_[5] = {};
    double n_[5] = {};
    double want_[5] = {};
    uint64_t count_ = 0;
};

inline bool iso15765_id(uint32_t id, bool extended)
{
    if (extended) {
        const uint32_t top = id & 0x1FFF0000u;
        return top == 0x18DA0000u || id == 0x18DB33F1u;
    }
    return id == 0x7DF || (id >= 0x7E0 && id <= 0x7EF);
}

struct id_state {
    uint64_t key = 0;
    uint64_t last_us = 0;
    uint64_t due_us = kNever;
    p2_median median;
    uint64_t drop_at = 0;
    uint64_t drop_end = 0;
    uint64_t drop_count = 0;
    bool drop_open = false;
    bool overdue = false;
    bool tp_open = false;
    uint8_t tp_next_sn = 0;
    uint64_t tp_at = 0;
    uint64_t tp_last = 0;
    uint64_t tp_expected = 0;
    uint64_t tp_received = 0;
    uint64_t tp_frames = 0;
};

class map_store
{
public:
    id_state* find(uint64_t key)
    {
        auto it = ids_.find(key);
        return it == ids_.end() ? nullptr : &it->second;
    }
    id_state* add(uint64_t key)
    {
        id_state& s = ids_[key];
        s.key = key;
        return &s;
    }
    size_t size() const { return ids_.size(); }
    template <typename F> bool each(F&& f)
    {
        for (auto& kv : ids_) {
            if (!f(kv.second)) {
                return false;
            }
        }
        return true;
    }

private:
    std::map<uint64_t, id_state> ids_;
};

class table_store
{
public:
    static constexpr uint32_t kIds = 512;
    static constexpr uint32_t kSlots = 2 * kIds;
    static constexpr uint16_t kFree = UINT16_MAX;

    table_store() : states_(kIds), order_(kIds)
    {
        std::fill(slot_, slot_ + kSlots, kFree);
    }

    id_state* find(uint64_t key)
    {
        const uint16_t at = slot_[probe(key)];
        return at == kFree ? nullptr : &states_[at];
    }
    id_state* add(uint64_t key)
    {
        if (count_ == kIds) {
            return nullptr;
        }
        const uint32_t s = probe(key);
        const uint16_t at = static_cast<uint16_t>(count_++);
        slot_[s] = at;
        states_[at] = id_state{};
        states_[at].key = key;
        uint32_t i = count_ - 1;
        while (i > 0 && states_[order_[i - 1]].key > key) {
            order_[i] = order_[i - 1];
            --i;
        }
        order_[i] = at;
        return &states_[at];
    }
    size_t size() const { return count_; }
    template <typename F> bool each(F&& f)
    {
        for (uint32_t i = 0; i < count_; ++i) {
            if (!f(states_[order_[i]])) {
                return false;
            }
        }
        return true;
    }
    size_t bytes() const
    {
        return sizeof *this + states_.capacity() * sizeof(id_state) +
               order_.capacity() * sizeof(uint16_t);
    }

private:
    uint32_t probe(uint64_t key) const
    {
        uint32_t s =
            static_cast<uint32_t>((key * 0x9E3779B97F4A7C15ull) >> 54) &
            (kSlots - 1);
        while (slot_[s] != kFree && states_[slot_[s]].key != key) {
            s = (s + 1) & (kSlots - 1);
        }
        return s;
    }

    std::vector<id_state> states_;
    std::vector<uint16_t> order_;
    uint16_t slot_[kSlots];
    uint32_t count_ = 0;
};

using finding_fn = bool (*)(const ecuio_check_finding_t& f, uint64_t term_us,
                            void* user);

using sleep_list = std::vector<std::pair<uint64_t, uint64_t>>;

template <typename Store> class detector
{
public:
    detector(const ecuio_check_options_t& o, bool isotp, sleep_list sleeps,
             finding_fn sink, void* user, uint64_t min_sweep_us = 0)
        : base_gap_us_(o.gap_us != 0 ? o.gap_us : kGapUs),
          gap_us_(gap_limit(base_gap_us_, min_sweep_us)),
          settle_us_(o.settle_us != 0 ? o.settle_us : kSettleUs),
          sleeps_(std::move(sleeps)), sink_(sink), user_(user),
          drop_x100_(o.rate_drop_x100 != 0 ? o.rate_drop_x100 : kRateDropX100),
          isotp_(isotp)
    {
        std::sort(sleeps_.begin(), sleeps_.end());
    }

    bool frame(uint64_t t, uint32_t id, uint32_t flags, const uint8_t* data,
               uint32_t length, uint64_t slept_us = 0)
    {
        t = any_frame_ ? (std::max)(t, last_any_us_) : t;
        ++summary_.frames;
        summary_.duration_us = (std::max)(summary_.duration_us, t);
        const bool overflow = (flags & ECUIO_FRAME_FLAG_OVERFLOW) != 0;
        if (!overflow && overflow_frames_ != 0 && !settle_overflow(t)) {
            return false;
        }
        if (any_frame_) {
            if (!end_quiet(t, slept_us)) {
                return false;
            }
        } else {
            first_us_ = t;
            any_frame_ = true;
        }
        last_any_us_ = t;
        if (overflow) {
            if (overflow_frames_ == 0) {
                overflow_at_ = t;
                if (!open(ECUIO_CHECK_OVERFLOW, 0,
                          ECUIO_CHECK_FINDING_WHOLE_BUS, t, t)) {
                    return false;
                }
            }
            overflow_last_ = t;
            ++overflow_frames_;
        }
        if ((flags & ECUIO_FRAME_FLAG_ERROR) != 0) {
            return true;
        }
        return id_frame(t, id, flags, data, length);
    }

    bool advance(uint64_t t, uint64_t slept_us = 0)
    {
        if (!any_frame_ || gap_open_ || t <= last_any_us_) {
            return true;
        }
        note_sleep(t, slept_us);
        const uint64_t quiet = t - last_any_us_;
        if (quiet > gap_us_ && quiet - covered(last_any_us_, t) > gap_us_) {
            return void_deadlines() && open_gap();
        }
        return true;
    }

    bool restart(uint64_t t, uint64_t min_sweep_us)
    {
        gap_us_ = gap_limit(base_gap_us_, min_sweep_us);
        if (!any_frame_) {
            return true;
        }
        t = (std::max)(t, last_any_us_);
        first_us_ = t;
        return store_.each([&](id_state& s) {
            const bool ok = settle_drop(s, t, t);
            s.median = p2_median{};
            s.due_us = kNever;
            return ok;
        });
    }

    bool finish()
    {
        if (overflow_frames_ != 0 && !settle_overflow(last_any_us_)) {
            return false;
        }
        if (!store_.each([&](id_state& s) {
                return settle_drop(s, last_any_us_, last_any_us_);
            })) {
            return false;
        }
        return store_.each([&](id_state& s) {
            return !s.tp_open || settle_incomplete(s, last_any_us_);
        });
    }

    bool report(const ecuio_check_finding_t& f, uint64_t term_us)
    {
        if (f.kind < 8 && (f.flags & ECUIO_CHECK_FINDING_OPEN) == 0) {
            ++summary_.counts[f.kind];
        }
        return sink_ == nullptr || sink_(f, term_us, user_);
    }

    const ecuio_check_summary_t& summary()
    {
        summary_.ids = static_cast<uint32_t>(store_.size());
        summary_.flags &=
            ~(ECUIO_CHECK_SKIPPED_ISOTP | ECUIO_CHECK_ISOTP_FLAGS_UNKNOWN |
              ECUIO_CHECK_ISOTP_NO_WIRE);
        if (!isotp_) {
            summary_.flags |=
                ECUIO_CHECK_SKIPPED_ISOTP | ECUIO_CHECK_ISOTP_FLAGS_UNKNOWN;
        } else if (!wire_seen_) {
            summary_.flags |=
                ECUIO_CHECK_SKIPPED_ISOTP | ECUIO_CHECK_ISOTP_NO_WIRE;
        }
        return summary_;
    }

    void extend(uint64_t t)
    {
        summary_.duration_us = (std::max)(summary_.duration_us, t);
    }

    size_t ids() const { return store_.size(); }
    bool ids_full() const
    {
        return (summary_.flags & ECUIO_CHECK_IDS_FULL) != 0;
    }
    Store& store() { return store_; }

private:
    static uint64_t gap_limit(uint64_t gap_us, uint64_t min_sweep_us)
    {
        return gap_us > UINT64_MAX - min_sweep_us ? UINT64_MAX
                                                  : gap_us + min_sweep_us;
    }

    static uint32_t extended_flag(bool extended)
    {
        return extended ? ECUIO_CHECK_FINDING_EXTENDED : 0;
    }

    static uint32_t extended_flag(const id_state& s)
    {
        return extended_flag((s.key >> 32) != 0);
    }

    bool send(uint32_t kind, uint32_t id, uint32_t flags, uint64_t at_us,
              uint64_t length_us, uint64_t count, uint64_t term_us)
    {
        ecuio_check_finding_t f{};
        f.kind = kind;
        f.arbitration_id = id;
        f.flags = flags;
        f.at_us = at_us;
        f.length_us = length_us;
        f.count = count;
        return report(f, term_us);
    }

    bool open(uint32_t kind, uint32_t id, uint32_t flags, uint64_t at_us,
              uint64_t term_us)
    {
        return send(kind, id, flags | ECUIO_CHECK_FINDING_OPEN, at_us, 0, 0,
                    term_us);
    }

    void note_sleep(uint64_t t, uint64_t slept_us)
    {
        if (slept_us != 0) {
            live_sleep_ = {t - (std::min)(slept_us, t), t};
        }
    }

    uint64_t covered(uint64_t a, uint64_t b) const
    {
        auto it = std::upper_bound(
            sleeps_.begin(), sleeps_.end(), a,
            [](uint64_t t, const std::pair<uint64_t, uint64_t>& s) {
                return t < s.second;
            });
        uint64_t sum = 0;
        for (; it != sleeps_.end() && it->first < b; ++it) {
            const uint64_t lo = (std::max)(a, it->first);
            const uint64_t hi = (std::min)(b, it->second);
            sum += hi > lo ? hi - lo : 0;
        }
        const uint64_t lo = (std::max)(a, live_sleep_.first);
        const uint64_t hi = (std::min)(b, live_sleep_.second);
        sum += hi > lo ? hi - lo : 0;
        return (std::min)(sum, b - a);
    }

    bool end_quiet(uint64_t t, uint64_t slept_us)
    {
        note_sleep(t, slept_us);
        const uint64_t from = last_any_us_;
        const uint64_t quiet = t - from;
        const uint64_t asleep = covered(from, t);
        const bool gap = quiet > gap_us_ && quiet - asleep > gap_us_;
        if (quiet <= gap_us_ && asleep == 0) {
            return settle_due(t);
        }
        if (!void_deadlines() || (gap && !open_gap())) {
            return false;
        }
        if (quiet > gap_us_) {
            quiet_start_ = from;
            quiet_seen_ = true;
        }
        if (gap_open_) {
            gap_open_ = false;
            return send(ECUIO_CHECK_GAP, 0, ECUIO_CHECK_FINDING_WHOLE_BUS, from,
                        quiet, 0, t);
        }
        return true;
    }

    bool open_gap()
    {
        if (gap_open_) {
            return true;
        }
        gap_open_ = true;
        return open(ECUIO_CHECK_GAP, 0, ECUIO_CHECK_FINDING_WHOLE_BUS,
                    last_any_us_, gap_limit(last_any_us_, gap_us_));
    }

    bool void_deadlines()
    {
        const uint64_t from = last_any_us_;
        next_due_ = kNever;
        return store_.each([&](id_state& s) {
            s.due_us = kNever;
            return settle_drop(s, from, from);
        });
    }

    bool settle_due(uint64_t t)
    {
        if (next_due_ >= t) {
            return true;
        }
        uint64_t next = kNever;
        const bool ok = store_.each([&](id_state& s) {
            if (s.due_us >= t) {
                next = (std::min)(next, s.due_us);
                return true;
            }
            const uint64_t due = s.due_us;
            s.due_us = kNever;
            s.overdue = true;
            if (s.drop_open) {
                return true;
            }
            s.drop_open = true;
            s.drop_at = s.last_us;
            s.drop_end = due;
            return open(ECUIO_CHECK_RATE_DROP, static_cast<uint32_t>(s.key),
                        extended_flag(s), s.drop_at, due);
        });
        next_due_ = next;
        return ok;
    }

    bool settle_overflow(uint64_t t)
    {
        const uint64_t n = overflow_frames_;
        overflow_frames_ = 0;
        return send(ECUIO_CHECK_OVERFLOW, 0, ECUIO_CHECK_FINDING_WHOLE_BUS,
                    overflow_at_, overflow_last_ - overflow_at_, n, t);
    }

    bool settle_drop(id_state& s, uint64_t end_us, uint64_t t)
    {
        if (!s.drop_open) {
            return true;
        }
        if (s.overdue) {
            s.drop_end = (std::max)(s.drop_end, end_us);
        }
        const uint64_t n = s.drop_count;
        s.drop_open = false;
        s.drop_count = 0;
        s.overdue = false;
        return send(ECUIO_CHECK_RATE_DROP, static_cast<uint32_t>(s.key),
                    extended_flag(s), s.drop_at, s.drop_end - s.drop_at, n, t);
    }

    uint64_t drop_after(double median) const
    {
        const double limit = median * static_cast<double>(drop_x100_);
        uint64_t g = static_cast<uint64_t>(limit / 100.0);
        while (g > 0 && static_cast<double>(g - 1) * 100.0 > limit) {
            --g;
        }
        while (!(static_cast<double>(g) * 100.0 > limit)) {
            ++g;
        }
        return (std::max)(g, kDropFloorUs);
    }

    void arm(id_state& s)
    {
        const double median = s.median.value();
        if (s.median.count() < kJudgedAfter || !(median > 0)) {
            s.due_us = kNever;
            return;
        }
        s.due_us = gap_limit(s.last_us, drop_after(median));
        next_due_ = (std::min)(next_due_, s.due_us);
    }

    bool id_frame(uint64_t t, uint32_t id, uint32_t flags, const uint8_t* data,
                  uint32_t length)
    {
        const bool extended = (flags & ECUIO_FRAME_FLAG_EXTENDED) != 0;
        const bool wire = isotp_ && iso15765_id(id, extended) &&
                          (flags & ECUIO_FRAME_FLAG_REASSEMBLED) == 0;
        const bool message_part =
            wire && length > 0 &&
            ((data[0] >> 4) == 0x2 || (data[0] >> 4) == 0x3);
        const uint64_t key = (extended ? (uint64_t{1} << 32) : 0) | id;
        id_state* s = store_.find(key);
        if (s == nullptr) {
            s = store_.add(key);
            if (s == nullptr) {
                summary_.flags |= ECUIO_CHECK_IDS_FULL;
                return true;
            }
            s->last_us = t;
            if (t > first_us_ + settle_us_ &&
                !send(ECUIO_CHECK_LATE_ID, id, extended_flag(extended), t, 0, 1,
                      t)) {
                return false;
            }
        } else if (!message_part && !interval(*s, t)) {
            return false;
        }
        if (!message_part) {
            s->last_us = t;
            arm(*s);
        }
        if (wire) {
            wire_seen_ = true;
            return isotp_frame(*s, id, extended, t, data, length);
        }
        return true;
    }

    bool interval(id_state& s, uint64_t t)
    {
        s.overdue = false;
        if ((quiet_seen_ && quiet_start_ >= s.last_us) ||
            covered(s.last_us, t) > 0) {
            return settle_drop(s, t, t);
        }
        const uint64_t gap = t - s.last_us;
        const double median = s.median.value();
        const bool judged = s.median.count() >= kJudgedAfter && median > 0;
        s.median.add(static_cast<double>(gap));
        if (judged && gap >= kDropFloorUs &&
            static_cast<double>(gap) * 100.0 >
                median * static_cast<double>(drop_x100_)) {
            if (!s.drop_open) {
                s.drop_open = true;
                s.drop_at = s.last_us;
                if (!open(ECUIO_CHECK_RATE_DROP, static_cast<uint32_t>(s.key),
                          extended_flag(s), s.drop_at,
                          (std::min)(t, s.last_us + drop_after(median)))) {
                    return false;
                }
            }
            s.drop_end = t;
            ++s.drop_count;
            return true;
        }
        return settle_drop(s, t, t);
    }

    bool settle_incomplete(id_state& s, uint64_t t)
    {
        s.tp_open = false;
        return send(ECUIO_CHECK_ISOTP, static_cast<uint32_t>(s.key),
                    extended_flag(s), s.tp_at, s.tp_last - s.tp_at, s.tp_frames,
                    t);
    }

    bool first_frame(id_state& s, uint64_t t, const uint8_t* data,
                     uint32_t length)
    {
        if (s.tp_open && !settle_incomplete(s, t)) {
            return false;
        }
        if (length < 2) {
            return true;
        }
        uint64_t total = (uint64_t{data[0] & 0x0Fu} << 8) | data[1];
        uint32_t header = 2;
        if (total == 0 && length >= 6) {
            total = (uint64_t{data[2]} << 24) | (uint64_t{data[3]} << 16) |
                    (uint64_t{data[4]} << 8) | data[5];
            header = 6;
        }
        s.tp_open = true;
        s.tp_at = t;
        s.tp_last = t;
        s.tp_expected = total;
        s.tp_received = length > header ? length - header : 0;
        s.tp_frames = 1;
        s.tp_next_sn = 1;
        if (s.tp_received >= s.tp_expected) {
            s.tp_open = false;
        }
        return true;
    }

    bool isotp_frame(id_state& s, uint32_t id, bool extended, uint64_t t,
                     const uint8_t* data, uint32_t length)
    {
        if (length == 0) {
            return true;
        }
        switch (data[0] >> 4) {
        case 0x0:
            return !s.tp_open || settle_incomplete(s, t);
        case 0x1:
            return first_frame(s, t, data, length);
        case 0x2: {
            const uint8_t sn = data[0] & 0x0Fu;
            if (!s.tp_open || sn != s.tp_next_sn) {
                s.tp_open = false;
                return send(ECUIO_CHECK_ISOTP, id, extended_flag(extended), t,
                            0, 1, t);
            }
            s.tp_received += length - 1;
            s.tp_last = t;
            ++s.tp_frames;
            s.tp_next_sn = static_cast<uint8_t>((sn + 1) & 0x0Fu);
            if (s.tp_received >= s.tp_expected) {
                s.tp_open = false;
            }
            return true;
        }
        default:
            return true;
        }
    }

    const uint64_t base_gap_us_;
    uint64_t gap_us_;
    const uint64_t settle_us_;
    sleep_list sleeps_;
    std::pair<uint64_t, uint64_t> live_sleep_{0, 0};
    finding_fn sink_;
    void* user_;
    ecuio_check_summary_t summary_{};
    Store store_;
    uint64_t first_us_ = 0;
    uint64_t last_any_us_ = 0;
    uint64_t quiet_start_ = 0;
    uint64_t next_due_ = kNever;
    uint64_t overflow_frames_ = 0;
    uint64_t overflow_at_ = 0;
    uint64_t overflow_last_ = 0;
    const uint32_t drop_x100_;
    const bool isotp_;
    bool any_frame_ = false;
    bool quiet_seen_ = false;
    bool wire_seen_ = false;
    bool gap_open_ = false;
};

}

#endif
