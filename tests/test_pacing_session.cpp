#include "pacing_cases.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace pacing_cases;

uint32_t rx_of(uint32_t m)
{
    return m < 8 ? 0x7E8 + m : 0x608 + 0x10 * (m - 8);
}

Registered car_of(uint32_t n, int rows)
{
    std::vector<ecuio_signal_def_t> defs;
    std::vector<uint32_t> rx;
    uint16_t id = 1;
    for (uint32_t m = 0; m < n; ++m) {
        rx.push_back(rx_of(m));
        for (int k = 0; k < rows; ++k) {
            defs.push_back(
                did_word(id++, rx_of(m), static_cast<uint16_t>(0x1000 + k)));
        }
    }
    return Registered("pacing-session-" + std::to_string(n), defs, rx);
}

pacing::bench_config config(const Registered& car, uint32_t n, int rows,
                            uint32_t keepalive_ms, bool pick_first = false)
{
    pacing::bench_config cfg;
    cfg.profile = "uds-generic&did=";
    for (uint32_t m = 0; m < n; ++m) {
        for (int k = 0; k < rows; ++k) {
            char key[24];
            std::snprintf(key, sizeof key, "%s%03X:%04X:u16",
                          (m == 0 && k == 0) ? "" : ",", rx_of(m), 0x1000 + k);
            cfg.profile += key;
        }
    }
    cfg.sim_keys = "profile=" + car.name() + "&sessions=1";
    cfg.model = pacing::elm327_bluetooth();
    cfg.timing = pacing::car_idle();
    cfg.params.identify = false;
    cfg.params.diagnose = false;
    if (keepalive_ms != 0) {
        cfg.params.session = ECUIO_SESSION_EXTENDED;
        cfg.params.keepalive_ms = keepalive_ms;
    }
    cfg.seconds = 70;
    cfg.settle_s = 15;
    for (int k = 0; pick_first && k < rows; ++k) {
        cfg.picks.push_back(
            static_cast<uint16_t>(ECUIO_UDS_GENERIC_SIG_ID_BASE + k));
    }
    return cfg;
}

std::vector<uint16_t> ids(uint32_t count)
{
    std::vector<uint16_t> out;
    for (uint32_t i = 0; i < count; ++i) {
        out.push_back(static_cast<uint16_t>(ECUIO_UDS_GENERIC_SIG_ID_BASE + i));
    }
    return out;
}

uint64_t keepalives(const pacing::bench_result& r)
{
    const int64_t from = static_cast<int64_t>(r.tally.from_us());
    uint64_t n = 0;
    for (size_t k = 0; k < r.sent_us.size(); ++k) {
        n += r.sent_us[k] >= from && r.sent_sid[k] == 0x3E ? 1 : 0;
    }
    return n;
}

void expect_every_session_kept(const pacing::bench_result& r, uint32_t n)
{
    ASSERT_EQ(r.support.size(), n);
    for (uint32_t c = 0; c < n; ++c) {
        EXPECT_EQ(r.support[c].session_state, ECUIO_SESSION_STATE_ENTERED)
            << "module " << c;
        EXPECT_GE(r.support[c].session_entries, 1u) << "module " << c;
        EXPECT_EQ(r.support[c].session_lost, 0u) << "module " << c;
    }
}
} // namespace

TEST(PacingTest, FourteenModulesInTheSessionKeepTheirLapThroughTheMxPlus)
{
    {
        SCOPED_TRACE("a session is entered on each of six modules");
        const Registered car = car_of(6, 4);
        const pacing::bench_result r = run(
            config(car, 6, 4,
                   static_cast<uint32_t>(ECUIO_ENGINE_KEEPALIVE_US / 1000)));
        EXPECT_EQ(seen_of(r, ids(24)).answered, 24u);
        expect_every_session_kept(r, 6);
    }
    {
        SCOPED_TRACE("fourteen modules in the session keep their lap through "
                     "the mx plus");
        const Registered car = car_of(14, 4);
        const seen alone = seen_of(run(config(car, 14, 4, 0)), ids(56));
        const pacing::bench_result r = run(config(car, 14, 4, 500));
        const seen s = seen_of(r, ids(56));
        EXPECT_EQ(s.answered, 56u);
        EXPECT_LT(s.high_p50, 1.1 * alone.high_p50)
            << s.high_p50 << " ms against " << alone.high_p50 << " alone";
        EXPECT_LT(s.worst, 1.25 * alone.worst)
            << s.worst << " ms against " << alone.worst << " alone";
        EXPECT_EQ(keepalives(r), 0u);
        expect_every_session_kept(r, 14);
    }
    {
        SCOPED_TRACE("a pick beside thirteen modules in the session keeps its "
                     "pace through the mx plus");
        const Registered car = car_of(14, 4);
        const seen alone = seen_of(run(config(car, 14, 4, 0, true)), ids(4));
        const pacing::bench_result r = run(config(car, 14, 4, 500, true));
        const seen s = seen_of(r, ids(4));
        EXPECT_EQ(s.answered, 4u);
        EXPECT_LT(s.high_p50, 1.25 * alone.high_p50)
            << s.high_p50 << " ms against " << alone.high_p50 << " alone";
        expect_every_session_kept(r, 14);
    }
}
