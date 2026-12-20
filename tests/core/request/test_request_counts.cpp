
#include <gtest/gtest.h>

#include "../../../core/src/request/request_engine.h"

#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
constexpr int64_t kMs = 1000;

struct OneRow {
    ecuio_request_engine e;
    OneRow()
    {
        EXPECT_TRUE(ecuio_engine_init(&e, 1));
        const uint8_t q[2] = {0x01, 0x0C};
        EXPECT_EQ(ecuio_engine_add(&e, 0, q, 2),
                  ecuio_engine_add_result::added);
    }
    int32_t send(int64_t now)
    {
        const int32_t r = ecuio_engine_due(&e, 0, now);
        EXPECT_NE(r, ECUIO_ENGINE_NONE);
        ecuio_engine_sent(&e, 0, r, true, now);
        return r;
    }
    ecuio_reply take(const Bytes& b, int64_t now)
    {
        return ecuio_engine_on_frame(&e, 0, b.data(),
                                     static_cast<uint16_t>(b.size()), now,
                                     nullptr);
    }
    const ecuio_engine_counts& counts() const { return e.chans[0].counts; }
};

TEST(RequestEngineTest, AWaitRunOutThatNoReadCoveredIsUnread)
{
    OneRow t;
    constexpr int64_t d = ECUIO_ENGINE_WAIT_US;
    EXPECT_FALSE(ecuio_engine_wait_unread(&t.e, 0, d)) << "nothing out";
    t.send(0);
    EXPECT_FALSE(ecuio_engine_wait_unread(&t.e, 0, d - 1)) << "still waiting";
    EXPECT_TRUE(ecuio_engine_wait_unread(&t.e, d - 1, d));
    EXPECT_TRUE(ecuio_engine_wait_unread(&t.e, 0, d + 50 * kMs));
    EXPECT_FALSE(ecuio_engine_wait_unread(&t.e, d, d)) << "read to it";
    EXPECT_FALSE(ecuio_engine_wait_unread(&t.e, d + 1, d + 2));
    EXPECT_TRUE(ecuio_engine_expire(&t.e, 0, d));
    EXPECT_FALSE(ecuio_engine_wait_unread(&t.e, 0, d)) << "ended";
}

TEST(RequestEngineTest, AReadCoversToItsEndOnlyEmptyAndWaitedOut)
{
    EXPECT_EQ(ecuio_engine_read_covers(90, 100, 10, false), 100);
    EXPECT_EQ(ecuio_engine_read_covers(90, 108, 10, false), 100)
        << "a stall after the adapter looked";
    EXPECT_EQ(ecuio_engine_read_covers(90, 99, 10, false), 90) << "early";
    EXPECT_EQ(ecuio_engine_read_covers(90, 100, 10, true), 90) << "a frame";
}

TEST(RequestCountsTest, TheEnginesCountsStopAtTheirMost)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ecuio_engine_overflowed(&e);
    ecuio_engine_write_refused(&e);
    EXPECT_EQ(e.overflowed, 1u);
    EXPECT_EQ(e.writes_refused, 1u);
    e.overflowed = UINT32_MAX;
    ecuio_engine_overflowed(&e);
    EXPECT_EQ(e.overflowed, UINT32_MAX);
}
} // namespace
