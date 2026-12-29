#include "operation/session_flash_support.h"

#include "../../core/src/error_detail.h"
#include "../../core/src/host_end_hold.h"
#include "ecuio/internal.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cwchar>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
using namespace session_operation;
using namespace session_flash;

constexpr char kTitle[] = "Havne";
constexpr char kWords[] = "Havne is writing to a module. Stopping now would "
                          "leave it half written.";

uint32_t flags_of(const ecuio_session_t* s)
{
    uint32_t flags = 0xFFFFFFFFu;
    EXPECT_EQ(ecuio_session_get_end_hold(s, &flags), ECUIO_OK);
    return flags;
}

TEST(EndHoldTest, TheCallsRefuseWhatTheyCannotTake)
{
    uint32_t flags = 7;
    EXPECT_EQ(ecuio_session_hold_end(nullptr, kTitle, kWords),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_end_hold(nullptr, &flags),
              ECUIO_ERR_NULL_ARGUMENT);
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://", &s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_get_end_hold(s, nullptr), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(flags_of(s), 0u);
#ifdef _WIN32
    const std::string longest(ECUIO_END_HOLD_TEXT_MAX - 1, 'w');
    const std::string too_long(ECUIO_END_HOLD_TEXT_MAX, 'w');
    EXPECT_EQ(ecuio_session_hold_end(s, nullptr, kWords),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, too_long.c_str()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_hold_end(s, too_long.c_str(), kWords),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, "\xFF"),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STRNE(ecuio_last_error_detail(), "");
    EXPECT_EQ(flags_of(s), 0u);
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, longest.c_str()), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(flags_of(s), ECUIO_END_HOLD_ARMED);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
#else
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, kWords),
              ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only Windows asks a process whether its session may end; "
                 "elsewhere the terminate signals hold a write");
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, nullptr), ECUIO_OK);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
    EXPECT_EQ(flags_of(s), 0u);
    EXPECT_EQ(ecuio_session_start(s), ECUIO_OK);
#endif
    ecuio_session_destroy(s);
}

void expect_nothing_entered(const Bench& b)
{
    for (const Bytes& q : b.sent) {
        const bool programming = q.size() == 2 && q[0] == 0x10 && q[1] == 0x02;
        EXPECT_FALSE(programming || q[0] == 0x27 || q[0] == 0x31 ||
                     q[0] == 0x34 || q[0] == 0x36)
            << "request " << std::hex << unsigned{q[0]}
            << " of a run canceled in its start";
    }
}

void stop_asked(void* bench)
{
    EXPECT_EQ(ecuio_session_operation_cancel_clean(
                  static_cast<Bench*>(bench)->s),
              ECUIO_OK);
}

TEST(EndHoldTest, AStopAskedInsideAStartIsTakenByTheRunItArms)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const Bytes before = b.region(kCode, 2 * kSector);
    EXPECT_EQ(ecuio_session_operation_cancel_clean(b.s), ECUIO_OK)
        << "no start is under way: nothing is kept for the next one";
    ecuio_test_operation_before_arm(stop_asked, &b);
    const ecuio_status_t st = start(b);
    ecuio_test_operation_before_arm(nullptr, nullptr);
    ASSERT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
    ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    expect_nothing_entered(b);
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN)
        << "the stop went with the start it was asked in: " << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(ecuio_session_operation_cancel_clean(b.s), ECUIO_OK)
        << "a stop after the run's end has nothing to wait for";
}

#ifdef _WIN32

constexpr wchar_t kWordsWide[] = L"Havne is writing to a module. Stopping "
                                 L"now would leave it half written.";
constexpr wchar_t kNoReason[] = L"<none>";

BOOL CALLBACK each_window(HWND w, LPARAM found)
{
    wchar_t name[64] = {};
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && GetClassNameW(w, name, 64) > 0 &&
        std::wcscmp(name, host_end_hold::kWindowClass) == 0) {
        reinterpret_cast<std::vector<HWND>*>(found)->push_back(w);
    }
    return TRUE;
}

std::vector<HWND> hold_windows()
{
    std::vector<HWND> found;
    EnumWindows(each_window, reinterpret_cast<LPARAM>(&found));
    return found;
}

LRESULT ask(HWND w, LPARAM how = 0)
{
    DWORD_PTR answer = 99;
    const LRESULT sent = SendMessageTimeoutW(w, WM_QUERYENDSESSION, 0, how,
                                             SMTO_NORMAL, 5000, &answer);
    return sent != 0 ? static_cast<LRESULT>(answer) : -1;
}

bool end_taken(HWND w, UINT within_ms)
{
    DWORD_PTR answer = 0;
    return SendMessageTimeoutW(w, WM_ENDSESSION, TRUE, 0, SMTO_NORMAL,
                               within_ms, &answer) != 0;
}

std::wstring reason_of(HWND w)
{
    wchar_t words[ECUIO_END_HOLD_TEXT_MAX + 1] = {};
    DWORD n = ECUIO_END_HOLD_TEXT_MAX;
    return ShutdownBlockReasonQuery(w, words, &n) ? std::wstring(words)
                                                  : std::wstring(kNoReason);
}

bool dropped_within(const ecuio_session_t* s, int ms)
{
    for (int i = 0; i < ms / 10; ++i) {
        if ((flags_of(s) & ECUIO_END_HOLD_REFUSING) == 0) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

int64_t ms_since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - t0)
        .count();
}

bool erase_of(const Bytes& q)
{
    return q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00;
}

bool programming_of(const Bytes& q)
{
    return q.size() == 2 && q[0] == 0x10 && q[1] == 0x02;
}

HWND armed(Bench& b)
{
    EXPECT_EQ(ecuio_session_hold_end(b.s, kTitle, kWords), ECUIO_OK)
        << ecuio_last_error_detail();
    const std::vector<HWND> found = hold_windows();
    EXPECT_EQ(found.size(), 1u);
    return found.empty() ? nullptr : found[0];
}

TEST(EndHoldTest, AnArmedSessionWithNoRunAllowsTheQueryAndDropsItsWindow)
{
    EXPECT_FALSE(host_end_hold::console_end(4000));
    ecuio_session_t* s = nullptr;
    ecuio_session_t* other = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://", &s), ECUIO_OK);
    ASSERT_EQ(ecuio_session_create("mock://", &other), ECUIO_OK);
    EXPECT_TRUE(hold_windows().empty());
    ASSERT_EQ(ecuio_session_hold_end(s, kTitle, kWords), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(hold_windows().size(), 1u);
    const HWND w = hold_windows()[0];
    wchar_t title[32] = {};
    GetWindowTextW(w, title, 32);
    EXPECT_STREQ(title, L"Havne");
    EXPECT_FALSE(IsWindowVisible(w));
    EXPECT_EQ(GetAncestor(w, GA_PARENT), GetDesktopWindow())
        << "a message-only window gets no session-end query";
    EXPECT_EQ(flags_of(s), ECUIO_END_HOLD_ARMED);
    EXPECT_EQ(flags_of(other), 0u);

    EXPECT_EQ(ask(w), 1);
    EXPECT_EQ(flags_of(s), ECUIO_END_HOLD_ARMED | ECUIO_END_HOLD_ASKED);
    EXPECT_EQ(reason_of(w), kNoReason);

    EXPECT_EQ(ecuio_session_hold_end(s, "Other", "other words"), ECUIO_OK);
    EXPECT_EQ(hold_windows(), std::vector<HWND>{w});
    EXPECT_EQ(flags_of(s), ECUIO_END_HOLD_ARMED | ECUIO_END_HOLD_ASKED);

    ASSERT_EQ(ecuio_session_hold_end(other, kTitle, kWords), ECUIO_OK);
    EXPECT_EQ(hold_windows().size(), 2u);
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, nullptr), ECUIO_OK);
    EXPECT_EQ(flags_of(s), 0u);
    ASSERT_EQ(hold_windows().size(), 1u);
    EXPECT_NE(hold_windows()[0], w);
    EXPECT_EQ(flags_of(other), ECUIO_END_HOLD_ARMED);

    ASSERT_EQ(ecuio_session_hold_end(s, kTitle, kWords), ECUIO_OK);
    EXPECT_EQ(flags_of(s), ECUIO_END_HOLD_ARMED);
    EXPECT_EQ(hold_windows().size(), 2u);
    EXPECT_EQ(ecuio_session_close(s), ECUIO_OK);
    EXPECT_EQ(hold_windows().size(), 1u);
    EXPECT_EQ(flags_of(s), 0u);
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, kWords),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_session_destroy(s);
    ecuio_session_destroy(other);
    EXPECT_TRUE(hold_windows().empty());
    const auto t0 = std::chrono::steady_clock::now();
    EXPECT_FALSE(host_end_hold::console_end(4000))
        << "the console handler stays: with no hold it has nothing to keep";
    EXPECT_LT(ms_since(t0), 1000);
}

struct StartAsk {
    HWND w = nullptr;
    bool console = false;
    LRESULT answer = -1;
    bool still = true;
};

void end_asked(void* user)
{
    auto* a = static_cast<StartAsk*>(user);
    if (a->console) {
        a->still = host_end_hold::console_end(4000);
    } else {
        a->answer = ask(a->w);
    }
}

TEST(EndHoldTest, AnEndAskedInsideAStartCancelsTheRunItArms)
{
    for (const bool console : {false, true}) {
        SCOPED_TRACE(console ? "a closed console" : "a query");
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        StartAsk a;
        a.w = armed(b);
        a.console = console;
        ASSERT_NE(a.w, nullptr);
        const Bytes before = b.region(kCode, 2 * kSector);
        ecuio_test_operation_before_arm(end_asked, &a);
        const ecuio_status_t st = start(b);
        ecuio_test_operation_before_arm(nullptr, nullptr);
        ASSERT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
        ecuio_operation_state_t v = b.until_ended(20000);
        if (console) {
            EXPECT_FALSE(a.still);
        } else {
            EXPECT_EQ(a.answer, 1);
        }
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
        EXPECT_EQ(count_routine(b, 0xFF00), 0u);
        expect_nothing_entered(b);
        EXPECT_EQ(b.region(kCode, 2 * kSector), before);
        EXPECT_EQ(flags_of(b.s), ECUIO_END_HOLD_ARMED | ECUIO_END_HOLD_ASKED);

        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN)
            << "a start after a called-off shutdown runs: " << v.words;
    }
}

TEST(EndHoldTest, ATakenEndStopsARunStartedInsideItAndReturnsInItsOwnTime)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const HWND w = armed(b);
    ASSERT_NE(w, nullptr);
    const Bytes before = b.region(kCode, 2 * kSector);
    std::atomic<bool> returned{false};
    const auto t0 = std::chrono::steady_clock::now();
    std::thread asker([&] {
        EXPECT_TRUE(end_taken(w, 10000));
        returned.store(true);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const ecuio_status_t st = start(b);
    EXPECT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
    EXPECT_FALSE(returned.load());
    asker.join();
    EXPECT_GE(ms_since(t0), int64_t{host_end_hold::kEndTakenMs} - 200);
    EXPECT_LT(ms_since(t0), int64_t{host_end_hold::kEndTakenMs} + 2500);
}

TEST(EndHoldTest, ASessionEndTakenWaitsForTheRelease)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://", &s), ECUIO_OK);
    ASSERT_EQ(ecuio_session_hold_end(s, kTitle, kWords), ECUIO_OK);
    ASSERT_EQ(hold_windows().size(), 1u);
    const HWND w = hold_windows()[0];
    std::atomic<bool> returned{false};
    const auto t0 = std::chrono::steady_clock::now();
    std::thread asker([&] {
        EXPECT_TRUE(end_taken(w, 10000));
        returned.store(true);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_FALSE(returned.load());
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, nullptr), ECUIO_OK);
    asker.join();
    EXPECT_LT(ms_since(t0), 3000);
    ecuio_session_destroy(s);
}

TEST(EndHoldTest, AQueryCancelsBeforeTheFirstEraseAndIsRefusedFromIt)
{
    struct Row {
        const char* name;
        std::function<bool(const Bytes&)> at;
        LRESULT answer;
        uint32_t end;
    };
    const Row rows[] = {
        {"before the first erase", programming_of, 1,
         ECUIO_OPERATION_END_CANCELED},
        {"the first erase offered", erase_of, 0, ECUIO_OPERATION_END_WRITTEN},
        {"past the first erase",
         [](const Bytes& q) { return q[0] == 0x36; }, 0,
         ECUIO_OPERATION_END_WRITTEN},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const HWND w = armed(b);
        ASSERT_NE(w, nullptr);
        const Bytes before = b.region(kCode, 2 * kSector);
        bool asked = false;
        LRESULT answer = -1;
        LRESULT forced = -1;
        uint32_t flags = 0;
        std::wstring reason;
        b.while_out = [&](Bench& x) {
            if (asked || !row.at(x.sent.back())) {
                return;
            }
            asked = true;
            answer = ask(w);
            forced = ask(w, static_cast<LPARAM>(ENDSESSION_CRITICAL));
            flags = flags_of(x.s);
            reason = reason_of(w);
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_TRUE(asked);
        EXPECT_EQ(answer, row.answer);
        EXPECT_EQ(forced, row.answer);
        EXPECT_EQ(v.end, row.end) << v.words;
        if (row.answer == 1) {
            EXPECT_EQ(flags, ECUIO_END_HOLD_ARMED | ECUIO_END_HOLD_ASKED);
            EXPECT_EQ(reason, kNoReason);
            EXPECT_EQ(count_routine(b, 0xFF00), 0u);
            EXPECT_EQ(b.region(kCode, 2 * kSector), before);
            EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        } else {
            EXPECT_EQ(flags, ECUIO_END_HOLD_ARMED | ECUIO_END_HOLD_ASKED |
                                 ECUIO_END_HOLD_REFUSING);
            EXPECT_EQ(reason, kWordsWide);
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        }
        EXPECT_TRUE(dropped_within(b.s, 1000));
        EXPECT_EQ(reason_of(w), kNoReason);
        EXPECT_EQ(ask(w), 1) << "the run has ended, the session is open";
    }
}

TEST(EndHoldTest, AFailedRunDropsTheHoldWithTheSessionOpen)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const HWND w = armed(b);
    ASSERT_NE(w, nullptr);
    LRESULT answer = -1;
    b.while_out = [&](Bench& x) {
        if (answer == -1 && erase_of(x.sent.back())) {
            answer = ask(w);
        }
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_EQ(answer, 0);
    EXPECT_TRUE(dropped_within(b.s, 1000));
    EXPECT_EQ(reason_of(w), kNoReason);
    EXPECT_EQ(ask(w), 1);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

TEST(EndHoldTest, AClosedConsoleBeforeTheFirstEraseStopsTheRun)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NE(armed(b), nullptr);
    const Bytes before = b.region(kCode, 2 * kSector);
    bool asked = false;
    bool still = true;
    int64_t took_ms = -1;
    b.while_out = [&](Bench& x) {
        if (asked || !programming_of(x.sent.back())) {
            return;
        }
        asked = true;
        const auto t0 = std::chrono::steady_clock::now();
        still = host_end_hold::console_end(4000);
        took_ms = ms_since(t0);
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_TRUE(asked);
    EXPECT_FALSE(still);
    EXPECT_LT(took_ms, 1000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    EXPECT_EQ(flags_of(b.s), ECUIO_END_HOLD_ARMED | ECUIO_END_HOLD_ASKED);
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
}

TEST(EndHoldTest, AForcedEndAndAClosedConsoleNeverCancelAWritePastItsErase)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const HWND w = armed(b);
    ASSERT_NE(w, nullptr);
    bool asked = false;
    bool still = false;
    bool taken = true;
    int64_t held_ms = -1;
    b.while_out = [&](Bench& x) {
        if (asked || x.sent.back()[0] != 0x36) {
            return;
        }
        asked = true;
        const auto t0 = std::chrono::steady_clock::now();
        still = host_end_hold::console_end(300);
        held_ms = ms_since(t0);
        taken = end_taken(w, 300);
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_TRUE(asked);
    EXPECT_TRUE(still) << "the run still refused a stop after the wait";
    EXPECT_GE(held_ms, 300);
    EXPECT_FALSE(taken) << "a forced end returned while the write went on";
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_TRUE(dropped_within(b.s, 1000));
}

#endif

}
