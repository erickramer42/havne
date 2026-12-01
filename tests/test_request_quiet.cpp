// File/layer: tests/test_request_quiet.cpp | test_obd2, Qt-free
// Testing: UNIT: RequestQuietTest (a quiet module's rule,
//          request_engine_quiet.h, with the time passed in: through the
//          turns of an adapter that asks one channel at a time, and through
//          channels asked side by side as SocketCAN's and J2534's are)

#include "request_quiet_support.h"

#include "ecuio/signal_sets.h"

#include <algorithm>

using namespace request_quiet_test;

/* A module silent from the connect, identification and diagnostics on:
 * its lists settle unanswered after its first two waits, unasked, so its
 * reports complete; it costs no more than its steps. When it answers,
 * the items settled so are asked again, every one. */
TEST(RequestQuietTest, AQuietModulesListsSettleUnaskedAndAreAskedAtItsAnswer)
{
    Pair p;
    ecuio_engine_identify(&p.a->e);
    ecuio_engine_diagnose(&p.a->e, nullptr);
    p.a->until(60000 * kMs);
    ecuio_channel_identity_t id{};
    ecuio_engine_identity(&p.a->e, 1, &id);
    EXPECT_NE(id.flags & ECUIO_IDENTITY_COMPLETE, 0u);
    for (uint32_t i = 0; i < id.items; ++i) {
        EXPECT_EQ(id.list[i].outcome, ECUIO_IDENTITY_UNANSWERED) << i;
    }
    ecuio_channel_diagnostics_t d{};
    ecuio_engine_diagnostics(&p.a->e, 1, &d);
    EXPECT_NE(d.flags & ECUIO_DIAG_COMPLETE, 0u);
    /* two waits, then one row a step: 0.5, 1, 2, 4 s, then each 5 s */
    const size_t asked = times_of(*p.a, 1).size();
    EXPECT_EQ(asked, 2u + 4u + (60000 - 400 - 7500) / 5000);

    p.awake = true;
    p.a->until(80000 * kMs);
    ecuio_engine_identity(&p.a->e, 1, &id);
    EXPECT_NE(id.flags & ECUIO_IDENTITY_COMPLETE, 0u);
    for (uint32_t i = 0; i < id.items; ++i) {
        EXPECT_NE(id.list[i].outcome, ECUIO_IDENTITY_UNANSWERED) << i;
    }
    ecuio_engine_diagnostics(&p.a->e, 1, &d);
    EXPECT_NE(d.flags & ECUIO_DIAG_COMPLETE, 0u);
    for (uint32_t i = 0; i < p.a->e.chans[1].diag_count; ++i) {
        EXPECT_NE(p.a->e.chans[1].diag_items[i].outcome, ECUIO_DIAG_UNANSWERED)
            << i;
    }
}

/* A module with no rows that never answers Service 09 but answers its
 * DIDs: its next step asks another service than the last step's, so its
 * second step's 22 item finds it, and only Service 09's four stay
 * unanswered */
TEST(RequestQuietTest, AModuleWithNoRowsAsksAnotherServiceAtItsNextStep)
{
    auto a = rowless([](uint32_t, const Bytes& q) {
        return q[0] == 0x09 ? Bytes{} : answer(q);
    });
    a->until(10000 * kMs);
    EXPECT_FALSE(a->e.chans[1].quiet);
    EXPECT_EQ(items_of(a->e, 1, ECUIO_IDENTITY_UNANSWERED), 4u);
    EXPECT_EQ(items_of(a->e, 1, ECUIO_IDENTITY_ANSWERED),
              size_t{ECUIO_IDENT_COUNT} - 4u);
}

/* A module with no rows heard before (its identification answered, its
 * scan's DIDs not) goes quiet and asks a settled entry at every step, the
 * 5 s ones too, since it can wake; at its answer the scan is asked again
 * and every DID found */
TEST(RequestQuietTest, AHeardModuleWithNoRowsAsksAtEveryStep)
{
    bool awake = false;
    auto a = rowless([&awake](uint32_t, const Bytes& q) {
        return (q[0] == 0x22 && q[1] == 0x40 && !awake) ? Bytes{} : answer(q);
    });
    for (uint16_t k = 0; k < 60; ++k) {
        ASSERT_TRUE(ecuio_engine_scan_add(&a->e, 1, 0x4000 + k));
    }
    a->until(30000 * kMs);
    ASSERT_TRUE(a->e.chans[1].quiet);
    EXPECT_GE(asked_between(*a, 1, 20000 * kMs, 30000 * kMs), 2u)
        << "its 5 s steps";
    awake = true;
    a->until(36000 * kMs);
    EXPECT_FALSE(a->e.chans[1].quiet);
    size_t found = 0;
    for (uint32_t i = 0; i < a->e.scan_count; ++i) {
        found += a->e.scan[i].outcome == ECUIO_SCAN_FOUND ? 1 : 0;
    }
    EXPECT_EQ(found, 60u);
}

/* An item a quiet module's step asks and that goes unanswered again moves
 * no report's generation, so havne-cli prints no identity or diagnostics
 * line again: an absent module's first four steps (identification and
 * diagnostics), then a heard module's steps through its scan */
TEST(RequestQuietTest, AnItemUnansweredAgainMovesNoReport)
{
    auto a = rowless([](uint32_t, const Bytes&) { return Bytes{}; });
    ecuio_engine_diagnose(&a->e, ecuio_obd2_signal_set());
    for (int i = 0; i < 100000 && times_of(*a, 1).size() < 3; ++i) {
        a->pass();
    }
    ASSERT_EQ(times_of(*a, 1).size(), 3u) << "the first step's item out";
    const uint32_t ident = a->e.chans[1].ident_generation;
    const uint32_t diag = a->e.chans[1].diag.generation;
    EXPECT_GT(ident, 0u) << "a first unanswered settle moves it";
    EXPECT_GT(diag, 0u) << "a first unanswered settle moves it";
    a->until(60000 * kMs);
    EXPECT_EQ(times_of(*a, 1).size(), 2u + 4u);
    EXPECT_EQ(a->e.chans[1].ident_generation, ident);
    EXPECT_EQ(a->e.chans[1].diag.generation, diag);

    auto b = rowless([](uint32_t, const Bytes& q) {
        return (q[0] == 0x22 && q[1] == 0x40) ? Bytes{} : answer(q);
    });
    for (uint16_t k = 0; k < 60; ++k) {
        ASSERT_TRUE(ecuio_engine_scan_add(&b->e, 1, 0x4000 + k));
    }
    for (int i = 0; i < 100000 && !b->e.chans[1].quiet; ++i) {
        b->pass();
    }
    size_t scanned = 0;
    for (const Sent& s : b->sent) {
        scanned +=
            (s.c == 1 && s.bytes[0] == 0x22 && s.bytes[1] == 0x40) ? 1 : 0;
    }
    ASSERT_GT(scanned, 0u);
    EXPECT_GE(b->e.chans[1].generation, scanned)
        << "each first unanswered settle moves it";
    b->until(15000 * kMs);
    ASSERT_TRUE(b->e.chans[1].quiet);
    const uint32_t scan = b->e.chans[1].generation;
    b->until(40000 * kMs);
    EXPECT_GE(asked_between(*b, 1, 15000 * kMs, 40000 * kMs), 4u);
    EXPECT_EQ(b->e.chans[1].generation, scan);
}

/* Held with no rows, a channel's next event and its turn's are its step
 * too, so a driver waits for it and an ELM327 turn reaches it */
TEST(RequestQuietTest, AHeldChannelWithNoRowsNextEventIsItsStep)
{
    auto a = rowless([](uint32_t, const Bytes&) { return Bytes{}; });
    const ecuio_engine_channel& ch = a->e.chans[1];
    for (int i = 0;
         i < 100000 && !(ch.quiet && ch.outstanding == ECUIO_ENGINE_NONE &&
                         ecuio_engine_quiet_due_us(&a->e, ch) > a->now);
         ++i) {
        a->pass();
    }
    ASSERT_TRUE(ecuio_engine_quiet_held(&a->e, ch));
    const int64_t now = a->now;
    const int64_t due = ecuio_engine_quiet_due_us(&a->e, ch);
    ASSERT_GT(due, now);
    EXPECT_EQ(ecuio_engine_next_event_us(&a->e, now, 1u), due - now);
    EXPECT_EQ(ecuio_engine_turn_next_us(&a->e, ch), due);
    EXPECT_EQ(ecuio_engine_due(&a->e, 1, now), ECUIO_ENGINE_NONE);
}

/* An absent module with no rows past its four steps asks no more and
 * holds back no other quiet module, though its last step is the oldest:
 * an absent one with rows before it goes on asking at its 5 s steps */
TEST(RequestQuietTest, ARowlessModulePastItsStepsHoldsNoOneBack)
{
    auto a = adapter(3);
    dids(&a->e, 0, 4);
    dids(&a->e, 1, 4, 0x80);
    a->exchange_us = 30 * kMs;
    a->ecus = [](uint32_t c, const Bytes& q) {
        return c == 0 ? answer(q) : Bytes{};
    };
    ecuio_engine_identify(&a->e);
    a->until(60000 * kMs);
    EXPECT_EQ(times_of(*a, 2).size(), 2u + 4u);
    EXPECT_GE(asked_between(*a, 1, 30000 * kMs, 60000 * kMs), 5u);
}

/* The oldest step goes first whatever channel a lap starts at: an ELM327's
 * turn starts past the last one's, so with the modules that answer at 4-7
 * every lap reaches 8-17 before 0-3. Waiting only for a later channel left
 * 0-3 unasked from 15 s. */
TEST(RequestQuietTest, QuietModulesBelowTheLiveOnesAreAskedInTurn)
{
    auto a = adapter(18);
    for (uint32_t c = 0; c < 18; ++c) {
        dids(&a->e, c, 4);
    }
    a->exchange_us = 30 * kMs;
    a->ecus = [](uint32_t c, const Bytes& q) {
        return (c >= 4 && c < 8) ? answer(q) : Bytes{};
    };
    a->until(70000 * kMs);
    for (uint32_t c = 0; c < 18; ++c) {
        if (c >= 4 && c < 8) {
            continue;
        }
        const Late l = late_of(times_of(*a, c), 15000 * kMs);
        EXPECT_GE(l.asks, 5u) << "channel " << c;
        EXPECT_LE(l.worst, 9500 * kMs) << "channel " << c;
    }
}

/* A held quiet channel in its session beside a live one, with the
 * keep-alive at its least: between its steps it has nothing but its
 * keep-alive, so that gives way to the live channel's rows and goes only
 * at its urgency; the live rows keep their pace */
TEST(RequestQuietTest, AHeldChannelsKeepAliveGivesWayToTheLiveRows)
{
    const auto run = [](bool session) {
        auto p = std::make_unique<Pair>();
        p->awake = true;
        if (session) {
            EXPECT_TRUE(ecuio_engine_session(&p->a->e, 0x03,
                                             ECUIO_ENGINE_KEEPALIVE_MIN_US));
        }
        Pair* self = p.get();
        p->a->ecus = [self](uint32_t c, const Bytes& q) {
            return (c == 0 || self->awake) ? in_session(q) : Bytes{};
        };
        p->a->until(1000 * kMs);
        p->awake = false;
        p->a->until(40000 * kMs);
        return p;
    };
    const auto median_of_0 = [](const Adapter& a) {
        const std::vector<int64_t> t = times_of(a, 0);
        std::vector<int64_t> gaps;
        for (size_t i = 1; i < t.size(); ++i) {
            if (t[i - 1] > 10000 * kMs) {
                gaps.push_back(t[i] - t[i - 1]);
            }
        }
        std::sort(gaps.begin(), gaps.end());
        return gaps.empty() ? INT64_MAX : gaps[gaps.size() / 2];
    };
    const auto alone = run(false);
    const auto both = run(true);
    ASSERT_EQ(both->a->e.chans[1].session_entries, 1u);
    EXPECT_LE(median_of_0(*both->a), median_of_0(*alone->a) * 5 / 4);
    int64_t last = -1;
    int keeps = 0;
    for (const Sent& s : both->a->sent) {
        if (s.c != 1) {
            continue;
        }
        if (s.bytes[0] == 0x3E) {
            ++keeps;
            EXPECT_GE(s.at_us - last,
                      ECUIO_ENGINE_S3_US - ECUIO_ENGINE_S3_MARGIN_US)
                << "a keep-alive at " << s.at_us << " before its urgency";
        }
        last = s.at_us;
    }
    EXPECT_GE(keeps, 1);
}
