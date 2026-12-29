#include "pacing_cases.h"

#include <gtest/gtest.h>

#include <string>
#include <utility>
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
                      int64_t gap_ms, size_t summed,
                      uint64_t* timeouts = nullptr)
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
    if (timeouts != nullptr) {
        *timeouts = r.timeouts;
    } else {
        EXPECT_EQ(r.timeouts, 0u);
    }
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
    pacing::adapter_model unheld = vx;
    unheld.hold = false;
    unheld.lost_under_segments = true;
    uint64_t timeouts = 0;
    near_the_car(answered_per_s(s1, unheld, -1, 2, &timeouts), 86.6,
                 "S1 with ?hold=0");
    EXPECT_NEAR(static_cast<double>(timeouts) / 60.0, 628.0 / 70.0, 1.5)
        << "a segmented reply under another module's gets no flow control";
}

TEST(PacingTest, TheVxsDefaultPackOfTwoFramesOnTheCar)
{
    pacing::bench_config cfg;
    cfg.timing = pacing::car_1118();
    cfg.supported = pacing::test_car_pids();
    cfg.one_byte = {0x06, 0x07, 0x09};
    cfg.seconds = 60;
    const pacing::bench_result two = run(cfg);
    cfg.params.pack_frames = ECUIO_REQUEST_PACK_FRAMES_MAX;
    const pacing::bench_result whole = run(cfg);
    near_the_car(two.requests_per_s(), 85.5, "P1-VX-pf2, requests");
    near_the_car(two.values_per_s(), 410.3, "P1-VX-pf2, values");
    near_the_car(whole.values_per_s(), 392.2, "P1-VX, values");
    EXPECT_GT(two.values_per_s(), whole.values_per_s());
    EXPECT_EQ(two.timeouts + whole.timeouts, 0u);
}

TEST(PacingTest, AReadSlowerThanTheIdentitySweepGetsEveryOtherTurn)
{
    const Registered car("pacing-t6-k1-period",
                         {did_word(1, 0x7E8, 0xF190, nullptr, 17)}, {0x7E8});
    const std::pair<int64_t, double> rows[] = {
        {2000, 4106.9}, {3000, 6207.5}, {4000, 8226.4}, {4500, 9235.0}};
    for (const auto& [period_ms, car_p50_ms] : rows) {
        pacing::bench_config cfg;
        cfg.profile = "uds-generic&did=7E8:F190";
        cfg.sim_keys = "profile=" + car.name() + "&sessions=1";
        cfg.model = pacing::elm327_bluetooth();
        cfg.timing = pacing::car_1118();
        cfg.params.session = ECUIO_SESSION_EXTENDED;
        cfg.params.gap_us = period_ms * 1000;
        cfg.seconds = 60;
        const pacing::bench_result r = run(cfg);
        const seen s = seen_of(r, uds_ids(1));
        EXPECT_EQ(r.timeouts, 0u);
        near_the_car(s.high_p50, car_p50_ms, "K1's F190 interval");
    }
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
