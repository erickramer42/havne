#ifndef ECUIO_TESTS_DID_READ_SUPPORT_H
#define ECUIO_TESTS_DID_READ_SUPPORT_H

#include "ecuio/core.h"

#include <gtest/gtest.h>

#include <chrono>
#include <initializer_list>
#include <memory>
#include <string>
#include <thread>

namespace did_read_test {

inline std::unique_ptr<ecuio_did_answer_t>
read_dids(ecuio_session_t* s, std::initializer_list<uint16_t> dids,
          ecuio_status_t want = ECUIO_OK)
{
    ecuio_did_read_t r{};
    r.request[0] = 0x22;
    r.length = 1;
    for (const uint16_t d : dids) {
        r.request[r.length++] = static_cast<uint8_t>(d >> 8);
        r.request[r.length++] = static_cast<uint8_t>(d);
    }
    uint32_t id = 0;
    auto a = std::make_unique<ecuio_did_answer_t>();
    EXPECT_EQ(ecuio_session_read_dids(s, &r, &id), want)
        << ecuio_last_error_detail();
    if (want != ECUIO_OK) {
        return a;
    }
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(15);
    do {
        EXPECT_EQ(ecuio_session_get_did_answer(s, a.get()), ECUIO_OK);
        if (a->state != ECUIO_DID_READ_WAITING) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < end);
    EXPECT_EQ(a->read_id, id);
    return a;
}

inline std::string record_of(const ecuio_did_answer_t& a, uint32_t k)
{
    if (a.record_offset[k] == 0) {
        return "dropped";
    }
    return std::string(reinterpret_cast<const char*>(a.reply) +
                           a.record_offset[k],
                       a.record_length[k]);
}

inline void expect_three_dids_split(ecuio_session_t* s)
{
    const auto a = read_dids(s, {0xF189, 0x1234, 0xF18A});
    EXPECT_EQ(a->state, ECUIO_DID_READ_ANSWERED);
    EXPECT_EQ(a->flags, 0u);
    ASSERT_EQ(a->asked_count, 3u);
    EXPECT_EQ(record_of(*a, 0), "FAKE 1.0");
    EXPECT_EQ(record_of(*a, 1), "dropped") << "the module left it out";
    EXPECT_EQ(record_of(*a, 2), "FAKE SUPPLIER");
}

inline void expect_unknown_dids_refused(ecuio_session_t* s)
{
    const auto a = read_dids(s, {0x1234, 0x4321});
    EXPECT_EQ(a->state, ECUIO_DID_READ_REFUSED);
    EXPECT_EQ(a->nrc, 0x31u);
    ASSERT_EQ(a->reply_length, 3u);
    EXPECT_EQ(a->reply[0], 0x7F);
    EXPECT_EQ(a->record_offset[0], 0u);
}
}

#endif
