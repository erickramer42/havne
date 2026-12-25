
#include "test_elm327_support.h"

#include "ecuio/signal_sets.h"

#include <cstdint>
#include <string>
#include <vector>

namespace {
class Elm327ModulesTest : public ::testing::Test
{
protected:
    fake_elm327::installed fake_;
};

struct ThreeModules {
    ThreeModules()
    {
        EXPECT_TRUE(fake_ecu::set_module_dids("7B8:D801=00 11;7B9:D802=00 12"));
    }
    ~ThreeModules() { fake_ecu::set_module_dids(nullptr); }
    ThreeModules(const ThreeModules&) = delete;
    ThreeModules& operator=(const ThreeModules&) = delete;
};
const char kThreeModules[] = "?profile=uds-generic&did=1E1C,7B8:D801,7B9:D802"
                             "&identify=0&diagnose=0";

ecuio_channel_support_t support_of(ecuio_session_t* s, uint32_t c)
{
    ecuio_channel_support_t sup{};
    EXPECT_EQ(ecuio_session_get_channel_support(s, c, &sup), ECUIO_OK);
    return sup;
}

bool states_reach(ecuio_session_t* s, const std::vector<uint32_t>& want)
{
    const uint32_t mask = ECUIO_SUPPORT_CLOSED | ECUIO_SUPPORT_NO_ROOM;
    return wait_for(
        [&] {
            for (uint32_t c = 0; c < want.size(); ++c) {
                if ((support_of(s, c).flags & mask) != want[c]) {
                    return false;
                }
            }
            return true;
        },
        5000);
}
} // namespace

TEST_F(Elm327ModulesTest, TheReceiveFilterFollowsTheOpenModules)
{
    ThreeModules modules;
    Session s;
    ASSERT_EQ(s.create(uri(kThreeModules)), ECUIO_OK)
        << ecuio_last_error_detail();
    uint16_t pick = ECUIO_UDS_GENERIC_SIG_ID_BASE + 1;
    ASSERT_EQ(ecuio_session_set_focus(s.s, &pick, 1), ECUIO_OK);
    s.start();
    ASSERT_TRUE(states_reach(s.s, {0, 0, ECUIO_SUPPORT_CLOSED}));
    ASSERT_TRUE(wait_for([] { return fake_count("ATCF7A8") >= 1; }, 5000));
    EXPECT_GE(fake_count("ATCM7AF"), 1u) << "the two open modules' filter";
    (void)on_fake<int>([](fake_elm327::adapter& a) {
        a.commands = 0;
        return 0;
    });
    pick = ECUIO_UDS_GENERIC_SIG_ID_BASE + 2;
    ASSERT_EQ(ecuio_session_set_focus(s.s, &pick, 1), ECUIO_OK);
    ASSERT_TRUE(states_reach(s.s, {0, ECUIO_SUPPORT_CLOSED, 0}));
    EXPECT_TRUE(wait_for([] { return fake_count("ATCM7AE") >= 1; }, 5000))
        << "the filter never followed the pick";
}

TEST_F(Elm327ModulesTest, AResetAnsweringAHeaderSwitchGetsItsSetupAgain)
{
    ThreeModules modules;
    Session s;
    ASSERT_EQ(s.create(uri(kThreeModules)), ECUIO_OK)
        << ecuio_last_error_detail();
    const uint16_t picks[2] = {ECUIO_UDS_GENERIC_SIG_ID_BASE + 1,
                               ECUIO_UDS_GENERIC_SIG_ID_BASE + 2};
    ASSERT_EQ(ecuio_session_set_focus(s.s, picks, 2), ECUIO_OK);
    s.start();
    ASSERT_TRUE(states_reach(s.s, {0, 0, 0}));
    ASSERT_TRUE(wait_for([] { return fake_count("ATSH7B") >= 4; }, 5000))
        << "the two modules' headers switch";
    const auto resets = [] {
        return on_fake<uint32_t>([](fake_elm327::adapter& a) { return a.resets; });
    };
    const uint32_t before = resets();
    set_knobs([](fake_elm327::knobs& k) { k.reset_on = "ATSH7B"; });
    EXPECT_TRUE(wait_for([&] { return resets() > before; }, 5000))
        << "a reset in a header's answer left the adapter unset up";
    uint32_t episodes = 99;
    EXPECT_TRUE(wait_for([&] { return s.state(&episodes) == ECUIO_OK; }, 5000));
    EXPECT_EQ(episodes, 0u) << "not a hard failure";
}

TEST_F(Elm327ModulesTest, AResetBetweenTheFiltersTwoCommandsGetsItsSetupAgain)
{
    ThreeModules modules;
    Session s;
    ASSERT_EQ(s.create(uri(kThreeModules)), ECUIO_OK)
        << ecuio_last_error_detail();
    uint16_t pick = ECUIO_UDS_GENERIC_SIG_ID_BASE + 1;
    ASSERT_EQ(ecuio_session_set_focus(s.s, &pick, 1), ECUIO_OK);
    s.start();
    ASSERT_TRUE(states_reach(s.s, {0, 0, ECUIO_SUPPORT_CLOSED}));
    ASSERT_TRUE(wait_for([] { return fake_count("ATCM7AF") >= 1; }, 5000));
    const auto resets = [] {
        return on_fake<uint32_t>([](fake_elm327::adapter& a) { return a.resets; });
    };
    const uint32_t before = resets();
    set_knobs([](fake_elm327::knobs& k) { k.banner_after = "ATCF"; });
    pick = ECUIO_UDS_GENERIC_SIG_ID_BASE + 2;
    ASSERT_EQ(ecuio_session_set_focus(s.s, &pick, 1), ECUIO_OK);
    ASSERT_TRUE(wait_for(
        [] {
            return on_fake<bool>(
                [](fake_elm327::adapter& a) { return a.k.banner_after == nullptr; });
        },
        5000))
        << "the filter was typed again";
    EXPECT_TRUE(wait_for([&] { return resets() > before; }, 5000))
        << "a banner read before AT CM left the adapter unset up";
    uint32_t episodes = 99;
    EXPECT_TRUE(wait_for([&] { return s.state(&episodes) == ECUIO_OK; }, 5000));
    EXPECT_EQ(episodes, 0u) << "not a hard failure";
}

TEST_F(Elm327ModulesTest, ACutHoldsTheModuleWhoseMessageItLeftUnderWay)
{
    ThreeModules modules;
    Session s;
    ASSERT_EQ(s.create(uri(kThreeModules)), ECUIO_OK)
        << ecuio_last_error_detail();
    const uint16_t picks[2] = {ECUIO_UDS_GENERIC_SIG_ID_BASE + 1,
                               ECUIO_UDS_GENERIC_SIG_ID_BASE + 2};
    ASSERT_EQ(ecuio_session_set_focus(s.s, picks, 2), ECUIO_OK);
    s.start();
    ASSERT_TRUE(states_reach(s.s, {0, 0, 0}));
    ASSERT_TRUE(wait_for([] { return fake_count("22D8021") >= 2; }, 5000))
        << "both modules polled with the digit";
    (void)on_fake<int>([](fake_elm327::adapter& a) {
        a.commands = 0;
        return 0;
    });
    set_knobs([](fake_elm327::knobs& k) {
        k.other_ff_on = "22D8011";
        k.other_ff_rx = 0x7B9;
        k.stamp_on = "22D802";
    });
    int64_t cut = 0;
    int64_t next = 0;
    ASSERT_TRUE(wait_for(
        [&] {
            return on_fake<bool>([&](fake_elm327::adapter& a) {
                cut = a.cut_us;
                next = a.stamped_us;
                return next != 0;
            });
        },
        5000))
        << "7B9's module asked again after the cut";
    EXPECT_GE(next - cut, 900000)
        << "7B9's module asked while its message was still under way";
    EXPECT_EQ(s.state(), ECUIO_OK);
}

TEST_F(Elm327ModulesTest, AnUndeclaredAnswererJoinsTheTable)
{
    ThreeModules modules;
    Session s;
    ASSERT_EQ(s.create(uri("?profile=uds-generic&did=7B8:D801&identify=0"
                           "&diagnose=0")),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
    ASSERT_EQ(info.module_count, 2u);
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(s.s, 1, &m), ECUIO_OK);
    EXPECT_EQ(m.rx_id, 0x7E8u);
    EXPECT_EQ(m.tx_id, 0x7E0u);
    EXPECT_NE(support_of(s.s, 1).open_reasons & ECUIO_MODULE_REASON_RANGE, 0u);
    EXPECT_EQ(support_of(s.s, 0).open_reasons & ECUIO_MODULE_REASON_RANGE, 0u)
        << "7B8 gave the probe no answer";
}
