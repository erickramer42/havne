
#include "test_obd2_support.h"

TEST(RequestEngineTest, NegativeRepliesDropOnAnswersThatLast) {
    const struct {
        uint8_t nrc;
        uint8_t reason;
    } kCases[] = {{0x12, ECUIO_DROP_NOT_SUPPORTED},
                  {0x31, ECUIO_DROP_NOT_SUPPORTED},
                  {0x33, ECUIO_DROP_ACCESS},
                  {0x7F, ECUIO_DROP_ACCESS},
                  {0x22, 0}, {0x21, 0}, {0x10, 0}, {0x13, 0}, {0x14, 0}};
    for (const auto& k : kCases) {
        ecuio_request_engine e;
        ecuio_engine_init(&e, 1);
        const uint8_t unknown[3] = {0x22, 0x1E, 0x1D};
        const uint8_t known[3] = {0x22, 0x1E, 0x1C};
        ASSERT_EQ(ecuio_engine_add(&e, 0, unknown, 3),
                  ecuio_engine_add_result::added);
        ASSERT_EQ(ecuio_engine_add(&e, 0, known, 3),
                  ecuio_engine_add_result::added);
        ecuio_engine_probe(&e);
        ASSERT_EQ(ecuio_engine_due(&e, 0, 0), 0) << std::hex << int{k.nrc};
        ecuio_engine_sent(&e, 0, 0, true, 0);
        EXPECT_EQ(answer_negative(&e, 0, 0x22, k.nrc, 4 * kMs),
                  ecuio_reply::negative);
        EXPECT_EQ(e.requests[0].dropped, k.reason) << std::hex << int{k.nrc};
        EXPECT_EQ(e.requests[0].nrc, (k.reason != 0) ? k.nrc : 0)
            << std::hex << int{k.nrc};
        EXPECT_EQ(e.requests[1].dropped, 0u);
        EXPECT_EQ(e.chans[0].requests, (k.reason != 0) ? 1u : 2u);
    }
}

TEST(RequestEngineTest, TheBudgetEndsTheWalk)
{
    {
        SCOPED_TRACE("a resumed walk keeps the last walks probed flag");
        ecuio_request_engine e;
        ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0B, 0x0C}));
        ecuio_engine_probe(&e);
        ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, 0));
        ASSERT_EQ(answer_bitmap(&e, 0, 0x00, 0x00100001u, 4 * kMs),
                  ecuio_reply::positive);
        int64_t now = ECUIO_ENGINE_GAP_US;
        ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x20, now));
        ASSERT_TRUE(ecuio_engine_expire(&e, 0, now + ECUIO_ENGINE_WAIT_US));
        ASSERT_FALSE(e.chans[0].walking) << "silence ended the walk";

        ecuio_engine_probe(&e);
        ASSERT_TRUE(e.chans[0].walking);
        ecuio_channel_support_t s;
        ecuio_engine_support(&e, 0, &s);
        EXPECT_EQ(s.ranges, 0x1u);
        EXPECT_EQ(s.flags, ECUIO_SUPPORT_PROBED);
    }
    {
        SCOPED_TRACE("another pids answer asks the bitmap again once");
        const uint8_t run_time[4] = {0x41, 0x1F, 0x00, 0x01};
        {
            ecuio_request_engine e;
            ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0B, 0x0C}));
            ecuio_engine_probe(&e);
            int64_t now = 0;
            ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, now));
            EXPECT_EQ(ecuio_engine_on_frame(&e, 0, run_time, sizeof(run_time),
                                            now + 4 * kMs, nullptr),
                      ecuio_reply::none);
            now += ECUIO_ENGINE_WAIT_US;
            EXPECT_TRUE(ecuio_engine_expire(&e, 0, now));
            ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, now))
                << "the same bitmap again";
            EXPECT_EQ(answer_bitmap(&e, 0, 0x00, 0xBE1FA812u, now + 4 * kMs),
                      ecuio_reply::positive);
            now += ECUIO_ENGINE_WAIT_US;
            EXPECT_EQ(send_next(&e, 0, now), 0x13u)
                << "the walk ended with the chain: the label probe is next";
            const uint8_t sensors[3] = {0x41, 0x13, 0x0F};
            EXPECT_EQ(ecuio_engine_on_frame(&e, 0, sensors, sizeof(sensors),
                                            now + 4 * kMs, nullptr),
                      ecuio_reply::positive);
            EXPECT_EQ(send_next(&e, 0, now + ECUIO_ENGINE_WAIT_US), 0x0Cu)
                << "the walk ended with the chain, and dropped 0x0B";
            ecuio_channel_support_t s;
            ecuio_engine_support(&e, 0, &s);
            EXPECT_EQ(s.ranges, 0x1u);
        }
        {
            ecuio_request_engine e;
            ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0B, 0x0C}));
            ecuio_engine_probe(&e);
            int64_t now = 0;
            for (int ask = 0; ask < 2; ++ask) {
                ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, now));
                (void)ecuio_engine_on_frame(&e, 0, run_time, sizeof(run_time),
                                            now + 4 * kMs, nullptr);
                now += ECUIO_ENGINE_WAIT_US;
                EXPECT_TRUE(ecuio_engine_expire(&e, 0, now));
            }
            EXPECT_EQ(send_next(&e, 0, now), 0x0Bu) << "the walk ended, once";
            ecuio_channel_support_t s;
            ecuio_engine_support(&e, 0, &s);
            EXPECT_EQ(s.ranges, 0u);
            EXPECT_EQ(s.dropped, 0u);
        }
    }
    {
        SCOPED_TRACE("the budget ends the walk");
        ecuio_request_engine e;
        ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0B, 0x0C, 0x2E}));
        ecuio_engine_probe(&e);
        ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, 0));
        EXPECT_EQ(
            answer_negative(&e, 0, 0x01, ECUIO_NRC_RESPONSE_PENDING, 10 * kMs),
            ecuio_reply::pending);
        const int64_t late = ECUIO_ENGINE_PROBE_BUDGET_US - 10 * kMs;
        EXPECT_EQ(answer_bitmap(&e, 0, 0x00, 0xBE1FA813u, late),
                  ecuio_reply::positive);
        EXPECT_EQ(send_next(&e, 0, ECUIO_ENGINE_PROBE_BUDGET_US), 0x0Cu)
            << "the walk asked past its budget";
        EXPECT_EQ(e.requests[0].dropped, ECUIO_DROP_BITMAP)
            << "0x0B's bit is clear";
        EXPECT_EQ(e.requests[2].dropped, 0u) << "0x2E wasn't reached";

        ecuio_channel_support_t s;
        ecuio_engine_support(&e, 0, &s);
        EXPECT_EQ(s.ranges, 0x1u);
        EXPECT_EQ(s.flags, ECUIO_SUPPORT_PROBED);
    }
    {
        SCOPED_TRACE("a refused bitmap ends the walk");
        ecuio_request_engine e;
        ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0C}));
        ecuio_engine_probe(&e);
        ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, 0));
        EXPECT_EQ(answer_negative(&e, 0, 0x01, 0x12, 4 * kMs),
                  ecuio_reply::negative);
        EXPECT_EQ(send_next(&e, 0, ECUIO_ENGINE_GAP_US), 0x0Cu);
        EXPECT_EQ(e.requests[0].dropped, 0u);

        ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0C, 0x0D}));
        const uint8_t did[3] = {0x22, 0x1E, 0x1C};
        ASSERT_EQ(ecuio_engine_add(&e, 0, did, 3),
                  ecuio_engine_add_result::added);
        ecuio_engine_probe(&e);
        ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, 0));
        EXPECT_EQ(answer_negative(&e, 0, 0x01, 0x11, 4 * kMs),
                  ecuio_reply::negative);
        EXPECT_EQ(e.requests[0].dropped, ECUIO_DROP_SERVICE);
        EXPECT_EQ(e.requests[1].dropped, ECUIO_DROP_SERVICE);
        EXPECT_EQ(send_next(&e, 0, ECUIO_ENGINE_GAP_US), 0x1Eu)
            << "the DID stays";

        ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0B}));
        ecuio_engine_probe(&e);
        ASSERT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, 0));
        const uint8_t short_bitmap[3] = {0x41, 0x00, 0xBE};
        EXPECT_EQ(
            ecuio_engine_on_frame(&e, 0, short_bitmap, 3, 4 * kMs, nullptr),
            ecuio_reply::positive);
        EXPECT_EQ(send_next(&e, 0, ECUIO_ENGINE_GAP_US), 0x0Bu);
        EXPECT_EQ(e.chans[0].ranges, 0u);
    }
}
