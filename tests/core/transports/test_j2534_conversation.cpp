#include <gtest/gtest.h>

#include "../../conversation_session_support.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "j2534_backend_fixture.h"
#include "session_log_dir.h"
#include "sim/sim_security.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

class J2534ConversationTest : public j2534_backends::BackendTest
{};

std::string spaced(const uint8_t* b, size_t n)
{
    std::string out;
    for (size_t i = 0; i < n; ++i) {
        char h[4];
        std::snprintf(h, sizeof h, i > 0 ? " %02X" : "%02X", b[i]);
        out += h;
    }
    return out;
}

} // namespace

TEST_F(J2534ConversationTest, TheModulesKeyUnlocksTheEngineEcu)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_SECURITY_STRICT", "1"));
    const j2534_backends::EnvSwap frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const SessionLogDir logs;
    conversation_session::DoorOpen open;
    conversation_session::Registered reg;
    ASSERT_NO_FATAL_FAILURE(conversation_session::register_made(
        &reg, conversation_session::made()));
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(conversation_session::create_session(
            &s, uri((std::string("?profile=") + reg.name +
                     "&identify=0&diagnose=0&gap=150")
                        .c_str())));
        ASSERT_EQ(ecuio_session_start(s.get()), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_channel_conversation_t c =
            conversation_session::report_talking(s.get());
        ASSERT_EQ(c.state, ECUIO_CONVERSATION_TALKING);
        EXPECT_EQ(c.flags & ECUIO_CONVERSATION_NOT_KEPT,
                  ECUIO_CONVERSATION_NOT_KEPT);
        ASSERT_NO_FATAL_FAILURE(conversation_session::ask_unlock(s.get(), &c));
        c = conversation_session::report_unlock_settled(s.get());
        EXPECT_EQ(c.unlock, ECUIO_UNLOCK_UNLOCKED) << "nrc " << int{c.nrc};

        const ecuio_sim_security_level* l = ecuio_sim_security_find(0x01);
        uint8_t key[16] = {};
        ecuio_sim_security_key(l->seed, l->bytes, key);
        fake_control::Write w;
        int seed_at = -1;
        for (uint32_t i = 0; fake_control::recorded_write(page, i, &w); ++i) {
            const bool seed =
                w.size == 6 && w.data[4] == 0x27 && w.data[5] == 0x01;
            if (seed) {
                seed_at = static_cast<int>(i);
                EXPECT_EQ(w.data[2], 0x07);
                EXPECT_EQ(w.data[3], 0xE0) << "the physical ID";
            } else if (seed_at >= 0 && static_cast<int>(i) == seed_at + 1) {
                ASSERT_EQ(w.size, 4u + 2u + l->bytes);
                EXPECT_EQ(w.data[4], 0x27);
                EXPECT_EQ(w.data[5], 0x02);
                EXPECT_EQ(std::memcmp(w.data + 6, key, l->bytes), 0)
                    << "the module's key straight after its seed";
            }
        }
        EXPECT_GE(seed_at, 0);
    }
    const ecuio_sim_security_level* l = ecuio_sim_security_find(0x01);
    uint8_t key[16] = {};
    ecuio_sim_security_key(l->seed, l->bytes, key);
    const uint8_t zeroes[16] = {};
    const std::string cut_key =
        "27 02 " + spaced(zeroes, l->bytes) + " (4 bytes cut)";
    const std::string cut_seed =
        "07 E8 67 01 " + spaced(zeroes, l->bytes) + " (4 bytes cut)";
    const std::string log = logs.text();
    EXPECT_EQ(log.find(spaced(key, l->bytes)), std::string::npos) << log;
    EXPECT_EQ(log.find(spaced(l->seed, l->bytes)), std::string::npos) << log;
    EXPECT_NE(log.find(cut_key), std::string::npos)
        << "no session log holds the cut key";
    EXPECT_NE(log.find(cut_seed), std::string::npos)
        << "no session log holds the cut seed";
}

namespace {

std::string session_log_of(const std::string& base,
                           const conversation_test::Made& m, bool consented,
                           std::string* prefix)
{
    const SessionLogDir logs;
    conversation_test::Plugin plugin = conversation_test::load_packed(m.json());
    EXPECT_NE(plugin, nullptr) << ecuio_last_error_detail();
    if (plugin == nullptr) {
        return {};
    }
    *prefix = conversation_session::print_prefix_of(plugin.get());
    char name[64] = {};
    EXPECT_EQ(ecuio_plugin_register(plugin.get(), 0, name, sizeof name),
              ECUIO_OK);
    {
        const std::string u =
            base + "?profile=" + name + "&identify=0&diagnose=0";
        ecuio_session_t* raw = nullptr;
        EXPECT_EQ(ecuio_session_create(u.c_str(), &raw), ECUIO_OK)
            << u << ": " << ecuio_last_error_detail();
        conversation_session::Session s(raw);
        if (consented) {
            conversation_session::give_and_apply("j2534-consent.json",
                                                 plugin.get(), s.get());
        }
        EXPECT_EQ(ecuio_session_start(s.get()), ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
    }
    EXPECT_EQ(ecuio_profile_unregister(name), ECUIO_OK);
    return logs.text();
}

} // namespace

TEST_F(J2534ConversationTest, TheSessionLogNamesAConsentAppliedOrWithheld)
{
    std::string prefix;
    std::string log =
        session_log_of(uri(""), conversation_session::made3(), true, &prefix);
    EXPECT_NE(log.find("consent applied  talker 1.2.0  " + prefix),
              std::string::npos)
        << "no session log names the consent";
    log =
        session_log_of(uri(""), conversation_session::made3(), false, &prefix);
    EXPECT_NE(log.find("consent withheld  talker 1.2.0"), std::string::npos)
        << "no session log names the part withheld";
}

TEST_F(J2534ConversationTest, TheSessionSaysWhetherAPartWantsConsent)
{
    conversation_session::Registered reg;
    ASSERT_NO_FATAL_FAILURE(conversation_session::register_made(
        &reg, conversation_session::made3()));
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(conversation_session::create_session(
            &s, uri("") + "?profile=" + reg.name + "&identify=0&diagnose=0"));
        EXPECT_EQ(conversation_session::wants_consent(s.get()), 1u);
        conversation_session::give_and_apply("j2534-consent-wants.json",
                                             reg.plugin.get(), s.get());
        EXPECT_EQ(conversation_session::wants_consent(s.get()), 0u);
    }
    EXPECT_EQ(ecuio_profile_unregister(reg.name), ECUIO_OK);
}
