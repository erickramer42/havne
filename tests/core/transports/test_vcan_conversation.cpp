
#include "../case_rows.h"
#include "../../conversation_session_support.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/sim.h"
#include "../../fakes/fake_ecus.h"
#include "test_vcan_fixture_support.h"
#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

namespace {
class SocketCanConversationTest : public vcan_bus::RequireBus
{};

CASE_ROWS(modules_key, case_rows::None);

CASE_ROW(modules_key, the_modules_key_unlocks_the_simulated_ecu, no_fixture)
{
    ecuio_sim_t* sim = nullptr;
    ASSERT_EQ(ecuio_sim_create_with("mock://sim?values=canned",
                                    vcan_bus::interface_name(), 0, &sim),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_sim_test_set_strict(sim, 1);
    conversation_session::DoorOpen open;
    conversation_session::Registered reg;
    ASSERT_NO_FATAL_FAILURE(conversation_session::register_made(
        &reg, conversation_session::made()));
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(conversation_session::create_session(
            &s, std::string("socketcan://") + vcan_bus::interface_name() +
                    "?profile=" + reg.name + "&identify=0&diagnose=0"));
        ASSERT_EQ(ecuio_session_start(s.get()), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_channel_conversation_t c =
            conversation_session::report_talking(s.get());
        ASSERT_EQ(c.state, ECUIO_CONVERSATION_TALKING);
        EXPECT_EQ(c.session, 3);
        ASSERT_NO_FATAL_FAILURE(conversation_session::ask_unlock(s.get(), &c));
        c = conversation_session::report_unlock_settled(s.get());
        EXPECT_EQ(c.unlock, ECUIO_UNLOCK_UNLOCKED) << "nrc " << int{c.nrc};
        ASSERT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
        EXPECT_TRUE(s->talk->bound[0].ended_in_session)
            << "the module's end came before the engine's 10 01";
    }
    ecuio_sim_destroy(sim);
}

struct VcanAsCan {
    VcanAsCan() { ecuio_socketcan_test_vcan_as_can(1); }
    ~VcanAsCan() { ecuio_socketcan_test_vcan_as_can(0); }
    VcanAsCan(const VcanAsCan&) = delete;
    VcanAsCan& operator=(const VcanAsCan&) = delete;
};

bool binds(const char* profile, uint32_t* wanted,
           const ecuio_plugin_t* consent_to = nullptr)
{
    conversation_session::Session s;
    EXPECT_NO_FATAL_FAILURE(conversation_session::create_session(
        &s, std::string("socketcan://") + vcan_bus::interface_name() +
                "?profile=" + profile + "&identify=0&diagnose=0"));
    *wanted = conversation_session::wants_consent(s.get());
    if (consent_to != nullptr) {
        conversation_session::give_and_apply("vcan-consent.json", consent_to,
                                             s.get());
        *wanted = *wanted * 10 + conversation_session::wants_consent(s.get());
    }
    EXPECT_EQ(ecuio_session_start(s.get()), ECUIO_OK)
        << ecuio_last_error_detail();
    const bool bound = s->talk != nullptr;
    EXPECT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
    return bound;
}

CASE_ROW(modules_key, vcan_binds_without_consent_and_a_cars_link_doesnt,
         no_fixture)
{
    ecuio_sim_t* sim = nullptr;
    ASSERT_EQ(ecuio_sim_create_with("mock://sim?values=canned",
                                    vcan_bus::interface_name(), 0, &sim),
              ECUIO_OK)
        << ecuio_last_error_detail();
    conversation_session::Registered reg;
    ASSERT_NO_FATAL_FAILURE(conversation_session::register_made(
        &reg, conversation_session::made3()));
    uint32_t wanted = 7;
    EXPECT_TRUE(binds(reg.name, &wanted))
        << "no car is on vcan: no consent is asked";
    EXPECT_EQ(wanted, 0u);
    {
        const VcanAsCan as_can;
        EXPECT_FALSE(binds(reg.name, &wanted))
            << "a car's link binds only with consent";
        EXPECT_EQ(wanted, 1u);
        EXPECT_TRUE(binds(reg.name, &wanted, reg.plugin.get()));
        EXPECT_EQ(wanted, 10u) << "wanted at create, not once applied";
    }
    EXPECT_EQ(ecuio_profile_unregister(reg.name), ECUIO_OK);
    ecuio_sim_destroy(sim);
}

TEST_F(SocketCanConversationTest, TheModulesKeyUnlocksTheSimulatedEcu)
{
    CASE_ROWS_RUN(modules_key);
}
} // namespace
