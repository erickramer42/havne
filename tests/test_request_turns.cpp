// File/layer: tests/test_request_turns.cpp | test_obd2, Qt-free
// Testing: UNIT: RequestTurnsTest (which channel asks next on an adapter
//          that asks one channel at a time, request_turns.h, and each
//          channel's walk budget, with the time passed in)

#include "request_turns_support.h"

using namespace request_turns_test;

/* Each channel's budget starts at its own first bitmap: a walk whose
 * first bitmap goes 1.5 s after the probe still walks, and ends a second
 * after that bitmap */
TEST(RequestTurnsTest, TheWalksSecondStartsAtItsFirstBitmap)
{
    auto a = adapter(1);
    add(&a->e, 0, {0x01, 0x0C});
    ecuio_engine_probe(&a->e);
    int64_t now = 1500 * kMs;
    const uint8_t bitmaps[] = {0x00, 0x20};
    for (const uint8_t pid : bitmaps) {
        ASSERT_EQ(ecuio_engine_due(&a->e, 0, now), ECUIO_ENGINE_ONCE)
            << "the walk ended at " << now;
        ASSERT_EQ(a->e.chans[0].once.bytes[1], pid);
        ecuio_engine_sent(&a->e, 0, ECUIO_ENGINE_ONCE, true, now);
        const Bytes r = answer({0x01, pid});
        (void)ecuio_engine_on_frame(&a->e, 0, r.data(),
                                    static_cast<uint16_t>(r.size()),
                                    now + 50 * kMs, nullptr);
        now += 100 * kMs;
    }
    /* a pending reply holds the third past the walk's own second */
    ASSERT_EQ(ecuio_engine_due(&a->e, 0, now), ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&a->e, 0, ECUIO_ENGINE_ONCE, true, now);
    const uint8_t pending[3] = {0x7F, 0x01, ECUIO_NRC_RESPONSE_PENDING};
    (void)ecuio_engine_on_frame(&a->e, 0, pending, 3, now + kMs, nullptr);
    const int64_t late = 1500 * kMs + ECUIO_ENGINE_PROBE_BUDGET_US;
    const Bytes r = answer({0x01, 0x40});
    (void)ecuio_engine_on_frame(&a->e, 0, r.data(),
                                static_cast<uint16_t>(r.size()), late, nullptr);
    EXPECT_FALSE(a->e.chans[0].walking) << "the walk asked past its second";
    EXPECT_EQ(a->e.chans[0].ranges, 0x7u);
}

/* Four channels with rows ahead of a fifth with none, the keep-alive at
 * its longest: the fifth's keep-alive goes out next when it falls due,
 * not after one exchange on each channel between */
TEST(RequestTurnsTest, ADueKeepAliveIsAskedNextPastEveryChannelBetween)
{
    auto a = adapter(5);
    for (uint32_t c = 0; c < 4; ++c) {
        dids(&a->e, c, 40, static_cast<int>(c) * 0x40);
    }
    ASSERT_TRUE(
        ecuio_engine_session(&a->e, 0x03, ECUIO_ENGINE_KEEPALIVE_MAX_US));
    a->ecus = [](uint32_t, const Bytes& q) { return in_session(q); };
    a->until(30000 * kMs);
    int keeps = 0;
    int64_t last = -1;
    for (const Sent& x : a->sent) {
        if (x.c != 4) {
            continue;
        }
        if (last >= 0) {
            EXPECT_LE(x.at_us - last,
                      ECUIO_ENGINE_KEEPALIVE_MAX_US + 2 * a->exchange_us)
                << "channel 4 waited on the channels between";
        }
        last = x.at_us;
        keeps += x.bytes[0] == 0x3E ? 1 : 0;
    }
    EXPECT_GE(keeps, 5);
    for (uint32_t c = 0; c < 5; ++c) {
        EXPECT_EQ(a->e.chans[c].session_lost, 0u) << "channel " << c;
    }
}

/* A walking channel waits out a floor longer than its exchanges, so its
 * second holds its own bitmaps, one a floor (100 ms): handed on at each
 * floor, two busy channels' exchanges (60 ms each) would come between
 * them, and eight wouldn't fit in the second */
TEST(RequestTurnsTest, AWalkWaitsOutALongFloor)
{
    auto a = adapter(3);
    dids(&a->e, 0, 30, 0x40);
    add(&a->e, 1, {0x01, 0x0C});
    dids(&a->e, 2, 30, 0x80);
    a->e.gap_us = 100 * kMs;
    a->exchange_us = 60 * kMs;
    a->ecus = [](uint32_t, const Bytes& q) { return answer(q); };
    ecuio_engine_probe(&a->e);
    a->until(4000 * kMs);
    EXPECT_TRUE(a->e.chans[1].walked) << "the walk stopped short";
    EXPECT_EQ(a->e.chans[1].ranges, 0xFFu);
}

/* A recovery while a bitmap is held pending gives the walk a new second:
 * the bitmap's late answer, past the old second, carries the walk on */
TEST(RequestTurnsTest, ARecoveryGivesAPendingBitmapANewSecond)
{
    auto a = adapter(1);
    add(&a->e, 0, {0x01, 0x0C});
    ecuio_engine_probe(&a->e);
    ASSERT_EQ(ecuio_engine_due(&a->e, 0, 0), ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&a->e, 0, ECUIO_ENGINE_ONCE, true, 0);
    const uint8_t pending[3] = {0x7F, 0x01, ECUIO_NRC_RESPONSE_PENDING};
    ASSERT_EQ(ecuio_engine_on_frame(&a->e, 0, pending, 3, 10 * kMs, nullptr),
              ecuio_reply::pending);
    ecuio_engine_probe(&a->e); /* the driver's recovery, at 1.5 s */
    const Bytes r = answer({0x01, 0x00});
    const int64_t late = 2000 * kMs;
    ASSERT_EQ(ecuio_engine_on_frame(&a->e, 0, r.data(),
                                    static_cast<uint16_t>(r.size()), late,
                                    nullptr),
              ecuio_reply::positive);
    EXPECT_TRUE(a->e.chans[0].walking) << "the old second ended the walk";
    ASSERT_EQ(ecuio_engine_due(&a->e, 0, late + ECUIO_ENGINE_GAP_US),
              ECUIO_ENGINE_ONCE);
    EXPECT_EQ(a->e.chans[0].once.bytes[1], 0x20u);
}

/* The same for a bitmap whose wait ends after another PID's answer came
 * while it waited: after a recovery it is asked once more */
TEST(RequestTurnsTest, ARecoveryLetsAStrayBitmapBeAskedAgain)
{
    auto a = adapter(1);
    add(&a->e, 0, {0x01, 0x0C});
    ecuio_engine_probe(&a->e);
    ASSERT_EQ(ecuio_engine_due(&a->e, 0, 0), ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&a->e, 0, ECUIO_ENGINE_ONCE, true, 0);
    const uint8_t pending[3] = {0x7F, 0x01, ECUIO_NRC_RESPONSE_PENDING};
    ASSERT_EQ(ecuio_engine_on_frame(&a->e, 0, pending, 3, 10 * kMs, nullptr),
              ecuio_reply::pending);
    const uint8_t stray[4] = {0x41, 0x0C, 0x1F, 0x40};
    (void)ecuio_engine_on_frame(&a->e, 0, stray, 4, 20 * kMs, nullptr);
    ASSERT_TRUE(a->e.chans[0].walk_stray);
    ecuio_engine_probe(&a->e); /* the driver's recovery */
    ASSERT_TRUE(ecuio_engine_expire(&a->e, 0, 6000 * kMs));
    EXPECT_TRUE(a->e.chans[0].walking) << "the old second ended the walk";
    EXPECT_TRUE(a->e.chans[0].walk_reasked);
}

/* A scanned DID whose write keeps failing holds the slot ahead of the
 * walk: that isn't the walk being asked, so the turn still ends at its
 * second and the other channel asks */
TEST(RequestTurnsTest, AOneShotAheadOfTheWalkEndsItsTurnAtASecond)
{
    auto a = adapter(2);
    add(&a->e, 0, {0x01, 0x0C});
    ASSERT_TRUE(ecuio_engine_scan_add(&a->e, 0, 0xD100));
    dids(&a->e, 1, 1, 0x80);
    a->ecus = [](uint32_t, const Bytes& q) { return answer(q); };
    a->unsent = [](uint32_t c, const Bytes& q) {
        return c == 0 && q.size() == 3 && q[0] == 0x22 && q[1] == 0xD1;
    };
    for (int i = 0; i < 50 && !a->e.chans[0].scanning; ++i) {
        a->pass();
    }
    ASSERT_TRUE(a->e.chans[0].scanning);
    ecuio_engine_probe(&a->e);
    ASSERT_TRUE(a->e.chans[0].walking);
    const size_t before = a->sent.size();
    a->until(a->now + 3000 * kMs);
    int other = 0;
    for (size_t i = before; i < a->sent.size(); ++i) {
        other += a->sent[i].c == 1 ? 1 : 0;
    }
    EXPECT_GE(other, 2) << "the failing write kept the turn";
}

/* The last module's bits are its own: held, channel 31 is passed over,
 * the turn it holds too, and a channel that shares its low bits (15)
 * still asks; its walk away from the turn is bit 31 alone */
TEST(RequestTurnsTest, TheLastModulesBitsAreItsOwn)
{
    constexpr uint32_t last = ECUIO_MAX_CHANNELS - 1;
    auto a = adapter(ECUIO_MAX_CHANNELS);
    dids(&a->e, 15, 4);
    dids(&a->e, last, 4, 0x40);
    a->ecus = [](uint32_t, const Bytes& q) { return answer(q); };
    for (int i = 0; i < 1000 && (a->sent.empty() || a->sent.back().c != last);
         ++i) {
        a->pass();
    }
    ASSERT_EQ(a->sent.back().c, last) << "channel 31 holds the turn";
    a->held = 1u << last;
    const size_t from = a->sent.size();
    a->asks(from + 12);
    for (const uint32_t c : a->channels(from)) {
        EXPECT_EQ(c, 15u) << "a held channel 31 asks nothing";
    }

    auto w = adapter(ECUIO_MAX_CHANNELS);
    add(&w->e, last, {0x01, 0x0C});
    ecuio_engine_probe(&w->e);
    ecuio_engine_turns t;
    ecuio_engine_channel& ch = w->e.chans[last];
    int64_t now = 100 * kMs;
    ASSERT_EQ(ecuio_engine_turn_due(&w->e, t, last, now), ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&w->e, last, ECUIO_ENGINE_ONCE, true, now);
    const Bytes r = answer({0x01, 0x00});
    now += 90 * kMs;
    ASSERT_EQ(ecuio_engine_on_frame(&w->e, last, r.data(),
                                    static_cast<uint16_t>(r.size()), now,
                                    nullptr),
              ecuio_reply::positive);
    ASSERT_TRUE(ch.walking);
    ecuio_engine_turn_left(&w->e, t, last, now);
    EXPECT_EQ(t.walk_away, 1u << last);
    const int64_t until = ch.walk_until_us;
    ch.next_send_us = now + 400 * kMs;
    EXPECT_EQ(ecuio_engine_turn_due(&w->e, t, last, now + 100 * kMs),
              ECUIO_ENGINE_NONE);
    EXPECT_EQ(ch.walk_until_us, until + 100 * kMs) << "its second stands still";
    ASSERT_EQ(ecuio_engine_turn_due(&w->e, t, last, now + 400 * kMs),
              ECUIO_ENGINE_ONCE);
    EXPECT_EQ(t.walk_away, 0u) << "it asks: away no more";
}

/* A held channel past bit 15 is its own: channel 16 held neither cuts
 * channel 0's floor short nor has its session request end a turn, where
 * channel 0's bit would say it isn't held */
TEST(RequestTurnsTest, AHeldChannelPastBitFifteenIsItsOwn)
{
    constexpr uint32_t n = 17;
    auto a = adapter(n);
    dids(&a->e, 0, 4);
    dids(&a->e, 16, 4, 0x80);
    const int64_t now = 100 * kMs;
    a->e.chans[0].next_send_us = now + 3 * ECUIO_ENGINE_GAP_US;
    a->e.chans[16].next_send_us = now + ECUIO_ENGINE_GAP_US;
    EXPECT_EQ(ecuio_engine_turn_floor_us(&a->e, 0, 0, now), 0)
        << "channel 16 asks first";
    EXPECT_EQ(ecuio_engine_turn_floor_us(&a->e, 0, 1u << 16, now),
              3 * ECUIO_ENGINE_GAP_US)
        << "held, channel 16 asks nothing";

    ASSERT_TRUE(
        ecuio_engine_session(&a->e, 0x03, ECUIO_ENGINE_KEEPALIVE_MIN_US));
    for (uint32_t c = 0; c < 16; ++c) {
        a->e.chans[c].session_step = ECUIO_SESSION_STATE_REFUSED;
    }
    const int64_t later = now + ECUIO_ENGINE_GAP_US;
    ASSERT_EQ(ecuio_engine_turn_session(&a->e, 0, n, later), 16u);
    EXPECT_EQ(ecuio_engine_turn_session(&a->e, 1u << 16, n, later), n)
        << "held, its session request is no one's turn";
}
