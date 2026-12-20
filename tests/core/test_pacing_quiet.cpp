#include "pacing_cases.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {
using namespace pacing_cases;

pacing::adapter_model the_vx()
{
    pacing::adapter_model m;
    m.lost_under_segments = true;
    return m;
}

struct module {
    uint32_t rx = 0x7E8;
    int words = 0;
    int texts = 0;
};

module words(uint32_t rx, int n)
{
    module m;
    m.rx = rx;
    m.words = n;
    return m;
}

std::vector<module> absent(uint32_t first, int n)
{
    std::vector<module> mods;
    for (int i = 0; i < n; ++i) {
        mods.push_back(words(first + 0x10u * static_cast<uint32_t>(i), 4));
    }
    return mods;
}

std::vector<module> joined(std::vector<module> a, const std::vector<module>& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

std::vector<ecuio_signal_def_t> defs_of(const std::vector<module>& mods)
{
    std::vector<ecuio_signal_def_t> defs;
    uint16_t id = 1;
    for (const module& m : mods) {
        for (int k = 0; k < m.words; ++k) {
            defs.push_back(
                did_word(id++, m.rx, static_cast<uint16_t>(0x1000 + k)));
        }
        for (int k = 0; k < m.texts; ++k) {
            defs.push_back(did_word(
                id++, m.rx, static_cast<uint16_t>(0x1400 + k), nullptr, 16));
        }
    }
    return defs;
}

std::vector<uint32_t> rx_of(const std::vector<module>& mods)
{
    std::vector<uint32_t> rx;
    for (const module& m : mods) {
        rx.push_back(m.rx);
    }
    return rx;
}

struct Car {
    Car(const std::vector<module>& present, const std::vector<module>& gone)
        : session("pacing-quiet", defs_of(joined(present, gone)),
                  rx_of(joined(present, gone))),
          car("pacing-quiet-car", defs_of(present), rx_of(present))
    {}
    pacing::bench_config config(const pacing::adapter_model& model) const
    {
        pacing::bench_config cfg;
        cfg.profile = session.name();
        cfg.sim_keys = "profile=" + car.name();
        cfg.model = model;
        cfg.timing = pacing::car_idle();
        cfg.params.identify = false;
        cfg.params.diagnose = false;
        cfg.seconds = 70;
        cfg.settle_s = 15;
        return cfg;
    }
    Registered session;
    Registered car;
};

struct pace {
    size_t answered = 0;
    double p50 = 0.0;
};

pace texts_pace(const pacing::bench_result& r, const Registered& set)
{
    pace p;
    std::vector<double> p50s;
    for (const ecuio_signal_def_t& d : set.defs()) {
        const cli::SignalTally* t = r.tally.tally_of(d.id);
        if (d.kind == ECUIO_VALUE_TEXT && t != nullptr && t->intervals > 0) {
            p50s.push_back(static_cast<double>(cli::interval_at(*t, 0.5)));
        }
    }
    p.answered = p50s.size();
    if (!p50s.empty()) {
        std::sort(p50s.begin(), p50s.end());
        p.p50 = p50s[p50s.size() / 2] / 1000.0;
    }
    return p;
}
} // namespace

TEST(PacingTest, TheHoldsSegmentedRowsKeepTheirPaceBesideAbsentOnes)
{
    module engine;
    engine.rx = 0x7E8;
    engine.texts = 20;
    const std::vector<module> present = {engine, words(0x7E9, 4)};
    const auto texts = [&](int gone) {
        const Car car(present, absent(0x508, gone));
        pacing::bench_config cfg = car.config(the_vx());
        cfg.settle_s = 30;
        return texts_pace(run(cfg), car.session);
    };
    const pace none = texts(0);
    ASSERT_EQ(none.answered, 20u);
    for (int gone : {1, 4, 14}) {
        const pace beside = texts(gone);
        EXPECT_EQ(beside.answered, 20u) << gone << " absent";
        EXPECT_LE(beside.p50, 1.1 * none.p50)
            << gone << " absent: P50 " << beside.p50 << " ms against "
            << none.p50 << " with none";
    }
}
