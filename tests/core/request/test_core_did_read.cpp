#include "../core_test_support.h"

#include "../../../core/src/did_split.h"
#include "ecuio/core.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <thread>

using namespace core_test;

namespace {

ecuio_did_read_t dids_read(std::initializer_list<uint16_t> dids,
                           uint8_t service = 0x22)
{
    ecuio_did_read_t r{};
    r.request[0] = service;
    r.length = 1;
    for (const uint16_t d : dids) {
        r.request[r.length++] = static_cast<uint8_t>(d >> 8);
        r.request[r.length++] = static_cast<uint8_t>(d);
    }
    return r;
}

struct Started {
    ecuio_session_t* s = nullptr;
    Started()
    {
        EXPECT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
        EXPECT_EQ(ecuio_session_start(s), ECUIO_OK);
    }
    ~Started() { ecuio_session_destroy(s); }
};

ecuio_did_answer_t answer_to(ecuio_session_t* s,
                             std::initializer_list<uint16_t> dids)
{
    const ecuio_did_read_t r = dids_read(dids);
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_read_dids(s, &r, &id), ECUIO_OK)
        << ecuio_last_error_detail();
    auto a = std::make_unique<ecuio_did_answer_t>();
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do {
        EXPECT_EQ(ecuio_session_get_did_answer(s, a.get()), ECUIO_OK);
        if (a->state != ECUIO_DID_READ_WAITING) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < end);
    EXPECT_EQ(a->read_id, id);
    return *a;
}

std::string record_of(const ecuio_did_answer_t& a, uint32_t k)
{
    if (a.record_offset[k] == 0) {
        return "dropped";
    }
    return std::string(reinterpret_cast<const char*>(a.reply) +
                           a.record_offset[k],
                       a.record_length[k]);
}

}

TEST(DidReadTest, RefusesAnythingButOneReadOfOneToSixDids)
{
    const ecuio_did_read_t ok = dids_read({0xF186});
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_read_dids(nullptr, &ok, &id),
              ECUIO_ERR_NULL_ARGUMENT);
    Started m;
    EXPECT_EQ(ecuio_session_read_dids(m.s, nullptr, &id),
              ECUIO_ERR_NULL_ARGUMENT);
    const ecuio_did_read_t write = dids_read({0xF186}, 0x2E);
    EXPECT_EQ(ecuio_session_read_dids(m.s, &write, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("0x2E is refused"),
              std::string::npos);
    for (const ecuio_did_read_t& r :
         {dids_read({}), dids_read({1, 2, 3, 4, 5, 6, 7})}) {
        EXPECT_EQ(ecuio_session_read_dids(m.s, &r, &id),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail()).find("1 to 6 DIDs"),
                  std::string::npos);
    }
    ecuio_did_read_t odd = ok;
    odd.length = 4;
    EXPECT_EQ(ecuio_session_read_dids(m.s, &odd, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_did_read_t flagged = ok;
    flagged.flags = 1;
    EXPECT_EQ(ecuio_session_read_dids(m.s, &flagged, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_info_t info;
    ASSERT_EQ(ecuio_session_get_info(m.s, &info), ECUIO_OK);
    ecuio_did_read_t past = ok;
    past.channel = info.module_count;
    EXPECT_EQ(ecuio_session_read_dids(m.s, &past, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    auto a = std::make_unique<ecuio_did_answer_t>();
    ASSERT_EQ(ecuio_session_get_did_answer(m.s, a.get()), ECUIO_OK);
    EXPECT_EQ(a->state, ECUIO_DID_READ_NONE) << "nothing refused was asked";
    ecuio_session_close(m.s);
    EXPECT_EQ(ecuio_session_read_dids(m.s, &ok, &id), ECUIO_ERR_SESSION_CLOSED);

    TempRecording rec(paced_rows(3));
    const std::string replay = rec.uri("?profile=obd2");
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create(replay.c_str(), &s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_read_dids(s, &ok, &id), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("sends no requests"),
              std::string::npos);
    ecuio_session_destroy(s);
}

TEST(DidReadTest, TheMockEchoesInRequestOrderAndDropsWhatItLacks)
{
    Started m;
    const ecuio_did_answer_t a = answer_to(m.s, {0xF195, 0xF186});
    EXPECT_EQ(a.state, ECUIO_DID_READ_ANSWERED);
    EXPECT_EQ(a.flags, 0u);
    ASSERT_EQ(a.asked_count, 2u);
    EXPECT_EQ(record_of(a, 0), "M1.0");
    EXPECT_EQ(record_of(a, 1), "\x01");
    EXPECT_EQ(a.reply_length, 10u);

    const ecuio_did_answer_t b = answer_to(m.s, {0x1234, 0xF186, 0xF18A});
    EXPECT_EQ(b.state, ECUIO_DID_READ_ANSWERED);
    EXPECT_EQ(b.flags, 0u);
    EXPECT_EQ(record_of(b, 0), "dropped") << "the first DID left out";
    EXPECT_EQ(record_of(b, 1), "\x01");
    EXPECT_EQ(record_of(b, 2), "HV");
}

TEST(DidReadTest, AHeldModuleIsRefusedAndLeavesTheSlotFree)
{
    Started m;
    m.s->part_written.fetch_or(1u);
    const ecuio_did_read_t held = dids_read({0xF186});
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_read_dids(m.s, &held, &id), ECUIO_ERR_IN_USE);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("part-written"),
              std::string::npos);
    auto a = std::make_unique<ecuio_did_answer_t>();
    ASSERT_EQ(ecuio_session_get_did_answer(m.s, a.get()), ECUIO_OK);
    EXPECT_EQ(a->state, ECUIO_DID_READ_NONE) << "the slot was never taken";
    m.s->part_written.fetch_and(~1u);
    EXPECT_EQ(answer_to(m.s, {0xF186}).state, ECUIO_DID_READ_ANSWERED)
        << "the next read is served";
}

TEST(DidReadTest, TheMocksRefusalsComeWithTheirCode)
{
    Started m;
    struct Case {
        std::initializer_list<uint16_t> dids;
        uint32_t nrc;
    };
    for (const Case& c : {Case{{0xF186, 0x0123}, 0x33},
                          Case{{0x0456, 0xF186}, 0x22}, Case{{0x1234}, 0x31}}) {
        const ecuio_did_answer_t a = answer_to(m.s, c.dids);
        EXPECT_EQ(a.state, ECUIO_DID_READ_REFUSED);
        EXPECT_EQ(a.nrc, c.nrc);
        ASSERT_EQ(a.reply_length, 3u);
        EXPECT_EQ(a.reply[0], 0x7F);
        EXPECT_EQ(a.record_offset[0], 0u);
    }
}

namespace {

ecuio_did_answer_t split_of(std::initializer_list<uint16_t> asked,
                            std::initializer_list<uint8_t> reply)
{
    auto a = std::make_unique<ecuio_did_answer_t>();
    for (const uint16_t d : asked) {
        a->asked[a->asked_count++] = d;
    }
    for (const uint8_t b : reply) {
        a->reply[a->reply_length++] = b;
    }
    auto t = std::make_unique<ecuio_did::table>();
    ecuio_did::split(a.get(), *t);
    return *a;
}

}

TEST(DidSplitTest, TheFirstDroppedAndARepeatedDidSplitOneWay)
{
    const ecuio_did_answer_t first =
        split_of({0xF1A0, 0xF186, 0xF195},
                 {0x62, 0xF1, 0x86, 0x01, 0xF1, 0x95, 0x4D, 0x31});
    EXPECT_EQ(first.flags, 0u);
    EXPECT_EQ(first.record_offset[0], 0u);
    EXPECT_EQ(record_of(first, 1), "\x01");
    EXPECT_EQ(record_of(first, 2), "M1");

    const ecuio_did_answer_t twice =
        split_of({0xF186, 0xF186}, {0x62, 0xF1, 0x86, 0x01, 0xF1, 0x86, 0x01});
    EXPECT_EQ(twice.flags, 0u) << "a repeat is kept both times or neither";
    EXPECT_EQ(twice.record_offset[0], 3u);
    EXPECT_EQ(twice.record_offset[1], 6u);
}

TEST(DidSplitTest, ATieIsAmbiguousAndNoSplitIsUnmatched)
{
    const ecuio_did_answer_t tie =
        split_of({0xF186, 0xF186},
                 {0x62, 0xF1, 0x86, 0x01, 0xF1, 0x86, 0x01, 0xF1, 0x86, 0x02});
    EXPECT_EQ(tie.flags, ECUIO_DID_ANSWER_AMBIGUOUS);
    EXPECT_NE(tie.record_offset[0], 0u);
    EXPECT_NE(tie.record_offset[1], 0u);

    const ecuio_did_answer_t stray =
        split_of({0xF186}, {0x62, 0xF1, 0x95, 0x01});
    EXPECT_EQ(stray.flags, ECUIO_DID_ANSWER_UNMATCHED);
    EXPECT_EQ(stray.record_offset[0], 0u);
    const ecuio_did_answer_t bare = split_of({0xF186}, {0x62, 0xF1, 0x86});
    EXPECT_EQ(bare.flags, ECUIO_DID_ANSWER_UNMATCHED) << "a record is a byte";
}

TEST(DidReadTest, AProbeTakesTheSlotAsOneTesterPresentAndSplitsNothing)
{
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_probe_module(nullptr, 0, &id),
              ECUIO_ERR_NULL_ARGUMENT);
    Started m;
    EXPECT_EQ(ecuio_session_probe_module(m.s, 99, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    ASSERT_EQ(ecuio_session_probe_module(m.s, 0, &id), ECUIO_OK)
        << ecuio_last_error_detail();
    auto a = std::make_unique<ecuio_did_answer_t>();
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do {
        ASSERT_EQ(ecuio_session_get_did_answer(m.s, a.get()), ECUIO_OK);
        if (a->state != ECUIO_DID_READ_WAITING) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < end);
    EXPECT_EQ(a->read_id, id);
    EXPECT_EQ(a->state, ECUIO_DID_READ_UNANSWERED)
        << "the mock's engine knows no 3E; the sim's answers it "
           "(CliTriageTest)";
    EXPECT_EQ(a->asked_count, 0u);
    EXPECT_EQ(answer_to(m.s, {0xF186}).state, ECUIO_DID_READ_ANSWERED)
        << "the slot serves the next read";
}
