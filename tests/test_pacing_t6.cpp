#include "pacing_cases.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {
using namespace pacing_cases;

struct module_rows {
    uint32_t rx;
    uint16_t rows;
    uint16_t text;
};

Registered car_of(const char* name, const std::vector<module_rows>& modules)
{
    std::vector<ecuio_signal_def_t> defs;
    std::vector<uint32_t> rx;
    for (const module_rows& m : modules) {
        rx.push_back(m.rx);
        for (uint16_t k = 0; k < m.rows; ++k) {
            const auto id = static_cast<uint16_t>(defs.size() + 1);
            defs.push_back(did_word(id, m.rx, static_cast<uint16_t>(0xD200 + k),
                                    nullptr, m.text));
        }
    }
    return Registered(name, defs, rx);
}

pacing::sim_timing replies_at(int64_t p50_us, int64_t p99_us)
{
    pacing::sim_timing t = pacing::car_idle();
    t.p50_us = p50_us;
    t.p99_us = p99_us;
    return t;
}

double answered_per_s(const Registered& car, pacing::adapter_model model,
                      int64_t gap_ms, size_t summed)
{
    pacing::bench_config cfg;
    cfg.profile = car.name();
    cfg.model = model;
    cfg.params.gap_us = gap_ms < 0 ? -1 : gap_ms * 1000;
    cfg.timing = pacing::car_1118();
    cfg.module_timing = {{0x728, replies_at(12500, 20000)},
                         {0x768, replies_at(19500, 26000)}};
    cfg.seconds = 60;
    const pacing::bench_result r = run(cfg);
    EXPECT_EQ(r.timeouts, 0u);
    double sum = 0.0;
    for (size_t c = 0; c < summed && c < r.answered.size(); ++c) {
        sum += static_cast<double>(r.answered[c]) / 60.0;
    }
    return sum;
}

void near_the_car(double model, double car, const char* row)
{
    EXPECT_NEAR(model, car, 0.1 * car)
        << row << ": " << model << " against " << car;
}
}

TEST(PacingTest, TheCarsT6RowsThroughTheVx)
{
    const pacing::adapter_model vx;
    const Registered p3 =
        car_of("pacing-t6-p3",
               {{0x7E8, 41, 0}, {0x7E9, 41, 0}, {0x728, 2, 0}, {0x768, 2, 0}});
    near_the_car(answered_per_s(p3, vx, -1, 2), 234.6, "P3, the heavy pair");
    near_the_car(answered_per_s(p3, vx, -1, 4), 352.5, "P3, all four");
    const Registered s1 =
        car_of("pacing-t6-s1", {{0x7E8, 9, 7}, {0x7E9, 3, 7}});
    near_the_car(answered_per_s(s1, vx, -1, 2), 87.7, "S1 with the hold");
}

TEST(PacingTest, TheCarsT6RowsThroughTheMxPlus)
{
    const pacing::adapter_model mx = pacing::elm327_bluetooth();
    const Registered p2 = car_of("pacing-t6-p2", {{0x7E8, 41, 0}});
    near_the_car(answered_per_s(p2, mx, -1, 1), 42.6, "P2");
    near_the_car(answered_per_s(p2, mx, 0, 1), 85.6, "P2 at gap=0");
    const Registered k1 = car_of("pacing-t6-k1", {{0x7E8, 1, 14}});
    near_the_car(answered_per_s(k1, mx, -1, 1), 12.6, "K1, no count digit");
}
