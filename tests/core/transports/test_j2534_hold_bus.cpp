#include "j2534_health_fixture.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

using j2534_health::J2534HealthTest;

namespace {

constexpr const char* kModules = "7E8:1E20=0102030405;7E9:D801=00";
constexpr const char* kTwoModules =
    "?profile=uds-generic&did=7E8:1E20,7E9:D801&identify=0&diagnose=0";

struct ById {
    std::atomic<int> e8{0};
    std::atomic<int> e9{0};
};
ById g_by_id;

void by_id_cb(const ecuio_frame_t* frame, void* user_data)
{
    auto* c = static_cast<ById*>(user_data);
    if (frame->arbitration_id == 0x7E8) {
        c->e8.fetch_add(1);
    } else if (frame->arbitration_id == 0x7E9) {
        c->e9.fetch_add(1);
    }
}

bool is_long(const fake_control::Write& w)
{
    return w.size >= 4 && w.data[3] == 0xE0;
}

std::vector<fake_control::Write> recorded(fake_control::Page* page)
{
    const uint32_t n = fake_control::writes(page) < fake_control::kWriteDepth
                           ? fake_control::writes(page)
                           : fake_control::kWriteDepth;
    std::vector<fake_control::Write> ws(n);
    for (uint32_t i = 0; i < n; ++i) {
        EXPECT_TRUE(fake_control::recorded_write(page, i, &ws[i]));
    }
    return ws;
}

bool short_inside_a_window(fake_control::Page* page, uint32_t first,
                           uint32_t reply_us)
{
    const std::vector<fake_control::Write> ws = recorded(page);
    const uint32_t n = static_cast<uint32_t>(ws.size());
    for (uint32_t i = first; i < n; ++i) {
        for (uint32_t k = i + 1; is_long(ws[i]) && k < n; ++k) {
            if (!is_long(ws[k]) && ws[k].us - ws[i].us < reply_us) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

TEST_F(J2534HealthTest, VxTheHoldLosesNoReplyUnderSegments)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VX", "1"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_MODULE_DIDS", kModules));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_LONG_REPLY_DELAY_MS", "6"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_LOST_UNDER_SEGMENTS", "1"));
    g_by_id.e8 = 0;
    g_by_id.e9 = 0;
    ASSERT_NO_FATAL_FAILURE(start_session(kTwoModules));
    ASSERT_EQ(ecuio_register_frame_callback(session, by_id_cb, &g_by_id),
              ECUIO_OK);
    ASSERT_TRUE(wait_for_frames(10, 5000)) << "replies didn't arrive";
    const uint32_t first_lap = fake_control::lost_under_segments(page);
    EXPECT_LE(first_lap, 1u);
    const int e8 = g_by_id.e8.load();
    const int e9 = g_by_id.e9.load();
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((g_by_id.e8.load() - e8 < 10 || g_by_id.e9.load() - e9 < 10) &&
           std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_EQ(fake_control::lost_under_segments(page), first_lap);
    EXPECT_GE(g_by_id.e8.load() - e8, 10) << "0x7E8's pace";
    EXPECT_GE(g_by_id.e9.load() - e9, 10) << "0x7E9's pace";
    close_session();
    EXPECT_FALSE(short_inside_a_window(page, 2, (4 + 6) * 1000));
    const std::vector<fake_control::Write> ws = recorded(page);
    for (size_t k = 6; k < ws.size(); ++k) {
        if (is_long(ws[k]) && !is_long(ws[k - 1])) {
            EXPECT_GE(ws[k].us - ws[k - 1].us, 3000u)
                << "write " << k << " didn't wait for 0x7E1's reply";
        }
    }
}

TEST_F(J2534HealthTest, VxTheHoldGivesTheHeldModuleTheNextTurn)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VX", "1"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_MODULE_DIDS", kModules));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_LONG_REPLY_DELAY_MS", "6"));
    ASSERT_NO_FATAL_FAILURE(start_session(kTwoModules));
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (fake_control::writes(page) < fake_control::kWriteDepth &&
           std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    close_session();
    ASSERT_GE(fake_control::writes(page), fake_control::kWriteDepth);
    bool long_waiting = false;
    for (uint32_t i = 0; i < fake_control::kWriteDepth; ++i) {
        fake_control::Write w{};
        ASSERT_TRUE(fake_control::recorded_write(page, i, &w));
        if (is_long(w)) {
            EXPECT_FALSE(long_waiting) << "write " << i << ": 0x7E1 skipped";
        }
        long_waiting = is_long(w);
    }
}

TEST_F(J2534HealthTest, VxHoldOffLosesUnderSegments)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VX", "1"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_MODULE_DIDS", kModules));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_LONG_REPLY_DELAY_MS", "6"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_LOST_UNDER_SEGMENTS", "1"));
    const std::string query = std::string(kTwoModules) + "&hold=0";
    ASSERT_NO_FATAL_FAILURE(start_session(query.c_str()));
    ASSERT_TRUE(wait_for_frames(10, 5000)) << "replies didn't arrive";
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (fake_control::lost_under_segments(page) < 3 &&
           std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    close_session();
    EXPECT_GE(fake_control::lost_under_segments(page), 3u);
    EXPECT_TRUE(short_inside_a_window(page, 2, (4 + 6) * 1000));
}
