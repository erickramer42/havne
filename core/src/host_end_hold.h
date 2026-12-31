#ifndef ECUIO_HOST_END_HOLD_H
#define ECUIO_HOST_END_HOLD_H

#include "ecuio/core.h"

#include <atomic>
#include <cstdint>
#include <mutex>

namespace host_end_hold {

struct hold;

#ifdef _WIN32
inline constexpr wchar_t kWindowClass[] = L"EcuioEndHold";
inline constexpr uint32_t kConsoleHoldMs = 4000;
inline constexpr uint32_t kEndTakenMs = 4000;
inline constexpr char kPendingWords[] =
    "Windows is ending the session: start the write again once the shutdown "
    "or sign-out is called off";
// trap: kEndAllowed goes at WM_ENDSESSION FALSE; kEndTaken (WM_ENDSESSION TRUE, a console close, logoff or shutdown) only with the hold
inline constexpr uint8_t kEndAllowed = 1;
inline constexpr uint8_t kEndTaken = 2;

bool console_end(uint32_t wait_ms);
int __stdcall on_console(unsigned long event);
#endif

// trap: for a flash's start alone: ECUIO_ERR_IN_USE with kPendingWords as the detail while a session end stands on any hold of the process; always ECUIO_OK off Windows
ecuio_status_t judge_start();

}

struct ecuio_end_hold_state {
    std::mutex mutex;
    host_end_hold::hold* held = nullptr;
    std::atomic<uint32_t> flags{0};
    std::atomic<uint8_t> pending{0};
};

void ecuio_end_hold_release(ecuio_session_t* session);

#endif
