#include <gtest/gtest.h>

#include "../../conversation_session_support.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "../../fakes/fake_elm327.h"
#include "sim/sim_security.h"
#include "test_elm327_support.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

std::string key_text(uint8_t level)
{
    const ecuio_sim_security_level* l = ecuio_sim_security_find(level);
    uint8_t key[16] = {};
    ecuio_sim_security_key(l->seed, l->bytes, key);
    char out[64] = {};
    int n = std::snprintf(out, sizeof out, "27%02X", level + 1);
    for (uint32_t i = 0; i < l->bytes; ++i) {
        n += std::snprintf(out + n, sizeof out - n, "%02X", key[i]);
    }
    return out;
}

void start_talking(const conversation_session::Registered& reg,
                   const std::string& store, conversation_session::Session* s,
                   ecuio_channel_conversation_t* c)
{
    ASSERT_NO_FATAL_FAILURE(conversation_session::create_session(
        s, uri(std::string("?profile=") + reg.name +
               "&identify=0&diagnose=0&gap=100")));
    ASSERT_EQ(ecuio_session_security_store(s->get(), store.c_str(), "Car"),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_start(s->get()), ECUIO_OK)
        << ecuio_last_error_detail();
    *c = conversation_session::report_talking(s->get());
    ASSERT_EQ(c->state, ECUIO_CONVERSATION_TALKING);
}

class Elm327ConversationTest : public ::testing::Test
{
protected:
    fake_elm327::installed fake_;

    void SetUp() override
    {
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_strict() = true;
    }

    void TearDown() override
    {
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_strict() = false;
    }
};

} // namespace

TEST_F(Elm327ConversationTest, TheModulesKeyUnlocksTheEngineEcu)
{
    conversation_session::DoorOpen open;
    conversation_session::Registered reg;
    ASSERT_NO_FATAL_FAILURE(conversation_session::register_made(
        &reg, conversation_session::made()));
    const std::string store = testing::TempDir() + temp_name("elm327_conv");
    std::remove(store.c_str());
    const EnvSet frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const LogDir logs("elm327-conversation");
    {
        conversation_session::Session s;
        ecuio_channel_conversation_t c{};
        ASSERT_NO_FATAL_FAILURE(start_talking(reg, store, &s, &c));
        EXPECT_EQ(c.session, 3);
        uint32_t wait = 0;
        ASSERT_NO_FATAL_FAILURE(
            conversation_session::ask_unlock(s.get(), &c, &wait));
        c = conversation_session::report_unlock_settled(s.get());
        EXPECT_EQ(c.unlock, ECUIO_UNLOCK_UNLOCKED) << "nrc " << int{c.nrc};
        const std::vector<std::string> all = fake_commands();
        std::string header;
        bool seed_seen = false;
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].rfind("ATSH", 0) == 0) {
                header = all[i];
            }
            if (all[i] == "2701") {
                seed_seen = true;
                EXPECT_EQ(header, "ATSH7E0") << "the physical ID";
                ASSERT_LT(i + 1, all.size());
                EXPECT_EQ(all[i + 1], key_text(0x01))
                    << "the key straight after its seed";
            }
        }
        EXPECT_TRUE(seed_seen);
        EXPECT_EQ(ecuio_plugin_free(reg.plugin.get()), ECUIO_ERR_IN_USE)
            << "free is refused while a session holds the bound set";
        ASSERT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
        EXPECT_TRUE(s->talk->bound[0].ended_in_session)
            << "the module's end came before the engine's 10 01";
        ASSERT_EQ(ecuio_session_get_channel_conversation(s.get(), 0, &c),
                  ECUIO_OK);
        EXPECT_EQ(c.state, ECUIO_CONVERSATION_ENDED);
    }
    std::remove(store.c_str());
    std::remove((store + ".salt").c_str());
    const ecuio_sim_security_level* l = ecuio_sim_security_find(0x01);
    uint8_t key[16] = {};
    ecuio_sim_security_key(l->seed, l->bytes, key);
    std::string seed_spaced;
    std::string seed_bare;
    for (uint32_t i = 0; i < l->bytes; ++i) {
        char b[4];
        std::snprintf(b, sizeof b, "%02X", l->seed[i]);
        seed_spaced += std::string(i > 0 ? " " : "") + b;
        seed_bare += b;
    }
    const std::string log = logs.only_log();
    EXPECT_EQ(log.find(key_text(0x01)), std::string::npos) << log;
    EXPECT_EQ(log.find(seed_spaced), std::string::npos) << log;
    EXPECT_EQ(log.find(seed_bare), std::string::npos) << log;
    EXPECT_NE(log.find("> 2702 (4 bytes cut)"), std::string::npos) << log;
    EXPECT_NE(log.find("< (a security access's line, cut: "), std::string::npos)
        << log;
    EXPECT_EQ(log.find("SHA-256"), std::string::npos) << log;
}

static void a_key_stays_cut_in_the_log(bool unwritten)
{
    conversation_session::DoorOpen open;
    conversation_session::Registered reg;
    ASSERT_NO_FATAL_FAILURE(conversation_session::register_made(
        &reg, conversation_session::made()));
    const std::string store = testing::TempDir() + temp_name("elm327_mute");
    std::remove(store.c_str());
    const EnvSet frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const LogDir logs(unwritten ? "elm327-conversation-unwritten"
                                : "elm327-conversation-mute");
    const ShortTimeouts quick(300, 0);
    set_knobs([&](fake_elm327::knobs& k) {
        (unwritten ? k.unwritten_on : k.silent_on) = "2702";
    });
    {
        conversation_session::Session s;
        ecuio_channel_conversation_t c{};
        ASSERT_NO_FATAL_FAILURE(start_talking(reg, store, &s, &c));
        ASSERT_NO_FATAL_FAILURE(conversation_session::ask_unlock(s.get(), &c));
        c = conversation_session::report_unlock_settled(s.get());
        EXPECT_NE(c.unlock, ECUIO_UNLOCK_UNLOCKED);
        ASSERT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
    }
    set_knobs([](fake_elm327::knobs& k) {
        k.silent_on = nullptr;
        k.unwritten_on = nullptr;
    });
    std::remove(store.c_str());
    std::remove((store + ".salt").c_str());
    const std::string log = logs.only_log();
    EXPECT_EQ(log.find(key_text(0x01)), std::string::npos) << log;
    const size_t echo = log.find("> 2702 (4 bytes cut)");
    ASSERT_NE(echo, std::string::npos) << log;
    EXPECT_NE(log.find("2702 (4 bytes cut)", echo + 1), std::string::npos)
        << "the timeout's or the failed write's line doesn't name the key "
           "cut:\n"
        << log;
}

TEST_F(Elm327ConversationTest, AnUnansweredOrUnwrittenKeyStaysCutInTheLog)
{
    a_key_stays_cut_in_the_log(false);
    a_key_stays_cut_in_the_log(true);
}
