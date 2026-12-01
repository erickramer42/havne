// File/layer: tests/test_j2534_hold.cpp | test_obd2, Qt-free
// Testing: UNIT: J2534HoldTest (core/src/j2534_hold.h: the J2534 worker's
//          hold for Known Issue #42, against a bus of modules answering
//          with the time passed in)

#include "j2534_hold_support.h"

#include <algorithm>

using namespace j2534_hold_test;

namespace {

/* Whether exchange a, a segmented one, overlaps any other channel's
 * exchange on the bus */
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

/* Each channel's writes against a pass with no hold: the same requests in
 * the same order, as far as the shorter run goes, and at least min each */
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

/* A Service 01 ECU at J1979's lengths, every bitmap listing every PID and
 * the next, packs answered whole; a DID's answer two bytes; any other
 * service refused */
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

/* Channel 0's long row, its def reading past a Single Frame, beside a
 * short row of its own and two Single Frame modules, the VX's loss on:
 * its reply holds the bus at its own time but is handed over 103 ms after
 * the write, past the 100 ms wait, while the short row is out. That late
 * reply teaches the row its frames, so every ask of it goes alone and no
 * reply is lost; a row a late reply taught nothing would count one frame
 * from its first wait on and share the bus at every lap */
TEST(J2534HoldTest, AReplyHandedOverLateTeachesItsRow)
{
    Bus b;
    ASSERT_NO_FATAL_FAILURE(two_modules(b, 3));
    const uint8_t shorter[3] = {0x22, 0x1E, 0x01};
    ASSERT_EQ(ecuio_engine_add(&b.e, 0, shorter, 3),
              ecuio_engine_add_result::added);
    b.e.requests[0].long_defs = 1;
    b.handed_of_us[0] = 103 * kMs;
    b.lose = true;
    b.reply_of = [](uint32_t c, const ecuio_request& q) {
        Bytes out = {0x62, q.bytes[1], q.bytes[2]};
        const bool long_row = c == 0 && q.bytes[2] == 0x00;
        out.insert(out.end(), long_row ? 17u : 2u, uint8_t{0x2A});
        return out;
    };
    b.until(2000 * kMs);
    size_t asks = 0;
    for (size_t i = 0; i < b.exchanges.size(); ++i) {
        const Exchange& x = b.exchanges[i];
        if (x.c == 0 && x.bytes == Bytes{0x22, 0x1E, 0x00}) {
            ++asks;
            EXPECT_FALSE(x.answered) << "handed over past its wait";
            EXPECT_FALSE(overlaps_another(b.exchanges, i)) << "ask " << asks;
        }
    }
    EXPECT_GE(asks, 5u);
    EXPECT_EQ(b.lost, 0u);
    EXPECT_EQ(b.e.requests[0].reply_frames, 3u);
}

/* Three modules, two answering segmented, one row each: wherever the two
 * stand in channel order, they take turns, the Single Frame module goes
 * at each segmented exchange's end, and no segmented exchange shares the
 * bus */
TEST(J2534HoldTest, ThreeModulesTwoSegmentedShareTheBus)
{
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
        const uint32_t sf = segmented == 0x3u ? 2 : segmented == 0x5u ? 1 : 0;
        const uint32_t s1 = sf == 0 ? 1 : 0;
        const uint32_t s2 = sf == 2 ? 1 : 2;
        /* each segmented exchange (13 ms) with a Single Frame one (3 ms)
         * beside it: about 2000 / 32 each, twice that for the third, 250
         * in all, where equal turns give 211 */
        EXPECT_GT(n[s1], 50u) << "segmented " << segmented;
        EXPECT_GT(n[s2], 50u) << "segmented " << segmented;
        EXPECT_LE(std::max(n[s1], n[s2]), std::min(n[s1], n[s2]) + 2)
            << "segmented " << segmented;
        EXPECT_GE(10 * n[sf], 16 * std::max(n[s1], n[s2]))
            << "segmented " << segmented;
        EXPECT_GE(n[0] + n[1] + n[2], 230u) << "segmented " << segmented;
    }
}

/* Identification on two channels: every item is expected segmented, so
 * the channels take turns item by item, each list in its own order, and no
 * two exchanges share the bus */
TEST(J2534HoldTest, IdentificationOnTwoChannelsTakesTurns)
{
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
        EXPECT_FALSE(overlaps_another(held.exchanges, i)) << "exchange " << i;
    }
}

/* A chosen row the focus parked while it waited is dropped, not written;
 * a row that was parked when chosen (an unpicked session's check, asked
 * outside the rotation) still goes */
TEST(J2534HoldTest, AChosenRowGoesUnlessTheFocusParkedItMeanwhile)
{
    for (const bool parked_meanwhile : {true, false}) {
        ecuio_request_engine e;
        ASSERT_TRUE(ecuio_engine_init(&e, 2));
        const uint8_t a[3] = {0x22, 0x1E, 0x00};
        const uint8_t b[3] = {0x22, 0x1E, 0x80};
        ASSERT_EQ(ecuio_engine_add(&e, 0, a, 3),
                  ecuio_engine_add_result::added);
        ASSERT_EQ(ecuio_engine_add(&e, 1, b, 3),
                  ecuio_engine_add_result::added);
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
            hold.chosen[0] = 0; /* a check row, chosen while parked */
            hold.rotating[0] = false;
        }
        e.requests[0].parked = 1;
        --e.chans[0].requests;
        const Bytes reply = {0x62, 0x1E, 0x80, 0x12, 0x34};
        (void)ecuio_engine_on_frame(&e, 1, reply.data(), 5, 4 * kMs, nullptr);
        const int32_t r = j2534_hold_next(hold, &e, 0, 4 * kMs, &held);
        EXPECT_EQ(r, parked_meanwhile ? ECUIO_ENGINE_NONE : 0)
            << (parked_meanwhile ? "parked meanwhile" : "parked when chosen");
        EXPECT_EQ(hold.chosen[0], ECUIO_ENGINE_NONE);
    }
}

/* A chosen pack one of whose rows the focus parked while it waited is
 * dropped, not written: no value goes out for a signal the pick left */
TEST(J2534HoldTest, AChosenPackWithARowParkedMeanwhileIsNotWritten)
{
    Bus b;
    ASSERT_TRUE(ecuio_engine_init(&b.e, 2));
    b.e.gap_us = 5 * kMs;
    b.e.pack = true;
    const uint8_t pids[] = {0x0C, 0x0D, 0x05, 0x0F, 0x11, 0x0B};
    for (const uint8_t pid : pids) {
        const uint8_t q[2] = {0x01, pid};
        ASSERT_EQ(ecuio_engine_add(&b.e, 0, q, 2),
                  ecuio_engine_add_result::added);
    }
    const uint8_t did[3] = {0x22, 0x1E, 0x80};
    ASSERT_EQ(ecuio_engine_add(&b.e, 1, did, 3),
              ecuio_engine_add_result::added);
    ecuio_engine_probe(&b.e);
    b.reply_of = [](uint32_t, const ecuio_request& q) { return obd2_ecu(q); };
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

/* A request in a pending wait (7F 22 78: 5.05 s) holds no one. Under
 * ?session=03 the other channel goes on asking and keeps its session;
 * waiting out the pending reply would stop its data for 5 s and lapse its
 * session past S3 */
TEST(J2534HoldTest, APendingReplyHoldsNoOneAndTheOthersKeepTheirSession)
{
    Bus b;
    ASSERT_TRUE(ecuio_engine_init(&b.e, 2));
    b.e.gap_us = 5 * kMs;
    ASSERT_TRUE(ecuio_engine_session(&b.e, ECUIO_SESSION_EXTENDED,
                                     ECUIO_ENGINE_KEEPALIVE_US));
    const uint8_t did[3] = {0x22, 0x1E, 0x80};
    ASSERT_EQ(ecuio_engine_add(&b.e, 1, did, 3),
              ecuio_engine_add_result::added);
    ASSERT_TRUE(ecuio_engine_scan_add(&b.e, 0, 0xF190)); /* segmented */
    b.reply_of = [](uint32_t, const ecuio_request& q) {
        switch (q.bytes[0]) {
        case 0x10:
            return Bytes{0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};
        case 0x3E:
            return Bytes{0x7E, 0x00};
        default:
            break;
        }
        if (q.bytes[1] == 0xF1) {
            return Bytes{0x7F, 0x22, 0x78}; /* its answer never comes */
        }
        return Bytes{0x62, q.bytes[1], q.bytes[2], 0x12, 0x34};
    };
    b.until(7000 * kMs);
    const Exchange* pending = nullptr;
    for (const Exchange& x : b.exchanges) {
        pending =
            pending == nullptr && x.c == 0 && x.bytes[1] == 0xF1 ? &x : pending;
    }
    ASSERT_NE(pending, nullptr);
    EXPECT_GE(pending->ended_us - pending->sent_us, 5000 * kMs);
    int64_t last = pending->sent_us;
    for (const Exchange& x : b.exchanges) {
        if (x.c == 1 && x.sent_us > pending->sent_us &&
            x.sent_us < pending->ended_us) {
            EXPECT_LT(x.sent_us - last, 50 * kMs) << "channel 1 held";
            last = x.sent_us;
        }
    }
    EXPECT_GT(last, pending->ended_us - 50 * kMs);
    EXPECT_EQ(b.e.chans[1].session_lost, 0u);
}

/* Two channels, channel 0's segmented row out at 0 and channel 1's row
 * due beside it */
void segmented_out(ecuio_request_engine& e)
{
    ASSERT_TRUE(ecuio_engine_init(&e, 2));
    e.gap_us = 5 * kMs;
    const uint8_t a[3] = {0x22, 0x1E, 0x00};
    const uint8_t b[3] = {0x22, 0x1E, 0x80};
    ASSERT_EQ(ecuio_engine_add(&e, 0, a, 3), ecuio_engine_add_result::added);
    ASSERT_EQ(ecuio_engine_add(&e, 1, b, 3), ecuio_engine_add_result::added);
    e.requests[0].reply_frames = 3;
    ecuio_engine_sent(&e, 0, 0, true, 0);
}

/* A pass counts each channel's waits run out in a row; a channel is silent
 * from the second, but for the request after every eighth, and holds no
 * one then; a frame from it, or the link's recovery (the rescan's
 * identification asked again on every channel), ends the run */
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
    /* a quiet module's first four steps are probes; from the fifth, its
     * 5 s cap, it is silent again */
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

/* Off, the pass is the plain one to the link's counters: channel 0's
 * write fails before channel 1's wait is ended, so the latch keeps that
 * timeout from counting. On, every wait is ended first, so it counts. */
TEST(J2534HoldTest, OffThePassIsThePlainOneToTheLinksCounts)
{
    struct Run {
        std::atomic<int32_t> published{ECUIO_OK};
        std::atomic<uint32_t> episodes{0};
        link_health h{published, episodes};
        ecuio_request_engine e;
    };
    const auto make = [](Run& run) {
        ASSERT_NO_FATAL_FAILURE(segmented_out(run.e));
        run.e.requests[0].reply_frames = 0;
        run.e.chans[0].outstanding = ECUIO_ENGINE_NONE;
        ecuio_engine_sent(&run.e, 1, 1, true, 0); /* its wait ends at 100 */
    };
    const int64_t now = ECUIO_ENGINE_WAIT_US;
    const auto fail = [](Run& run, uint32_t c, int32_t r) {
        link_on_write(run.h, false);
        ecuio_engine_sent(&run.e, c, r, false, ECUIO_ENGINE_WAIT_US);
    };
    Run plain;
    ASSERT_NO_FATAL_FAILURE(make(plain));
    for (uint32_t c = 0; c < 2; ++c) {
        if (ecuio_engine_expire(&plain.e, c, now)) {
            link_on_request_timeout(plain.h);
        }
        const int32_t r = ecuio_engine_due(&plain.e, c, now);
        if (r != ECUIO_ENGINE_NONE) {
            fail(plain, c, r);
        }
    }
    for (const bool on : {false, true}) {
        Run run;
        ASSERT_NO_FATAL_FAILURE(make(run));
        j2534_hold hold;
        hold.on = on;
        j2534_hold_pass(
            hold, &run.e, now,
            [&](uint32_t) { link_on_request_timeout(run.h); },
            [&](uint32_t c, int32_t r) { fail(run, c, r); });
        const bool same = run.h.unanswered == plain.h.unanswered &&
                          run.h.quiet_runs == plain.h.quiet_runs &&
                          run.h.write_failed == plain.h.write_failed &&
                          run.published.load() == plain.published.load() &&
                          run.episodes.load() == plain.episodes.load();
        EXPECT_EQ(same, !on) << (on ? "on" : "off");
    }
    EXPECT_FALSE(plain.h.unanswered);
    EXPECT_TRUE(plain.h.write_failed);
}

/* A held channel, or one whose chosen request waits, waits on another's
 * reply: the worker's next event is that reply's wait, not the held
 * channel's floor (a read of 1 ms over and over) */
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
    hold.held = 3; /* nothing else left: the whole figure */
    EXPECT_EQ(j2534_hold_next_event_us(hold, &e, now), 0);
    hold.held = 2;
    hold.on = false;
    EXPECT_EQ(j2534_hold_next_event_us(hold, &e, now), 0) << "off";
}

/* Known Issue #42 on the bus, channel 1 answering inside channel 0's
 * segmented reply (8 ms, against its first frame at 3 ms): with no def
 * marking channel 0's row long, the first lap, before its reply is
 * learned, may lose one of channel 1's replies, and that one timeout
 * leaves channel 1 protected; with its def reading past a Single Frame,
 * its first ask goes alone and none is lost. Either way nothing more is
 * lost and both keep a pace */
TEST(J2534HoldTest, AModuleAnsweringInsideTheOthersReplyStaysProtected)
{
    for (const uint8_t long_defs : {uint8_t{0}, uint8_t{1}}) {
        Bus b;
        ASSERT_NO_FATAL_FAILURE(two_modules(b));
        b.e.requests[0].long_defs = long_defs;
        b.first_of_us[1] = 8 * kMs;
        b.lose = true;
        b.until(2000 * kMs);
        EXPECT_LE(b.lost, long_defs != 0 ? 0u : 1u) << int{long_defs};
        size_t ones = 0;
        for (const Exchange& x : b.exchanges) {
            ones += x.c == 1 && x.answered ? 1u : 0u;
        }
        EXPECT_GT(ones, 50u) << int{long_defs};
    }
}

/* Channel 0's row, its def reading past a Single Frame, goes unanswered
 * at its first ask (its reply lost), beside two Single Frame modules, the
 * VX's loss on: from then it counts one frame, so its second ask goes
 * with the Single Frames, and only one ending under its reply is lost.
 * That reply teaches its length: from the third ask on it is alone on the
 * bus and nothing more is lost */
TEST(J2534HoldTest, ARowWhoseFirstReplyWasLostCostsOneExchange)
{
    Bus b;
    ASSERT_NO_FATAL_FAILURE(two_modules(b, 3));
    b.e.requests[0].long_defs = 1;
    b.lose = true;
    size_t asks = 0;
    b.reply_of = [&asks](uint32_t c, const ecuio_request& q) {
        if (c == 0 && asks++ == 0) {
            return Bytes{};
        }
        Bytes out = {0x62, q.bytes[1], q.bytes[2]};
        out.insert(out.end(), c == 0 ? 17u : 2u, uint8_t{0x2A});
        return out;
    };
    b.until(1000 * kMs);
    std::vector<size_t> row;
    for (size_t i = 0; i < b.exchanges.size(); ++i) {
        if (b.exchanges[i].c == 0) {
            row.push_back(i);
        }
    }
    ASSERT_GE(row.size(), 10u);
    EXPECT_FALSE(b.exchanges[row[0]].answered);
    EXPECT_FALSE(overlaps_another(b.exchanges, row[0])) << "the first ask";
    const Exchange& second = b.exchanges[row[1]];
    size_t beside = 0;
    for (const Exchange& y : b.exchanges) {
        const bool under = y.c != 0 && y.sent_us < second.ended_us &&
                           second.sent_us < y.ended_us;
        beside += under ? 1 : 0;
        EXPECT_TRUE(y.c == 0 || y.answered || y.ended_us == INT64_MAX || under)
            << "a reply lost away from the second ask, at " << y.sent_us;
    }
    EXPECT_GT(beside, 0u) << "the second ask went with the Single Frames";
    EXPECT_GT(b.lost, 0u);
    EXPECT_LE(b.lost, beside);
    for (size_t k = 2; k < row.size(); ++k) {
        EXPECT_FALSE(overlaps_another(b.exchanges, row[k])) << "ask " << k;
    }
}

/* Channel 1 silent for a second (asleep at connect), then answering
 * inside channel 0's segmented reply: silent, it holds no one, and some of
 * its requests are still asked under the hold, so once it answers it is
 * protected again and loses nothing more */
TEST(J2534HoldTest, AModuleBackFromSilenceIsProtectedAgain)
{
    Bus b;
    ASSERT_NO_FATAL_FAILURE(two_modules(b));
    b.first_of_us[1] = 8 * kMs;
    b.lose = true;
    const auto answer = b.reply_of;
    b.reply_of = [&b, answer](uint32_t c, const ecuio_request& q) {
        return c == 1 && b.now < 1000 * kMs ? Bytes{} : answer(c, q);
    };
    b.until(3000 * kMs);
    const size_t lost = b.lost;
    b.until(4000 * kMs);
    EXPECT_EQ(b.lost, lost) << "channel 1 still loses its replies";
    size_t ones = 0;
    for (const Exchange& x : b.exchanges) {
        ones += x.c == 1 && x.answered && x.sent_us >= 3000 * kMs ? 1u : 0u;
    }
    EXPECT_GT(ones, 25u);
}
