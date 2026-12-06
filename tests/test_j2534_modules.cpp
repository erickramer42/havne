
#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/signal_sets.h"

#ifdef _WIN32
#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "j2534_backend_fixture.h"
#include "start_probe_seam.h"

namespace {
const char kSmallDids[] =
    "7E9:1000=11;7EA:1001=12;7EB:1002=13;7EC:1003=14;7ED:1004=15;7EE:1005=16";
const char kSmallQuery[] = "?profile=uds-generic&identify=0&diagnose=0&did="
                           "7E9:1000:u8,7EA:1001:u8,7EB:1002:u8,7EC:1003:u8,"
                           "7ED:1004:u8,7EE:1005:u8";
constexpr uint32_t kJoined = 6; /* 7E8's channel */

constexpr int kWide = 11;

uint32_t wide_id(int i)
{
    return 0x18DAF140u + static_cast<uint32_t>(i);
}

std::string wide_dids(int named = kWide)
{
    std::string spec;
    char row[48];
    for (int i = 0; i < named; ++i) {
        snprintf(row, sizeof row, "%s%08X:4A00=%02X", i == 0 ? "" : ";",
                 static_cast<unsigned>(wide_id(i)), i);
        spec += row;
    }
    return spec;
}

std::string wide_query(bool diagnose)
{
    std::string q = "?profile=uds-generic&identify=0";
    q += diagnose ? "&did=" : "&diagnose=0&did=";
    char item[32];
    for (int i = 0; i < kWide; ++i) {
        snprintf(item, sizeof item, "%s%08X:4A00:u8", i == 0 ? "" : ",",
                 static_cast<unsigned>(wide_id(i)));
        q += item;
    }
    return q;
}

struct Heard {
    std::mutex mutex;
    std::map<uint32_t, int> frames;
    std::map<uint32_t, int> pending;

    static void on_frame(const ecuio_frame_t* f, void* user)
    {
        auto* self = static_cast<Heard*>(user);
        const std::lock_guard<std::mutex> lock(self->mutex);
        if (f->data_length >= 3 && f->data[0] == 0x7F && f->data[2] == 0x78) {
            ++self->pending[f->arbitration_id];
            return;
        }
        ++self->frames[f->arbitration_id];
    }

    int of(uint32_t rx)
    {
        const std::lock_guard<std::mutex> lock(mutex);
        const auto it = frames.find(rx);
        return it == frames.end() ? 0 : it->second;
    }

    int pending_of(uint32_t rx)
    {
        const std::lock_guard<std::mutex> lock(mutex);
        const auto it = pending.find(rx);
        return it == pending.end() ? 0 : it->second;
    }
};

class J2534ModulesTest : public j2534_backends::BackendTest
{
protected:
    Heard heard; /* outlives the session, which TearDown closes */
    std::unique_ptr<StartProbe> probe_;
    std::string spec_;
    std::unique_ptr<j2534_backends::EnvSwap> dids_;
    ecuio_session_t* session = nullptr;

    void TearDown() override
    {
        if (session != nullptr) {
            EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
            ecuio_session_destroy(session);
            session = nullptr;
        }
        BackendTest::TearDown();
    }

    void create(const std::string& query)
    {
        const std::string u = uri(query.c_str());
        ASSERT_EQ(ecuio_session_create(u.c_str(), &session), ECUIO_OK)
            << u << ": " << ecuio_last_error_detail();
        ASSERT_EQ(
            ecuio_register_frame_callback(session, Heard::on_frame, &heard),
            ECUIO_OK);
    }

    void small_session()
    {
        ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_FILTER_GATING", "1"));
        probe_ = std::make_unique<StartProbe>();
        dids_ = std::make_unique<j2534_backends::EnvSwap>(
            "ECUIO_FAKE_MODULE_DIDS", kSmallDids);
        create(kSmallQuery);
    }

    void wide_session(bool diagnose, int named = kWide)
    {
        spec_ = wide_dids(named);
        dids_ = std::make_unique<j2534_backends::EnvSwap>(
            "ECUIO_FAKE_MODULE_DIDS", spec_.c_str());
        create(wide_query(diagnose));
    }

    void pick(std::initializer_list<int> modules)
    {
        std::vector<uint16_t> ids;
        for (const int m : modules) {
            ids.push_back(static_cast<uint16_t>(ECUIO_UDS_GENERIC_SIG_ID_BASE +
                                                static_cast<uint32_t>(m - 1)));
        }
        ASSERT_EQ(ecuio_session_set_focus(session, ids.data(),
                                          static_cast<uint32_t>(ids.size())),
                  ECUIO_OK)
            << ecuio_last_error_detail();
    }

    uint32_t support(uint32_t c)
    {
        ecuio_channel_support_t sup{};
        EXPECT_EQ(ecuio_session_get_channel_support(session, c, &sup),
                  ECUIO_OK);
        return sup.flags;
    }

    uint32_t reasons(uint32_t c)
    {
        ecuio_channel_support_t sup{};
        EXPECT_EQ(ecuio_session_get_channel_support(session, c, &sup),
                  ECUIO_OK);
        return sup.open_reasons;
    }

    uint32_t diagnostics(uint32_t c) { return report(c).flags; }

    ecuio_channel_diagnostics_t report(uint32_t c)
    {
        ecuio_channel_diagnostics_t d{};
        EXPECT_EQ(ecuio_session_get_channel_diagnostics(session, c, &d),
                  ECUIO_OK);
        return d;
    }

    uint32_t active() const { return fake_control::filters_active(page); }
    uint32_t peak() const { return fake_control::filters_peak(page); }
    uint32_t refused() const { return fake_control::filters_refused(page); }
    uint32_t started() const { return fake_control::filters_started(page); }

    static bool wait_for(const std::function<bool()>& done, int ms = 5000)
    {
        const auto until =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (!done()) {
            if (std::chrono::steady_clock::now() >= until) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return true;
    }

    static uint32_t small_rx(int m)
    {
        return 0x7E8u + static_cast<uint32_t>(m);
    }

    uint32_t flags_of(int m)
    {
        return support(m == 0 ? kJoined : static_cast<uint32_t>(m - 1));
    }
};

} // namespace

TEST_F(J2534ModulesTest, AClosedModulesFilterStopsAfterItsLastReply)
{
    ASSERT_NO_FATAL_FAILURE(small_session());
    ASSERT_NO_FATAL_FAILURE(pick({1, 2}));
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    ASSERT_TRUE(wait_for([&] {
        return heard.of(small_rx(1)) > 0 && heard.of(small_rx(2)) > 0;
    }));
    ASSERT_EQ(active(), 3u);

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_HELD_SERVICE", "22"));
    ASSERT_TRUE(wait_for([&] { return heard.pending_of(small_rx(2)) > 0; }))
        << "7EA's request never went pending";
    ASSERT_NO_FATAL_FAILURE(pick({1}));
    ASSERT_TRUE(wait_for([&] { return reasons(1) == 0; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(flags_of(2) & ECUIO_SUPPORT_CLOSED, 0u);
    EXPECT_EQ(active(), 3u) << "7EA's filter stopped with its reply still due";

    const uint8_t reply[8] = {0x00, 0x00, 0x07, 0xEA, 0x62, 0x10, 0x01, 0x12};
    ASSERT_TRUE(fake_control::post(page, reply, sizeof(reply), 0, 0));
    EXPECT_TRUE(wait_for([&] { return active() == 2u; }, 2000))
        << active() << " filters held after 7EA's reply";
    EXPECT_NE(flags_of(2) & ECUIO_SUPPORT_CLOSED, 0u);
}

TEST_F(J2534ModulesTest, AFreedFilterOpensTheModuleWaitingForOne)
{
    ASSERT_NO_FATAL_FAILURE(small_session());
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_FILTER_MAX", "3"));
    ASSERT_NO_FATAL_FAILURE(pick({1, 2, 3}));
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    ASSERT_TRUE(wait_for([&] {
        return (flags_of(3) & ECUIO_SUPPORT_NO_ROOM) != 0 &&
               heard.of(small_rx(1)) > 0;
    }));
    ASSERT_NO_FATAL_FAILURE(pick({2, 3}));
    EXPECT_TRUE(wait_for([&] { return heard.of(small_rx(3)) > 0; }))
        << "7EB never read after 7E9 closed";
    EXPECT_NE(flags_of(1) & ECUIO_SUPPORT_CLOSED, 0u);
    EXPECT_EQ(active(), 3u);
}

TEST_F(J2534ModulesTest, AVisitAfterARefusalEndsNotOpened)
{
    ASSERT_NO_FATAL_FAILURE(wide_session(true));
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    ASSERT_TRUE(wait_for([&] {
        for (uint32_t c = 0; c < 9; ++c) {
            if ((diagnostics(c) & ECUIO_DIAG_COMPLETE) == 0) {
                return false;
            }
        }
        return true;
    }));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_FILTER_MAX", "9"));
    ASSERT_EQ(ecuio_session_read_diagnostics(session), ECUIO_OK);
    EXPECT_TRUE(wait_for([&] {
        return (diagnostics(9) & ECUIO_DIAG_NOT_OPENED) != 0 &&
               (diagnostics(10) & ECUIO_DIAG_NOT_OPENED) != 0;
    }));
    const int before = heard.of(wide_id(0));
    EXPECT_TRUE(wait_for([&] { return heard.of(wide_id(0)) > before; }));
    EXPECT_EQ(active(), 9u);
    EXPECT_EQ(refused(), 1u) << "the second visit asked for a filter again";
}

TEST_F(J2534ModulesTest, AClearOfAModuleWaitingForAFilterStartsItsFilterOnce)
{
    constexpr uint32_t kFlags =
        ECUIO_CLEAR_ALLOW_RUNNING | ECUIO_CLEAR_ALLOW_MOVING;
    ASSERT_NO_FATAL_FAILURE(wide_session(true, 9));
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    ASSERT_TRUE(wait_for([&] {
        for (uint32_t c = 0; c < 9; ++c) {
            if ((diagnostics(c) & ECUIO_DIAG_COMPLETE) == 0) {
                return false;
            }
        }
        return true;
    }));
    ASSERT_EQ(ecuio_session_read_diagnostics(session), ECUIO_OK);
    ASSERT_TRUE(wait_for([&] {
        return (diagnostics(9) & ECUIO_DIAG_COMPLETE) != 0 &&
               (diagnostics(10) & ECUIO_DIAG_COMPLETE) != 0 && active() == 9u;
    }));
    ASSERT_NE(support(9) & ECUIO_SUPPORT_NO_ROOM, 0u);
    fake_control::clear_filters_peak(page);
    ASSERT_EQ(ecuio_session_clear_diagnostics_with(
                  session, 9, report(9).generation, kFlags),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_TRUE(wait_for([&] {
        const ecuio_channel_diagnostics_t d = report(9);
        return d.clear == ECUIO_CLEAR_CLEARED &&
               (d.flags & ECUIO_DIAG_CLEARING) == 0 &&
               (d.flags & ECUIO_DIAG_COMPLETE) != 0 && active() == 9u;
    })) << "clear "
        << int{report(9).clear} << ", filters " << active();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(started(), 1u) << "the visit's filter started again";
    EXPECT_EQ(active(), 9u) << "the visit's filter not stopped once";
    EXPECT_NE(support(9) & ECUIO_SUPPORT_NO_ROOM, 0u) << "waiting again";
    ecuio_status_t again = ECUIO_ERR_IN_USE;
    EXPECT_TRUE(wait_for(
        [&] {
            again = ecuio_session_clear_diagnostics_with(
                session, 9, report(9).generation, kFlags);
            return again != ECUIO_ERR_IN_USE;
        },
        2000));
    EXPECT_EQ(again, ECUIO_OK) << "a later clear refused";
}

#endif /* _WIN32 */
