
#include "j2534_hold_support.h"

#include <algorithm>

using namespace j2534_hold_test;

namespace {
bool overlaps_another(const std::vector<Exchange>& xs, size_t a)
{
    for (size_t i = 0; i < xs.size(); ++i) {
        if (i != a && xs[i].c != xs[a].c && xs[i].sent_us < xs[a].ended_us &&
            xs[a].sent_us < xs[i].ended_us) {
            return true;
        }
    }
    return false;
}

void expect_dues_order(const Bus& held, const Bus& plain, size_t min)
{
    for (uint32_t c = 0; c < held.e.chan_count; ++c) {
        const std::vector<Bytes> a = held.written(c);
        const std::vector<Bytes> b = plain.written(c);
        ASSERT_GE(a.size(), min) << "channel " << c;
        ASSERT_GE(b.size(), min) << "channel " << c;
        for (size_t i = 0; i < a.size() && i < b.size(); ++i) {
            ASSERT_EQ(a[i], b[i]) << "channel " << c << ", write " << i;
        }
    }
}

Bytes obd2_ecu(const ecuio_request& q)
{
    if (q.bytes[0] == 0x22) {
        return {0x62, q.bytes[1], q.bytes[2], 0x12, 0x34};
    }
    if (q.bytes[0] != 0x01) {
        return {0x7F, q.bytes[0], 0x11};
    }
    Bytes out = {0x41};
    for (uint8_t i = 1; i < q.len; ++i) {
        const uint8_t pid = q.bytes[i];
        out.push_back(pid);
        if (pid % 0x20 == 0) {
            const uint8_t bitmap[4] = {0xFF, 0xFF, 0xFF,
                                       uint8_t(pid == 0xE0 ? 0xFE : 0xFF)};
            out.insert(out.end(), bitmap, bitmap + 4);
        } else {
            out.insert(out.end(), ECUIO_OBD2_PID_BYTES[pid], uint8_t{0x2A});
        }
    }
    return out;
}

} // namespace

TEST(J2534HoldTest, ThreeModulesTwoSegmentedShareTheBus)
{
    {
        SCOPED_TRACE("three modules two segmented share the bus");
        for (const uint32_t segmented : {0x3u, 0x5u, 0x6u}) {
            Bus b;
            ASSERT_NO_FATAL_FAILURE(two_modules(b, 3));
            b.reply_of = [segmented](uint32_t c, const ecuio_request& q) {
                Bytes out = {0x62, q.bytes[1], q.bytes[2]};
                out.insert(out.end(), ((segmented >> c) & 1u) != 0 ? 17u : 2u,
                           uint8_t{0x2A});
                return out;
            };
            b.until(2000 * kMs);
            size_t n[3] = {};
            bool learned[3] = {};
            for (size_t i = 0; i < b.exchanges.size(); ++i) {
                const uint32_t c = b.exchanges[i].c;
                ++n[c];
                if (((segmented >> c) & 1u) != 0 && learned[c]) {
                    EXPECT_FALSE(overlaps_another(b.exchanges, i))
                        << "segmented " << segmented << ", exchange " << i;
                }
                learned[c] = true;
            }
            const uint32_t sf = segmented == 0x3u   ? 2
                                : segmented == 0x5u ? 1
                                                    : 0;
            const uint32_t s1 = sf == 0 ? 1 : 0;
            const uint32_t s2 = sf == 2 ? 1 : 2;
            EXPECT_GT(n[s1], 50u) << "segmented " << segmented;
            EXPECT_GT(n[s2], 50u) << "segmented " << segmented;
            EXPECT_LE(std::max(n[s1], n[s2]), std::min(n[s1], n[s2]) + 2)
                << "segmented " << segmented;
            EXPECT_GE(10 * n[sf], 16 * std::max(n[s1], n[s2]))
                << "segmented " << segmented;
            EXPECT_GE(n[0] + n[1] + n[2], 230u) << "segmented " << segmented;
        }
    }
    {
        SCOPED_TRACE("identification on two channels takes turns");
        const auto make = [](Bus& b) {
            ASSERT_TRUE(ecuio_engine_init(&b.e, 2));
            b.e.gap_us = 5 * kMs;
            ecuio_engine_identify(&b.e);
            b.reply_of = [](uint32_t, const ecuio_request& q) {
                if (q.len == 2 && q.bytes[0] == 0x09 && q.bytes[1] == 0x02) {
                    Bytes vin = {0x49, 0x02, 0x01};
                    vin.insert(vin.end(), 17u, uint8_t{0x41});
                    return vin;
                }
                return Bytes{0x7F, q.bytes[0], 0x31};
            };
        };
        Bus held;
        Bus plain;
        ASSERT_NO_FATAL_FAILURE(make(held));
        ASSERT_NO_FATAL_FAILURE(make(plain));
        plain.plain = true;
        held.until(1000 * kMs);
        plain.until(1000 * kMs);
        expect_dues_order(held, plain, ECUIO_IDENT_COUNT);
        for (size_t i = 0; i < held.exchanges.size(); ++i) {
            EXPECT_FALSE(overlaps_another(held.exchanges, i))
                << "exchange " << i;
        }
    }
}

TEST(J2534HoldTest, AChosenRowGoesUnlessTheFocusParkedItMeanwhile)
{
    {
        SCOPED_TRACE("a chosen row goes unless the focus parked it meanwhile");
        for (const bool parked_meanwhile : {true, false}) {
            ecuio_request_engine e;
            ASSERT_NO_FATAL_FAILURE(two_rows(e));
            e.requests[0].reply_frames = 3;
            j2534_hold hold;
            uint32_t held = 0;
            ASSERT_EQ(j2534_hold_next(hold, &e, 1, 0, &held), 1);
            ecuio_engine_sent(&e, 1, 1, true, 0);
            if (parked_meanwhile) {
                EXPECT_EQ(j2534_hold_next(hold, &e, 0, 0, &held),
                          ECUIO_ENGINE_NONE);
                ASSERT_EQ(hold.chosen[0], 0) << "row 0 waits as chosen";
            } else {
                hold.chosen[0] = 0;
                hold.rotating[0] = false;
            }
            e.requests[0].parked = 1;
            --e.chans[0].requests;
            const Bytes reply = {0x62, 0x1E, 0x80, 0x12, 0x34};
            (void)ecuio_engine_on_frame(&e, 1, reply.data(), 5, 4 * kMs,
                                        nullptr);
            const int32_t r = j2534_hold_next(hold, &e, 0, 4 * kMs, &held);
            EXPECT_EQ(r, parked_meanwhile ? ECUIO_ENGINE_NONE : 0)
                << (parked_meanwhile ? "parked meanwhile"
                                     : "parked when chosen");
            EXPECT_EQ(hold.chosen[0], ECUIO_ENGINE_NONE);
        }
    }
    {
        SCOPED_TRACE(
            "a chosen pack with a row parked meanwhile is not written");
        Bus b;
        ASSERT_TRUE(ecuio_engine_init(&b.e, 2));
        b.e.gap_us = 5 * kMs;
        b.e.pack = true;
        const uint8_t pids[] = {0x0C, 0x0D, 0x05, 0x0F, 0x11, 0x0B};
        for (const uint8_t pid : pids) {
            ASSERT_NO_FATAL_FAILURE(add_row(b.e, 0, {0x01, pid}));
        }
        ASSERT_NO_FATAL_FAILURE(add_row(b.e, 1, {0x22, 0x1E, 0x80}));
        ecuio_engine_probe(&b.e);
        b.reply_of = [](uint32_t, const ecuio_request& q) {
            return obd2_ecu(q);
        };
        for (int i = 0; i < 100000 && b.hold.chosen[0] != ECUIO_ENGINE_PACK &&
                        b.now < 2000 * kMs;
             ++i) {
            b.pass();
        }
        ASSERT_EQ(b.hold.chosen[0], ECUIO_ENGINE_PACK) << "no pack waited";
        ecuio_engine_channel& ch = b.e.chans[0];
        ASSERT_EQ(ch.pack_count, 6u);
        const uint32_t row = ch.pack_rows[2];
        const uint8_t pid = b.e.requests[row].bytes[1];
        b.e.requests[row].parked = 1;
        --ch.requests;
        const size_t from = b.exchanges.size();
        for (int i = 0; i < 100000 && b.hold.chosen[0] != ECUIO_ENGINE_NONE &&
                        b.now < 4000 * kMs;
             ++i) {
            b.pass();
        }
        ASSERT_EQ(b.hold.chosen[0], ECUIO_ENGINE_NONE);
        b.until(b.now + 200 * kMs);
        size_t writes = 0;
        for (size_t i = from; i < b.exchanges.size(); ++i) {
            const Exchange& x = b.exchanges[i];
            if (x.c != 0) {
                continue;
            }
            ++writes;
            EXPECT_EQ(std::find(x.bytes.begin() + 1, x.bytes.end(), pid),
                      x.bytes.end())
                << "write " << i << " asks the parked PID";
        }
        EXPECT_GT(writes, 0u) << "channel 0 goes on with the rest";
    }
}

void segmented_out(ecuio_request_engine& e)
{
    ASSERT_NO_FATAL_FAILURE(two_rows(e));
    e.gap_us = 5 * kMs;
    e.requests[0].reply_frames = 3;
    ecuio_engine_sent(&e, 0, 0, true, 0);
}

TEST(J2534HoldTest, AChannelIsSilentFromItsSecondWaitInARow)
{
    ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(segmented_out(e));
    j2534_hold hold;
    uint32_t held = 0;
    EXPECT_EQ(j2534_hold_next(hold, &e, 1, 10 * kMs, &held), ECUIO_ENGINE_NONE);
    EXPECT_EQ(held, 2u) << "channel 0 holds";
    const auto nothing = [](uint32_t, int32_t) {};
    j2534_hold_pass(hold, &e, ECUIO_ENGINE_WAIT_US, [](uint32_t) {}, nothing);
    EXPECT_EQ(hold.misses[0], 1u) << "channel 0's wait ran out";
    EXPECT_EQ(hold.misses[1], 0u);
    ecuio_engine_sent(&e, 0, 0, true, ECUIO_ENGINE_WAIT_US);
    j2534_hold_pass(
        hold, &e, 2 * ECUIO_ENGINE_WAIT_US, [](uint32_t) {}, nothing);
    EXPECT_EQ(hold.misses[0], 2u) << "and again";
    for (uint32_t m = 0; m <= 17; ++m) {
        hold.misses[0] = m;
        EXPECT_EQ(j2534_hold_silent(hold, &e, 0), m >= 2 && m != 8 && m != 16)
            << m << " in a row";
    }
    hold.misses[0] = 3;
    e.chans[0].quiet = true;
    for (uint32_t asks = 0; asks <= ECUIO_ENGINE_QUIET_STEP_COUNT; ++asks) {
        e.chans[0].quiet_asks = asks;
        EXPECT_EQ(j2534_hold_silent(hold, &e, 0), asks == 0 || asks >= 5)
            << asks << " steps asked";
    }
    e.chans[0].quiet = false;
    e.chans[0].quiet_asks = 0;
    for (int how = 0; how < 2; ++how) {
        hold.misses[0] = 2;
        ecuio_engine_sent(&e, 0, 0, true, 200 * kMs);
        e.chans[1].outstanding = ECUIO_ENGINE_NONE;
        e.chans[1].next_send_us = 0;
        held = 0;
        EXPECT_EQ(j2534_hold_next(hold, &e, 1, 210 * kMs, &held), 1)
            << "silent, channel 0 holds no one";
        e.chans[1].outstanding = ECUIO_ENGINE_NONE;
        if (how == 0) {
            j2534_hold_answered(hold, &e, 0);
        } else {
            j2534_hold_recovered(hold);
        }
        held = 0;
        EXPECT_EQ(j2534_hold_next(hold, &e, 1, 210 * kMs, &held),
                  ECUIO_ENGINE_NONE)
            << (how == 0 ? "after a frame" : "after a recovery");
        EXPECT_EQ(held, 2u);
    }
}

TEST(J2534HoldTest, HeldAndChosenChannelsWaitOnTheOthersReply)
{
    ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(segmented_out(e));
    j2534_hold hold;
    const int64_t now = 10 * kMs;
    uint32_t held = 0;
    ASSERT_EQ(j2534_hold_next(hold, &e, 1, now, &held), ECUIO_ENGINE_NONE);
    j2534_hold_pass_end(hold, held);
    EXPECT_EQ(ecuio_engine_next_event_us(&e, now), 0);
    EXPECT_EQ(j2534_hold_next_event_us(hold, &e, now),
              ECUIO_ENGINE_WAIT_US - now)
        << "held";
    hold.held = 0;
    hold.chosen[1] = 1;
    EXPECT_EQ(j2534_hold_next_event_us(hold, &e, now),
              ECUIO_ENGINE_WAIT_US - now)
        << "chosen";
    hold.chosen[1] = ECUIO_ENGINE_NONE;
    hold.held = 3;
    EXPECT_EQ(j2534_hold_next_event_us(hold, &e, now), 0);
    hold.held = 2;
    hold.on = false;
    EXPECT_EQ(j2534_hold_next_event_us(hold, &e, now), 0) << "off";
}

TEST(J2534HoldTest, ALongTalkBesideASingleFrameModuleLosesNothing)
{
    Bus b;
    ASSERT_TRUE(ecuio_engine_init(&b.e, 2));
    b.e.gap_us = 5 * kMs;
    ASSERT_NO_FATAL_FAILURE(add_row(b.e, 0, {0x22, 0x1E, 0x00}));
    ASSERT_NO_FATAL_FAILURE(add_row(b.e, 0, {0x22, 0x1E, 0x01}));
    const Bytes talk = {0x22, 0xD3, 0x01};
    b.reply_of = [&talk](uint32_t c, const ecuio_request& q) {
        if (c == 1 && Bytes(q.bytes, q.bytes + q.len) == talk) {
            Bytes out = {0x62, 0xD3, 0x01};
            out.insert(out.end(), 15u, uint8_t{0x2A});
            return out;
        }
        return Bytes{0x62, q.bytes[1], q.bytes[2], 0x12, 0x34};
    };
    b.lose = true;
    ecuio_talk_request q;
    q.pdu = talk.data();
    q.len = 3;
    q.echo = 3;
    uint32_t answered = 0;
    while (b.now < 3000 * kMs) {
        ecuio_talk_result r;
        if (ecuio_engine_talk_take(b.e.chans[1].talk, &r)) {
            answered += r.end == ecuio_talk_end::answered ? 1u : 0u;
        }
        (void)ecuio_engine_offer_talk(&b.e, 1, q, b.now);
        b.pass();
    }
    EXPECT_GT(answered, 20u);
    EXPECT_EQ(b.lost, 0u) << "an 18-byte reply held its bus alone";
}
