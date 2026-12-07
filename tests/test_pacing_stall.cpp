#include "pacing_cases.h"
#include "uds_generic.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

namespace {
using namespace pacing_cases;

std::vector<uint8_t> car_chain()
{
    const uint8_t bitmaps[6][4] = {
        {0xFE, 0x7F, 0xA8, 0x13}, {0xA0, 0x17, 0xF0, 0x11},
        {0xFE, 0xD0, 0x8C, 0x81}, {0x63, 0x08, 0x00, 0x01},
        {0x00, 0x04, 0x00, 0x0D}, {0x04, 0x00, 0x00, 0x00}};
    std::vector<uint8_t> pids;
    for (uint32_t b = 0; b < 6; ++b) {
        for (uint32_t k = 0; k < 32; ++k) {
            if (bitmaps[b][k / 8] & (0x80u >> (k % 8))) {
                pids.push_back(static_cast<uint8_t>(b * 0x20 + k + 1));
            }
        }
    }
    return pids;
}

constexpr uint8_t kDashPids[] = {0x04, 0x05, 0x0C, 0x0D, 0x0F, 0x11, 0x42,
                                 0x10, 0x06, 0x07, 0x0B, 0x0E, 0x33, 0x44,
                                 0x46, 0x49, 0x68, 0x22, 0x5C};

constexpr uint16_t kTransmissionId = 30001;
constexpr uint16_t kSilentId = 30002;
constexpr uint16_t kRefusingId = 30003;

std::vector<ecuio_signal_def_t> dashboard_pids()
{
    std::vector<ecuio_signal_def_t> defs;
    const ecuio_signal_set_t* obd2 = nullptr;
    EXPECT_EQ(ecuio_profile_lookup("obd2", &obd2), ECUIO_OK);
    for (uint32_t i = 0; obd2 != nullptr && i < obd2->count; ++i) {
        const ecuio_signal_def_t& d = obd2->defs[i];
        const auto pid = static_cast<uint8_t>(d.mux_key & 0xFF);
        if ((d.flags & ECUIO_DEF_FLAG_COMPUTED) == 0 && d.mux_length == 2 &&
            (d.mux_key >> 8) == 0x41u &&
            std::find(std::begin(kDashPids), std::end(kDashPids), pid) !=
                std::end(kDashPids)) {
            defs.push_back(d);
        }
    }
    return defs;
}

std::vector<ecuio_signal_def_t>
with(std::vector<ecuio_signal_def_t> defs,
     std::initializer_list<ecuio_signal_def_t> more)
{
    defs.insert(defs.end(), more.begin(), more.end());
    return defs;
}

constexpr const char* kSession = "pacing-stall";
constexpr const char* kCar = "pacing-stall-car";

struct FourModules {
    Registered session{
        kSession,
        with(dashboard_pids(),
             {did_word(kTransmissionId, 0x7E9, 0xD200, "Transmission"),
              did_word(kSilentId, 0x769, 0xD300, "Silent"),
              did_word(kRefusingId, 0x72E, 0xD400, "Refusing")}),
        {0x7E8, 0x7E9, 0x769, 0x72E}};
    Registered car{kCar,
                   {did_word(kTransmissionId, 0x7E9, 0xD200, "Transmission"),
                    did_word(kRefusingId, 0x72E, 0xD401, "Other")},
                   {0x7E8, 0x7E9, 0x72E}};
};

std::vector<uint16_t> dashboard_picks(bool transmission)
{
    std::vector<uint16_t> picks;
    for (const ecuio_signal_def_t& d : dashboard_pids()) {
        picks.push_back(d.id);
    }
    if (transmission) {
        picks.push_back(kTransmissionId);
    }
    picks.push_back(kRefusingId);
    return picks;
}

double p50_of(const pacing::bench_result& r, uint16_t id)
{
    const cli::SignalTally* t = r.tally.tally_of(id);
    return t == nullptr || t->intervals == 0
               ? 0.0
               : static_cast<double>(cli::interval_at(*t, 0.5)) / 1000.0;
}

pacing::bench_config the_dashboard(const std::vector<uint32_t>& order)
{
    pacing::bench_config cfg;
    cfg.profile = kSession;
    cfg.sim_keys = std::string("profile=") + kCar;
    cfg.model = pacing::elm327_bluetooth();
    cfg.timing = pacing::car_idle();
    cfg.supported = car_chain();
    cfg.channel_order = order;
    cfg.seconds = 70;
    cfg.settle_s = 10;
    return cfg;
}
} // namespace

TEST(PacingTest, TheStallsDashboardKeepsEveryValueOnTimeThroughTheMxPlus)
{
    const FourModules profile;
    const std::vector<std::vector<uint32_t>> orders = {
        {}, {0x769, 0x72E, 0x7E9, 0x7E8}};
    for (const std::vector<uint32_t>& order : orders) {
        SCOPED_TRACE(order.empty() ? "the plugin's order"
                                   : "the engine ECU last");
        pacing::bench_config cfg = the_dashboard(order);
        cfg.picks = dashboard_picks(true);
        const pacing::bench_result r = run(cfg);
        const seen s = seen_of(r, cfg.picks);
        EXPECT_EQ(s.answered, 19u)
            << "the 17 PIDs' 18 values and the transmission's DID";
        EXPECT_LT(s.high_p50, 150.0) << "the slowest value's P50, ms";
        EXPECT_LT(s.worst, 200.0) << "the worst interval, ms";
        EXPECT_LT(s.high_p50, 1.25 * s.low_p50)
            << s.low_p50 << " to " << s.high_p50
            << " ms: no value gets more turns";

        cfg.picks = dashboard_picks(false);
        const pacing::bench_result alone = run(cfg);
        const double rpm = p50_of(r, ECUIO_OBD2_SIG_RPM_ID);
        const double rpm_alone = p50_of(alone, ECUIO_OBD2_SIG_RPM_ID);
        ASSERT_GT(rpm_alone, 0.0);
        EXPECT_LT(rpm, 1.7 * rpm_alone)
            << "RPM's P50 " << rpm << " ms with the transmission's DID, "
            << rpm_alone << " without";
    }
}

TEST(PacingTest, AKeepAliveTakesNoTurnBeforeItsTimeThroughTheMxPlus)
{
    pacing::bench_config cfg;
    cfg.profile =
        "uds-generic&did=7E8:D200:u16&did=7E9:D100:u8&did=7E9:D101:u8";
    cfg.sim_keys = "modules=2";
    cfg.model = pacing::elm327_bluetooth();
    cfg.timing = pacing::car_idle();
    cfg.params.session = 3;
    cfg.seconds = 40;
    cfg.settle_s = 5;
    const pacing::bench_result r = run(cfg);
    std::vector<uint16_t> ids;
    for (uint16_t i = 0; i < 3; ++i) {
        ids.push_back(static_cast<uint16_t>(ECUIO_UDS_GENERIC_SIG_ID_BASE + i));
    }
    const seen s = seen_of(r, ids);
    EXPECT_EQ(s.answered, 3u) << "the session's DID and the module's two";
    EXPECT_LT(s.high_p50, 1.25 * s.low_p50)
        << s.low_p50 << " to " << s.high_p50 << " ms: no row gets more turns";
    EXPECT_EQ(r.timeouts, 0u);
}
