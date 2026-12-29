
#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/j2534_ptypes.h"
#include "ecuio/profile.h"

#if ECUIO_HAVE_J2534
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../request/did_read_support.h"
#include "../request/raw_request_support.h"
#include "j2534_backend_fixture.h"
#include "sim/sim_security.h"
#include "../sim/sim_key.h"
#include "talk_support.h"

namespace {
using namespace talk_test;

Bytes seed_of(uint8_t level)
{
    const ecuio_sim_security_level* l = ecuio_sim_security_find(level);
    Bytes reply = {0x67, level};
    reply.insert(reply.end(), l->seed, l->seed + l->bytes);
    return reply;
}

Bytes long_read()
{
    Bytes pdu = {0x2C, 0x01};
    for (uint8_t k = 0; k < 16; ++k) {
        pdu.push_back(static_cast<uint8_t>(0xA0 + k));
    }
    return pdu;
}

const Bytes kRead = {0x22, 0x1E, 0x1C};
const Bytes kGated = {0x22, 0xD2, 0x10};
const Bytes kGatedData = {0x62, 0xD2, 0x10, 0x4B, 0x2D};

const char* const kQuery =
    "?profile=uds-generic&did=1E1C&session=03&identify=0&diagnose=0&gap=150";
const char* const kDefaultSession =
    "?profile=uds-generic&did=1E1C&identify=0&diagnose=0&gap=150";
const char* const kKeepAlive =
    "?profile=uds-generic&did=1E1C&session=03&keepalive_ms=500&identify=0"
    "&diagnose=0&gap=150";

class J2534TalkTest : public j2534_backends::BackendTest
{
protected:
    ecuio_session_t* session = nullptr;
    Replies replies;

    void TearDown() override
    {
        if (session != nullptr) {
            EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
            ecuio_session_destroy(session);
            session = nullptr;
        }
        BackendTest::TearDown();
    }

    void start_session(const char* query)
    {
        const std::string u = uri(query);
        ASSERT_EQ(ecuio_session_create(u.c_str(), &session), ECUIO_OK)
            << u << ": " << ecuio_last_error_detail();
        ASSERT_NO_FATAL_FAILURE(expect_opened_in_the_surrogate());
        ASSERT_EQ(
            ecuio_register_frame_callback(session, Replies::on_frame, &replies),
            ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    }

    void start_strict(const char* query)
    {
        ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_SECURITY_STRICT", "1"));
        ASSERT_NO_FATAL_FAILURE(start_session(query));
    }

    bool talk(const Bytes& pdu, uint8_t echo, int kind, Ended* out,
              uint32_t window_ms = 1000, int budget_ms = 8000)
    {
        return talk_and_wait(session, pdu, echo, kind, window_ms, out,
                             budget_ms, [](auto done, int ms) {
                                 return j2534_backends::wait_for(done, ms);
                             });
    }

    bool wait_for_reply(const Bytes& want, int budget_ms = 3000)
    {
        return j2534_backends::wait_for([&] { return replies.has(want); },
                                        budget_ms);
    }

    int32_t state_after_waiting_for(int32_t want, int budget_ms)
    {
        return error_state_after(session, want, budget_ms,
                                 [](auto done, int ms) {
                                     return j2534_backends::wait_for(done, ms);
                                 });
    }

    std::vector<fake_control::Write> writes_of(const Bytes& head)
    {
        std::vector<fake_control::Write> out;
        fake_control::Write w;
        for (uint32_t i = 0; fake_control::recorded_write(page, i, &w); ++i) {
            if (w.size >= 4 + head.size() &&
                memcmp(w.data + 4, head.data(), head.size()) == 0) {
                out.push_back(w);
            }
        }
        return out;
    }

    int write_index(const Bytes& head, fake_control::Write* w)
    {
        for (uint32_t i = 0; fake_control::recorded_write(page, i, w); ++i) {
            if (w->size >= 4 + head.size() &&
                memcmp(w->data + 4, head.data(), head.size()) == 0) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    std::string writes_text()
    {
        std::string out = "\n";
        fake_control::Write w;
        char hex[8];
        for (uint32_t i = 0; fake_control::recorded_write(page, i, &w); ++i) {
            out += "  " + std::to_string(w.us / 1000) + " ms:";
            for (uint32_t b = 0; b < w.size; ++b) {
                snprintf(hex, sizeof hex, " %02X", w.data[b]);
                out += hex;
            }
            out += "\n";
        }
        return out;
    }
};

} // namespace

TEST_F(J2534TalkTest, ASeedAndItsEighteenByteKeyUnlockEachInOneWrite)
{
    ASSERT_NO_FATAL_FAILURE(start_strict(kQuery));
    Ended e;
    ASSERT_TRUE(talk({0x27, 0x03}, 2, kSeed, &e));
    ASSERT_EQ(e.offer, kTaken);
    ASSERT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc};
    EXPECT_TRUE(wait_for_reply(seed_of(0x03)))
        << "a talk's reply reaches the callbacks as any" << replies.text();

    const Bytes key = key_for(0x03);
    ASSERT_EQ(key.size(), 18u);
    ASSERT_TRUE(talk(key, 2, kKey, &e));
    ASSERT_EQ(e.offer, kTaken);
    EXPECT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc} << writes_text();
    EXPECT_TRUE(wait_for_reply({0x67, 0x04})) << replies.text();
    ASSERT_TRUE(talk(kGated, 3, kPlain, &e));
    EXPECT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc};
    EXPECT_TRUE(wait_for_reply(kGatedData))
        << "the gated DID answers once unlocked" << replies.text();

    const std::vector<fake_control::Write> keys = writes_of({0x27, 0x04});
    ASSERT_EQ(keys.size(), 1u) << "a key goes out once" << writes_text();
    EXPECT_EQ(keys[0].size, 4u + 18u);
    const uint8_t physical[4] = {0x00, 0x00, 0x07, 0xE0};
    EXPECT_EQ(memcmp(keys[0].data, physical, 4), 0)
        << "never the functional ID";
    EXPECT_EQ(memcmp(keys[0].data + 4, key.data(), key.size()), 0);
    EXPECT_NE(keys[0].tx_flags & ECUIO_PT_TX_ISO15765_FRAME_PAD, 0u);
    const std::vector<fake_control::Write> seeds = writes_of({0x27, 0x03});
    ASSERT_EQ(seeds.size(), 1u);
    EXPECT_EQ(seeds[0].size, 6u);
    EXPECT_EQ(memcmp(seeds[0].data, physical, 4), 0);
    int32_t state = 0;
    uint32_t count = 0;
    ASSERT_EQ(ecuio_session_get_error_state(session, &state, &count), ECUIO_OK);
    EXPECT_EQ(state, ECUIO_OK);
}

TEST_F(J2534TalkTest, NothingIsWrittenBetweenASeedAndItsKey)
{
    ASSERT_NO_FATAL_FAILURE(start_strict(kKeepAlive));
    Ended e;
    ASSERT_TRUE(talk({0x27, 0x01}, 2, kSeed, &e, 4000));
    ASSERT_EQ(e.offer, kTaken);
    ASSERT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc};
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    const Bytes key = key_for(0x01);
    ASSERT_TRUE(talk(key, 2, kKey, &e));
    ASSERT_EQ(e.offer, kTaken) << "inside its window";
    EXPECT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc} << writes_text();
    ASSERT_TRUE(talk(kGated, 3, kPlain, &e));
    EXPECT_EQ(e.end, kAnswered) << "the strict ECU unlocked";

    fake_control::Write seed;
    fake_control::Write sent_key;
    const int at = write_index({0x27, 0x01}, &seed);
    ASSERT_GE(at, 0) << writes_text();
    ASSERT_EQ(write_index({0x27, 0x02}, &sent_key), at + 1)
        << "a write between the seed and its key" << writes_text();
    EXPECT_GE(sent_key.us - seed.us, 2400000u);
}

TEST_F(J2534TalkTest, AKeyAfterItsWindowIsRefusedAndItsRowFollows)
{
    ASSERT_NO_FATAL_FAILURE(start_strict(kKeepAlive));
    Ended e;
    ASSERT_TRUE(talk({0x27, 0x01}, 2, kSeed, &e, 800));
    ASSERT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc};
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    ASSERT_TRUE(talk(key_for(0x01), 2, kKey, &e));
    EXPECT_EQ(e.offer, kRefusedOffer);
    EXPECT_EQ(e.end, 0);
    fake_control::Write seed;
    fake_control::Write next;
    const int at = write_index({0x27, 0x01}, &seed);
    ASSERT_GE(at, 0) << writes_text();
    j2534_backends::wait_for(
        [&] { return fake_control::recorded_write(page, at + 1, &next); },
        3000);
    ASSERT_TRUE(fake_control::recorded_write(page, at + 1, &next))
        << writes_text();
    EXPECT_EQ(next.data[4], 0x22) << writes_text();
    EXPECT_GE(next.us - seed.us, 800000u) << "not before the window's end";
    EXPECT_TRUE(writes_of({0x27, 0x02}).empty()) << writes_text();
}

TEST_F(J2534TalkTest, AnAdaptersFailureEndsTheWindow)
{
    ASSERT_NO_FATAL_FAILURE(
        start_strict("?profile=uds-generic&did=1E1C,7E9:D801:u16&session=03"
                     "&identify=0&diagnose=0&probe=0&gap=150"));
    Ended e;
    ASSERT_TRUE(talk({0x27, 0x01}, 2, kSeed, &e, 4000));
    ASSERT_EQ(e.end, kAnswered) << "nrc " << int{e.nrc};
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "7"));
    ASSERT_EQ(state_after_waiting_for(ECUIO_ERR_TRANSPORT_HARD_FAILURE, 3000),
              ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    ASSERT_TRUE(talk(key_for(0x01), 2, kKey, &e));
    EXPECT_EQ(e.offer, kRefusedOffer)
        << "the seed may not have outlived what failed";
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", nullptr));
    EXPECT_EQ(state_after_waiting_for(ECUIO_OK, 10000), ECUIO_OK);
}

TEST_F(J2534TalkTest, AFunctionalChannelTakesNoSeedAndNoLongTalk)
{
    ASSERT_NO_FATAL_FAILURE(
        start_session("?profile=uds-generic&did=1E1C&txid=0x7DF&identify=0"
                      "&diagnose=0&gap=150"));
    Ended e;
    ASSERT_TRUE(talk({0x27, 0x01}, 2, kSeed, &e));
    EXPECT_EQ(e.offer, kRefusedOffer);
    Bytes read = {0x22, 0xD3, 0x01, 0xD3, 0x02, 0xD3, 0x03, 0xD3};
    ASSERT_TRUE(talk(read, 3, kPlain, &e));
    EXPECT_EQ(e.offer, kTooLong) << "8 bytes to every module at once";
    read.pop_back();
    ASSERT_TRUE(talk(read, 3, kPlain, &e));
    EXPECT_EQ(e.offer, kTaken);
    EXPECT_NE(e.end, kUnsent);
    const std::vector<fake_control::Write> sent = writes_of({0x22, 0xD3, 0x01});
    ASSERT_EQ(sent.size(), 1u) << writes_text();
    const uint8_t functional[4] = {0x00, 0x00, 0x07, 0xDF};
    EXPECT_EQ(memcmp(sent[0].data, functional, 4), 0);
    EXPECT_TRUE(writes_of({0x27}).empty()) << writes_text();
}

TEST_F(J2534TalkTest, TheLongestTalkCrossesThePipeWhole)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kQuery));
    Bytes pdu(60, 0x00);
    pdu[0] = 0x22;
    for (size_t i = 1; i < pdu.size(); ++i) {
        pdu[i] = static_cast<uint8_t>(0xA0 + i);
    }
    Ended e;
    ASSERT_TRUE(talk(pdu, 3, kPlain, &e));
    ASSERT_EQ(e.offer, kTaken);
    EXPECT_NE(e.end, kUnsent) << "end " << e.end;
    const std::vector<fake_control::Write> sent = writes_of({0x22, 0xA1, 0xA2});
    ASSERT_EQ(sent.size(), 1u);
    EXPECT_EQ(sent[0].size, 64u);
    EXPECT_EQ(memcmp(sent[0].data + 4, pdu.data(), pdu.size()), 0);
    pdu.push_back(0x00);
    EXPECT_EQ(ecuio_session_test_talk(session, 0, pdu.data(), 61, 3, kPlain, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_test_talk(session, 0, pdu.data(), 3, 3, 3, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_test_talk(session, 0, pdu.data(), 3, 3, -1, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
}

TEST_F(J2534TalkTest, NothingOutsideTheCeilingIsWritten)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kQuery));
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
    fake_control::Write w;
    for (uint32_t i = 0; fake_control::recorded_write(page, i, &w); ++i) {
        const uint8_t sid = w.data[4];
        EXPECT_TRUE(sid == 0x10 || sid == 0x22 || sid == 0x3E)
            << "write " << i << ": service " << int{sid};
        if (sid == 0x10) {
            EXPECT_EQ(w.data[5], 0x03) << "write " << i;
        }
    }
}

TEST_F(J2534TalkTest, AWriteTheAdapterRefusesSettlesItUnsentAndItIsNotSentAgain)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kQuery));
    Ended e;
    ASSERT_TRUE(talk(kRead, 3, kPlain, &e));
    ASSERT_EQ(e.end, kAnswered);
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_STATUS", "7"));
    ASSERT_TRUE(talk(long_read(), 2, kPlain, &e));
    EXPECT_EQ(e.offer, kTaken);
    EXPECT_EQ(e.end, kUnsent);
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_STATUS", nullptr));
    ASSERT_TRUE(talk(kRead, 3, kPlain, &e, 0, 15000));
    EXPECT_EQ(e.end, kAnswered);
    EXPECT_TRUE(writes_of({0x2C, 0x01}).empty())
        << "a talk is never sent twice, nor once late";
}

TEST_F(J2534TalkTest, ADidReadSplitsWhatTheModuleEchoedAndSeesItsRefusal)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kQuery));
    ASSERT_NO_FATAL_FAILURE(did_read_test::expect_three_dids_split(session));
    const std::vector<fake_control::Write> sent = writes_of({0x22, 0xF1, 0x89});
    ASSERT_EQ(sent.size(), 1u) << writes_text();
    EXPECT_EQ(sent[0].size, 4u + 7u) << "the three DIDs go in one write";
    ASSERT_NO_FATAL_FAILURE(
        did_read_test::expect_unknown_dids_refused(session));
}

TEST_F(J2534TalkTest, ARawRequestWaitsOutItsPendingAndTakesP2StarFromThe5003)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kDefaultSession));
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(session, 0, &m), ECUIO_OK);
    const auto entered =
        raw_request_test::send_and_wait(session, m.tx_id, m.rx_id, {0x10, 0x03});
    ASSERT_EQ(entered->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED));
    EXPECT_EQ(entered->p2_ms, 50u);
    EXPECT_EQ(entered->p2star_ms, 5000u);
    EXPECT_EQ(entered->flags,
              static_cast<uint32_t>(ECUIO_RAW_ANSWER_TIMING_HEARD));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_PENDING", "1"));
    const auto a = raw_request_test::send_and_wait(
        session, m.tx_id, m.rx_id, {0x22, 0xF1, 0x89, 0xF1, 0x8A});
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_PENDING", nullptr));
    ASSERT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED));
    EXPECT_EQ(a->pending_count, 1u) << "one 7F 22 78 before the answer";
    const std::string reply(reinterpret_cast<const char*>(a->reply),
                            a->reply_length);
    EXPECT_EQ(reply, std::string("\x62\xF1\x89"
                                 "FAKE 1.0"
                                 "\xF1\x8A"
                                 "FAKE SUPPLIER"))
        << "a reply of several frames, whole";
    const std::vector<fake_control::Write> sent =
        writes_of({0x22, 0xF1, 0x89, 0xF1, 0x8A});
    ASSERT_EQ(sent.size(), 1u) << writes_text();
    ecuio_pair_stats_t p{};
    ASSERT_EQ(ecuio_session_get_pair_stats(session, m.tx_id, m.rx_id, 0, &p),
              ECUIO_OK);
    EXPECT_EQ(p.requests, 2u);
    EXPECT_EQ(p.answers, 2u);
    EXPECT_EQ(p.pending_count, 1u);
    const auto refused = raw_request_test::send_and_wait(
        session, m.tx_id, m.rx_id, {0x2E, 0xF1, 0x90, 0x00});
    EXPECT_EQ(refused->state, static_cast<uint32_t>(ECUIO_RAW_NOT_ALLOWED));
    EXPECT_TRUE(writes_of({0x2E}).empty()) << "nothing outside the ceiling";
}

TEST_F(J2534TalkTest, ARawSessionRequestIsBusyWhereCoreHoldsTheSession)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kQuery));
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(session, 0, &m), ECUIO_OK);
    ASSERT_TRUE(j2534_backends::wait_for(
        [&] {
            ecuio_channel_support_t s{};
            return ecuio_session_get_channel_support(session, 0, &s) ==
                       ECUIO_OK &&
                   s.session_state == ECUIO_SESSION_STATE_ENTERED;
        },
        3000));
    const auto relock =
        raw_request_test::send_and_wait(session, m.tx_id, m.rx_id, {0x10, 0x01});
    EXPECT_EQ(relock->state, static_cast<uint32_t>(ECUIO_RAW_BUSY));
    EXPECT_EQ(relock->p2_ms, 50u) << "the pair's timing, as on any end";
    EXPECT_EQ(relock->p2star_ms, 5000u);
    EXPECT_TRUE(writes_of({0x10, 0x01}).empty()) << writes_text();
    const auto present =
        raw_request_test::send_and_wait(session, m.tx_id, m.rx_id, {0x3E, 0x00});
    EXPECT_EQ(present->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED))
        << "only a 10 is held back";
}

TEST_F(J2534TalkTest, ARawRequestOnTheWireAtTheCloseEndsUnanswered)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kDefaultSession));
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(session, 0, &m), ECUIO_OK);
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_HELD_SERVICE", "19"));
    const auto q = raw_request_test::request_of(m.tx_id, m.rx_id,
                                                {0x19, 0x02, 0xFF});
    uint32_t id = 0;
    ASSERT_EQ(ecuio_session_request(session, q.get(), &id), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_TRUE(j2534_backends::wait_for(
        [&] { return !writes_of({0x19, 0x02, 0xFF}).empty(); }, 3000))
        << writes_text();
    ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_HELD_SERVICE", nullptr));
    ecuio_raw_answer_t a{};
    ASSERT_EQ(ecuio_session_get_raw_answer(session, id, &a), ECUIO_OK);
    EXPECT_EQ(a.state, static_cast<uint32_t>(ECUIO_RAW_UNANSWERED))
        << "written, and the worker ended before its answer";
    EXPECT_EQ(a.p2star_ms, 5000u);
    ecuio_pair_stats_t p{};
    ASSERT_EQ(ecuio_session_get_pair_stats(session, m.tx_id, m.rx_id, 0, &p),
              ECUIO_OK);
    EXPECT_EQ(p.unanswered, 1u);
    ecuio_session_destroy(session);
    session = nullptr;
}

#endif
