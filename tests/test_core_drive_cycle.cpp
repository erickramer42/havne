// File/layer: tests/test_core_drive_cycle.cpp | GTest, UNIT tier, headless CI job
// Testing: UNIT: CoreTest (test_core)

#include "core_test_support.h"

using namespace core_test;

// ---------------------------------------------------------------------------
// Mock drive cycle: stepped deterministically, no worker, no wall clock
// ---------------------------------------------------------------------------

namespace {

constexpr int kPhaseCount = static_cast<int>(Phase::Cooldown) + 1;

struct PhaseStats {
    uint32_t ticks = 0;
    float entry_rpm = 0.0f;    /* after the phase's first tick */
    float entry_kmh = 0.0f;
    float min_rpm = 1e9f;
    float peak_rpm = 0.0f;
    float peak_kmh = 0.0f;
    float peak_coolant = -100.0f;
    float peak_iat = -100.0f;
    float peak_oil = -100.0f;
    int max_gear = 0;
};

struct LoopRun {
    PhaseStats phase[kPhaseCount];
    std::vector<Phase> order;  /* phases in visit order */
    bool closed = false;       /* looped back to KeyOn */
    DriveCycle end;
};

} // namespace

TEST(CoreTest, MockDriveCycleLaterLoopsRunAtOperatingTemperature)
{
    /* Only the first loop starts cold; each later one picks up where the
     * last ended. The first loop's runs stay on a cold engine. From the
     * third the coolant holds the thermostat's range, and by the last
     * loop here it climbs past 210 F at WOT until the fan cuts in, with
     * the oil built up to 226-243 F. */
    constexpr uint32_t kLoops = 6;
    struct Range {
        float lo = 1e9f, hi = -1e9f;
        void add(float v)
        {
            lo = std::fmin(lo, v);
            hi = std::fmax(hi, v);
        }
    };
    Range coolant[kLoops];
    Range oil[kLoops];
    bool restarted_cold = false;

    /* The cold first loop */
    float first_pull2_coolant = -1e9f;
    float first_end_coolant = 0.0f, first_end_oil = 0.0f;

    /* The hot last loop: coolant at cruise and at WOT (the pulls, their
     * limiters and the quarter mile), the fan, and the oil across the
     * quarter mile and the stop after it */
    Range hot_cruise_coolant, hot_wot_coolant, hot_drag_oil;
    float hot_drag_oil_entry = 0.0f;
    bool hot_fan = false;
    float hot_end_coolant = 0.0f, hot_end_oil = 0.0f;

    DriveCycle dc;
    while (dc.loops < kLoops && dc.tick < ecuio_mock::ticks_for(1200.0f)) {
        dc.step();
        if (dc.loops >= kLoops) {
            break;
        }
        const uint32_t i = dc.loops;
        coolant[i].add(dc.coolant_c);
        oil[i].add(dc.oil_c);
        restarted_cold = restarted_cold || (i > 0 && dc.phase == Phase::WarmUp);
        if (i == 0) {
            if (dc.phase == Phase::Pull2nd) {
                first_pull2_coolant =
                    std::fmax(first_pull2_coolant, dc.coolant_c);
            }
            first_end_coolant = dc.coolant_c;
            first_end_oil = dc.oil_c;
        } else if (i == kLoops - 1) {
            const Phase p = dc.phase;
            if (p == Phase::Cruise4th) {
                hot_cruise_coolant.add(dc.coolant_c);
            }
            if (p == Phase::Pull2nd || p == Phase::Limiter2nd ||
                p == Phase::Pull3rd || p == Phase::Limiter3rd ||
                p == Phase::DragRun) {
                hot_wot_coolant.add(dc.coolant_c);
            }
            if (p == Phase::DragRun || p == Phase::Shutdown) {
                if (hot_drag_oil.hi < -1e8f) {
                    hot_drag_oil_entry = dc.oil_c;
                }
                hot_drag_oil.add(dc.oil_c);
            }
            hot_fan = hot_fan || dc.fan_on;
            hot_end_coolant = dc.coolant_c;
            hot_end_oil = dc.oil_c;
        }
    }
    ASSERT_EQ(dc.loops, kLoops) << "six loops never completed";
    EXPECT_FALSE(restarted_cold) << "a later loop ran the cold start";

    /* Cold first loop: the thermostat never opens, and the oil trails
     * the coolant as the sump's mass warms */
    EXPECT_LT(first_pull2_coolant, 40.0f);
    EXPECT_LT(coolant[0].hi, ecuio_mock::kThermostatOpenC);
    EXPECT_LT(first_end_oil, first_end_coolant);

    /* From the third loop on, the coolant never falls below the
     * thermostat's range */
    for (uint32_t i = 2; i < kLoops; ++i) {
        EXPECT_GE(coolant[i].lo, 85.0f) << "loop " << i + 1;
    }

    /* Hot: the thermostat holds the cruise, the radiator can't keep up
     * at WOT, and the fan cuts in */
    EXPECT_GE(hot_cruise_coolant.lo, 85.0f);
    EXPECT_LE(hot_cruise_coolant.hi, 97.0f);
    EXPECT_GE(hot_wot_coolant.hi, 100.0f) << "the radiator kept up at WOT";
    EXPECT_LE(hot_wot_coolant.hi, 105.0f);
    EXPECT_TRUE(hot_fan) << "the fan never cut in";
    EXPECT_GE(oil[kLoops - 1].lo, 100.0f);
    EXPECT_GE(oil[kLoops - 1].hi, 112.0f);
    EXPECT_LE(oil[kLoops - 1].hi, 125.0f);
    /* The sump's mass: a quarter mile moves the oil several degrees, not
     * the coolant's swing */
    EXPECT_GE(hot_drag_oil.hi - hot_drag_oil_entry, 2.0f);
    EXPECT_LE(hot_drag_oil.hi - hot_drag_oil_entry, 9.0f);
    EXPECT_GT(hot_end_oil, hot_end_coolant)
        << "the oil cooled below the coolant";
}

TEST(CoreTest, MockDriveCycleEveryTickRoundTripsThroughTheMockSet)
{
    /* Three loops: the cold first one, the one that warms through the
     * thermostat, and a hot one. Every tick goes through the real
     * encoder and decoder. A value the wire can't carry would clamp in
     * the encoder and show up as a large error. */
    const ecuio_signal_set_t* set = ecuio_mock_signal_set();
    ASSERT_NE(set, nullptr);

    /* Per-signal accumulators, indexed like set->defs. */
    constexpr uint32_t kMaxDefs = 16;
    ASSERT_LE(set->count, kMaxDefs);
    double worst_err[kMaxDefs] = {};
    double lo[kMaxDefs];
    double hi[kMaxDefs];
    for (uint32_t i = 0; i < kMaxDefs; ++i) {
        lo[i] = 1e9;
        hi[i] = -1e9;
    }

    DriveCycle dc;
    uint32_t steps = 0;
    double boost_lo = 1e9, boost_hi = -1e9;
    while (dc.loops < 3 && steps < ecuio_mock::ticks_for(1200.0f)) {
        dc.step();
        ++steps;
        uint8_t payload[ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN];
        ecuio_mock::encode_payload(dc, payload);

        double map = 0.0, baro = 0.0;
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& def = set->defs[i];
            if (def.flags & ECUIO_DEF_FLAG_COMPUTED) {
                continue; /* boost: from the two below */
            }
            double val = 0.0;
            ASSERT_EQ(ecuio_decode_signal(&def, payload, ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN, &val), 0)
                << def.name << " at tick " << steps;
            double phys = 0.0;
            switch (def.id) {
            case ECUIO_MOCK_SIG_RPM_ID:       phys = dc.rpm; break;
            case ECUIO_MOCK_SIG_COOLANT_ID:   phys = dc.coolant_c; break;
            case ECUIO_MOCK_SIG_SPEED_ID:     phys = dc.speed_kmh; break;
            case ECUIO_MOCK_SIG_THROTTLE_ID: phys = dc.throttle_pct; break;
            case ECUIO_MOCK_SIG_IAT_ID:       phys = dc.iat_c; break;
            case ECUIO_MOCK_SIG_LOAD_ID:      phys = dc.load_pct; break;
            case ECUIO_MOCK_SIG_MAF_ID:       phys = dc.maf_gs; break;
            case ECUIO_MOCK_SIG_OIL_ID:       phys = dc.oil_c; break;
            case ECUIO_MOCK_SIG_LAMBDA_ID:    phys = dc.lambda; break;
            case ECUIO_MOCK_SIG_MAP_ID:
                phys = dc.map_kpa;
                map = val;
                break;
            case ECUIO_MOCK_SIG_BARO_ID:
                phys = dc.baro_kpa;
                baro = val;
                break;
            case ECUIO_MOCK_SIG_BATTERY_V_ID:
                phys = dc.battery_v;
                break;
            default: FAIL() << "unknown signal id in mock set: " << def.id;
            }
            worst_err[i] = std::fmax(worst_err[i], std::fabs(val - phys));
            lo[i] = std::fmin(lo[i], val);
            hi[i] = std::fmax(hi[i], val);
        }
        /* Boost as the wire's two whole kPa give it */
        boost_lo = std::fmin(boost_lo, map - baro);
        boost_hi = std::fmax(boost_hi, map - baro);
    }
    ASSERT_EQ(dc.loops, 3u) << "three loops never completed";
    EXPECT_GE(boost_lo, kMockBoostMin);
    EXPECT_LE(boost_hi, kMockBoostMax);

    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t& def = set->defs[i];
        if (def.flags & ECUIO_DEF_FLAG_COMPUTED) {
            continue;
        }
        /* Half an LSB of each signal's scale, plus float slack */
        const double tol = 0.5 * std::fabs(def.scale) + 0.01;
        EXPECT_LE(worst_err[i], tol) << def.name << " lost precision or clamped";
        /* Every value the cycle sends inside the def's range, which a
         * gauge's default scale starts from (ADR-0057) */
        double range_lo = 0.0;
        double range_hi = 0.0;
        ASSERT_EQ(ecuio_def_range(&def, &range_lo, &range_hi), ECUIO_DECODE_OK)
            << def.name;
        EXPECT_GE(lo[i], range_lo) << def.name;
        EXPECT_LE(hi[i], range_hi) << def.name;

        switch (def.id) {
        case ECUIO_MOCK_SIG_RPM_ID:
            EXPECT_GE(lo[i], kMockRpmMin);     EXPECT_LE(hi[i], kMockRpmMax); break;
        case ECUIO_MOCK_SIG_COOLANT_ID:
            EXPECT_GE(lo[i], kMockCoolantMin); EXPECT_LE(hi[i], kMockCoolantMax); break;
        case ECUIO_MOCK_SIG_SPEED_ID:
            EXPECT_GE(lo[i], 0.0f);            EXPECT_LE(hi[i], kMockSpeedMax); break;
        case ECUIO_MOCK_SIG_IAT_ID:
            EXPECT_GE(lo[i], kMockIatMin);     EXPECT_LE(hi[i], kMockIatMax); break;
        case ECUIO_MOCK_SIG_MAF_ID:
            EXPECT_GE(lo[i], 0.0f);    EXPECT_LE(hi[i], kMockMafMax); break;
        case ECUIO_MOCK_SIG_OIL_ID:
            EXPECT_GE(lo[i], kMockOilMin); EXPECT_LE(hi[i], kMockOilMax); break;
        case ECUIO_MOCK_SIG_LAMBDA_ID:
            EXPECT_GE(lo[i], kMockLambdaMin); EXPECT_LE(hi[i], kMockLambdaMax); break;
        case ECUIO_MOCK_SIG_MAP_ID:
            EXPECT_GE(lo[i], kMockMapMin);
            EXPECT_LE(hi[i], kMockMapMax);
            break;
        case ECUIO_MOCK_SIG_BARO_ID:
            EXPECT_GE(lo[i], kMockBaroMin);
            EXPECT_LE(hi[i], kMockBaroMax);
            break;
        case ECUIO_MOCK_SIG_BATTERY_V_ID:
            EXPECT_GE(lo[i], kMockBatteryMin);
            EXPECT_LE(hi[i], kMockBatteryMax);
            break;
        default:
            EXPECT_GE(lo[i], 0.0f);            EXPECT_LE(hi[i], 100.0f); break;
        }
    }
}

namespace {

} // namespace

TEST(CoreTest, MockDriveCycleSignalsStayPhysical)
{
    /* Three loops (cold, warming, hot), every tick, against the rules a
     * real ECU's log keeps:
     * rpm locked to wheel speed in gear, no speed at idle rpm with the
     * clutch in, airflow consistent with rpm and load, lambda lean
     * exactly when fuel is cut, and temperatures that move like masses
     * of metal and coolant. */
    DriveCycle dc;
    DriveCycle prev = dc;
    uint32_t cut_run = 0;
    uint32_t fueled_run = 0;
    uint32_t fueled_at_limit = 0;
    int checked_locked = 0;
    while (dc.loops < 3 && dc.tick < ecuio_mock::ticks_for(1200.0f)) {
        dc.step();
        const float k = dc.gear > 0 ? ecuio_mock::rpm_per_mps(dc.gear) : 0.0f;
        const bool limiter = dc.phase == Phase::Limiter2nd || dc.phase == Phase::Limiter3rd;
        const bool locked = dc.gear > 0 && !dc.clutch_slip && !dc.shifting() && !dc.spinning;

        if (locked && !limiter) {
            /* Within the crank reading's firing-pulse jitter */
            EXPECT_NEAR(dc.rpm, dc.wheel_mps * k, 10.0f) << "tick " << dc.tick;
            ++checked_locked;
        } else if (locked) {
            /* The saw is crank speed against the driveline's compliance */
            EXPECT_NEAR(dc.rpm, dc.wheel_mps * k, 200.0f) << "tick " << dc.tick;
        }
        if (dc.gear == 0 && !dc.shifting()) {
            EXPECT_LE(dc.speed_kmh, 50.0f) << "clutch in at speed, tick " << dc.tick;
        }
        if (dc.gear > 0 && !dc.clutch_slip && !dc.shifting()) {
            EXPECT_GE(dc.rpm, 1000.0f) << "lugging in gear " << dc.gear
                                       << ", tick " << dc.tick;
        }
        if (dc.spinning) {
            EXPECT_GE(dc.wheel_mps, dc.v_mps) << "tick " << dc.tick;
            EXPECT_LE(dc.slip(), 0.5f) << "tick " << dc.tick;
        }

        /* Below full load the load is the fill, so MAF is WOT's airflow
         * times it; at full load (boost reads 100 %) MAF carries the rest,
         * at least WOT's airflow and at most what the boost's charge adds */
        const float wot = ecuio_mock::maf_wot_gs(dc.rpm);
        if (dc.load_pct < 99.0f) {
            const float estimate = wot * dc.load_pct / 100.0f;
            EXPECT_NEAR(dc.maf_gs, estimate, 0.1f * estimate + 0.5f)
                << "tick " << dc.tick;
        } else {
            EXPECT_GE(dc.maf_gs, 0.9f * wot) << "tick " << dc.tick;
            EXPECT_LE(dc.maf_gs,
                      1.1f * wot *
                          ecuio_mock::charge_fill(dc.boost_kpa, dc.baro_kpa))
                << "tick " << dc.tick;
        }
        if (dc.running && dc.rpm >= 600.0f) {
            EXPECT_GT(dc.maf_gs, 5.0f) << "engine running, tick " << dc.tick;
        }

        /* The manifold: never above the outside air plus the most boost
         * the wastegate holds, and above the outside air only on boost,
         * which needs full load above the spool rpm; the outside air
         * itself with the engine stopped; with no boost, once it pumps a
         * full vacuum, the residual plus load's share of the outside air,
         * less the intake's loss; near the outside air at WOT, a deep
         * vacuum at idle */
        EXPECT_LE(dc.map_kpa, dc.baro_kpa + ecuio_mock::kBoostMaxKpa)
            << "tick " << dc.tick;
        if (dc.map_kpa > dc.baro_kpa) {
            EXPECT_GE(dc.load_pct, 95.0f)
                << "boost without load, tick " << dc.tick;
            EXPECT_GE(dc.rpm, ecuio_mock::kSpoolRpm)
                << "boost below the spool, tick " << dc.tick;
        }
        if (dc.rpm == 0.0f) {
            EXPECT_FLOAT_EQ(dc.map_kpa, dc.baro_kpa)
                << "stopped, tick " << dc.tick;
        }
        if (dc.rpm >= ecuio_mock::kMapPumpRpm && dc.boost_kpa == 0.0f) {
            const float fill = ecuio_mock::kMapResidualKpa +
                               (dc.baro_kpa - ecuio_mock::kMapResidualKpa) *
                                   dc.load_pct / 100.0f;
            EXPECT_LE(dc.map_kpa, fill + 0.01f) << "tick " << dc.tick;
            EXPECT_GE(dc.map_kpa, fill - 1.2f * ecuio_mock::kIntakeLossKpa)
                << "tick " << dc.tick;
            EXPECT_GE(dc.map_kpa, kMockMapMin) << "tick " << dc.tick;
        }
        if (dc.load_pct >= 95.0f) {
            EXPECT_GE(dc.map_kpa, 0.9f * dc.baro_kpa)
                << "WOT, tick " << dc.tick;
        }
        if (dc.phase == Phase::Stage) {
            EXPECT_GE(dc.map_kpa, 25.0f) << "idle, tick " << dc.tick;
            EXPECT_LE(dc.map_kpa, 50.0f) << "idle, tick " << dc.tick;
        }
        EXPECT_GE(dc.throttle_pct, ecuio_mock::kTpClosedPct - 0.01f);
        EXPECT_LE(dc.throttle_pct, ecuio_mock::kTpWotPct + 0.01f);

        cut_run = dc.fuel_cut ? cut_run + 1 : 0;
        fueled_run = dc.fuel_cut ? 0 : fueled_run + 1;
        /* The rev limit cuts fuel the tick after rpm meets it, whatever
         * the phase: a lift off the limiter doesn't sit there fueled */
        fueled_at_limit = (!limiter && !dc.fuel_cut && dc.rpm >= ecuio_mock::kLimiterOnRpm)
            ? fueled_at_limit + 1 : 0;
        EXPECT_LE(fueled_at_limit, 1u) << "fueled at the rev limit, tick " << dc.tick;
        if (cut_run >= 2) {
            EXPECT_GT(dc.lambda, 1.3f) << "fuel cut, tick " << dc.tick;
        }
        if (fueled_run >= 3) {
            EXPECT_GE(dc.lambda, 0.8f) << "tick " << dc.tick;
            EXPECT_LE(dc.lambda, 1.1f) << "tick " << dc.tick;
        }

        EXPECT_LE(std::fabs(dc.coolant_c - prev.coolant_c), 0.5f) << "tick " << dc.tick;
        EXPECT_LE(std::fabs(dc.oil_c - prev.oil_c), 0.5f) << "tick " << dc.tick;
        EXPECT_LE(std::fabs(dc.iat_c - prev.iat_c), 0.5f) << "tick " << dc.tick;
        prev = dc;
    }
    ASSERT_EQ(dc.loops, 3u) << "three loops never completed";
    EXPECT_GT(checked_locked, 1000) << "too few in-gear ticks checked";
}

TEST(CoreTest, MockDriveCycleReadingsNeverHoldDeadStill)
{
    /* A running engine's rpm, as the wire carries it, never holds one
     * value for long: the idle hunts, the driver's speed wanders, the
     * crank reading jitters. A stopped one reads 0 (KeyOn). And away
     * from the moments that are quick on a real car (a shift, the
     * limiter, the launch and the drag run), rpm never steps between
     * ticks by more than an engine can change, phase changes, a stop and
     * a start included. */
    DriveCycle dc;
    uint8_t payload[ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN] = {};
    uint16_t last_raw = 0;
    uint32_t same = 0, longest = 0;
    float prev_rpm = dc.rpm;
    float worst_step = 0.0f;
    uint64_t worst_tick = 0;
    while (dc.loops < 2 && dc.tick < ecuio_mock::ticks_for(1200.0f)) {
        dc.step();
        ecuio_mock::encode_payload(dc, payload);
        const uint16_t raw = static_cast<uint16_t>(payload[0] | (payload[1] << 8));
        same = (dc.tick > 1 && raw == last_raw && dc.phase != Phase::KeyOn)
                   ? same + 1
                   : 0;
        longest = std::max(longest, same);
        last_raw = raw;

        const bool quick = dc.shifting() || dc.phase == Phase::Limiter2nd ||
                           dc.phase == Phase::Limiter3rd || dc.phase == Phase::Launch ||
                           dc.phase == Phase::DragRun;
        if (!quick && std::fabs(dc.rpm - prev_rpm) > worst_step) {
            worst_step = std::fabs(dc.rpm - prev_rpm);
            worst_tick = dc.tick;
        }
        prev_rpm = dc.rpm;
    }
    ASSERT_EQ(dc.loops, 2u) << "two loops never completed";
    EXPECT_LE(longest, 10u) << "rpm read the same for over half a second";
    EXPECT_LE(worst_step, 150.0f) << "rpm stepped at tick " << worst_tick;
}

TEST(CoreTest, MockDriveCycleEachWotPullBoostsAndALiftVentsIt)
{
    /* Three loops. In each WOT pull (2nd, 3rd, the quarter mile) boost,
     * MAP over the outside air as a gauge reads it, passes 12 psi above
     * the spool rpm, trailing the throttle (none in a road pull's first
     * ticks); and a lift from WOT (off the limiters, past the line, each
     * of the strip's upshifts) vents it through the blow-off valve: MAP
     * below the outside air within three ticks of the blade starting to
     * close. At 12 psi the charge's density puts MAF well past WOT's and
     * the fueling runs rich, lambda 0.80-0.85 */
    constexpr float k12Psi = 82.7f;
    constexpr uint32_t kVentTicks = 3;
    float peak[3][3] = {};
    float first_ticks_hi = -1e9f;
    uint32_t vents = 0;
    uint32_t on_boost = 0;
    DriveCycle dc;
    float prev_blade = 0.0f;
    uint32_t closing = 0;
    while (dc.loops < 3 && dc.tick < ecuio_mock::ticks_for(1200.0f)) {
        dc.step();
        if (dc.loops >= 3) {
            break;
        }
        const float boost = dc.map_kpa - dc.baro_kpa;
        const int pull = dc.phase == Phase::Pull2nd   ? 0
                         : dc.phase == Phase::Pull3rd ? 1
                         : dc.phase == Phase::DragRun ? 2
                                                      : -1;
        if (pull >= 0 && dc.rpm >= ecuio_mock::kSpoolRpm) {
            float& p = peak[dc.loops][pull];
            p = std::fmax(p, boost);
        }
        if (pull >= 0 && pull < 2 && dc.phase_ticks <= 2) {
            first_ticks_hi = std::fmax(first_ticks_hi, boost);
        }
        if (pull >= 0 && boost >= k12Psi && !dc.fuel_cut) {
            EXPECT_GE(dc.maf_gs, 1.4f * ecuio_mock::maf_wot_gs(dc.rpm))
                << "tick " << dc.tick;
            EXPECT_GE(dc.lambda, 0.80f) << "tick " << dc.tick;
            EXPECT_LE(dc.lambda, 0.85f) << "tick " << dc.tick;
            ++on_boost;
        }
        /* A blade closing from WOT and still closing (a lift, not the
         * strip's feathering, which eases it and holds) */
        if (dc.blade < prev_blade && prev_blade >= 0.99f) {
            closing = 1;
        } else if (closing > 0 && dc.blade < prev_blade) {
            ++closing;
        } else {
            closing = 0;
        }
        if (closing == kVentTicks) {
            EXPECT_LT(dc.map_kpa, dc.baro_kpa)
                << "the boost wasn't vented, tick " << dc.tick;
            closing = 0;
            ++vents;
        }
        prev_blade = dc.blade;
    }
    ASSERT_EQ(dc.loops, 3u);
    for (uint32_t loop = 0; loop < 3; ++loop) {
        for (int pull = 0; pull < 3; ++pull) {
            EXPECT_GE(peak[loop][pull], k12Psi)
                << "loop " << loop + 1 << ", pull " << pull;
        }
    }
    EXPECT_LT(first_ticks_hi, 5.0f) << "boost came with the throttle, no lag";
    EXPECT_GE(vents, 3u * 6u) << "too few lifts seen";
    EXPECT_GE(on_boost, ecuio_mock::ticks_for(30.0f))
        << "too little boost seen";
}

