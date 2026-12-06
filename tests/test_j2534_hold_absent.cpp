// File/layer: tests/test_j2534_hold_absent.cpp | test_obd2, Qt-free
// Testing: UNIT: J2534HoldTest (core/src/j2534_hold.h: what an absent or
//          sleeping module costs the others under the hold, on the hold's
//          test bus with the time passed in)

#include "j2534_hold_support.h"

#include <algorithm>
#include <functional>
#include <vector>

using namespace j2534_hold_test;

namespace {

Bytes did_reply(const ecuio_request& q, unsigned data)
{
    Bytes out = {0x62, q.bytes[1], q.bytes[2]};
    out.insert(out.end(), data, uint8_t{0x2A});
    return out;
}

bool identity_item(const ecuio_request& q)
{
    return q.bytes[0] == 0x09 || (q.bytes[0] == 0x22 && q.bytes[1] == 0xF1);
}

/* Modules of rows DIDs each, identification on every one: the present
 * ones (the first) refuse Service 09, answer each F1xx DID in 20 bytes and
 * each row in one frame, the long ones' rows in three. The others answer
 * nothing until wake_us (never when 0). */
struct Shape {
    uint32_t present;
    uint32_t absent;
    uint32_t rows;
    bool absent_long = false; /* the others' rows read long, and answer so */
    bool first_long = false;  /* module 0's first row too */
    int64_t wake_us = 0;
};

struct Count {
    size_t first_3s = 0; /* the present modules' rows answered */
    size_t lost = 0;
    size_t lost_after_wake = 0;
    size_t lost_settled = 0; /* from a second after its first frame */
};

void add_rows(Bus& b, const Shape& s)
{
    const uint32_t chans = s.present + s.absent;
    for (uint32_t c = 0; c < chans; ++c) {
        for (uint32_t k = 0; k < s.rows; ++k) {
            const uint8_t did[3] = {0x22, static_cast<uint8_t>(0x10 + c),
                                    static_cast<uint8_t>(k)};
            ASSERT_EQ(ecuio_engine_add(&b.e, c, did, 3),
                      ecuio_engine_add_result::added);
            const bool long_row = (c >= s.present && s.absent_long) ||
                                  (c == 0 && k == 0 && s.first_long);
            b.e.requests[b.e.count - 1].long_defs = long_row ? 1 : 0;
        }
    }
}

Count run(const Shape& s, int64_t until_us = 3000 * kMs)
{
    Count out;
    Bus b;
    EXPECT_TRUE(ecuio_engine_init(&b.e, s.present + s.absent));
    /* the hold's own judgment: at the cap of 4, the absent modules' waits
     * hold slots the present ones would take */
    ecuio_engine_slots(&b.e, ECUIO_MAX_CHANNELS, ECUIO_MAX_CHANNELS);
    b.e.gap_us = 5 * kMs;
    add_rows(b, s);
    ecuio_engine_identify(&b.e);
    b.lose = true;
    b.reply_of = [&b, s](uint32_t c, const ecuio_request& q) {
        const bool other = c >= s.present;
        if (other && (s.wake_us == 0 || b.now < s.wake_us)) {
            return Bytes{};
        }
        if (identity_item(q)) {
            return q.bytes[0] == 0x09 ? Bytes{0x7F, 0x09, 0x11}
                                      : did_reply(q, 17);
        }
        const bool long_row = (other && s.absent_long) ||
                              (c == 0 && q.bytes[2] == 0x00 && s.first_long);
        return did_reply(q, long_row ? 17u : 2u);
    };
    size_t at_wake = 0;
    size_t at_settled = 0;
    int64_t heard_us = INT64_MAX; /* a module that slept, at its first frame */
    while (b.now < until_us) {
        for (uint32_t c = s.present; c < s.present + s.absent; ++c) {
            heard_us =
                b.e.chans[c].heard && heard_us == INT64_MAX ? b.now : heard_us;
        }
        if (s.wake_us != 0 && b.now < s.wake_us) {
            at_wake = b.lost;
        }
        if (s.wake_us != 0 &&
            (heard_us == INT64_MAX || b.now - heard_us < 1000 * kMs)) {
            at_settled = b.lost;
        }
        b.pass();
    }
    for (const Exchange& x : b.exchanges) {
        if (x.c < s.present && x.answered && x.sent_us < 3000 * kMs &&
            x.bytes[0] == 0x22 && x.bytes[1] != 0xF1) {
            ++out.first_3s;
        }
    }
    out.lost = b.lost;
    out.lost_after_wake = s.wake_us != 0 ? b.lost - at_wake : 0;
    out.lost_settled = s.wake_us != 0 ? b.lost - at_settled : 0;
    return out;
}

} // namespace

TEST(J2534HoldTest, AbsentModulesHoldNoOne)
{
    {
        SCOPED_TRACE("absent modules hold no one");
        {
            const Count alone = run({4, 0, 20});
            const Count absent = run({4, 14, 20});
            const Count absent_long = run({4, 14, 20, true});
            ASSERT_GT(alone.first_3s, 1000u);
            EXPECT_GE(absent.first_3s, alone.first_3s * 85 / 100);
            EXPECT_GE(absent_long.first_3s, alone.first_3s * 30 / 100);
            EXPECT_EQ(absent.lost + absent_long.lost, 0u);
        }
        {
            Shape s{18, 0, 20};
            s.first_long = true;
            const Count c = run(s);
            EXPECT_EQ(c.lost, 0u);
        }
    }
    {
        SCOPED_TRACE(
            "a module awake after a silence is judged by its defs again");
        Shape s{3, 1, 20, true};
        s.wake_us = 5000 * kMs;
        const Count c = run(s, 10000 * kMs);
        EXPECT_LE(c.lost_after_wake, size_t{s.present})
            << "one each, at the wake";
        EXPECT_EQ(c.lost_settled, 0u);
        EXPECT_EQ(c.lost, c.lost_after_wake) << "nothing while it slept";
    }
}

namespace {

/* Three modules of 20 long rows (three frames each) beside a fourth of 20
 * one-frame rows, under the hold with the VX's loss: the fourth answers
 * until sleep_us (0: never), then is silent until wake_us, then answers
 * every request. The time from its wake to its first frame. */
int64_t wake_delay(int64_t sleep_us, int64_t wake_us)
{
    Bus b;
    EXPECT_TRUE(ecuio_engine_init(&b.e, 4));
    b.e.gap_us = 5 * kMs;
    for (uint32_t c = 0; c < 4; ++c) {
        for (uint32_t k = 0; k < 20; ++k) {
            const uint8_t did[3] = {0x22, static_cast<uint8_t>(0x10 + c),
                                    static_cast<uint8_t>(k)};
            EXPECT_EQ(ecuio_engine_add(&b.e, c, did, 3),
                      ecuio_engine_add_result::added);
            b.e.requests[b.e.count - 1].long_defs = c < 3 ? 1 : 0;
        }
    }
    b.lose = true;
    b.reply_of = [&b, sleep_us, wake_us](uint32_t c, const ecuio_request& q) {
        if (c == 3 && b.now >= sleep_us && b.now < wake_us) {
            return Bytes{};
        }
        return did_reply(q, c < 3 ? 17u : 2u);
    };
    while (b.now < wake_us + 120000 * kMs) {
        b.pass();
        if (b.now >= wake_us && b.e.chans[3].heard &&
            b.e.chans[3].heard_us >= wake_us) {
            return b.e.chans[3].heard_us - wake_us;
        }
    }
    return INT64_MAX;
}

/* The worst wake_delay for wakes 2.5 s apart from first_us to 95 s */
int64_t worst_wake(int64_t sleep_us, int64_t first_us)
{
    int64_t worst = 0;
    for (int64_t w = first_us; w <= 95000 * kMs; w += 2500 * kMs) {
        worst = std::max(worst, wake_delay(sleep_us, w));
    }
    return worst;
}

} // namespace

namespace {

/* Channel 0's `long_rows` rows of three frames beside channel 1's 8
 * one-frame rows, under the hold with the VX's loss, for 20 s: channel 1
 * answers its rows for which answers(k, now) holds and nothing to the
 * rest */
struct BesideUnanswered {
    Bus b;
    BesideUnanswered(uint32_t long_rows,
                     std::function<bool(unsigned, int64_t)> answers)
    {
        EXPECT_TRUE(ecuio_engine_init(&b.e, 2));
        b.e.gap_us = 5 * kMs;
        for (uint32_t c = 0; c < 2; ++c) {
            for (uint32_t k = 0; k < (c == 0 ? long_rows : 8u); ++k) {
                const uint8_t did[3] = {0x22, static_cast<uint8_t>(0x10 + c),
                                        static_cast<uint8_t>(k)};
                EXPECT_EQ(ecuio_engine_add(&b.e, c, did, 3),
                          ecuio_engine_add_result::added);
                b.e.requests[b.e.count - 1].long_defs = c == 0 ? 1 : 0;
            }
        }
        b.lose = true;
        Bus* bus = &b;
        b.reply_of = [bus, answers](uint32_t c, const ecuio_request& q) {
            if (c == 0) {
                return did_reply(q, 17);
            }
            return answers(q.bytes[2], bus->now) ? did_reply(q, 2) : Bytes{};
        };
        b.until(20000 * kMs);
    }

    /* The median of channel 0's rows' median intervals from 5 s on */
    int64_t long_rows_interval() const
    {
        std::vector<std::vector<int64_t>> at(256);
        for (const Exchange& x : b.exchanges) {
            if (x.c == 0 && x.sent_us >= 5000 * kMs) {
                at[x.bytes[2]].push_back(x.sent_us);
            }
        }
        std::vector<int64_t> medians;
        for (const std::vector<int64_t>& t : at) {
            std::vector<int64_t> gaps;
            for (size_t i = 1; i < t.size(); ++i) {
                gaps.push_back(t[i] - t[i - 1]);
            }
            if (!gaps.empty()) {
                std::sort(gaps.begin(), gaps.end());
                medians.push_back(gaps[gaps.size() / 2]);
            }
        }
        std::sort(medians.begin(), medians.end());
        return medians.empty() ? INT64_MAX : medians[medians.size() / 2];
    }
};

} // namespace

TEST(J2534HoldTest, ASmallRotationWakesNoSoonerThanEightMisses)
{
    const auto woken_after = [](uint8_t rows, uint32_t misses) {
        ecuio_request_engine e;
        EXPECT_TRUE(ecuio_engine_init(&e, 1));
        for (uint8_t k = 0; k < rows; ++k) {
            const uint8_t did[3] = {0x22, 0x1E, k};
            EXPECT_EQ(ecuio_engine_add(&e, 0, did, 3),
                      ecuio_engine_add_result::added);
            e.requests[e.count - 1].reply_frames = 1;
            e.requests[e.count - 1].ran_out = 1;
        }
        EXPECT_EQ(e.chans[0].requests, uint32_t{rows});
        j2534_hold h;
        h.misses[0] = misses;
        j2534_hold_answered(h, &e, 0);
        return e.requests[0].ran_out == 0 && e.requests[0].reply_frames == 0;
    };
    for (const uint32_t m : {3u, 7u}) {
        EXPECT_FALSE(woken_after(3, m)) << m << " waits in a row";
    }
    EXPECT_TRUE(woken_after(3, J2534_HOLD_ASLEEP_MISSES));
    EXPECT_FALSE(woken_after(20, 19));
    EXPECT_TRUE(woken_after(20, 20));
}

TEST(J2534HoldTest, RowsAModuleNeverAnswersHoldNoChosenRequestUntilItAnswers)
{
    {
        SCOPED_TRACE("a row a module never answers holds the bus once");
        const auto answered = [](unsigned run, bool unanswered_long) {
            const auto silent = [run](uint32_t c, unsigned k) {
                return c == 0 && k >= 5 && k < 5 + run;
            };
            Bus b;
            EXPECT_TRUE(ecuio_engine_init(&b.e, 2));
            b.e.gap_us = 5 * kMs;
            for (uint32_t c = 0; c < 2; ++c) {
                for (uint8_t k = 0; k < 20; ++k) {
                    const uint8_t q[3] = {0x22, static_cast<uint8_t>(0x10 + c),
                                          k};
                    EXPECT_EQ(ecuio_engine_add(&b.e, c, q, 3),
                              ecuio_engine_add_result::added);
                    b.e.requests[b.e.count - 1].long_defs =
                        silent(c, k) && unanswered_long ? 1 : 0;
                }
            }
            b.reply_of = [silent](uint32_t c, const ecuio_request& q) {
                return silent(c, q.bytes[2]) ? Bytes{} : did_reply(q, 2);
            };
            b.until(10000 * kMs);
            size_t n = 0;
            for (const Exchange& x : b.exchanges) {
                n += x.c == 1 && x.answered ? 1u : 0u;
            }
            return n;
        };
        for (const unsigned run : {1u, 8u, 12u}) {
            SCOPED_TRACE(run);
            const size_t plain = answered(run, false);
            const size_t held = answered(run, true);
            ASSERT_GT(plain, 100u);
            EXPECT_GE(held, plain * 95 / 100) << held << " against " << plain;
        }
    }
    {
        SCOPED_TRACE("rows a module never answers hold no chosen request until "
                     "it answers");
        {
            for (const uint32_t rows : {8u, 20u, 40u}) {
                SCOPED_TRACE(rows);
                const BesideUnanswered all(
                    rows, [](unsigned, int64_t) { return true; });
                const BesideUnanswered half(
                    rows, [](unsigned k, int64_t) { return k % 2 == 0; });
                const int64_t paced = all.long_rows_interval();
                ASSERT_NE(paced, INT64_MAX);
                EXPECT_LE(half.long_rows_interval(), 2 * paced)
                    << half.long_rows_interval() / kMs << " ms against "
                    << paced / kMs;
                EXPECT_EQ(half.b.lost, 0u);
            }
        }
        {
            static constexpr int64_t wakes = 6000 * kMs;
            const BesideUnanswered b(20, [](unsigned k, int64_t now) {
                return k % 2 == 0 || (k == 1 && now >= wakes);
            });
            int64_t first = INT64_MAX;
            uint32_t before = 0;
            for (const Exchange& x : b.b.exchanges) {
                if (x.c != 1 || x.bytes[2] != 1 || x.sent_us < wakes) {
                    continue;
                }
                if (x.answered && first == INT64_MAX) {
                    first = x.sent_us;
                }
                before += first == INT64_MAX ? 1u : 0u;
            }
            ASSERT_NE(first, INT64_MAX) << "the row never answered";
            EXPECT_LE(before, J2534_HOLD_PROBE_EVERY - 1)
                << "asks lost after 6 s";
            EXPECT_LE(b.b.lost, J2534_HOLD_PROBE_EVERY - 1);
            for (const Exchange& x : b.b.exchanges) {
                if (x.c == 1 && x.bytes[2] == 1 && x.sent_us > first &&
                    x.ended_us != INT64_MAX) {
                    EXPECT_TRUE(x.answered) << "an ask at " << x.sent_us / kMs;
                }
            }
        }
    }
}

/* A module heard and then asleep beside long replies (the ignition-off
 * shape) is quiet; each of its steps is a probe under the hold, so it is
 * read at its next step after it wakes, up to 5 s, however long it slept.
 * Without the probe past its first four steps, the 5 s steps' one-frame
 * replies were lost under the others' and only the hold's own probe, once
 * in 40 s, read it (37.9 s). A module asleep from the connect, never
 * heard, is an absent module to the hold past its first four steps: its
 * later steps hold no one, so a late wake is read by the hold's own probe,
 * every eighth wait, up to 40 s (an absent module costs 707's pin
 * nothing) */
TEST(J2534HoldTest, AModuleWakingLateIsReadAtItsNextStepOrByTheHoldsProbe)
{
    {
        const int64_t worst = worst_wake(1000 * kMs, 5000 * kMs);
        EXPECT_LE(worst, 5500 * kMs) << worst / kMs << " ms";
    }
    {
        const int64_t worst = worst_wake(0, 5000 * kMs);
        EXPECT_LE(worst, 41000 * kMs) << worst / kMs << " ms";
    }
}

