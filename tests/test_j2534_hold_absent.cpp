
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

struct Shape {
    uint32_t present;
    uint32_t absent;
    uint32_t rows;
    bool absent_long = false;
    bool first_long = false;
    int64_t wake_us = 0;
};

struct Count {
    size_t first_3s = 0;
    size_t lost = 0;
    size_t lost_after_wake = 0;
    size_t lost_settled = 0;
};

void add_rows(Bus& b, const Shape& s)
{
    const uint32_t chans = s.present + s.absent;
    for (uint32_t c = 0; c < chans; ++c) {
        for (uint32_t k = 0; k < s.rows; ++k) {
            const bool long_row = (c >= s.present && s.absent_long) ||
                                  (c == 0 && k == 0 && s.first_long);
            ASSERT_NO_FATAL_FAILURE(add_row(
                b.e, c, {0x22, uint8_t(0x10 + c), uint8_t(k)}, long_row));
        }
    }
}

Count run(const Shape& s, int64_t until_us = 3000 * kMs)
{
    Count out;
    Bus b;
    EXPECT_TRUE(ecuio_engine_init(&b.e, s.present + s.absent));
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
    int64_t heard_us = INT64_MAX;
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
    {
        SCOPED_TRACE("a small rotation wakes no sooner than eight misses");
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
            return e.requests[0].ran_out == 0 &&
                   e.requests[0].reply_frames == 0;
        };
        for (const uint32_t m : {3u, 7u}) {
            EXPECT_FALSE(woken_after(3, m)) << m << " waits in a row";
        }
        EXPECT_TRUE(woken_after(3, J2534_HOLD_ASLEEP_MISSES));
        EXPECT_FALSE(woken_after(20, 19));
        EXPECT_TRUE(woken_after(20, 20));
    }
}
