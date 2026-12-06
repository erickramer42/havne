
#include <gtest/gtest.h>

#include "../core/src/request_engine.h"

#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
constexpr int64_t kMs = 1000;

void entered(ecuio_request_engine* e)
{
    ASSERT_TRUE(ecuio_engine_init(e, 1));
    ASSERT_TRUE(ecuio_engine_session(e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    ASSERT_EQ(ecuio_engine_due(e, 0, 0), ECUIO_ENGINE_ONCE);
    ASSERT_EQ(e->chans[0].once.bytes[0], 0x10);
    ecuio_engine_sent(e, 0, ECUIO_ENGINE_ONCE, true, 0);
    const Bytes ok = {0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};
    (void)ecuio_engine_on_frame(e, 0, ok.data(), 6, 10 * kMs, nullptr);
    ASSERT_EQ(e->chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
}

Bytes next_after(ecuio_request_engine* e, int64_t quiet)
{
    const int64_t at = e->chans[0].last_sent_us + quiet;
    if (ecuio_engine_due(e, 0, at) != ECUIO_ENGINE_ONCE) {
        return {};
    }
    const ecuio_request& q = e->chans[0].once;
    return Bytes(q.bytes, q.bytes + q.len);
}
} // namespace

TEST(SessionControlTest, AKeepAliveTooLateForS3EntersAgain)
{
    static ecuio_request_engine late;
    ASSERT_NO_FATAL_FAILURE(entered(&late));
    EXPECT_EQ(next_after(&late, ECUIO_ENGINE_S3_US - 200 * kMs),
              (Bytes{0x10, 0x03}));
    EXPECT_EQ(late.chans[0].session_lost, 1u);
    EXPECT_EQ(late.chans[0].session_step, ECUIO_SESSION_STATE_ENTERING);

    static ecuio_request_engine kept;
    ASSERT_NO_FATAL_FAILURE(entered(&kept));
    EXPECT_EQ(next_after(&kept, ECUIO_ENGINE_S3_US - 300 * kMs),
              (Bytes{0x3E, 0x00}));
    EXPECT_EQ(kept.chans[0].session_lost, 0u);
    EXPECT_EQ(ECUIO_ENGINE_S3_LATE_US, ECUIO_ENGINE_S3_US - 250 * kMs);
}
