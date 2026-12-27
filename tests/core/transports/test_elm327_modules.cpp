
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
    ModuleDids modules_{"7B8:D801=00 11;7B9:D802=00 12"};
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

void focus_on(Session& s, std::initializer_list<uint16_t> modules)
{
    std::vector<uint16_t> picks;
    for (const uint16_t m : modules) {
        picks.push_back(
            static_cast<uint16_t>(ECUIO_UDS_GENERIC_SIG_ID_BASE + m));
    }
    ASSERT_EQ(ecuio_session_set_focus(s.s, picks.data(),
                                      static_cast<uint32_t>(picks.size())),
              ECUIO_OK);
}

void expect_a_setup_after(Session& s, uint32_t before)
{
    EXPECT_TRUE(wait_for(
        [&] { return fake_value(&fake_elm327::adapter::resets) > before; },
        5000))
        << "the reset left the adapter unset up";
    uint32_t episodes = 99;
    EXPECT_TRUE(wait_for([&] { return s.state(&episodes) == ECUIO_OK; }, 5000));
    EXPECT_EQ(episodes, 0u) << "not a hard failure";
}
} // namespace

TEST_F(Elm327ModulesTest, TheReceiveFilterFollowsTheOpenModules)
{
    Session s{uri(kThreeModules)};
    ASSERT_NO_FATAL_FAILURE(focus_on(s, {1}));
    s.start();
    ASSERT_TRUE(states_reach(s.s, {0, 0, ECUIO_SUPPORT_CLOSED}));
    ASSERT_TRUE(wait_for([] { return fake_count("ATCF7A8") >= 1; }, 5000));
    EXPECT_GE(fake_count("ATCM7AF"), 1u) << "the two open modules' filter";
    (void)on_fake<int>([](fake_elm327::adapter& a) {
        a.commands = 0;
        return 0;
    });
    ASSERT_NO_FATAL_FAILURE(focus_on(s, {2}));
    ASSERT_TRUE(states_reach(s.s, {0, ECUIO_SUPPORT_CLOSED, 0}));
    EXPECT_TRUE(wait_for([] { return fake_count("ATCM7AE") >= 1; }, 5000))
        << "the filter never followed the pick";
}

TEST_F(Elm327ModulesTest, AResetAnsweringAHeaderSwitchGetsItsSetupAgain)
{
    Session s{uri(kThreeModules)};
    ASSERT_NO_FATAL_FAILURE(focus_on(s, {1, 2}));
    s.start();
    ASSERT_TRUE(states_reach(s.s, {0, 0, 0}));
    ASSERT_TRUE(wait_for([] { return fake_count("ATSH7B") >= 4; }, 5000))
        << "the two modules' headers switch";
    const uint32_t before = fake_value(&fake_elm327::adapter::resets);
    set_knobs([](fake_elm327::knobs& k) { k.reset_on = "ATSH7B"; });
    expect_a_setup_after(s, before);
}

TEST_F(Elm327ModulesTest, AResetBetweenTheFiltersTwoCommandsGetsItsSetupAgain)
{
    Session s{uri(kThreeModules)};
    ASSERT_NO_FATAL_FAILURE(focus_on(s, {1}));
    s.start();
    ASSERT_TRUE(states_reach(s.s, {0, 0, ECUIO_SUPPORT_CLOSED}));
    ASSERT_TRUE(wait_for([] { return fake_count("ATCM7AF") >= 1; }, 5000));
    const uint32_t before = fake_value(&fake_elm327::adapter::resets);
    set_knobs([](fake_elm327::knobs& k) { k.banner_after = "ATCF"; });
    ASSERT_NO_FATAL_FAILURE(focus_on(s, {2}));
    ASSERT_TRUE(wait_for(
        [] {
            return on_fake<bool>(
                [](fake_elm327::adapter& a) { return a.k.banner_after == nullptr; });
        },
        5000))
        << "the filter was typed again";
    expect_a_setup_after(s, before);
}

TEST_F(Elm327ModulesTest, ACutHoldsTheModuleWhoseMessageItLeftUnderWay)
{
    Session s{uri(kThreeModules)};
    ASSERT_NO_FATAL_FAILURE(focus_on(s, {1, 2}));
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
    Session s{uri("?profile=uds-generic&did=7B8:D801&identify=0"
                  "&diagnose=0")};
    const ecuio_session_info_t info = s.info();
    ASSERT_EQ(info.module_count, 2u);
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(s.s, 1, &m), ECUIO_OK);
    EXPECT_EQ(m.rx_id, 0x7E8u);
    EXPECT_EQ(m.tx_id, 0x7E0u);
    EXPECT_NE(support_of(s.s, 1).open_reasons & ECUIO_MODULE_REASON_RANGE, 0u);
    EXPECT_EQ(support_of(s.s, 0).open_reasons & ECUIO_MODULE_REASON_RANGE, 0u)
        << "7B8 gave the probe no answer";
}
