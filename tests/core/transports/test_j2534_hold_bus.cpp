#include "j2534_health_fixture.h"

#include "ecuio/internal.h"
#include "ecuio/j2534_ptypes.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using j2534_health::J2534HealthTest;

namespace {

constexpr const char* kModules = "7E8:1E20=0102030405;7E9:D801=00";
constexpr const char* kTwoModules =
    "?profile=uds-generic&did=7E8:1E20,7E9:D801&identify=0&diagnose=0";
constexpr uint8_t kLong[7] = {0x00, 0x00, 0x07, 0xE0, 0x22, 0x1E, 0x20};
constexpr uint8_t kShort[7] = {0x00, 0x00, 0x07, 0xE1, 0x22, 0xD8, 0x01};
constexpr uint8_t kOwnShort[7] = {0x00, 0x00, 0x07, 0xE0, 0x22, 0x1E, 0x21};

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

TEST_F(J2534HealthTest, TheFakeLosesASingleFrameUnderAnotherModulesSegments)
{
    struct HandleGuard {
        ecuio_j2534_handle_t* h = nullptr;
        ~HandleGuard() { (void)ecuio_j2534_close(h); }
    } guard;
    ecuio_j2534_device_t dev = {};
    strncpy_s(dev.dll_path, sizeof(dev.dll_path), dll.c_str(), _TRUNCATE);
    ASSERT_EQ(ecuio_j2534_open(&dev, &guard.h), ECUIO_OK);
    ASSERT_NO_FATAL_FAILURE(expect_opened_in_the_surrogate());
    unsigned long ch = 0;
    ASSERT_EQ(ecuio_j2534_connect_channel(guard.h, 0, 0, &ch), ECUIO_OK);
    const uint8_t mask[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t rx[4] = {0x00, 0x00, 0x07, 0xE8};
    const uint8_t tx[4] = {0x00, 0x00, 0x07, 0xE0};
    unsigned long fid = 0;
    ASSERT_EQ(ecuio_j2534_start_msg_filter(guard.h, ch,
                                           ECUIO_PT_FLOW_CONTROL_FILTER, mask,
                                           4, rx, 4, tx, 4, 0, &fid),
              ECUIO_OK);
    const uint8_t rx9[4] = {0x00, 0x00, 0x07, 0xE9};
    const uint8_t tx9[4] = {0x00, 0x00, 0x07, 0xE1};
    unsigned long fid9 = 0;
    ASSERT_EQ(ecuio_j2534_start_msg_filter(guard.h, ch,
                                           ECUIO_PT_FLOW_CONTROL_FILTER, mask,
                                           4, rx9, 4, tx9, 4, 0, &fid9),
              ECUIO_OK);
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_MODULE_DIDS", kModules));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_LONG_REPLY_DELAY_MS", "50"));

    struct Case {
        const char* name;
        bool lose;
        const uint8_t* first;
        int first_ms;
        int gap_ms;
        const uint8_t* second;
        int second_ms;
        int e8;
        int e9;
    };
    const Case cases[] = {
        {"off", false, kLong, 4, 0, kShort, 4, 1, 1},
        {"after, inside", true, kLong, 4, 0, kShort, 4, 1, 0},
        {"before, inside", true, kShort, 60, 20, kLong, 4, 1, 0},
        {"after, before the First Frame", true, kLong, 30, 0, kShort, 4, 1, 1},
        {"after, past the whole reply", true, kLong, 4, 0, kShort, 80, 1, 1},
        {"before, before the First Frame", true, kShort, 4, 20, kLong, 4, 1, 1},
        {"before, past the whole reply", true, kShort, 100, 0, kLong, 4, 1, 1},
        {"the long reply's own ID, inside", true, kLong, 4, 0, kOwnShort, 4, 2,
         0},
    };
    uint32_t lost = 0;
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        ASSERT_NO_FATAL_FAILURE(
            knob("ECUIO_FAKE_LOST_UNDER_SEGMENTS", c.lose ? "1" : "0"));
        for (int k = 0; k < 2; ++k) {
            const std::string ms =
                std::to_string(k == 0 ? c.first_ms : c.second_ms);
            ASSERT_NO_FATAL_FAILURE(
                knob("ECUIO_FAKE_REPLY_DELAY_MS", ms.c_str()));
            const std::string gap = std::to_string(c.gap_ms);
            ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_GAP_MS",
                                         k == 0 ? nullptr : gap.c_str()));
            uint32_t written = 0;
            ASSERT_EQ(ecuio_j2534_write_frame(guard.h, ch,
                                              k == 0 ? c.first : c.second, 7, 0,
                                              0, &written),
                      ECUIO_OK);
            ASSERT_EQ(written, 1u);
        }
        int e8 = 0;
        int e9 = 0;
        const auto end =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
        for (;;) {
            const bool past_end = std::chrono::steady_clock::now() >= end;
            ecuio_pt_rx_t f = {};
            bool got = false;
            const ecuio_status_t rd =
                ecuio_j2534_read_msg(guard.h, ch, &f, 10, &got);
            ASSERT_TRUE(rd == ECUIO_OK || rd == ECUIO_ERR_VEHICLE_TIMEOUT);
            if (!got && past_end) {
                break;
            }
            if (!got) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                continue;
            }
            ASSERT_GE(f.data_size, 4u);
            e8 += f.data[3] == 0xE8 ? 1 : 0;
            e9 += f.data[3] == 0xE9 ? 1 : 0;
        }
        lost += c.e8 + c.e9 < 2 ? 1u : 0u;
        EXPECT_EQ(e8, c.e8) << "from 0x7E8";
        EXPECT_EQ(e9, c.e9) << "from 0x7E9";
        EXPECT_EQ(fake_control::lost_under_segments(page), lost);
    }
    EXPECT_EQ(ecuio_j2534_stop_msg_filter(guard.h, ch, fid), ECUIO_OK);
    EXPECT_EQ(ecuio_j2534_disconnect_channel(guard.h, ch), ECUIO_OK);
}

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
