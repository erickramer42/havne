// File/layer: tests/test_pacing.cpp | test_pacing, Qt-free, C++17
// Testing: UNIT: PacingTest (test_pacing)
//
// tests/pacing_bench.h: the request engine on a simulated clock against
// the simulated car, and the draw it takes from core/src/sim_timing.h.
// The bounds pin the engine's pacing against the model's timing, so a
// change to the floor or the rotation moves them; the car pins hold the
// model within 10% of the car's runs.

#include "pacing_bench.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// The 2026-11-03 tap's engine ECU at idle (docs/bench-sessions/2026-11-03-socketcan-car.md)
pacing::sim_timing car_idle()
{
    pacing::sim_timing t;
    t.p50_us = 3460;
    t.p99_us = 10930;
    t.fc_us = 4800;
    t.cf_us = 5300;
    return t;
}

// The 2026-11-18 car's engine ECU on the bus, its 0x22 replies
// (docs/bench-sessions/2026-11-18-pacing-car.md)
pacing::sim_timing car_1118()
{
    pacing::sim_timing t = car_idle();
    t.p50_us = 3800;
    t.p99_us = 12500;
    return t;
}

uint16_t id_of(const char* name)
{
    const ecuio_signal_set_t* set = nullptr;
    EXPECT_EQ(ecuio_profile_lookup("obd2", &set), ECUIO_OK);
    for (uint32_t i = 0; set != nullptr && i < set->count; ++i) {
        if (std::strcmp(set->defs[i].name, name) == 0) {
            return set->defs[i].id;
        }
    }
    ADD_FAILURE() << "no obd2 signal named " << name;
    return 0;
}

pacing::bench_result run(const pacing::bench_config& cfg)
{
    pacing::bench b(cfg);
    std::string why;
    EXPECT_TRUE(b.open(&why)) << why;
    return b.run();
}

pacing::bench_config one_pid(pacing::adapter kind)
{
    pacing::bench_config cfg;
    cfg.model.kind = kind;
    if (kind == pacing::adapter::socketcan) {
        cfg.model.deliver_us = 0;
    }
    cfg.timing = car_idle();
    cfg.picks = {id_of("RPM")};
    cfg.seconds = 30;
    return cfg;
}

} // namespace

pacing::bench_config one_pid_elm(const pacing::adapter_model& m)
{
    pacing::bench_config cfg = one_pid(pacing::adapter::elm327);
    cfg.model = m;
    return cfg;
}

/* The VX in ELM mode on firmware 1.1.12.447 against the simulated car on
 * the desk bus (docs/bench-sessions/2026-12-04-desk-vx-fw447.md): a
 * six-PID pack's prompt at a median 2.7 ms after its write, at the count
 * digit, with no late prompt */
TEST(PacingTest, TheVxInElmModePromptsAPackAsFirmware447Did)
{
    pacing::bench_config cfg = one_pid_elm(pacing::vx_elm_mode());
    cfg.timing = pacing::sim_timing{};
    cfg.picks.clear();
    cfg.seconds = 20;
    const pacing::bench_result r = run(cfg);
    std::vector<int64_t> p = r.pack_prompt_us;
    ASSERT_GT(p.size(), 100u);
    std::nth_element(p.begin(), p.begin() + p.size() / 2, p.end());
    const double median_ms = static_cast<double>(p[p.size() / 2]) / 1000.0;
    EXPECT_NEAR(median_ms, 2.7, 0.27);
    EXPECT_EQ(r.cuts, 0u);
}

/* The VX's old firmware, before 1.1.10.426, prompted late after a reply
 * of more than one frame: Single Frame packs end at the count digit's
 * prompt, about 2.2 values each 22 ms floor against 7.0 each 117 ms late
 * prompt */
TEST(PacingTest, OneFramePacksSpareTheVxInElmModeItsLatePrompt)
{
    pacing::bench_config cfg = one_pid_elm(pacing::vx_elm_mode());
    cfg.model.late_prompt_us = 100000;
    cfg.picks.clear();
    cfg.supported = pacing::test_car_pids();
    const pacing::bench_result whole = run(cfg);
    cfg.params.pack_frames = 1;
    const pacing::bench_result one = run(cfg);
    ASSERT_GT(whole.values_per_s(), 0.0);
    EXPECT_GT(one.values_per_s(), 1.5 * whole.values_per_s())
        << one.values_per_s() << " one-frame packs, " << whole.values_per_s()
        << " unlimited";
    EXPECT_GT(one.requests_per_s(), 4.0 * whole.requests_per_s());
    EXPECT_EQ(one.cuts, 0u);
    EXPECT_EQ(one.timeouts, 0u);
}

namespace {

ecuio_signal_def_t did_word(uint16_t id, uint32_t rx, uint16_t did,
                            const char* name)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_length = 3;
    d.mux_key = 0x620000u | did;
    d.kind = ECUIO_VALUE_UINT;
    d.byte_order = ECUIO_BYTE_ORDER_BE;
    d.start_byte = 3;
    d.bit_length = 16;
    d.scale = 1.0;
    std::snprintf(d.name, sizeof d.name, "%s", name);
    return d;
}

// Two modules' DIDs, each a word in one Single Frame, registered for the
// session and the simulated car alike (which answers each module from
// the set); the registry keeps the pointers, so static storage
struct TwoModules {
    TwoModules()
    {
        static const ecuio_signal_def_t defs[] = {
            did_word(1, 0x7E8, 0x1E1C, "Engine A"),
            did_word(2, 0x7E8, 0x1E1D, "Engine B"),
            did_word(3, 0x7EA, 0xD200, "Module A"),
            did_word(4, 0x7EA, 0xD201, "Module B"),
        };
        static const ecuio_channel_decl_t channels[] = {
            {0x7E8, 0x7E0, 0, 0, {}}, {0x7EA, 0x7E2, 0, 0, {}}};
        static ecuio_signal_set_t set{};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = 4;
        set.defs = defs;
        set.channel_count = 2;
        set.channels = channels;
        ecuio_validation_t why{};
        EXPECT_EQ(ecuio_profile_register(kName, &set, &why), ECUIO_OK)
            << "code " << why.code << " at " << why.index;
    }
    ~TwoModules() { EXPECT_EQ(ecuio_profile_unregister(kName), ECUIO_OK); }
    TwoModules(const TwoModules&) = delete;
    TwoModules& operator=(const TwoModules&) = delete;
    static constexpr const char* kName = "pacing-two";
};

// TwoModules with the engine ECU's second DID a 16-byte text, whose reply
// takes three frames
struct TwoModulesOneLong {
    TwoModulesOneLong()
    {
        static ecuio_signal_def_t defs[] = {
            did_word(1, 0x7E8, 0x1E1C, "Engine A"),
            did_word(2, 0x7E8, 0x1E1D, "Engine name"),
            did_word(3, 0x7EA, 0xD200, "Module A"),
            did_word(4, 0x7EA, 0xD201, "Module B"),
        };
        defs[1].kind = ECUIO_VALUE_TEXT;
        defs[1].bit_length = 0;
        defs[1].byte_length = 16;
        static const ecuio_channel_decl_t channels[] = {
            {0x7E8, 0x7E0, 0, 0, {}}, {0x7EA, 0x7E2, 0, 0, {}}};
        static ecuio_signal_set_t set{};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = 4;
        set.defs = defs;
        set.channel_count = 2;
        set.channels = channels;
        ecuio_validation_t why{};
        EXPECT_EQ(ecuio_profile_register(kName, &set, &why), ECUIO_OK)
            << "code " << why.code << " at " << why.index;
    }
    ~TwoModulesOneLong()
    {
        EXPECT_EQ(ecuio_profile_unregister(kName), ECUIO_OK);
    }
    TwoModulesOneLong(const TwoModulesOneLong&) = delete;
    TwoModulesOneLong& operator=(const TwoModulesOneLong&) = delete;
    static constexpr const char* kName = "pacing-two-long";
};

// The engine ECU's segmented DID (a 10-byte text, two frames) and a
// second module's one-frame DID (a byte), registered as TwoModules is
struct TwoDids {
    TwoDids()
    {
        static ecuio_signal_def_t defs[] = {
            did_word(1, 0x7E8, 0xD200, "Engine text"),
            did_word(2, 0x7E9, 0xD201, "Module byte"),
        };
        defs[0].kind = ECUIO_VALUE_TEXT;
        defs[0].bit_length = 0;
        defs[0].byte_length = 10;
        defs[1].bit_length = 8;
        static const ecuio_channel_decl_t channels[] = {
            {0x7E8, 0x7E0, 0, 0, {}}, {0x7E9, 0x7E1, 0, 0, {}}};
        static ecuio_signal_set_t set{};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = 2;
        set.defs = defs;
        set.channel_count = 2;
        set.channels = channels;
        ecuio_validation_t why{};
        EXPECT_EQ(ecuio_profile_register(kName, &set, &why), ECUIO_OK)
            << "code " << why.code << " at " << why.index;
    }
    ~TwoDids() { EXPECT_EQ(ecuio_profile_unregister(kName), ECUIO_OK); }
    TwoDids(const TwoDids&) = delete;
    TwoDids& operator=(const TwoDids&) = delete;
    static constexpr const char* kName = "pacing-two-dids";
};

// A car run's model; a J2534 one checked to be the same run with
// ?hold=0, one module's channel, which the hold leaves alone. The
// ELM327 model never reads the hold, so its rerun would prove nothing.
pacing::bench_result car_run(pacing::bench_config cfg)
{
    cfg.seconds = 60;
    const pacing::bench_result r = run(cfg);
    if (cfg.model.kind == pacing::adapter::j2534) {
        cfg.model.hold = false;
        const pacing::bench_result plain = run(cfg);
        EXPECT_EQ(r.sent_us, plain.sent_us) << "the hold acted on one module";
    }
    EXPECT_EQ(r.timeouts, 0u);
    return r;
}

// The car's figure, replies a second, and the model's within a share of
// it, 10% unless a case says why
void near_the_car(const pacing::bench_result& r, double car,
                  double within = 0.1)
{
    EXPECT_NEAR(r.requests_per_s(), car, within * car)
        << r.requests_per_s() << " a second against the car's " << car;
}

pacing::bench_config the_car(pacing::adapter_model model)
{
    pacing::bench_config cfg = one_pid(model.kind);
    cfg.model = model;
    cfg.timing = car_1118();
    cfg.picks.clear();
    cfg.supported = pacing::test_car_pids();
    return cfg;
}

} // namespace

/* docs/bench-sessions/2026-11-18-pacing-car.md's D1 and D3, and T6
 * (2026-11-30): slowest P50 318 ms over ELM, 311 over J2534. D4 (?gap=0)
 * has no pin: the model's reply timing doesn't follow the pace */
TEST(PacingTest, PackedRunsKeepTheCarsPaceAndTiers)
{
    /* at 10% a character or command time a step off (6% each) would pass */
    near_the_car(car_run(the_car(pacing::elm327_bluetooth())), 40.9, 0.05);
    const pacing::bench_result j2534 = car_run(the_car({}));
    near_the_car(j2534, 58.7);
    const pacing::bench_result elm = car_run(the_car(pacing::vx_elm_mode()));
    near_the_car(elm, 46.9);
    for (const pacing::bench_result* r : {&j2534, &elm}) {
        const auto worst = cli::summary_figures(r->tally, {}).worst_p50_us;
        EXPECT_NEAR(worst * r->requests_per_s() / 1e6, 15.0, 1.5) << worst;
    }
}

/* D11, two modules through the VX with ?hold=0, as the car ran it: the
 * engine ECU's segmented DID and a second module's one-frame DID, Known
 * Issue #42's loss under lost_under_segments. The car: 0x7E8 answered
 * 83.7 a second; 0x7E9 asked 18.0 and answered 0.551 of them. The model
 * gives one timing to every module, where the car's second module
 * answered faster than the engine ECU, so the model's replies land under
 * the segments more often: its share runs about 10 points under the
 * car's, pinned within 0.15. With the knob off nothing is lost */
TEST(PacingTest, TwoModulesThroughTheVxLoseAsTheCarDid)
{
    const TwoDids profile;
    pacing::bench_config cfg = one_pid(pacing::adapter::j2534);
    cfg.timing = car_1118();
    cfg.profile = TwoDids::kName;
    cfg.picks.clear();
    cfg.seconds = 60;
    cfg.model.hold = false;
    const pacing::bench_result clean = run(cfg);
    EXPECT_EQ(clean.lost + clean.timeouts, 0u);

    cfg.model.lost_under_segments = true;
    const pacing::bench_result r = run(cfg);
    const double engine = static_cast<double>(r.answered[0]) / 60.0;
    const double asked = static_cast<double>(r.asked[1]) / 60.0;
    const double share =
        static_cast<double>(r.answered[1]) / static_cast<double>(r.asked[1]);
    EXPECT_NEAR(engine, 83.7, 8.37);
    EXPECT_NEAR(asked, 18.0, 1.8);
    EXPECT_NEAR(share, 0.551, 0.15);
    EXPECT_GT(r.lost, 0u);
    /* each loss is a wait run out, the last perhaps after the run's end */
    EXPECT_LE(r.timeouts, r.lost);
    EXPECT_GE(r.timeouts + 1, r.lost);
}

TEST(PacingTest, TheHoldsPredictionForTwoModulesThroughTheVx)
{
    {
        SCOPED_TRACE("the holds prediction for two modules through the vx");
        const TwoDids profile;
        pacing::bench_config cfg = one_pid(pacing::adapter::j2534);
        cfg.profile = TwoDids::kName;
        cfg.picks.clear();
        cfg.seconds = 60;
        cfg.model.lost_under_segments = true;
        const pacing::bench_result held = run(cfg);
        cfg.model.hold = false;
        const pacing::bench_result plain = run(cfg);
        EXPECT_EQ(held.lost, 0u);
        EXPECT_GT(static_cast<double>(held.answered[1]),
                  0.99 * static_cast<double>(held.asked[1]));
        const double kept = static_cast<double>(held.answered[0]) /
                            static_cast<double>(plain.answered[0]);
        EXPECT_GT(kept, 0.55);
        EXPECT_LT(kept, 0.75);
    }
    {
        SCOPED_TRACE("the hold takes turns between two modules");
        const TwoDids profile;
        pacing::bench_config cfg = one_pid(pacing::adapter::j2534);
        cfg.profile = TwoDids::kName;
        cfg.picks.clear();
        cfg.seconds = 60;
        cfg.model.lost_under_segments = true;
        const pacing::bench_result held = run(cfg);
        cfg.model.hold = false;
        const pacing::bench_result plain = run(cfg);
        EXPECT_EQ(held.lost, 0u);
        EXPECT_GE(static_cast<double>(held.answered[1]),
                  4.0 * static_cast<double>(plain.answered[1]))
            << held.answered[1] << " held, " << plain.answered[1]
            << " with ?hold=0";

        ASSERT_EQ(held.sent_chan.size(), held.sent_us.size());
        ASSERT_FALSE(held.sent_us.empty());
        const int64_t from = held.sent_us.front();
        std::vector<uint32_t> asked(static_cast<size_t>(cfg.seconds), 0u);
        for (size_t i = 0; i < held.sent_us.size(); ++i) {
            const auto s =
                static_cast<size_t>((held.sent_us[i] - from) / 1000000);
            if (s < asked.size()) {
                asked[s] |= 1u << held.sent_chan[i];
            }
        }
        for (size_t s = 0; s + 1 < asked.size(); ++s) {
            EXPECT_EQ(asked[s], 3u) << "second " << s;
        }
    }
}

TEST(PacingTest, J2534TakesTurnsAroundALongReplyByDefault)
{
    {
        SCOPED_TRACE("the hold changes nothing without a segmented reply");
        const TwoModules profile;
        pacing::bench_config cfg = one_pid(pacing::adapter::j2534);
        cfg.profile = TwoModules::kName;
        cfg.params.identify = false;
        cfg.params.diagnose = false;
        cfg.picks.clear();
        cfg.model.lost_under_segments = true;
        const pacing::bench_result held = run(cfg);
        cfg.model.hold = false;
        const pacing::bench_result plain = run(cfg);
        ASSERT_GT(held.sent_us.size(), 1000u);
        EXPECT_EQ(held.sent_us, plain.sent_us);
        EXPECT_EQ(held.sent_chan, plain.sent_chan);
        EXPECT_EQ(held.lost + plain.lost, 0u);
        EXPECT_EQ(held.timeouts + plain.timeouts, 0u);
    }
    {
        SCOPED_TRACE("j2534 takes turns around a long reply by default");
        const TwoModulesOneLong profile;
        pacing::bench_config cfg = one_pid(pacing::adapter::j2534);
        cfg.profile = TwoModulesOneLong::kName;
        cfg.params.identify = false;
        cfg.params.diagnose = false;
        cfg.picks.clear();
        const pacing::bench_result held = run(cfg);
        cfg.model.hold = false;
        const pacing::bench_result plain = run(cfg);
        const cli::SummaryFigures f = cli::summary_figures(held.tally, {});
        EXPECT_EQ(f.signals, 4u);
        EXPECT_EQ(held.timeouts + plain.timeouts, 0u);
        ASSERT_GT(plain.requests_per_s(), 0.0);
        EXPECT_LT(held.requests_per_s(), 0.75 * plain.requests_per_s())
            << held.requests_per_s() << " held, " << plain.requests_per_s()
            << " with ?hold=0";
    }
}

TEST(PacingTest, AnElm327TakesBackAPendedDid)
{
    pacing::bench_config cfg = one_pid_elm(pacing::elm327_bluetooth());
    cfg.profile = "uds-generic&did=7E9:D101:u8";
    cfg.sim_keys = "modules=2&faults=pending:1@7E9";
    cfg.params.identify = false;
    cfg.params.diagnose = false;
    cfg.picks.clear();
    cfg.seconds = 10;
    const pacing::bench_result r = run(cfg);
    ASSERT_GE(r.sent_us.size(), 2u);
    EXPECT_LT(r.sent_us[1] - r.sent_us[0], 100000)
        << "the pended DID waited " << (r.sent_us[1] - r.sent_us[0]) << " us";
}

TEST(PacingTest, TheDrawIsTheSimulatedCarsOwn)
{
    {
        SCOPED_TRACE("the draw is the simulated cars own");
        EXPECT_DOUBLE_EQ(pacing::inverse_normal(0.5), 0.0);
        EXPECT_NEAR(pacing::inverse_normal(0.75), 0.6744897501960817, 1e-14);
        EXPECT_NEAR(pacing::inverse_normal(0.9), 1.2815515655446004, 1e-14);
        EXPECT_NEAR(pacing::inverse_normal(0.975), 1.959963984540054, 1e-14);
        EXPECT_NEAR(pacing::inverse_normal(0.99), 2.326347874040841, 1e-14);
        EXPECT_NEAR(pacing::inverse_normal(1e-10), -6.361340902404056, 1e-12);
        EXPECT_NEAR(pacing::inverse_normal(1e-300), -37.0471, 1e-3);

        const pacing::sim_timing t = car_idle();
        auto a = pacing::sim_timing_rng(t.seed, 0x7E8);
        auto b = pacing::sim_timing_rng(t.seed, 0x7E8);
        auto other = pacing::sim_timing_rng(t.seed, 0x7E9);
        const int64_t first = pacing::sim_timing_draw(t, a);
        EXPECT_EQ(first, pacing::sim_timing_draw(t, b));
        EXPECT_NE(first, pacing::sim_timing_draw(t, other));

        std::vector<int64_t> d;
        auto rng = pacing::sim_timing_rng(t.seed, 0x7E8);
        for (int i = 0; i < 20000; ++i) {
            d.push_back(pacing::sim_timing_draw(t, rng));
        }
        std::sort(d.begin(), d.end());
        EXPECT_NEAR(static_cast<double>(d[10000]), 3460.0, 3460.0 * 0.03);
        EXPECT_NEAR(static_cast<double>(d[19800]), 10930.0, 10930.0 * 0.06);

        pacing::sim_timing none;
        auto r = pacing::sim_timing_rng(none.seed, 0x7E8);
        EXPECT_EQ(pacing::sim_timing_draw(none, r), 0);

        pacing::sim_timing wide;
        wide.p50_us = 1;
        wide.p99_us = 10000000;
        auto w = pacing::sim_timing_rng(wide.seed, 0x7E8);
        int64_t most = 0;
        for (int i = 0; i < 20000; ++i) {
            most = std::max(most, pacing::sim_timing_draw(wide, w));
        }
        EXPECT_EQ(most, 60000000);
    }
    {
        SCOPED_TRACE("the draws fixed vectors");
        const pacing::sim_timing t = car_idle();
        auto rng = pacing::sim_timing_rng(1, 0x7E8);
        std::vector<int64_t> got;
        for (int i = 0; i < 5; ++i) {
            got.push_back(pacing::sim_timing_draw(t, rng));
        }
        EXPECT_EQ(got, (std::vector<int64_t>{6352, 6622, 2326, 1854, 2248}));

        const auto five = [&t](uint64_t seed, uint32_t reply_id) {
            auto g = pacing::sim_timing_rng(seed, reply_id);
            std::vector<int64_t> v;
            for (int i = 0; i < 5; ++i) {
                v.push_back(pacing::sim_timing_draw(t, g));
            }
            return v;
        };
        EXPECT_EQ(five(1, 0x7E9),
                  (std::vector<int64_t>{7344, 1638, 2645, 4478, 2293}));
        EXPECT_EQ(five(7, 0x7E8),
                  (std::vector<int64_t>{2689, 6248, 4034, 5173, 2489}));
    }
}

