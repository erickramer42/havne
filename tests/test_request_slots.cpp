// File/layer: tests/test_request_slots.cpp | test_obd2, Qt-free
// Testing: UNIT: RequestSlotsTest (the cap on requests out at once and the
//          free slot going to the module due longest: ecuio_engine_slots,
//          ecuio_engine_out_count and ecuio_engine_slots_full in the engine,
//          ecuio_engine_next_slot in request_turns.h; ADR-0065 section 11),
//          J2534HoldTest's cap cases (j2534_hold_pass at the cap)

#include <gtest/gtest.h>

#include "../core/src/request_turns.h"
#include "j2534_hold_support.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;
constexpr int64_t kMs = 1000;

/* j2534_hold_pass, held and plain, over six Single Frame modules */
void six_single_frames(j2534_hold_test::Bus& b)
{
    ASSERT_TRUE(ecuio_engine_init(&b.e, 6));
    b.e.gap_us = 5 * kMs;
    for (uint32_t c = 0; c < 6; ++c) {
        const uint8_t did[3] = {0x22, 0x1E, static_cast<uint8_t>(c)};
        ASSERT_EQ(ecuio_engine_add(&b.e, c, did, 3),
                  ecuio_engine_add_result::added);
    }
    b.first_us = 20 * kMs;
    b.reply_of = [](uint32_t, const ecuio_request& q) {
        return Bytes{0x62, q.bytes[1], q.bytes[2], 0x2A};
    };
}

/* The most requests out at once over b's exchanges */
uint32_t peak_out(const j2534_hold_test::Bus& b)
{
    uint32_t peak = 0;
    for (const j2534_hold_test::Exchange& x : b.exchanges) {
        uint32_t out = 0;
        for (const j2534_hold_test::Exchange& y : b.exchanges) {
            out += (y.sent_us <= x.sent_us && x.sent_us < y.ended_us) ? 1u : 0u;
        }
        peak = std::max(peak, out);
    }
    return peak;
}

TEST(J2534HoldTest, TheHoldWritesNoMoreThanTheCap)
{
    j2534_hold_test::Bus b;
    ASSERT_NO_FATAL_FAILURE(six_single_frames(b));
    b.until(2000 * kMs);
    EXPECT_EQ(peak_out(b), ECUIO_ENGINE_INFLIGHT_DEFAULT);
    for (uint32_t c = 0; c < 6; ++c) {
        EXPECT_GT(b.written(c).size(), 10u) << "module " << c;
    }
}

TEST(J2534HoldTest, ThePlainPassWritesNoMoreThanTheCap)
{
    j2534_hold_test::Bus b;
    ASSERT_NO_FATAL_FAILURE(six_single_frames(b));
    b.plain = true;
    b.until(2000 * kMs);
    EXPECT_EQ(peak_out(b), ECUIO_ENGINE_INFLIGHT_DEFAULT);
    for (uint32_t c = 0; c < 6; ++c) {
        EXPECT_GT(b.written(c).size(), 10u) << "module " << c;
    }
}

} // namespace
