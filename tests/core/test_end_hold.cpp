#include "operation/session_flash_support.h"

#include "../../core/src/error_detail.h"
#include "../../core/src/host_end_hold.h"
#include "../../core/src/operation/operation_session.h"
#include "ecuio/internal.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cwchar>
#include <functional>
#include <mutex>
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

struct Arming {
    Bench* b = nullptr;
    std::thread asker;
    std::atomic<bool> answered{false};
    ecuio_status_t answer = ECUIO_ERR_NULL_ARGUMENT;
    bool early = true;
};

void stop_at_the_arming(void* user)
{
    auto* a = static_cast<Arming*>(user);
    a->asker = std::thread([a] {
        a->answer = ecuio_session_operation_cancel_clean(a->b->s);
        a->answered.store(true);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    a->early = a->answered.load();
}

TEST(EndHoldTest, AStopThatMeetsTheArmingWaitsForTheStageAndCancelsThatRun)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const Bytes before = b.region(kCode, 2 * kSector);
    Arming a;
    a.b = &b;
    ecuio_test_operation_arming(stop_at_the_arming, &a);
    const ecuio_status_t st = start(b);
    ecuio_test_operation_arming(nullptr, nullptr);
    ASSERT_TRUE(a.asker.joinable());
    a.asker.join();
    ASSERT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_FALSE(a.early) << "the stop returned before the run's stage was told";
    EXPECT_EQ(a.answer, ECUIO_OK);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    expect_nothing_entered(b);
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
}

struct Late {
    std::atomic<bool> in{false};
    std::atomic<bool> go{false};
};

void held_after_the_gate(void* user)
{
    auto* late = static_cast<Late*>(user);
    late->in.store(true);
    while (!late->go.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

TEST(EndHoldTest, AStopTakenByOneRunNeverReachesTheNextPastItsErase)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    Late late;
    std::thread stopper;
    ecuio_status_t answer = ECUIO_ERR_NULL_ARGUMENT;
    bool asked = false;
    b.while_out = [&](Bench& x) {
        const Bytes& q = x.sent.back();
        if (!asked && q.size() == 2 && q[0] == 0x10 && q[1] == 0x02) {
            asked = true;
            ecuio_test_operation_cancel_taken(held_after_the_gate, &late);
            stopper = std::thread(
                [&] { answer = ecuio_session_operation_cancel_clean(x.s); });
            while (!late.in.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            ecuio_test_operation_cancel_taken(nullptr, nullptr);
        } else if (asked && q[0] == 0x36 && !late.go.load()) {
            late.go.store(true);
            stopper.join();
        }
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    ASSERT_TRUE(asked);
    const ecuio_status_t second = start(b);
    v = second == ECUIO_OK ? b.until_ended(20000) : v;
    if (stopper.joinable()) {
        late.go.store(true);
        stopper.join();
    }
    ASSERT_EQ(second, ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(answer, ECUIO_OK);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN)
        << "a stop the run before took reached this one: " << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
}

TEST(EndHoldTest, ASessionEndAskedStopsOnlyAFlashAndATakenOneEveryRun)
{
    for (const bool taken : {false, true}) {
        SCOPED_TRACE(taken ? "a read, the end taken" : "a read, the end asked");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ecuio_status_t answer = ECUIO_ERR_NULL_ARGUMENT;
        b.while_out = [&](Bench& x) {
            if (answer == ECUIO_ERR_NULL_ARGUMENT) {
                answer = ecuio_operation_end_asked(x.s, taken);
            }
        };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(answer, ECUIO_OK);
        EXPECT_EQ(v.end, taken ? ECUIO_OPERATION_END_CANCELED
                               : ECUIO_OPERATION_END_SAVED)
            << v.words;
    }
    struct Row {
        const char* name;
        uint8_t at;
        bool taken;
        ecuio_status_t answer;
        uint32_t end;
    };
    const Row rows[] = {
        {"a flash before its erase, the end asked", 0x10, false, ECUIO_OK,
         ECUIO_OPERATION_END_CANCELED},
        {"a flash before its erase, the end taken", 0x10, true, ECUIO_OK,
         ECUIO_OPERATION_END_CANCELED},
        {"a flash past its erase, the end asked", 0x36, false,
         ECUIO_ERR_IN_USE, ECUIO_OPERATION_END_WRITTEN},
        {"a flash past its erase, the end taken", 0x36, true, ECUIO_ERR_IN_USE,
         ECUIO_OPERATION_END_WRITTEN},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const Bytes before = b.region(kCode, 2 * kSector);
        ecuio_status_t answer = ECUIO_ERR_NULL_ARGUMENT;
        b.while_out = [&](Bench& x) {
            const Bytes& q = x.sent.back();
            const bool at = row.at == 0x36 ? q[0] == 0x36
                                           : q.size() == 2 && q[0] == 0x10 &&
                                                 q[1] == 0x02;
            if (at && answer == ECUIO_ERR_NULL_ARGUMENT) {
                answer = ecuio_operation_end_asked(x.s, row.taken);
            }
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(answer, row.answer);
        EXPECT_EQ(v.end, row.end) << v.words;
        EXPECT_EQ(b.region(kCode, 2 * kSector),
                  row.answer == ECUIO_OK ? before : image_two_sectors());
    }
    EXPECT_EQ(host_end_hold::judge_start(), ECUIO_OK)
        << "no hold of the process was asked";
}

void end_queried(void* bench)
{
    EXPECT_EQ(ecuio_operation_end_asked(static_cast<Bench*>(bench)->s, false),
              ECUIO_OK);
}

void end_queried_then_stopped(void* bench)
{
    end_queried(bench);
    stop_asked(bench);
}

void stopped_then_end_queried(void* bench)
{
    stop_asked(bench);
    end_queried(bench);
}

TEST(EndHoldTest, AQueryInsideAStartStopsOnlyAFlashAndAFullStopEveryRun)
{
    struct Row {
        const char* name;
        void (*hook)(void*);
        uint32_t end;
    };
    const Row reads[] = {
        {"a query in a copy's start", end_queried, ECUIO_OPERATION_END_SAVED},
        {"a query, then a full stop", end_queried_then_stopped,
         ECUIO_OPERATION_END_CANCELED},
        {"a full stop, then a query", stopped_then_end_queried,
         ECUIO_OPERATION_END_CANCELED},
    };
    for (const Row& row : reads) {
        SCOPED_TRACE(row.name);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ecuio_test_operation_before_arm(row.hook, &b);
        const ecuio_status_t st = b.begin();
        ecuio_test_operation_before_arm(nullptr, nullptr);
        ASSERT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row.end) << v.words;
    }
    SCOPED_TRACE("a query in a flash's start");
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const Bytes before = b.region(kCode, 2 * kSector);
    ecuio_test_operation_before_arm(end_queried, &b);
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
        << "the query went with the start it was asked in: " << v.words;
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

bool end_called_off(HWND w)
{
    DWORD_PTR answer = 0;
    return SendMessageTimeoutW(w, WM_ENDSESSION, FALSE, 0, SMTO_NORMAL, 5000,
                               &answer) != 0;
}

constexpr uint32_t kAsked = ECUIO_END_HOLD_ARMED | ECUIO_END_HOLD_ASKED;
constexpr uint32_t kPending = kAsked | ECUIO_END_HOLD_PENDING;

void expect_refused_as_ending(Bench& b)
{
    const size_t sent = b.sent.size();
    const ecuio_operation_state_t at_start = b.state();
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "Windows is ending the session: start the write again once "
                 "the shutdown or sign-out is called off");
    b.passes(4);
    for (size_t i = sent; i < b.sent.size(); ++i) {
        const uint8_t sid = b.sent[i][0];
        const bool programming = sid == 0x10 && b.sent[i].size() == 2 &&
                                 b.sent[i][1] == 0x02;
        EXPECT_FALSE(programming || sid == 0x27 || sid == 0x31 ||
                     sid == 0x34 || sid == 0x36)
            << "a refused start sent request " << std::hex << unsigned{sid};
    }
    EXPECT_EQ(b.state().end, at_start.end);
    EXPECT_EQ(b.state().generation, at_start.generation);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

void expect_written(Bench& b)
{
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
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
    EXPECT_EQ(flags_of(s), kPending);
    EXPECT_EQ(reason_of(w), kNoReason);
    EXPECT_EQ(host_end_hold::judge_start(), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), host_end_hold::kPendingWords);

    EXPECT_EQ(ecuio_session_hold_end(s, "Other", "other words"), ECUIO_OK);
    EXPECT_EQ(hold_windows(), std::vector<HWND>{w});
    EXPECT_EQ(flags_of(s), kPending);
    EXPECT_TRUE(end_called_off(w));
    EXPECT_EQ(flags_of(s), kAsked);
    EXPECT_EQ(host_end_hold::judge_start(), ECUIO_OK);
    EXPECT_EQ(ask(w), 1);
    EXPECT_EQ(flags_of(s), kPending) << "a later query sets it again";

    ASSERT_EQ(ecuio_session_hold_end(other, kTitle, kWords), ECUIO_OK);
    EXPECT_EQ(hold_windows().size(), 2u);
    EXPECT_EQ(ecuio_session_hold_end(s, kTitle, nullptr), ECUIO_OK);
    EXPECT_EQ(flags_of(s), 0u);
    EXPECT_EQ(host_end_hold::judge_start(), ECUIO_OK)
        << "the bit outlived the hold's release";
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
        EXPECT_EQ(flags_of(b.s), kPending);

        expect_refused_as_ending(b);
        EXPECT_TRUE(end_called_off(a.w));
        if (console) {
            EXPECT_EQ(flags_of(b.s), kPending);
            expect_refused_as_ending(b);
            EXPECT_EQ(ecuio_session_hold_end(b.s, kTitle, nullptr), ECUIO_OK);
        } else {
            EXPECT_EQ(flags_of(b.s), kAsked);
        }
        SCOPED_TRACE("a start after the end is called off, or the hold gone");
        expect_written(b);
    }
}

TEST(EndHoldTest, AnEndAllowedWithNoRunRefusesAFlashStartUntilItIsCalledOff)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const HWND w = armed(b);
    ASSERT_NE(w, nullptr);
    for (int round = 0; round < 2; ++round) {
        SCOPED_TRACE(round == 0 ? "the first query" : "a later query");
        EXPECT_EQ(ask(w), 1);
        EXPECT_EQ(flags_of(b.s), kPending);
        expect_refused_as_ending(b);
        EXPECT_TRUE(end_called_off(w));
        EXPECT_EQ(flags_of(b.s), kAsked);
    }
    ecuio_session_t* other = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://", &other), ECUIO_OK);
    ASSERT_EQ(ecuio_session_hold_end(other, kTitle, kWords), ECUIO_OK);
    for (const HWND each : hold_windows()) {
        if (each != w) {
            EXPECT_EQ(ask(each), 1);
        }
    }
    EXPECT_EQ(flags_of(b.s), kAsked);
    SCOPED_TRACE("another session's hold allowed the end");
    expect_refused_as_ending(b);
    ecuio_session_destroy(other);
    expect_written(b);
}

TEST(EndHoldTest, AStartOnAnotherThreadMeetsTheEndInItsMarkOrInTheBit)
{
    {
        SCOPED_TRACE("a start waiting for the session's calls");
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const HWND w = armed(b);
        ASSERT_NE(w, nullptr);
        ecuio_status_t st = ECUIO_OK;
        std::string words;
        std::thread starter;
        {
            const std::lock_guard<std::mutex> calls(b.s->conversation_mutex);
            starter = std::thread([&] {
                st = start(b);
                words = ecuio_last_error_detail();
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            EXPECT_EQ(ask(w), 1);
        }
        starter.join();
        EXPECT_EQ(st, ECUIO_ERR_IN_USE);
        EXPECT_NE(words.find("Windows is ending the session"),
                  std::string::npos)
            << words;
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    }
    for (int round = 0; round < 6; ++round) {
        SCOPED_TRACE("a start racing the query, round " +
                     std::to_string(round));
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const HWND w = armed(b);
        ASSERT_NE(w, nullptr);
        const Bytes before = b.region(kCode, 2 * kSector);
        std::atomic<bool> go{false};
        ecuio_status_t st = ECUIO_ERR_NULL_ARGUMENT;
        std::thread starter([&] {
            while (!go.load()) {
            }
            st = start(b);
        });
        go.store(true);
        for (int spin = 0; spin < round * 2000; ++spin) {
            (void)go.load();
        }
        EXPECT_EQ(ask(w), 1);
        starter.join();
        if (st == ECUIO_OK) {
            const ecuio_operation_state_t v = b.until_ended(20000);
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
        } else {
            EXPECT_EQ(st, ECUIO_ERR_IN_USE);
        }
        EXPECT_EQ(count_routine(b, 0xFF00), 0u);
        EXPECT_EQ(b.region(kCode, 2 * kSector), before);
    }
}

TEST(EndHoldTest, ATakenEndWithNoRunReturnsAtOnceAndNoFlashStartsAfterIt)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const HWND w = armed(b);
    ASSERT_NE(w, nullptr);
    const auto t0 = std::chrono::steady_clock::now();
    EXPECT_TRUE(end_taken(w, 10000));
    EXPECT_LT(ms_since(t0), 1000) << "a sign-out was kept with no run live";
    EXPECT_EQ(flags_of(b.s), kPending);
    expect_refused_as_ending(b);
    EXPECT_TRUE(end_called_off(w));
    EXPECT_EQ(flags_of(b.s), kPending) << "a taken end is never called off";
    expect_refused_as_ending(b);
}

TEST(EndHoldTest, AQueryLeavesAReadAloneAndATakenEndStopsIt)
{
    for (const bool taken : {false, true}) {
        SCOPED_TRACE(taken ? "the end taken" : "a query, then called off");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        const HWND w = armed(b);
        ASSERT_NE(w, nullptr);
        bool asked = false;
        LRESULT answer = -1;
        b.while_out = [&](Bench& x) {
            if (asked) {
                return;
            }
            asked = true;
            if (taken) {
                EXPECT_FALSE(end_taken(w, 300))
                    << "the handler returned with the read still live";
            } else {
                answer = ask(w);
                EXPECT_EQ(flags_of(x.s), kPending);
                EXPECT_TRUE(end_called_off(w));
            }
        };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_TRUE(asked);
        if (taken) {
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
            const auto t0 = std::chrono::steady_clock::now();
            EXPECT_EQ(ask(w), 1);
            EXPECT_LT(ms_since(t0), 1000)
                << "the handler kept the end after the read had ended";
        } else {
            EXPECT_EQ(answer, 1);
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        }
    }
}

TEST(EndHoldTest, ATakenEndStopsAFlashBeforeItsEraseAndIsNotTakenWhenFalse)
{
    for (const bool taken : {false, true}) {
        SCOPED_TRACE(taken ? "WM_ENDSESSION TRUE" : "WM_ENDSESSION FALSE");
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const HWND w = armed(b);
        ASSERT_NE(w, nullptr);
        const Bytes before = b.region(kCode, 2 * kSector);
        bool asked = false;
        b.while_out = [&](Bench& x) {
            if (asked || !programming_of(x.sent.back())) {
                return;
            }
            asked = true;
            if (taken) {
                EXPECT_FALSE(end_taken(w, 300));
            } else {
                EXPECT_TRUE(end_called_off(w));
                EXPECT_EQ(flags_of(x.s), ECUIO_END_HOLD_ARMED);
            }
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_TRUE(asked);
        if (taken) {
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
            EXPECT_EQ(count_routine(b, 0xFF00), 0u);
            EXPECT_EQ(b.region(kCode, 2 * kSector), before);
            EXPECT_EQ(flags_of(b.s), kPending);
        } else {
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
        }
    }
}

TEST(EndHoldTest, ATakenEndGivesALiveRunItsSecondsFromTheLastRefusal)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const HWND w = armed(b);
    ASSERT_NE(w, nullptr);
    std::atomic<bool> returned{false};
    std::thread asker;
    b.while_out = [&](Bench& x) {
        if (asker.joinable() || x.sent.back()[0] != 0x36) {
            return;
        }
        asker = std::thread([&] {
            (void)end_taken(w, 30000);
            returned.store(true);
        });
        std::this_thread::sleep_for(
            std::chrono::milliseconds(host_end_hold::kEndTakenMs + 300));
        EXPECT_FALSE(returned.load()) << "returned from a write past its erase";
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    bool tail = false;
    ecuio_operation_state_t v = b.state();
    for (int i = 0; i < 20000 && v.end == ECUIO_OPERATION_END_NONE; ++i) {
        b.pass();
        v = b.state();
        if (!tail && asker.joinable() && v.end == ECUIO_OPERATION_END_NONE &&
            !ecuio_operation::refuses_cancel(*b.s->operation)) {
            tail = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            EXPECT_FALSE(returned.load())
                << "the wait wasn't counted from the last refusal";
        }
    }
    ASSERT_TRUE(asker.joinable());
    const auto t0 = std::chrono::steady_clock::now();
    asker.join();
    EXPECT_LT(ms_since(t0), 1000) << "kept after the run had ended";
    EXPECT_TRUE(tail) << "the run ended with its last refusal";
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
}

TEST(EndHoldTest, TheConsoleHandlerIsRegisteredAndTakesOnlyAClosingEvent)
{
    for (const DWORD event : {DWORD{CTRL_C_EVENT}, DWORD{CTRL_CLOSE_EVENT}}) {
        SCOPED_TRACE(event == CTRL_C_EVENT ? "Ctrl+C" : "a closed console");
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_NE(armed(b), nullptr);
        EXPECT_TRUE(SetConsoleCtrlHandler(host_end_hold::on_console, FALSE))
            << "the first hold registered no handler";
        EXPECT_TRUE(SetConsoleCtrlHandler(host_end_hold::on_console, TRUE));
        bool asked = false;
        b.while_out = [&](Bench& x) {
            if (!asked && programming_of(x.sent.back())) {
                asked = true;
                EXPECT_FALSE(host_end_hold::on_console(event));
            }
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_TRUE(asked);
        if (event == CTRL_C_EVENT) {
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN)
                << "Ctrl+C is the front end's: " << v.words;
            EXPECT_TRUE(dropped_within(b.s, 1000));
            EXPECT_EQ(flags_of(b.s), ECUIO_END_HOLD_ARMED);
        } else {
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
            EXPECT_EQ(count_routine(b, 0xFF00), 0u);
            EXPECT_EQ(flags_of(b.s), kPending);
        }
    }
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
            EXPECT_EQ(flags, kPending);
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
    EXPECT_EQ(flags_of(b.s), kPending);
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
    int64_t released_ms = -1;
    b.while_out = [&](Bench& x) {
        if (asked || x.sent.back()[0] != 0x36) {
            return;
        }
        asked = true;
        const auto t0 = std::chrono::steady_clock::now();
        still = host_end_hold::console_end(300);
        held_ms = ms_since(t0);
        taken = end_taken(w, 300);
        const auto t1 = std::chrono::steady_clock::now();
        EXPECT_EQ(ecuio_session_hold_end(x.s, kTitle, nullptr), ECUIO_OK);
        released_ms = ms_since(t1);
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_TRUE(asked);
    EXPECT_TRUE(still) << "the run still refused a stop after the wait";
    EXPECT_GE(held_ms, 300);
    EXPECT_FALSE(taken) << "a forced end returned while the write went on";
    EXPECT_GE(released_ms, 0);
    EXPECT_LT(released_ms, 1000) << "the release waited for the taken end";
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_TRUE(dropped_within(b.s, 1000));
}

#endif

}
