#ifndef ECUIO_TESTS_RAW_REQUEST_SUPPORT_H
#define ECUIO_TESTS_RAW_REQUEST_SUPPORT_H

#include "ecuio/core.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

namespace raw_request_test {

using Bytes = std::vector<uint8_t>;

inline std::unique_ptr<ecuio_raw_request_t>
request_of(uint32_t tx, uint32_t rx, const Bytes& payload)
{
    auto q = std::make_unique<ecuio_raw_request_t>();
    *q = ecuio_raw_request_t{};
    q->tx_id = tx;
    q->rx_id = rx;
    q->length = static_cast<uint32_t>(payload.size());
    std::memcpy(q->payload, payload.data(), payload.size());
    return q;
}

inline std::unique_ptr<ecuio_raw_answer_t>
send_and_wait(ecuio_session_t* s, uint32_t tx, uint32_t rx,
              const Bytes& payload, uint32_t timeout_ms = 0)
{
    auto q = request_of(tx, rx, payload);
    q->timeout_ms = timeout_ms;
    uint32_t id = 0;
    auto a = std::make_unique<ecuio_raw_answer_t>();
    EXPECT_EQ(ecuio_session_request(s, q.get(), &id), ECUIO_OK)
        << ecuio_last_error_detail();
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    do {
        EXPECT_EQ(ecuio_session_get_raw_answer(s, id, a.get()), ECUIO_OK)
            << ecuio_last_error_detail();
        if (a->state != ECUIO_RAW_WAITING) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < end);
    EXPECT_EQ(a->id, id);
    return a;
}

}

#endif
