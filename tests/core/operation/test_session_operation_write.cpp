#include "../case_rows.h"
#include "../../awake_seam.h"
#include "session_operation_support.h"

#include "../../../core/src/host_power.h"
#include "../../../core/src/operation/operation_checks.h"

#include <ecuio/internal.h>

#include <gtest/gtest.h>

#include <atomic>
#include <string>

namespace {

using engine_talk_test::Bytes;
using session_operation::Bench;
using session_operation::request;
using session_operation::HostPower;

constexpr uint32_t kMay =
    ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_BATTERY_SUPPORT;

struct WriteClass {
    WriteClass() { ecuio_test_operation_write_class(1); }
    ~WriteClass() { ecuio_test_operation_write_class(0); }
    WriteClass(const WriteClass&) = delete;
    WriteClass& operator=(const WriteClass&) = delete;
};

ecuio_status_t start_write(Bench& b, uint32_t flags = kMay)
{
    const ecuio_operation_request_t q = request(flags);
    return ecuio_session_operation_start(b.s, &q, b.folder.str().c_str());
}

TEST(HostPowerTest, TheSuppliesSayMainsOrTheBatterysPercent)
{
    using host_power::supply;
    const supply laptop_off[] = {{"Mains", 0, -1}, {"Battery", -1, 22}};
    host_power::reading r = host_power::judge_supplies(laptop_off, 2);
    EXPECT_TRUE(r.known);
    EXPECT_FALSE(r.mains);
    EXPECT_EQ(r.percent, 22);
    const supply laptop_on[] = {{"Battery", -1, 22}, {"Mains", 1, -1}};
    r = host_power::judge_supplies(laptop_on, 2);
    EXPECT_TRUE(r.known && r.mains);
    const supply usb_c[] = {{"USB", 1, -1}, {"Battery", -1, 50}};
    EXPECT_TRUE(host_power::judge_supplies(usb_c, 2).mains);
    const supply desktop[] = {{"Mains", 0, -1}};
    r = host_power::judge_supplies(desktop, 1);
    EXPECT_TRUE(r.known && r.mains) << "no battery: on mains";
    EXPECT_FALSE(host_power::judge_supplies(nullptr, 0).known);
    const supply desktop_mouse[] = {{"Battery", -1, 4, true}};
    r = host_power::judge_supplies(desktop_mouse, 1);
    EXPECT_FALSE(r.known) << "a device's battery isn't the host's";
    const supply mouse_and_mains[] = {{"Mains", 1, -1},
                                      {"Battery", -1, 4, true}};
    r = host_power::judge_supplies(mouse_and_mains, 2);
    EXPECT_TRUE(r.known && r.mains && r.percent == -1);
    const supply two[] = {{"Battery", -1, 80}, {"Battery", -1, 10}};
    EXPECT_EQ(host_power::judge_supplies(two, 2).percent, 10)
        << "the emptier battery";
}

TEST(HostPowerTest, WindowsUnknownIsNotMains)
{
    EXPECT_FALSE(host_power::judge_windows(0, 255, 255).known)
        << "offline with an unknown battery";
    EXPECT_FALSE(host_power::judge_windows(255, 128, 255).known);
    host_power::reading r = host_power::judge_windows(0, 128, 255);
    EXPECT_TRUE(r.known && r.mains) << "no battery";
    r = host_power::judge_windows(0, 1, 40);
    EXPECT_TRUE(r.known && !r.mains);
    EXPECT_EQ(r.percent, 40);
    EXPECT_TRUE(host_power::judge_windows(1, 255, 255).mains);
}

CASE_ROWS(write_needs, Bench);

CASE_ROW(write_needs, a_write_needs_a_voltage_source,
         fixture)
{
    const WriteClass write;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.s->battery.source = false;
    EXPECT_EQ(start_write(b), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this adapter reads no battery voltage: a write needs one");
    EXPECT_EQ(b.state().generation, 0u);
    EXPECT_TRUE(b.files().empty());
}

CASE_ROW(write_needs, a_dump_needs_no_battery_support_nor_the_parked_word, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.s->battery.source = false;
    b.battery_source = false;
    const ecuio_operation_request_t q =
        request(ECUIO_OPERATION_MAY_UNLOCK, false);
    ASSERT_EQ(ecuio_session_operation_start(b.s, &q, b.folder.str().c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_NOT_PARKED, 0u);
    Bench k;
    ASSERT_NO_FATAL_FAILURE(k.start(
        session_operation::kernel_made(session_operation::sim_kernel())));
    const ecuio_operation_request_t r = request(0, false);
    EXPECT_EQ(ecuio_session_operation_start(k.s, &r, k.folder.str().c_str()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("parked"), SIZE_MAX);
}

CASE_ROW(write_needs, a_writes_battery_is_judged_once_at_its_start, fixture)
{
    using ecuio_operation::kWriteRefuseHighMv;
    using ecuio_operation::kWriteStartFloorMv;
    using ecuio_operation::kWriteWarnMv;
    const WriteClass write;
    const struct {
        uint32_t mv;
        uint32_t end;
        uint32_t warning;
    } cases[] = {
        {kWriteStartFloorMv - 1, ECUIO_OPERATION_END_VOLTAGE_LOW, 0},
        {kWriteStartFloorMv, ECUIO_OPERATION_END_SAVED,
         ECUIO_OPERATION_CHECK_VOLTS_LOW},
        {kWriteWarnMv - 1, ECUIO_OPERATION_END_SAVED,
         ECUIO_OPERATION_CHECK_VOLTS_LOW},
        {kWriteWarnMv, ECUIO_OPERATION_END_SAVED, 0},
        {kWriteRefuseHighMv, ECUIO_OPERATION_END_SAVED,
         ECUIO_OPERATION_CHECK_VOLTS_HIGH},
        {kWriteRefuseHighMv + 1, ECUIO_OPERATION_END_VOLTAGE_HIGH, 0},
    };
    for (const auto& c : cases) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        const uint32_t mv = c.mv;
        b.battery = [mv](uint32_t) { return mv; };
        const size_t from = b.sent.size();
        ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, c.end) << c.mv << ": " << v.words;
        if (c.end == ECUIO_OPERATION_END_SAVED) {
            EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_VOLTS_LOW |
                                  ECUIO_OPERATION_CHECK_VOLTS_HIGH),
                      c.warning)
                << c.mv;
        } else {
            EXPECT_EQ(b.count(0x27, from) + b.count(0x23, from), 0u);
            EXPECT_TRUE(b.files().empty());
        }
    }
}

CASE_ROW(write_needs, a_modules_own_low_reading_stops_before_the_entry, fixture)
{
    const WriteClass write;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    size_t read_at = 0;
    b.script = [&b, &read_at](const Bytes& q, size_t,
                              session_operation::Answer* out) {
        if (q != Bytes{0x01, 0x42}) {
            return false;
        }
        read_at = b.sent.size();
        out->frames = {Bytes{0x41, 0x42, 0x2A, 0xF8}};
        return true;
    };
    ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
    b.battery_source = false;
    b.s->battery.source = false;
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_VOLTAGE_LOW) << v.words;
    ASSERT_NE(read_at, 0u) << "with no adapter reading the module's is taken";
    EXPECT_EQ(b.sent.size() - b.count(0x22, read_at), read_at)
        << "after the reading, request " << std::hex
        << (b.sent.size() > read_at ? int{b.sent[read_at][0]} : 0);
    EXPECT_TRUE(b.files().empty());
}

CASE_ROW(write_needs, a_writes_start_refusals_say_why, fixture)
{
    const WriteClass write;
    {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.battery = [](uint32_t) { return 11300u; };
        ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_STREQ(b.until_ended().words,
                     "the battery reads 11.3 V at the adapter, under the "
                     "11.5 V a write needs: connect a charger; nothing was "
                     "written");
    }
    {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.battery = [](uint32_t) { return 16400u; };
        ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_STREQ(b.until_ended().words,
                     "the battery reads 16.4 V at the adapter: set the "
                     "charger to its power-supply mode (24 V systems aren't "
                     "supported); nothing was written");
    }
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.battery = [](uint32_t) { return 0u; };
    const size_t from = b.sent.size();
    ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_VOLTAGE_LOW);
    EXPECT_STREQ(v.words, "no battery reading at the adapter: a write needs "
                          "one; nothing was written");
    for (size_t i = from; i < b.sent.size(); ++i) {
        EXPECT_NE(b.sent[i], (Bytes{0x01, 0x40}))
            << "a write takes no module's reading";
    }
}

CASE_ROW(write_needs, a_writes_sag_through_the_run_goes_on, fixture)
{
    const WriteClass write;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.battery = [](uint32_t nth) { return nth < 2 ? 12600u : 9800u; };
    ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(v.volts_min_mv, 9800u);
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_VOLTS_SAG, 0u)
        << "the sag's warning is a dump's";
}

CASE_ROW(write_needs, the_hosts_power_and_no_battery_support_warn_a_write_and_a_dump, fixture)
{
    {
        const HostPower power(9, 0);
        const WriteClass write;
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ASSERT_EQ(start_write(b, ECUIO_OPERATION_MAY_UNLOCK), ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_ON_BATTERY |
                              ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT),
                  ECUIO_OPERATION_CHECK_ON_BATTERY |
                      ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT);
    }
    {
        const HostPower power(10, 0);
        const WriteClass write;
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_ON_BATTERY, 0u);
    }
    for (const int state : {0, -1, 1}) {
        const HostPower power(5, state);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ((v.checks & ECUIO_OPERATION_CHECK_ON_BATTERY) != 0,
                  state == 0)
            << state;
    }
}

TEST(SessionOperationTest, AWriteNeedsItsBatteryJudgedOnceAtItsStart)
{
    CASE_ROWS_RUN(write_needs);
}

CASE_ROWS(run_holds, Bench);

CASE_ROW(run_holds, a_run_holds_the_host_awake_until_its_end, fixture)
{
    const AwakeSeam seam;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.s->info.backend = ECUIO_BACKEND_J2534_SURROGATE;
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(AwakeSeam::takes.load(), 1);
    EXPECT_EQ(AwakeSeam::last_level.load(), 1u) << "the sleep level";
    EXPECT_EQ(AwakeSeam::releases.load(), 0);
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE, 0u);
    EXPECT_EQ(AwakeSeam::releases.load(), 1);
}

CASE_ROW(run_holds, a_hold_refused_warns_a_dump_and_a_write, fixture)
{
    const AwakeSeam seam;
    AwakeSeam::refuse_with("the host can't be held awake here");
    {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.s->info.backend = ECUIO_BACKEND_J2534_SURROGATE;
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_STREQ(ecuio_last_error_detail(), "");
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE, 0u);
    }
    const WriteClass write;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.s->info.backend = ECUIO_BACKEND_J2534_SURROGATE;
    ASSERT_EQ(start_write(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_NE(b.until_ended().checks & ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE,
              0u);
}

CASE_ROW(run_holds, a_refusal_after_the_hold_lets_it_go, fixture)
{
    const AwakeSeam seam;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.s->info.backend = ECUIO_BACKEND_J2534_SURROGATE;
    const ecuio_operation_request_t q = request(ECUIO_OPERATION_MAY_UNLOCK);
    EXPECT_EQ(
        ecuio_session_operation_start(b.s, &q, b.folder.at("none").c_str()),
        ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(AwakeSeam::takes.load(), 1);
    EXPECT_EQ(AwakeSeam::releases.load(), 1);
}

TEST(SessionOperationTest, ARunHoldsTheHostAwakeUntilItsEnd)
{
    CASE_ROWS_RUN(run_holds);
}
} // namespace
