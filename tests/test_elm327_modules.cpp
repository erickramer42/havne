// File/layer: tests/test_elm327_modules.cpp | test_elm327, Qt-free
// Testing: HARNESS: Elm327ModulesTest (the modules a session opens by the
//          pick and the start's probe on the fake ELM327: the support
//          report's CLOSED and NO_ROOM flags and open_reasons, the info's
//          module_budget, an undeclared answerer joining, the receive
//          filter following the open modules; ADR-0065 step 5)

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

/* The engine ECU (the one answer to the start's probe) and two modules
 * outside the emissions range, each with a DID: their signals 20000,
 * 20001 and 20002. The fake's ECUs answer only 7E0-7E7's requests, so the
 * two are judged by what is typed to them */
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

/* Whether the support reports' flags (CLOSED, NO_ROOM) read want[c] for
 * every channel within the time */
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

/* The adapter's receive filter passes the open modules: typed again
 * when a pick closes one and opens another. 0x7E8 (the probe's) and
 * 0x7B8 take the mask 7AF, which 0x7B9 doesn't pass; 0x7E8 and 0x7B9
 * take 7AE */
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
    /* The record holds the first commands: begin it again */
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

/* The start's probe (request_probe.h): the engine ECU answers the
 * functional 01 00, and a set that doesn't declare it gains it as a
 * module, open for RANGE with nothing of its own asked */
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
