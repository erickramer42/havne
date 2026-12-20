#ifndef ECUIO_TESTS_TALK_SUPPORT_H
#define ECUIO_TESTS_TALK_SUPPORT_H

#include "ecuio/core.h"
#include "ecuio/internal.h"

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace talk_test {
using Bytes = std::vector<uint8_t>;

inline constexpr int kPlain = 0;
inline constexpr int kSeed = 1;
inline constexpr int kKey = 2;
inline constexpr int kWrite = 5;
inline constexpr int kClosing = 7;
inline constexpr int kTaken = 0;
inline constexpr int kAnswered = 1;
inline constexpr int kTooLong = 2;
inline constexpr int kUnanswered = 3;
inline constexpr int kRefusedOffer = 3;
inline constexpr int kUnsent = 4;

struct Ended {
    int offer = -1;
    int end = 0;
    uint8_t nrc = 0;
};

struct Replies {
    std::mutex mutex;
    std::vector<Bytes> got;
    uint32_t id;
    bool skip_errors;

    explicit Replies(uint32_t reply_id = 0x7E8u, bool skip = false)
        : id(reply_id), skip_errors(skip)
    {}

    static void on_frame(const ecuio_frame_t* f, void* user)
    {
        auto* self = static_cast<Replies*>(user);
        if (f->arbitration_id != self->id ||
            (self->skip_errors && (f->flags & ECUIO_FRAME_FLAG_ERROR) != 0)) {
            return;
        }
        const std::lock_guard<std::mutex> lock(self->mutex);
        self->got.emplace_back(f->data, f->data + f->data_length);
    }

    bool has(const Bytes& want)
    {
        const std::lock_guard<std::mutex> lock(mutex);
        for (const Bytes& b : got) {
            if (b == want) {
                return true;
            }
        }
        return false;
    }

    std::string text()
    {
        const std::lock_guard<std::mutex> lock(mutex);
        std::string out = "\n";
        char hex[8];
        for (const Bytes& b : got) {
            out += " ";
            for (const uint8_t byte : b) {
                snprintf(hex, sizeof hex, " %02X", byte);
                out += hex;
            }
            out += "\n";
        }
        return out;
    }
};

inline bool talk_result(ecuio_session_t* s, Ended* out)
{
    return ecuio_session_test_talk_result(s, &out->offer, &out->end,
                                          &out->nrc) == 1;
}

inline bool talk_start(ecuio_session_t* s, const Bytes& pdu, uint8_t echo,
                       int kind, uint32_t window_ms, Ended* out)
{
    *out = Ended{};
    return ecuio_session_test_talk(s, 0, pdu.data(),
                                   static_cast<uint32_t>(pdu.size()), echo,
                                   kind, window_ms) == ECUIO_OK;
}

template <typename Wait>
bool talk_and_wait(ecuio_session_t* s, const Bytes& pdu, uint8_t echo, int kind,
                   uint32_t window_ms, Ended* out, int budget_ms, Wait wait)
{
    if (!talk_start(s, pdu, echo, kind, window_ms, out)) {
        return false;
    }
    return wait([&] { return talk_result(s, out); }, budget_ms);
}

template <typename Wait>
int32_t error_state_after(ecuio_session_t* s, int32_t want, int budget_ms,
                          Wait wait)
{
    int32_t state = 0;
    uint32_t count = 0;
    wait(
        [&] {
            (void)ecuio_session_get_error_state(s, &state, &count);
            return state == want;
        },
        budget_ms);
    return state;
}
}

#endif
