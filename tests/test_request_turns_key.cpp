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
