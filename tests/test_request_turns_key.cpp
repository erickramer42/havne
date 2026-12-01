// File/layer: tests/test_request_turns_key.cpp | test_obd2, Qt-free
// Testing: UNIT: RequestTurnsTest (request_turns.h and a key's window:
//          whose turn an offered key takes, and what a turn taken from
//          a walk leaves of its budget, with the time passed in)

#include "request_turns_support.h"

using namespace request_turns_test;

namespace {

/* What key_turn's ECUs answer: a level 01 seed, its key by the echo
 * bytes the one-shot holds, and every DID */
const Bytes kSeed = {0x27, 0x01};
const Bytes kKeyEcho = {0x27, 0x02};
const Bytes kKey = {0x27, 0x02, 0x11, 0x22, 0x33, 0x44};

Bytes key_ecu(uint32_t, const Bytes& q)
{
    if (q == kSeed) {
        return {0x67, 0x01, 0x5A, 0x17, 0xC3, 0x08};
    }
    return q == kKeyEcho ? Bytes{0x67, 0x02} : answer(q);
}

/* Channel c's seed offered with a window of 300 ms, sent and answered */
void seed_on(Adapter* a, uint32_t c)
{
    ecuio_talk_request q;
    q.pdu = kSeed.data();
    q.len = 2;
    q.echo = 2;
    q.kind = ecuio_talk_kind::seed;
    q.window_us = 300 * kMs;
    ASSERT_EQ(ecuio_engine_offer_talk(&a->e, c, q, a->now),
              ecuio_talk_offer::taken);
    ecuio_talk_result settled;
    for (int i = 0;
         i < 200 && !ecuio_engine_talk_take(a->e.chans[c].talk, &settled);
         ++i) {
        a->pass();
    }
    ASSERT_EQ(settled.end, ecuio_talk_end::answered);
}

ecuio_talk_offer offer_key(Adapter* a, uint32_t c = 2)
{
    ecuio_talk_request k;
    k.pdu = kKey.data();
    k.len = 6;
    k.echo = 2;
    k.kind = ecuio_talk_kind::key;
    return ecuio_engine_offer_talk(&a->e, c, k, a->now);
}

} // namespace

namespace {

/* The bitmaps channel 0 was asked, from the from-th request on */
std::vector<uint8_t> bitmaps(const Adapter& a, size_t from)
{
    std::vector<uint8_t> out;
    for (size_t i = from; i < a.sent.size(); ++i) {
        const Sent& x = a.sent[i];
        if (x.c == 0 && x.bytes.size() == 2 && x.bytes[0] == 0x01 &&
            x.bytes[1] % 0x20 == 0) {
            out.push_back(x.bytes[1]);
        }
    }
    return out;
}

const std::vector<uint8_t> kWholeWalk = {0x00, 0x20, 0x40, 0x60,
                                         0x80, 0xA0, 0xC0, 0xE0};

} // namespace

/* A walk's second holds its channel's own exchanges only. A key on
 * another channel takes the turn two bitmaps in (rule 5), and that
 * channel then asks its forty rows for a second: the walk goes on from
 * its third bitmap with the rest of its second, and walks the table. */
TEST(RequestTurnsTest, AWalkInterruptedByAKeyStillWalksItsTable)
{
    auto a = adapter(2);
    add(&a->e, 0, {0x01, 0x0C});
    dids(&a->e, 1, 40);
    a->ecus = key_ecu;
    a->until(500 * kMs);
    seed_on(a.get(), 1);
    ASSERT_FALSE(::testing::Test::HasFailure());
    ecuio_engine_probe(&a->e);
    ASSERT_TRUE(a->e.chans[0].walking);
    const size_t from = a->sent.size();
    a->pass();
    a->pass();
    ASSERT_EQ(bitmaps(*a, from), (std::vector<uint8_t>{0x00, 0x20}));
    ASSERT_EQ(offer_key(a.get(), 1), ecuio_talk_offer::taken);
    a->pass();
    ASSERT_EQ(a->sent.back().c, 1u);
    ASSERT_EQ(a->sent.back().bytes, kKeyEcho);
    const size_t keyed = a->sent.size();
    a->until(a->now + 3000 * kMs);
    size_t rows = 0;
    while (keyed + rows < a->sent.size() && a->sent[keyed + rows].c == 1) {
        ++rows;
    }
    EXPECT_GE(static_cast<int64_t>(rows) * a->exchange_us,
              ECUIO_ENGINE_PROBE_BUDGET_US - 2 * a->exchange_us)
        << "channel 1 kept the turn past the rest of the walk's second";
    EXPECT_EQ(bitmaps(*a, from), kWholeWalk);
    EXPECT_FALSE(a->e.chans[0].walking);
}

/* The budget's bookkeeping by itself: a walk is away from its turn's end
 * to its channel's next request, each stretch counted once, and a channel
 * that isn't walking is never away */
TEST(RequestTurnsTest, AWalksSecondStandsStillWhileItsChannelIsAway)
{
    auto a = adapter(2);
    add(&a->e, 0, {0x01, 0x0C});
    dids(&a->e, 1, 1);
    ecuio_engine_probe(&a->e);
    ecuio_engine_turns t;
    ecuio_engine_channel& ch = a->e.chans[0];
    int64_t now = 100 * kMs;
    ASSERT_EQ(ecuio_engine_turn_due(&a->e, t, 0, now), ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&a->e, 0, ECUIO_ENGINE_ONCE, true, now);
    const int64_t until = ch.walk_until_us;
    ASSERT_EQ(until, now + ECUIO_ENGINE_PROBE_BUDGET_US);
    const Bytes r = answer({0x01, 0x00});
    now += 90 * kMs;
    ASSERT_EQ(ecuio_engine_on_frame(&a->e, 0, r.data(),
                                    static_cast<uint16_t>(r.size()), now,
                                    nullptr),
              ecuio_reply::positive);
    ASSERT_TRUE(ch.walking);
    EXPECT_EQ(t.walk_away, 0u);

    ecuio_engine_turn_left(&a->e, t, 1, now);
    EXPECT_EQ(t.walk_away, 0u) << "channel 1 isn't walking";
    ecuio_engine_turn_left(&a->e, t, 0, now);
    EXPECT_EQ(t.walk_away, 1u);
    /* asked twice before its floor has passed: nothing, and away still */
    ch.next_send_us = now + 400 * kMs;
    EXPECT_EQ(ecuio_engine_turn_due(&a->e, t, 0, now + 100 * kMs),
              ECUIO_ENGINE_NONE);
    EXPECT_EQ(ch.walk_until_us, until + 100 * kMs);
    EXPECT_EQ(ecuio_engine_turn_due(&a->e, t, 0, now + 300 * kMs),
              ECUIO_ENGINE_NONE);
    EXPECT_EQ(ch.walk_until_us, until + 300 * kMs) << "each stretch once";
    EXPECT_EQ(t.walk_away, 1u);
    ASSERT_EQ(ecuio_engine_turn_due(&a->e, t, 0, now + 400 * kMs),
              ECUIO_ENGINE_ONCE);
    EXPECT_EQ(ch.once.bytes[1], 0x20u);
    EXPECT_EQ(ch.walk_until_us, until + 400 * kMs);
    EXPECT_EQ(t.walk_away, 0u) << "it asks: away no more";
    ecuio_engine_sent(&a->e, 0, ECUIO_ENGINE_ONCE, true, now + 400 * kMs);
    EXPECT_EQ(ecuio_engine_turn_due(&a->e, t, 0, now + 450 * kMs),
              ECUIO_ENGINE_NONE);
    EXPECT_EQ(ch.walk_until_us, until + 400 * kMs)
        << "its own exchange is its second's";

    /* a walk the driver's recovery started again takes a new second */
    ecuio_engine_turn_left(&a->e, t, 0, now + 450 * kMs);
    ecuio_engine_probe(&a->e);
    ASSERT_FALSE(ch.walk_timed);
    const int64_t before = ch.walk_until_us;
    (void)ecuio_engine_turn_due(&a->e, t, 0, now + 900 * kMs);
    EXPECT_EQ(ch.walk_until_us, before)
        << "nothing added to a second not begun";
}
