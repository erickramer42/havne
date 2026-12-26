// File/layer: core/src/recording/recording_check.h | internal, C++17, Qt-free,
//             header-only; ALL platforms
// Testing: UNIT: CheckRulesTest, RecordingCheckTest (test_core); FUZZ:
//          fuzz_recording
//

#ifndef ECUIO_RECORDING_CHECK_H
#define ECUIO_RECORDING_CHECK_H

#include "../frame_check.h"
#include "recording_rows.h"

#include "ecuio/core.h"
#include "ecuio/recording.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace ecuio_check {

/* "<words> (state <code>, <n> episode[s])", the recorder's link line */
inline bool parse_link(const char* p, size_t n, int32_t* code,
                       uint64_t* episodes)
{
    const char* const lead = " (state ";
    const size_t lead_n = std::strlen(lead);
    size_t at = n;
    for (size_t i = n; i-- > 0;) {
        if (i + lead_n <= n && std::memcmp(p + i, lead, lead_n) == 0) {
            at = i;
            break;
        }
    }
    if (at == n) {
        return false;
    }
    const char* q = p + at + lead_n;
    const char* end = p + n;
    bool negative = false;
    if (q < end && *q == '-') {
        negative = true;
        ++q;
    }
    const char* digits = q;
    while (q < end && *q >= '0' && *q <= '9') {
        ++q;
    }
    uint64_t c = 0;
    if (!ecuio_recording_rows::parse_count(
            digits, static_cast<size_t>(q - digits), &c) ||
        c > 0x7FFFFFFFu || end - q < 2 || q[0] != ',' || q[1] != ' ') {
        return false;
    }
    q += 2;
    digits = q;
    while (q < end && *q >= '0' && *q <= '9') {
        ++q;
    }
    uint64_t e = 0;
    if (!ecuio_recording_rows::parse_count(
            digits, static_cast<size_t>(q - digits), &e)) {
        return false;
    }
    const size_t rest = static_cast<size_t>(end - q);
    const bool one = rest == 9 && std::memcmp(q, " episode)", 9) == 0;
    const bool many = rest == 10 && std::memcmp(q, " episodes)", 10) == 0;
    if (!one && !many) {
        return false;
    }
    *code = negative ? -static_cast<int32_t>(c) : static_cast<int32_t>(c);
    *episodes = e;
    return true;
}

/* "Asleep for N[.N] s: ...", both front ends' sleep line, in us */
inline bool parse_asleep(const char* p, size_t n, uint64_t* us)
{
    const char* const lead = "Asleep for ";
    const size_t lead_n = std::strlen(lead);
    if (n <= lead_n || std::memcmp(p, lead, lead_n) != 0) {
        return false;
    }
    size_t i = lead_n;
    const size_t start = i;
    while (i < n && ((p[i] >= '0' && p[i] <= '9') || p[i] == '.')) {
        ++i;
    }
    double s = 0;
    if (i == start || i + 2 > n || p[i] != ' ' || p[i + 1] != 's' ||
        !ecuio_recording_rows::parse_number(p + start, i - start, &s) ||
        !(s >= 0) || s > 1e9) {
        return false;
    }
    *us = static_cast<uint64_t>(std::llround(s * 1e6));
    return true;
}

/* "min sweep  N ms", the header's line for a focus's minimum time between
 * sweeps (ADR-0056), in us; false for anything else, a time no
 * focus can have included */
inline bool parse_min_sweep(const char* p, size_t n, uint64_t* us)
{
    const char* const lead = "min sweep  ";
    const size_t lead_n = std::strlen(lead);
    if (n <= lead_n || std::memcmp(p, lead, lead_n) != 0) {
        return false;
    }
    const char* const digits = p + lead_n;
    const char* const end = p + n;
    const char* q = digits;
    while (q < end && *q >= '0' && *q <= '9') {
        ++q;
    }
    uint64_t ms = 0;
    if (!ecuio_recording_rows::parse_count(
            digits, static_cast<size_t>(q - digits), &ms) ||
        ms > ECUIO_FOCUS_MIN_SWEEP_MAX_MS || end - q != 3 ||
        std::memcmp(q, " ms", 3) != 0) {
        return false;
    }
    *us = ms * 1000;
    return true;
}

/* An events.log line the check keeps: a link transition or a sleep */
struct event {
    uint64_t at_us;     /* the line's time */
    uint32_t kind;      /* ECUIO_CHECK_LINK or _ASLEEP */
    int32_t code;       /* a link's state */
    uint64_t episodes;  /* a link's */
    uint64_t length_us; /* a sleep's; the stretch is [at - length, at] */
};

/* The finding's sink: false stops the check */
using sink_fn = bool (*)(const ecuio_check_finding_t&, void*);

class checker
{
public:
    /* options already judged; events in time order; isotp: events.log
     * says the frame flags are complete; min_sweep_us: the recording's
     * minimum time between sweeps, allowed on top of the gap, since a
     * sweep can end in that long a wait */
    checker(const ecuio_check_options_t& o, std::vector<event> events,
            bool isotp, sink_fn sink, void* user, uint64_t min_sweep_us = 0)
        : events_(std::move(events)), sink_(sink), user_(user),
          detector_(o, isotp, sleeps_of(events_), settled, this, min_sweep_us)
    {
    }

    /* One frame, in file order. False when the sink stopped the check. */
    bool frame(uint64_t host_us, uint32_t id, uint32_t flags,
               const uint8_t* data, uint32_t length)
    {
        return emit_events_until(host_us) &&
               detector_.frame(host_us, id, flags, data, length);
    }

    /* The end of frames.csv: what's still under way, and the events.log
     * lines after the last frame. False when the sink stopped it. */
    bool finish()
    {
        if (!detector_.finish() || !emit_events_until(UINT64_MAX)) {
            return false;
        }
        complete();
        return true;
    }

    const ecuio_check_summary_t& summary() { return detector_.summary(); }

    void complete()
    {
        for (const event& e : events_) {
            detector_.extend(e.at_us);
        }
    }

    size_t ids() const { return detector_.ids(); }

private:
    static sleep_list sleeps_of(const std::vector<event>& events)
    {
        sleep_list out;
        for (const event& e : events) {
            if (e.kind == ECUIO_CHECK_ASLEEP) {
                const uint64_t len = (std::min)(e.length_us, e.at_us);
                out.push_back({e.at_us - len, e.at_us});
            }
        }
        return out;
    }

    static bool settled(const ecuio_check_finding_t& f, uint64_t, void* user)
    {
        const checker* c = static_cast<const checker*>(user);
        return (f.flags & ECUIO_CHECK_FINDING_OPEN) != 0 ||
               c->sink_ == nullptr || c->sink_(f, c->user_);
    }

    /* The events.log lines up to t, as findings */
    bool emit_events_until(uint64_t t)
    {
        while (next_event_ < events_.size() &&
               events_[next_event_].at_us <= t) {
            const event& e = events_[next_event_++];
            ecuio_check_finding_t f{};
            f.flags = ECUIO_CHECK_FINDING_WHOLE_BUS;
            f.kind = e.kind;
            if (e.kind == ECUIO_CHECK_LINK) {
                f.at_us = e.at_us;
                f.count = e.episodes;
                f.code = e.code;
            } else {
                f.length_us = (std::min)(e.length_us, e.at_us);
                f.at_us = e.at_us - f.length_us;
            }
            if (!detector_.report(f, e.at_us)) {
                return false;
            }
        }
        return true;
    }

    const std::vector<event> events_;
    size_t next_event_ = 0;
    sink_fn sink_;
    void* user_;
    detector<map_store> detector_;
};

} // namespace ecuio_check

#endif /* ECUIO_RECORDING_CHECK_H */
