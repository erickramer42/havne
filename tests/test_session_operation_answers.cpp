#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::image_at;
using session_operation::kLowAt;
using session_operation::kLowBytes;
using sim_memory_test::read_of;

static constexpr int64_t kMs = engine_talk_test::kMs;

static size_t asked(const Bench& b, const Bytes& q)
{
    return static_cast<size_t>(std::count(b.sent.begin(), b.sent.end(), q));
}

static std::string line_of(const ecuio_session_t* s, const char* head)
{
    for (uint32_t i = 0; i < s->run_lines.count; ++i) {
        const std::string text = s->run_lines.text[i];
        if (text.rfind(head, 0) == 0) {
            return text;
        }
    }
    return "";
}

static Bytes low_of(const Bench& b, const ecuio_operation_state_t& v)
{
    const std::vector<uint8_t> image = image_at(b.folder.at(v.name));
    return Bytes(image.begin(),
                 image.begin() + (std::min)(image.size(), size_t{kLowBytes}));
}

TEST(SessionOperationAnswersTest, AnAnswerPastTheShortWaitIsItsRequestsOwn)
{
    const Bytes third = read_of(kLowAt + 512, 256);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.script = [&](const Bytes& q, size_t, Answer* a) {
        if (q != third) {
            return false;
        }
        a->frames = {b.node.ask(q)};
        a->first_us = 150 * kMs;
        a->timed = true;
        return true;
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(asked(b, third), 1u) << "waited for, not asked again";
    EXPECT_EQ(low_of(b, v), b.region(kLowAt, kLowBytes));
    EXPECT_EQ(line_of(b.s, "run timing"),
              "run timing  slowest answer 150 ms; silence judged at 2500 ms, "
              "under S3 and ISO's P2*; read twice after a re-ask: 0");
}

TEST(SessionOperationAnswersTest, ABlockAfterAReAskIsReadTwiceAndKeptWhenInStep)
{
    const Bytes third = read_of(kLowAt + 512, 256);
    const Bytes fourth = read_of(kLowAt + 768, 256);
    const Bytes fifth = read_of(kLowAt + 1024, 256);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.script = [&](const Bytes& q, size_t, Answer*) {
        return q == third && asked(b, third) == 1;
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(asked(b, third), 2u);
    EXPECT_EQ(asked(b, fourth), 2u) << "the block after the re-ask, twice";
    EXPECT_EQ(asked(b, fifth), 1u) << "once a block proved the replies in step";
    EXPECT_EQ(low_of(b, v), b.region(kLowAt, kLowBytes));
    EXPECT_NE(line_of(b.s, "run timing").find("read twice after a re-ask: 1"),
              std::string::npos)
        << line_of(b.s, "run timing");
}

TEST(SessionOperationAnswersTest, ALate63AfterAReAskEndsTheRunWithNothingKept)
{
    const Bytes third = read_of(kLowAt + 512, 256);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    Bytes stale;
    bool behind = false;
    b.script = [&](const Bytes& q, size_t, Answer* a) {
        if (q[0] != 0x23) {
            return false;
        }
        if (q == third && asked(b, third) == 1) {
            return true;
        }
        if (q == third && !behind) {
            behind = true;
            a->frames = {b.node.ask(q)};
            stale = b.node.ask(q);
            return true;
        }
        if (!behind) {
            return false;
        }
        a->frames = {stale};
        stale = b.node.ask(q);
        return true;
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_BAD_REPLY) << v.words;
    EXPECT_STREQ(v.words, "the block at offset 768 of \"low\", read twice "
                          "after a request asked again, did not match: "
                          "nothing was kept");
    EXPECT_STREQ(v.name, "");
    EXPECT_TRUE(b.files().empty());
}

TEST(SessionOperationAnswersTest, ASilenceWhileBlocksAreReadTwiceEndsTheRun)
{
    const Bytes third = read_of(kLowAt + 512, 256);
    const Bytes fourth = read_of(kLowAt + 768, 256);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.script = [&](const Bytes& q, size_t, Answer*) {
        return (q == third && asked(b, third) == 1) ||
               (q == fourth && asked(b, fourth) == 1);
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_NO_ANSWER) << v.words;
    EXPECT_EQ(asked(b, fourth), 1u) << "a second late reply could be in flight";
    EXPECT_TRUE(b.files().empty());
}
