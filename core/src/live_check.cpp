#include "live_check.h"

#include <algorithm>
#include <cassert>

namespace {

bool instant(uint32_t kind)
{
    return kind == ECUIO_CHECK_LATE_ID || kind == ECUIO_CHECK_ISOTP;
}

}

std::unique_ptr<ecuio_live_check>
ecuio_live_check::make(const ecuio_check_options_t& options, bool isotp,
                       uint64_t min_sweep_us)
{
    std::unique_ptr<ecuio_live_check> c(new ecuio_live_check());
    c->options = options;
    c->isotp = isotp;
    c->found.reset(
        new detector(options, isotp, {}, take, c.get(), min_sweep_us));
    c->findings.resize(kFindings);
    c->changes.resize(kChanges);
    c->deltas_.resize(kFindings + kKinds);
    return c;
}

size_t ecuio_live_check::bytes() const
{
    return sizeof *this + sizeof(detector) - sizeof(ecuio_check::table_store) +
           found->store().bytes() +
           findings.capacity() * sizeof(ecuio_check_finding_t) +
           changes.capacity() * sizeof(change) +
           deltas_.capacity() * sizeof(delta);
}

bool ecuio_live_check::take(const ecuio_check_finding_t& f, uint64_t term_us,
                            void* user)
{
    ecuio_live_check* c = static_cast<ecuio_live_check*>(user);
    assert(c->finding_count < c->findings.size() &&
           "a frame gave more findings than its bound");
    if (c->finding_count < c->findings.size()) {
        c->findings[c->finding_count++] = f;
    }
    if (f.kind >= kKinds || f.kind == 0 ||
        c->delta_count_ == c->deltas_.size()) {
        return true;
    }
    const bool opens = (f.flags & ECUIO_CHECK_FINDING_OPEN) != 0;
    delta& d = c->deltas_[c->delta_count_];
    d.at_us = term_us;
    d.seq = c->delta_count_++;
    d.kind = f.kind;
    d.id = f.arbitration_id;
    d.flags = f.flags &
              (ECUIO_CHECK_FINDING_WHOLE_BUS | ECUIO_CHECK_FINDING_EXTENDED);
    d.step = instant(f.kind) ? 0 : opens ? 1 : -1;
    return true;
}

void ecuio_live_check::begin(uint64_t t)
{
    change_count = 0;
    delta_count_ = 0;
    newest_us = (std::max)(newest_us, t);
    for (uint32_t k = 0; k < kKinds; ++k) {
        if (instant(k) && on_[k] != 0 && until_[k] < newest_us) {
            delta& d = deltas_[delta_count_];
            d.at_us = until_[k];
            d.seq = delta_count_++;
            d.kind = k;
            d.id = last_id_[k];
            d.flags = last_flags_[k];
            d.step = -1;
        }
    }
}

void ecuio_live_check::push(uint64_t at_us, uint32_t kind, uint32_t id,
                            uint32_t flags, bool on)
{
    for (uint32_t i = change_count; i-- > 0;) {
        change& c = changes[i];
        if (c.kind == kind) {
            if (c.at_us == at_us && (c.on != 0) != on) {
                std::copy(changes.begin() + i + 1,
                          changes.begin() + change_count, changes.begin() + i);
                --change_count;
                return;
            }
            break;
        }
    }
    if (change_count == changes.size()) {
        assert(false && "a frame changed the check terms past its bound");
        return;
    }
    change& c = changes[change_count++];
    c.at_us = at_us;
    c.kind = kind;
    c.id = id;
    c.flags = flags;
    c.on = on ? 1 : 0;
}

void ecuio_live_check::apply(const delta& d)
{
    const uint32_t k = d.kind;
    if (d.step == 0) {
        until_[k] = d.at_us + ECUIO_CHECK_INSTANT_US;
        last_id_[k] = d.id;
        last_flags_[k] = d.flags;
        if (on_[k] == 0) {
            on_[k] = 1;
            push(d.at_us, k, d.id, d.flags, true);
        }
        return;
    }
    if (instant(k)) {
        on_[k] = 0;
        push(d.at_us, k, d.id, d.flags, false);
        return;
    }
    if (d.step > 0) {
        if (open_[k]++ == 0) {
            on_[k] = 1;
            last_id_[k] = d.id;
            last_flags_[k] = d.flags;
            push(d.at_us, k, d.id, d.flags, true);
        }
    } else if (open_[k] > 0 && --open_[k] == 0) {
        on_[k] = 0;
        push(d.at_us, k, d.id, d.flags, false);
    }
}

void ecuio_live_check::end()
{
    std::sort(deltas_.begin(), deltas_.begin() + delta_count_,
              [](const delta& a, const delta& b) {
                  return a.at_us != b.at_us ? a.at_us < b.at_us : a.seq < b.seq;
              });
    for (uint32_t i = 0; i < delta_count_; ++i) {
        apply(deltas_[i]);
    }
}

void ecuio_live_check::frame(const ecuio_frame_t& f, uint64_t slept_us)
{
    begin(f.timestamp_us);
    started = true;
    (void)found->frame(newest_us, f.arbitration_id, f.flags, f.data,
                       f.data_length, slept_us);
    end();
}

void ecuio_live_check::advance(uint64_t t, uint64_t slept_us)
{
    begin(t);
    (void)found->advance(newest_us, slept_us);
    end();
}

void ecuio_live_check::restart(uint64_t t, uint64_t min_sweep_us)
{
    begin(t);
    (void)found->restart(newest_us, min_sweep_us);
    end();
}

uint32_t ecuio_live_check::truth() const
{
    uint32_t bits = 0;
    for (uint32_t k = 0; k < kKinds; ++k) {
        bits |= on_[k] != 0 ? 1u << k : 0u;
    }
    return bits;
}

void ecuio_check_published::put(const ecuio_check_summary_t& s, bool all,
                                uint64_t of)
{
    frames.store(s.frames, std::memory_order_relaxed);
    duration_us.store(s.duration_us, std::memory_order_relaxed);
    if (all) {
        ids.store(s.ids, std::memory_order_relaxed);
        flags.store(s.flags, std::memory_order_relaxed);
        for (uint32_t k = 0; k < 8; ++k) {
            counts[k].store(s.counts[k], std::memory_order_relaxed);
        }
    }
    generation.store(of, std::memory_order_release);
}

ecuio_check_summary_t ecuio_check_published::get(uint64_t current) const
{
    ecuio_check_summary_t s{};
    if (generation.load(std::memory_order_acquire) != current) {
        return s;
    }
    s.frames = frames.load(std::memory_order_relaxed);
    s.duration_us = duration_us.load(std::memory_order_relaxed);
    s.ids = ids.load(std::memory_order_relaxed);
    s.flags = flags.load(std::memory_order_relaxed);
    for (uint32_t k = 0; k < 8; ++k) {
        s.counts[k] = counts[k].load(std::memory_order_relaxed);
    }
    return s;
}
