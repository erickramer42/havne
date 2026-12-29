#include "raw_request_support.h"

#include "ecuio/core.h"
#include "request/request_raw.h"
#include "session.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using raw_request_test::Bytes;
using raw_request_test::request_of;
using raw_request_test::send_and_wait;

namespace {

constexpr uint32_t kTx = 0x7E0;
constexpr uint32_t kRx = 0x7E8;

struct Started {
    ecuio_session_t* s = nullptr;
    Started()
    {
        EXPECT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
        EXPECT_EQ(ecuio_session_start(s), ECUIO_OK);
    }
    ~Started() { ecuio_session_destroy(s); }
    Started(const Started&) = delete;
    Started& operator=(const Started&) = delete;
};

std::unique_ptr<ecuio_pair_stats_t> stats_of(ecuio_session_t* s)
{
    auto p = std::make_unique<ecuio_pair_stats_t>();
    EXPECT_EQ(ecuio_session_get_pair_stats(s, kTx, kRx, 0, p.get()), ECUIO_OK)
        << ecuio_last_error_detail();
    return p;
}

Bytes reply_of(const ecuio_raw_answer_t& a)
{
    return Bytes(a.reply, a.reply + a.reply_length);
}

}

TEST(RawRequestTest, AReadIsAnsweredWholeAndCountedOnItsPair)
{
    Started m;
    const auto a = send_and_wait(m.s, kTx, kRx, {0x22, 0xF1, 0x95});
    EXPECT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED));
    EXPECT_EQ(reply_of(*a), (Bytes{0x62, 0xF1, 0x95, 'M', '1', '.', '0'}));
    EXPECT_EQ(a->p2_ms, 50u) << "ISO 14229-2's before any 50 xx";
    EXPECT_EQ(a->p2star_ms, 5000u);
    EXPECT_EQ(a->flags, 0u);
    const auto p = stats_of(m.s);
    EXPECT_EQ(p->requests, 1u);
    EXPECT_EQ(p->answers, 1u);
    EXPECT_EQ(p->unanswered, 0u);
}

TEST(RawRequestTest, AReadOfTwoDidsIsAnsweredThoughTheModuleLeavesOneOut)
{
    Started m;
    const auto a =
        send_and_wait(m.s, kTx, kRx, {0x22, 0x12, 0x34, 0xF1, 0x95});
    EXPECT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED));
    EXPECT_EQ(reply_of(*a), (Bytes{0x62, 0xF1, 0x95, 'M', '1', '.', '0'}))
        << "the mock knows no 1234";
    EXPECT_EQ(stats_of(m.s)->unanswered, 0u);
}

TEST(RawRequestTest, AnotherMockEcuIsUnansweredAtOnceAndNeverWritten)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create(
                  "mock://x?profile=uds-generic&did=7E8:D100:u8,7E9:D101:u8",
                  &s),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    const auto a = send_and_wait(s, 0x7E1, 0x7E9, {0x22, 0xF1, 0x95});
    EXPECT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_UNANSWERED));
    ecuio_pair_stats_t p{};
    ASSERT_EQ(ecuio_session_get_pair_stats(s, 0x7E1, 0x7E9, 0, &p), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(p.requests, 0u) << "the mock simulates the engine ECU alone";
    EXPECT_EQ(send_and_wait(s, kTx, kRx, {0x22, 0xF1, 0x95})->state,
              static_cast<uint32_t>(ECUIO_RAW_ANSWERED))
        << "the slot serves the next request";
    ecuio_session_destroy(s);
}

TEST(RawRequestTest, TheExtendedSessionsReplyGivesThePairItsP2AndP2Star)
{
    Started m;
    const auto a = send_and_wait(m.s, kTx, kRx, {0x10, 0x03});
    ASSERT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED));
    EXPECT_EQ(reply_of(*a), (Bytes{0x50, 0x03, 0x00, 0x19, 0x01, 0x2C}));
    EXPECT_EQ(a->p2_ms, 25u);
    EXPECT_EQ(a->p2star_ms, 3000u);
    EXPECT_EQ(a->flags, static_cast<uint32_t>(ECUIO_RAW_ANSWER_TIMING_HEARD));
    const auto b = send_and_wait(m.s, kTx, kRx, {0x3E, 0x00});
    EXPECT_EQ(reply_of(*b), (Bytes{0x7E, 0x00}));
    EXPECT_EQ(b->p2star_ms, 3000u) << "the pair keeps its last 50 xx's";
    const auto p = stats_of(m.s);
    EXPECT_EQ(p->p2_ms, 25u);
    EXPECT_EQ(p->flags, static_cast<uint32_t>(ECUIO_RAW_ANSWER_TIMING_HEARD));
    EXPECT_EQ(p->answers, 2u);
    Bytes too_long = {0x22};
    for (int k = 0; k < 40; ++k) {
        too_long.push_back(0xF1);
        too_long.push_back(0x95);
    }
    for (const Bytes& q : {Bytes{0x10, 0x02}, too_long}) {
        const auto c = send_and_wait(m.s, kTx, kRx, q);
        EXPECT_NE(c->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED));
        EXPECT_EQ(c->p2_ms, 25u) << "an end with no talk carries the pair's";
        EXPECT_EQ(c->p2star_ms, 3000u);
        EXPECT_EQ(c->flags,
                  static_cast<uint32_t>(ECUIO_RAW_ANSWER_TIMING_HEARD));
    }
}

TEST(RawRequestTest, ARefusalComesWithItsCodeAndCountsItOnThePair)
{
    Started m;
    const auto a = send_and_wait(m.s, kTx, kRx, {0x22, 0x12, 0x34});
    EXPECT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_REFUSED));
    EXPECT_EQ(a->nrc, 0x31u);
    EXPECT_EQ(reply_of(*a), (Bytes{0x7F, 0x22, 0x31}));
    const auto b = send_and_wait(m.s, kTx, kRx, {0x24, 0xF1, 0x90});
    EXPECT_EQ(b->nrc, 0x31u);
    const auto p = stats_of(m.s);
    EXPECT_EQ(p->requests, 2u);
    EXPECT_EQ(p->answers, 0u);
    EXPECT_EQ(p->nrc_counts[0x31], 2u);
}

TEST(RawRequestTest, ATesterPresentThatSuppressesItsReplyIsAnsweredWithNone)
{
    Started m;
    const auto a = send_and_wait(m.s, kTx, kRx, {0x3E, 0x80});
    EXPECT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED));
    EXPECT_EQ(a->reply_length, 0u);
    EXPECT_EQ(a->flags, static_cast<uint32_t>(ECUIO_RAW_ANSWER_SUPPRESSED));
    EXPECT_EQ(stats_of(m.s)->answers, 0u) << "no reply came to count";
}

TEST(RawRequestTest, EveryRequestOutsideTheCeilingIsNotAllowedBeforeTheWire)
{
    Started m;
    const std::vector<Bytes> outside = {
        {0x10, 0x02},       {0x10, 0x83},       {0x27, 0x01},
        {0x2E, 0xF1, 0x90, 0x00}, {0x11, 0x01}, {0x31, 0x01, 0xFF, 0x00},
        {0x14, 0xFF, 0xFF, 0xFF}, {0x04},       {0x3E, 0x01},
        {0x19, 0x82, 0xFF}, {0x22, 0xF1},       {0x24, 0xF1, 0x90, 0x00},
        {0x34, 0x00, 0x44}, {0x85, 0x02},       {0x28, 0x03, 0x01}};
    for (const Bytes& q : outside) {
        const auto a = send_and_wait(m.s, kTx, kRx, q);
        EXPECT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_NOT_ALLOWED))
            << "service 0x" << std::hex << int{q[0]};
        EXPECT_EQ(a->reply_length, 0u);
    }
    const auto p = stats_of(m.s);
    EXPECT_EQ(p->requests, 0u) << "none of them reached the pair";
}

TEST(RawRequestTest, ACallThatNamesNoModuleOrABadRequestIsRefused)
{
    Started m;
    uint32_t id = 0;
    auto q = request_of(0x7E1, 0x7E9, {0x22, 0xF1, 0x90});
    EXPECT_EQ(ecuio_session_request(m.s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a pair that is none of the session's modules";
    q = request_of(kTx, kRx, {0x22, 0xF1, 0x90});
    q->flags = ECUIO_RAW_REQUEST_EXTENDED;
    EXPECT_EQ(ecuio_session_request(m.s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "an 11-bit session has no 29-bit pair";
    q->flags = 0x2;
    EXPECT_EQ(ecuio_session_request(m.s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    q->flags = 0;
    q->timeout_ms = ECUIO_RAW_TIMEOUT_MOST_MS + 1;
    EXPECT_EQ(ecuio_session_request(m.s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    q->timeout_ms = 0;
    q->reserved[2] = 1;
    EXPECT_EQ(ecuio_session_request(m.s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    q->reserved[2] = 0;
    q->length = 0;
    EXPECT_EQ(ecuio_session_request(m.s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    q->length = ECUIO_RAW_REQUEST_MAX + 1;
    EXPECT_EQ(ecuio_session_request(m.s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_request(m.s, nullptr, &id),
              ECUIO_ERR_NULL_ARGUMENT);
    auto a = std::make_unique<ecuio_raw_answer_t>();
    EXPECT_EQ(ecuio_session_get_raw_answer(m.s, 1, a.get()),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "no request has an answer yet";
    ecuio_pair_stats_t p{};
    EXPECT_EQ(ecuio_session_get_pair_stats(m.s, 0x7E1, 0x7E9, 0, &p),
              ECUIO_ERR_INVALID_ARGUMENT);
    const auto b = send_and_wait(m.s, kTx, kRx, {0x22, 0xF1, 0x95});
    EXPECT_EQ(ecuio_session_get_raw_answer(m.s, b->id - 1, a.get()),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "only the last request's answer is kept";
}

TEST(RawRequestTest, ARequestTooLongForOneTalkIsToldSoAndNotSent)
{
    Started m;
    Bytes q = {0x22};
    for (int k = 0; k < 40; ++k) {
        q.push_back(0xF1);
        q.push_back(0x95);
    }
    const auto a = send_and_wait(m.s, kTx, kRx, q);
    EXPECT_EQ(a->state, static_cast<uint32_t>(ECUIO_RAW_TOO_LONG));
    EXPECT_EQ(stats_of(m.s)->requests, 0u);
}

TEST(RawRequestTest, ANullOrClosedSessionTakesNoRequest)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    const auto q = request_of(kTx, kRx, {0x22, 0xF1, 0x95});
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_request(nullptr, q.get(), &id),
              ECUIO_ERR_NULL_ARGUMENT);
    ASSERT_EQ(ecuio_session_close(s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_request(s, q.get(), &id),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_session_destroy(s);
}

TEST(RawRequestTest, ASessionNotStartedTakesNoRequestAndTheIdSkipsZero)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    const auto q = request_of(kTx, kRx, {0x22, 0xF1, 0x95});
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_request(s, q.get(), &id),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "no worker would ever take it";
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a raw request goes on a started session: start this one "
                 "first");
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    {
        const std::lock_guard<std::mutex> lock(s->raw.mutex);
        s->raw.answer.id = UINT32_MAX;
    }
    EXPECT_EQ(send_and_wait(s, kTx, kRx, {0x22, 0xF1, 0x95})->id, 1u);
    ecuio_session_destroy(s);
}

TEST(RawRequestTest, ARequestStillWaitingAtTheCloseIsEnded)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    (void)send_and_wait(s, kTx, kRx, {0x3E, 0x00});
    const auto q = request_of(kTx, kRx, {0x22, 0xF1, 0x95});
    uint32_t id = 0;
    ASSERT_EQ(ecuio_session_request(s, q.get(), &id), ECUIO_OK);
    ASSERT_EQ(ecuio_session_close(s), ECUIO_OK);
    auto a = std::make_unique<ecuio_raw_answer_t>();
    ASSERT_EQ(ecuio_session_get_raw_answer(s, id, a.get()), ECUIO_OK);
    EXPECT_TRUE(a->state == ECUIO_RAW_UNSENT || a->state == ECUIO_RAW_ANSWERED)
        << "between the mock's ticks it is UNSENT, never still waiting: "
        << a->state;
    ecuio_session_destroy(s);
}

TEST(RawRequestTest, OnlyA10IsHeldWhereTheEngineHoldsTheSession)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    auto e = std::make_unique<ecuio_request_engine>();
    ASSERT_TRUE(ecuio_engine_init(e.get(), 1));
    const auto relock = request_of(kTx, kRx, {0x10, 0x01});
    const auto read = request_of(kTx, kRx, {0x22, 0xF1, 0x95});
    const uint8_t held[] = {ECUIO_SESSION_STATE_ENTERING,
                            ECUIO_SESSION_STATE_ENTERED};
    for (const uint8_t step : held) {
        e->chans[0].session_step = step;
        EXPECT_TRUE(ecuio_raw_session_held(s, e.get(), 0, *relock)) << +step;
        EXPECT_FALSE(ecuio_raw_session_held(s, e.get(), 0, *read)) << +step;
    }
    e->chans[0].session_step = ECUIO_SESSION_STATE_REFUSED;
    EXPECT_FALSE(ecuio_raw_session_held(s, e.get(), 0, *relock))
        << "the module stayed in its default session";
    ecuio_session_destroy(s);
}
