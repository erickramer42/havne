
#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "../request/did_read_support.h"
#include "ecuio/internal.h"
#include "../../fakes/fake_elm327.h"
#include "../sim/sim_key.h"
#include "sim/sim_security.h"
#include "talk_support.h"
#include "test_elm327_support.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace talk_test;

const std::string kUri = uri("?profile=uds-generic&did=1E1C&did=1E1D-1E1E"
                             "&session=03&identify=0&diagnose=0&gap=100");
const std::string kKeepAlive = uri("?profile=uds-generic&did=1E1C&session=03"
                                   "&keepalive_ms=500&identify=0&diagnose=0"
                                   "&gap=100");

const Bytes kRead = {0x22, 0x1E, 0x1C};
const Bytes kGated = {0x22, 0xD2, 0x10};
const Bytes kGatedData = {0x62, 0xD2, 0x10, 0x4B, 0x2D};

std::string hex_of(const Bytes& b)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string s;
    for (const uint8_t byte : b) {
        s += digits[byte >> 4];
        s += digits[byte & 0x0F];
    }
    return s;
}

uint32_t typed_exactly(const std::string& command, std::string* header)
{
    uint32_t n = 0;
    std::string last;
    for (const std::string& c : fake_commands()) {
        if (c.rfind("ATSH", 0) == 0) {
            last = c;
        } else if (c == command) {
            if (n == 0 && header != nullptr) {
                *header = last;
            }
            ++n;
        }
    }
    return n;
}

class Elm327TalkTest : public ::testing::Test
{
protected:
    fake_elm327::installed fake_;
    Replies replies;
    ecuio_session_t* session = nullptr;

    void SetUp() override
    {
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_strict() = true;
    }

    void TearDown() override
    {
        ecuio_session_destroy(session);
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_strict() = false;
    }

    void start_session(const std::string& uri = kUri)
    {
        ASSERT_EQ(ecuio_session_create(uri.c_str(), &session), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(
            ecuio_register_frame_callback(session, Replies::on_frame, &replies),
            ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    }

    bool talk(const Bytes& pdu, uint8_t echo, int kind, Ended* out,
              uint32_t window_ms = 1000)
    {
        return talk_and_wait(session, pdu, echo, kind, window_ms, out, 10000,
                             [](const std::function<bool()>& p, int ms) {
                                 return wait_for(p, ms);
                             });
    }

    int32_t state_after_waiting_for(int32_t want, int budget_ms)
    {
        return error_state_after(session, want, budget_ms,
                                 [](const std::function<bool()>& p, int ms) {
                                     return wait_for(p, ms);
                                 });
    }
};

} // namespace

TEST_F(Elm327TalkTest, APortsFailureEndsTheWindow)
{
    ASSERT_NO_FATAL_FAILURE(start_session());
    Ended e;
    ASSERT_TRUE(talk({0x27, 0x01}, 2, kSeed, &e, 4000));
    ASSERT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc};
    fake_elm327::with([](fake_elm327::adapter& a) { a.k.dropped = true; });
    ASSERT_EQ(state_after_waiting_for(ECUIO_ERR_TRANSPORT_HARD_FAILURE, 3000),
              ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    const Bytes key = key_for(0x01);
    ASSERT_TRUE(talk(key, 2, kKey, &e));
    EXPECT_EQ(e.offer, kRefusedOffer)
        << "the seed may not have outlived what failed";
    fake_elm327::with([](fake_elm327::adapter& a) { a.k.dropped = false; });
    EXPECT_EQ(typed_exactly(hex_of(key), nullptr), 0u);
}

TEST_F(Elm327TalkTest, AFunctionalChannelTakesNoSeed)
{
    ASSERT_NO_FATAL_FAILURE(
        start_session(uri("?profile=uds-generic&did=1E1C&txid=0x7DF&identify=0"
                          "&diagnose=0&gap=100")));
    Ended e;
    ASSERT_TRUE(talk({0x27, 0x01}, 2, kSeed, &e));
    EXPECT_EQ(e.offer, kRefusedOffer);
    ASSERT_TRUE(talk({0x22, 0xD3, 0x01}, 3, kPlain, &e));
    EXPECT_EQ(e.offer, kTaken);
    std::string header;
    EXPECT_EQ(typed_exactly("22D301", &header), 1u);
    EXPECT_EQ(header, "ATSH7DF");
    EXPECT_EQ(typed_exactly("2701", nullptr), 0u);
}

TEST_F(Elm327TalkTest, SevenBytesAreTypedAndEightNever)
{
    ASSERT_NO_FATAL_FAILURE(start_session());
    const Bytes seven = {0x22, 0xD3, 0x01, 0xD3, 0x02, 0xD3, 0x03};
    Ended e;
    ASSERT_TRUE(talk(seven, 3, kPlain, &e));
    ASSERT_EQ(e.offer, kTaken);
    EXPECT_EQ(typed_exactly("22D301D302D303", nullptr), 1u)
        << "typed whole, once";

    Bytes eight = seven;
    eight.push_back(0xD3);
    ASSERT_TRUE(talk(eight, 3, kPlain, &e));
    EXPECT_EQ(e.offer, kTooLong) << "an ELM327 sends one frame";
    EXPECT_EQ(e.end, 0);
    ASSERT_TRUE(talk(kRead, 3, kPlain, &e));
    EXPECT_EQ(e.end, kAnswered);
    for (const std::string& c : fake_commands()) {
        EXPECT_NE(c.rfind("22D301D302D303D", 0), 0u) << c;
    }
}

TEST_F(Elm327TalkTest, NothingOutsideTheCeilingIsTyped)
{
    ASSERT_NO_FATAL_FAILURE(start_session());
    Ended e;
    for (const Bytes& pdu :
         {Bytes{0x2E, 0xF1, 0x90, 0x00}, Bytes{0x10, 0x02}, Bytes{0x31, 0x01},
          Bytes{0x27, 0x81}, Bytes{0x14, 0xFF, 0xFF, 0xFF},
          Bytes{0x27, 0x01}}) {
        ASSERT_TRUE(talk(pdu, 2, kPlain, &e)) << int{pdu[0]};
        EXPECT_EQ(e.offer, kRefusedOffer) << int{pdu[0]};
        EXPECT_EQ(e.end, 0);
    }
    ASSERT_TRUE(talk(key_for(0x01), 2, kKey, &e));
    EXPECT_EQ(e.offer, kRefusedOffer) << "a key with no seed before it";
    ASSERT_TRUE(talk(kRead, 3, kPlain, &e));
    EXPECT_EQ(e.end, kAnswered) << "the session is none the worse";
    for (const std::string& c : fake_commands()) {
        if (c.rfind("AT", 0) == 0 || c.rfind("ST", 0) == 0) {
            continue;
        }
        EXPECT_TRUE(c.rfind("1003", 0) == 0 || c.rfind("22", 0) == 0 ||
                    c.rfind("3E00", 0) == 0 || c == "0100")
            << c << " was typed";
    }
}

TEST_F(Elm327TalkTest, AStepThatChangesTheModuleKeepsItsWaitAfterNoData)
{
    ASSERT_NO_FATAL_FAILURE(start_session());
    constexpr uint32_t kWaitMs = 1500;
    const auto ask = [&](const Bytes& pdu, int kind) {
        return ecuio_session_test_talk_waiting(
            session, 0, pdu.data(), static_cast<uint32_t>(pdu.size()), 1, kind,
            0, kWaitMs);
    };
    Ended e;
    ASSERT_EQ(ask(Bytes{0x36, 0x01, 0xAA}, kWrite), ECUIO_OK);
    ASSERT_TRUE(wait_for([&] { return talk_result(session, &e); }, 10000));
    EXPECT_EQ(e.offer, kTooLong) << "an ELM327 run sends no write";

    fake_elm327::with([](fake_elm327::adapter& a) { a.k.no_data_on = "3101"; });
    const auto from = std::chrono::steady_clock::now();
    ASSERT_EQ(ask(Bytes{0x31, 0x01, 0xFF, 0x00}, kClosing), ECUIO_OK);
    ASSERT_TRUE(wait_for([&] { return talk_result(session, &e); }, 10000));
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - from);
    ASSERT_EQ(e.offer, kTaken);
    EXPECT_EQ(e.end, kUnanswered);
    EXPECT_EQ(typed_exactly("3101FF00", nullptr), 1u) << "never asked again";
    EXPECT_GE(took.count(), kWaitMs - 50) << "the module has its time";
}

TEST_F(Elm327TalkTest, ADidReadSplitsWhatTheModuleEchoedAndSeesItsRefusal)
{
    ASSERT_NO_FATAL_FAILURE(start_session());
    ASSERT_NO_FATAL_FAILURE(did_read_test::expect_three_dids_split(session));
    EXPECT_EQ(typed_exactly("22F1891234F18A", nullptr), 1u);
    ASSERT_NO_FATAL_FAILURE(
        did_read_test::expect_unknown_dids_refused(session));
}

TEST_F(Elm327TalkTest, MoreThanThreeDidsAreTooLongAndNothingIsTyped)
{
    ASSERT_NO_FATAL_FAILURE(start_session());
    const auto a =
        did_read_test::read_dids(session, {0xF189, 0xF18A, 0xF187, 0xF188});
    EXPECT_EQ(a->state, ECUIO_DID_READ_TOO_LONG);
    EXPECT_EQ(typed_exactly("22F189F18AF187F188", nullptr), 0u);
    const auto b = did_read_test::read_dids(session, {0xF189});
    EXPECT_EQ(b->state, ECUIO_DID_READ_ANSWERED) << "the refusal costs no turn";
}
