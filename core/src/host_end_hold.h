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

bool console_end(uint32_t wait_ms);
#endif

}

struct ecuio_end_hold_state {
    std::mutex mutex;
    host_end_hold::hold* held = nullptr;
    std::atomic<uint32_t> flags{0};
};

void ecuio_end_hold_release(ecuio_session_t* session);

#endif
