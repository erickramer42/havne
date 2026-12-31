#include "host_end_hold.h"

#include "ecuio/core.h"
#include "ecuio/operation.h"
#include "error_detail.h"
#include "operation/operation_session.h"
#include "session.h"

#include <cstddef>
#include <cstdint>
#include <mutex>

#ifdef _WIN32
#include "status_guard.h"
#include "win_utf8.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <memory>
#include <string>
#include <thread>
#include <vector>

struct host_end_hold::hold {
    ecuio_session_t* session = nullptr;
    std::wstring title;
    std::wstring words;
    std::thread thread;
    HANDLE ready = nullptr;
    HANDLE released = nullptr;
    HWND window = nullptr;
    bool refusing = false;

    hold() = default;
    hold(const hold&) = delete;
    hold& operator=(const hold&) = delete;
    ~hold()
    {
        if (ready != nullptr) {
            CloseHandle(ready);
        }
        if (released != nullptr) {
            CloseHandle(released);
        }
    }
};

namespace {

using host_end_hold::hold;

constexpr DWORD kTickMs = 50;

// trap: user32 is loaded by the first arm, never linked: a console process with it loaded gets no logoff or shutdown event
struct window_calls {
    ATOM(WINAPI* register_class)(const WNDCLASSEXW*) = nullptr;
    HWND(WINAPI* create)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int,
                         HWND, HMENU, HINSTANCE, LPVOID) = nullptr;
    BOOL(WINAPI* destroy)(HWND) = nullptr;
    LRESULT(WINAPI* default_proc)(HWND, UINT, WPARAM, LPARAM) = nullptr;
    BOOL(WINAPI* peek)(LPMSG, HWND, UINT, UINT, UINT) = nullptr;
    LRESULT(WINAPI* dispatch)(const MSG*) = nullptr;
    DWORD(WINAPI* wait)(DWORD, const HANDLE*, BOOL, DWORD, DWORD) = nullptr;
    BOOL(WINAPI* reason_create)(HWND, LPCWSTR) = nullptr;
    BOOL(WINAPI* reason_destroy)(HWND) = nullptr;
    bool ok = false;
};

template <typename F> bool bound(HMODULE dll, const char* name, F* out)
{
    *out = reinterpret_cast<F>(
        reinterpret_cast<void (*)()>(GetProcAddress(dll, name)));
    return *out != nullptr;
}

window_calls loaded()
{
    window_calls c;
    const HMODULE dll =
        LoadLibraryExW(L"user32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dll == nullptr) {
        return c;
    }
    c.ok = bound(dll, "RegisterClassExW", &c.register_class) &&
           bound(dll, "CreateWindowExW", &c.create) &&
           bound(dll, "DestroyWindow", &c.destroy) &&
           bound(dll, "DefWindowProcW", &c.default_proc) &&
           bound(dll, "PeekMessageW", &c.peek) &&
           bound(dll, "DispatchMessageW", &c.dispatch) &&
           bound(dll, "MsgWaitForMultipleObjects", &c.wait) &&
           bound(dll, "ShutdownBlockReasonCreate", &c.reason_create) &&
           bound(dll, "ShutdownBlockReasonDestroy", &c.reason_destroy);
    return c;
}

// trap: clang-tidy 22's analyzer takes each pointer of the table for null; arm() returns unless ok, which is every one bound, before a window or a pump exists (the NOLINTNEXTLINE lines)
const window_calls& user32()
{
    static const window_calls calls = loaded();
    return calls;
}

struct registry {
    std::mutex mutex;
    std::vector<hold*> armed;
};

registry& holds()
{
    static registry* const all = new registry;
    return *all;
}

thread_local hold* t_hold = nullptr;

bool refuses(const ecuio_session_t* s)
{
    const ecuio_operation::session_run* o =
        s->operation_live.load(std::memory_order_acquire);
    return o != nullptr && ecuio_operation::refuses_cancel(*o);
}

bool nothing_live(const ecuio_session_t* s)
{
    if (s->operation_start.load() != ecuio_operation::kStartNone) {
        return false;
    }
    const ecuio_operation::session_run* o =
        s->operation_live.load(std::memory_order_acquire);
    const uint8_t stage = o == nullptr
                              ? ecuio_operation::kStageIdle
                              : o->stage.load(std::memory_order_acquire);
    return stage != ecuio_operation::kStageArmed &&
           stage != ecuio_operation::kStageRunning;
}

// trap: the stop and the refusal are the gate's one compare-exchange, so no erase starts after an end was allowed
// trap: the pending bit is set before the stop asks the start's mark: a start either finds its mark asked or reads the bit (core_operation.cpp start())
bool refuse_end(hold& h, bool taken)
{
    ecuio_end_hold_state& state = h.session->end_hold;
    state.flags.fetch_or(ECUIO_END_HOLD_ASKED);
    state.pending.fetch_or(taken ? host_end_hold::kEndTaken
                                 : host_end_hold::kEndAllowed);
    const bool refused =
        ecuio_operation_end_asked(h.session, taken) == ECUIO_ERR_IN_USE;
    if (refused && !taken) {
        state.pending.fetch_and(host_end_hold::kEndTaken);
    }
    return refused;
}

// trap: the block reason is the window's thread's alone to create and destroy (ERROR_ACCESS_DENIED elsewhere)
void sync(hold& h)
{
    const bool want = refuses(h.session);
    if (want == h.refusing) {
        return;
    }
    h.refusing = want;
    std::atomic<uint32_t>& flags = h.session->end_hold.flags;
    if (want) {
        (void)user32().reason_create(h.window, h.words.c_str());
        flags.fetch_or(ECUIO_END_HOLD_REFUSING);
    } else {
        (void)user32().reason_destroy(h.window);
        flags.fetch_and(~ECUIO_END_HOLD_REFUSING);
    }
}

bool released_within(const hold& h, DWORD ms)
{
    return WaitForSingleObject(h.released, ms) != WAIT_TIMEOUT;
}

// trap: once WM_ENDSESSION returns Windows may end the process, so a write past its erase keeps it until Windows' own limit
// trap: no flash starts after a taken end (the pending bit), so with no run live and no start under way it returns at once; a live run is asked again each tick and has kEndTakenMs from its last refusal
void end_taken(hold& h)
{
    uint32_t waited = 0;
    for (;;) {
        const bool refused = refuse_end(h, true);
        sync(h);
        if (!refused && (waited >= host_end_hold::kEndTakenMs ||
                         nothing_live(h.session))) {
            return;
        }
        if (released_within(h, kTickMs)) {
            return;
        }
        waited = refused ? 0 : waited + kTickMs;
    }
}

LRESULT CALLBACK on_message(HWND window, UINT message, WPARAM wparam,
                            LPARAM lparam)
{
    hold* const h = t_hold;
    if (h != nullptr && message == WM_QUERYENDSESSION) {
        const bool refused = refuse_end(*h, false);
        sync(*h);
        return refused ? FALSE : TRUE;
    }
    if (h != nullptr && message == WM_ENDSESSION && wparam != FALSE) {
        end_taken(*h);
        return 0;
    }
    if (h != nullptr && message == WM_ENDSESSION) {
        h->session->end_hold.pending.fetch_and(host_end_hold::kEndTaken);
        return 0;
    }
    // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage)
    return user32().default_proc(window, message, wparam, lparam);
}

HWND make_window(const hold& h)
{
    static const int anchor = 0;
    const window_calls& u = user32();
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&anchor), &self)) {
        return nullptr;
    }
    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = on_message;
    c.hInstance = self;
    c.lpszClassName = host_end_hold::kWindowClass;
    // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage)
    if (u.register_class(&c) == 0 &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return nullptr;
    }
    // trap: top-level and never shown; a message-only window (HWND_MESSAGE) gets no WM_QUERYENDSESSION
    return u.create(0, host_end_hold::kWindowClass, h.title.c_str(), 0, 0, 0,
                    0, 0, nullptr, nullptr, self, nullptr);
}

void pump(hold* h)
{
    const window_calls& u = user32();
    t_hold = h;
    h->window = make_window(*h);
    SetEvent(h->ready);
    if (h->window == nullptr) {
        return;
    }
    bool released = false;
    while (!released) {
        // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage)
        released = u.wait(1, &h->released, FALSE, kTickMs, QS_ALLINPUT) ==
                   WAIT_OBJECT_0;
        MSG m;
        while (u.peek(&m, nullptr, 0, 0, PM_REMOVE)) {
            u.dispatch(&m);
        }
        if (!released) {
            sync(*h);
        }
    }
    if (h->refusing) {
        // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage)
        (void)u.reason_destroy(h->window);
    }
    (void)u.destroy(h->window);
}

bool text_of(const char* utf8, std::wstring* out)
{
    size_t n = 0;
    while (n < ECUIO_END_HOLD_TEXT_MAX && utf8[n] != 0) {
        ++n;
    }
    wchar_t wide[ECUIO_END_HOLD_TEXT_MAX] = {};
    if (n >= ECUIO_END_HOLD_TEXT_MAX ||
        !ecuio_utf8_to_wide(utf8, wide, ECUIO_END_HOLD_TEXT_MAX)) {
        return false;
    }
    *out = wide;
    return true;
}

void unlist(const hold* h) noexcept
{
    registry& all = holds();
    const std::lock_guard<std::mutex> listed(all.mutex);
    all.armed.erase(std::remove(all.armed.begin(), all.armed.end(), h),
                    all.armed.end());
}

// trap: registered once, never removed and outside the registry's mutex: on_console takes that mutex, and with no hold listed it keeps nothing
// trap: the handler and the window class outlive every hold, so the module is pinned first: a host that unloaded core would crash at the next Ctrl+C
void console_handled()
{
    static const BOOL once = [] {
        static const int anchor = 0;
        HMODULE self = nullptr;
        (void)GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                     GET_MODULE_HANDLE_EX_FLAG_PIN,
                                 reinterpret_cast<LPCWSTR>(&anchor), &self);
        return SetConsoleCtrlHandler(host_end_hold::on_console, TRUE);
    }();
    (void)once;
}

ecuio_status_t arm(ecuio_session_t* s, const char* title, const char* words)
{
    auto h = std::make_unique<hold>();
    h->session = s;
    if (title == nullptr || !text_of(title, &h->title) ||
        !text_of(words, &h->words)) {
        ecuio_detail_set("the title and the words are UTF-8 of fewer than "
                         "ECUIO_END_HOLD_TEXT_MAX bytes each");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_end_hold_state& state = s->end_hold;
    const std::lock_guard<std::mutex> lock(state.mutex);
    if (s->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if (state.held != nullptr) {
        return ECUIO_OK;
    }
    if (!user32().ok) {
        ecuio_detail_set("user32.dll gave no window to hold the session's "
                         "end with");
        return ECUIO_ERR_NOT_IMPLEMENTED;
    }
    h->ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    h->released = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool up = h->ready != nullptr && h->released != nullptr;
    if (up) {
        console_handled();
        // trap: set before the hold is listed and the window can answer: a store after either would wipe the ASKED or REFUSING of a console event or a query in between
        state.flags.store(ECUIO_END_HOLD_ARMED);
        // trap: listed before the thread starts: a throw here leaves no thread to join
        registry& all = holds();
        const std::lock_guard<std::mutex> listed(all.mutex);
        all.armed.push_back(h.get());
    }
    if (up) {
        try {
            h->thread = std::thread(pump, h.get());
        } catch (const std::exception&) {
            up = false;
        }
    }
    if (h->thread.joinable()) {
        WaitForSingleObject(h->ready, INFINITE);
        up = h->window != nullptr;
    }
    if (!up) {
        unlist(h.get());
        if (h->thread.joinable()) {
            h->thread.join();
        }
        state.flags.store(0);
        state.pending.store(0);
        ecuio_detail_set("Windows gave no window to hold the session's end "
                         "with");
        return ECUIO_ERR_NOT_IMPLEMENTED;
    }
    state.held = h.release();
    return ECUIO_OK;
}

}

BOOL WINAPI host_end_hold::on_console(DWORD event)
{
    if (event == CTRL_CLOSE_EVENT || event == CTRL_LOGOFF_EVENT ||
        event == CTRL_SHUTDOWN_EVENT) {
        (void)host_end_hold::console_end(host_end_hold::kConsoleHoldMs);
    }
    return FALSE;
}

ecuio_status_t host_end_hold::judge_start()
{
    registry& all = holds();
    const std::lock_guard<std::mutex> listed(all.mutex);
    const bool pending =
        std::any_of(all.armed.begin(), all.armed.end(), [](const hold* h) {
            return h->session->end_hold.pending.load() != 0;
        });
    if (!pending) {
        return ECUIO_OK;
    }
    ecuio_detail_set("%s", host_end_hold::kPendingWords);
    return ECUIO_ERR_IN_USE;
}

bool host_end_hold::console_end(uint32_t wait_ms)
{
    const auto until = std::chrono::steady_clock::now() +
                       std::chrono::milliseconds(wait_ms);
    for (;;) {
        bool still = false;
        {
            registry& all = holds();
            const std::lock_guard<std::mutex> listed(all.mutex);
            for (hold* h : all.armed) {
                still = refuse_end(*h, true) || still;
            }
        }
        if (!still || std::chrono::steady_clock::now() >= until) {
            return still;
        }
        Sleep(kTickMs);
    }
}

void ecuio_end_hold_release(ecuio_session_t* session)
{
    ecuio_end_hold_state& state = session->end_hold;
    const std::lock_guard<std::mutex> lock(state.mutex);
    hold* const h = state.held;
    if (h == nullptr) {
        return;
    }
    unlist(h);
    SetEvent(h->released);
    h->thread.join();
    delete h;
    state.held = nullptr;
    state.flags.store(0);
    state.pending.store(0);
}

#else

void ecuio_end_hold_release(ecuio_session_t* session)
{
    (void)session;
}

ecuio_status_t host_end_hold::judge_start()
{
    return ECUIO_OK;
}

#endif

extern "C" {

ecuio_status_t ecuio_session_hold_end(ecuio_session_t* session,
                                      const char* title, const char* words)
{
    ecuio_detail_clear();
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (words == nullptr) {
        ecuio_end_hold_release(session);
        return ECUIO_OK;
    }
#ifdef _WIN32
    return ecuio_guard([&] { return arm(session, title, words); });
#else
    (void)title;
    ecuio_detail_set("only Windows asks a process whether its session may "
                     "end; elsewhere the terminate signals hold a write");
    return ECUIO_ERR_NOT_IMPLEMENTED;
#endif
}

ecuio_status_t ecuio_session_get_end_hold(const ecuio_session_t* session,
                                          uint32_t* out_flags)
{
    if (session == nullptr || out_flags == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const uint32_t pending =
        session->end_hold.pending.load() != 0 ? ECUIO_END_HOLD_PENDING : 0u;
    *out_flags = session->end_hold.flags.load() | pending;
    return ECUIO_OK;
}

}
