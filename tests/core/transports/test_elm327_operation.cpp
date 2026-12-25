
#include <gtest/gtest.h>

#include "../../dump_file_support.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "../../fakes/fake_elm327.h"
#include "../operation/operation_plan_support.h"
#include "test_elm327_support.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace {
using session_operation::kLowAt;
using session_operation::kLowBytes;

class Elm327OperationTest : public ::testing::Test
{
protected:
    fake_elm327::installed fake_;
    conversation_session::DoorOpen door_;
    conversation_test::Plugin plugin_;
    char name_[64] = {};
    dump_file_test::Folder folder_;

    void SetUp() override
    {
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_strict() = true;
        fake_ecu::diagnostics().engine_off = true;
    }

    void TearDown() override
    {
        if (name_[0] != '\0') {
            EXPECT_EQ(ecuio_profile_unregister(name_), ECUIO_OK);
        }
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_strict() = false;
        fake_ecu::reset_diagnostics();
    }

    void open(const session_operation::PlanShape& plan,
              conversation_session::Session* s)
    {
        plugin_ = conversation_test::load_packed(
            session_operation::made(session_operation::GuestShape(), plan)
                .json());
        ASSERT_NE(plugin_, nullptr) << ecuio_last_error_detail();
        ASSERT_EQ(ecuio_plugin_register(plugin_.get(), 0, name_, sizeof name_),
                  ECUIO_OK);
        const std::string uri = std::string("elm327://") + kPort +
                                "?profile=" + name_ + "&identify=0&diagnose=0";
        ecuio_session_t* raw = nullptr;
        ASSERT_EQ(ecuio_session_create(uri.c_str(), &raw), ECUIO_OK)
            << ecuio_last_error_detail();
        s->reset(raw);
        ASSERT_EQ(ecuio_session_start(raw), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_NO_FATAL_FAILURE(session_operation::talking(raw));
    }

    ecuio_status_t begin(ecuio_session_t* s) { return begin(s, folder_); }

    static ecuio_status_t begin(ecuio_session_t* s,
                                const dump_file_test::Folder& f)
    {
        const ecuio_operation_request_t q =
            session_operation::request(ECUIO_OPERATION_MAY_UNLOCK);
        return ecuio_session_operation_start(s, &q, f.str().c_str());
    }

    std::vector<std::string> files() const
    {
        std::vector<std::string> names;
        std::error_code ec;
        for (const auto& e :
             dump_file_test::fs::directory_iterator(folder_.path, ec)) {
            names.push_back(e.path().filename().generic_u8string());
        }
        return names;
    }
};
} // namespace

TEST_F(Elm327OperationTest, APlanThatFitsAFrameIsCopiedWhole)
{
    const EnvSet frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const LogDir logs("elm327-operation");
    const std::vector<uint8_t> memory =
        session_operation::memory_of(fake_ecu::kVin, kLowAt, kLowBytes);
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
        ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = session_operation::ended(s.get());
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(v.bytes_done, kLowBytes);
        ASSERT_EQ(files(), std::vector<std::string>{v.name});
        EXPECT_EQ(session_operation::image_at(folder_.at(v.name)), memory);
        uint32_t fixed = 0;
        fake_elm327::with(
            [&](fake_elm327::adapter& a) { fixed = a.count("ATAT0"); });
        EXPECT_EQ(fixed, 1u) << "no adaptive wait shorter than a slow answer";
    }
    const std::string log = logs.only_log();
    EXPECT_NE(log.find("> 231301000080"), std::string::npos) << log;
    const std::string cut = "< (a memory read's line, cut: ";
    size_t cut_lines = 0;
    for (size_t at = log.find(cut); at != std::string::npos;
         at = log.find(cut, at + 1)) {
        const size_t from = at + cut.size();
        const size_t words = log.find_first_not_of("0123456789", from);
        EXPECT_GT(words, from) << "the line's length";
        EXPECT_EQ(log.compare(words, 12, " characters)"), 0)
            << log.substr(at, 80);
        ++cut_lines;
    }
    EXPECT_GT(cut_lines, 0u) << log;
    EXPECT_NE(log.find("< (a security access's line, cut: "),
              std::string::npos);
    EXPECT_NE(log.find("run envelope  7E8  battery "), std::string::npos)
        << log;
    std::string spaced;
    std::string bare;
    for (size_t i = 5; i < 12; ++i) {
        char b[4];
        std::snprintf(b, sizeof b, "%02X", memory[i]);
        spaced += std::string(i > 5 ? " " : "") + b;
        bare += b;
    }
    EXPECT_EQ(log.find(spaced), std::string::npos) << spaced;
    EXPECT_EQ(log.find(bare), std::string::npos) << bare;
}

TEST_F(Elm327OperationTest, NoRowIsAskedFromTheRunsStartOn)
{
    const EnvSet frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const LogDir logs("elm327-operation");
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
        ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(session_operation::ended(s.get()).end,
                  ECUIO_OPERATION_END_SAVED);
        uint32_t id = 0;
        ASSERT_EQ(ecuio_session_read_module_codes(s.get(), 0, 0, &id), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_module_codes_t r{};
        for (int i = 0; i < 400; ++i) {
            ASSERT_EQ(ecuio_session_get_module_codes(s.get(), 0, &r), ECUIO_OK);
            if ((r.flags & ECUIO_MODULE_CODES_COMPLETE) != 0 &&
                r.read_id >= id) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ASSERT_NE(r.flags & ECUIO_MODULE_CODES_COMPLETE, 0u);
    }
    const std::string log = logs.only_log();
    const size_t run = log.find("run envelope");
    ASSERT_NE(run, std::string::npos) << log;
    EXPECT_EQ(log.find("> 22F40D", run), std::string::npos) << log.substr(run);
}

TEST_F(Elm327OperationTest, APlanAskedInMoreThanAFrameIsRefusedAtTheStart)
{
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::PlanShape(), &s));
    EXPECT_EQ(begin(s.get()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "step \"low\" is asked in 8 bytes: it doesn't fit one "
                 "request on this adapter (7 bytes)");
    EXPECT_EQ(files(), std::vector<std::string>{});
    ecuio_operation_state_t v{};
    v.struct_size = sizeof v;
    ASSERT_EQ(ecuio_session_get_operation(s.get(), &v), ECUIO_OK);
    EXPECT_EQ(v.generation, 0u) << "no run began";
    s.reset();

    session_operation::PlanShape every = session_operation::one_frame_plan();
    every.extra = R"("closing": [{"request": "04", "functional": true}], )";
    ASSERT_NO_FATAL_FAILURE(open(every, &s));
    const ecuio_operation_request_t q = session_operation::request(
        ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR);
    EXPECT_EQ(ecuio_session_operation_start(s.get(), &q, folder_.str().c_str()),
              ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the plan ends by clearing every module's codes, a "
                 "functional request this ELM327 run doesn't send");
}

TEST_F(Elm327OperationTest,
       AFunctionalClearIsRefusedAtTheStartWhateverItsService)
{
    const char* const rows[] = {
        R"("closing": [{"request": "14 FF FF FF", "functional": true}], )",
        R"("closing": [{"request": "04", "functional": true},)"
        R"( {"request": "14 FF FF FF", "functional": true}], )",
        R"("closing": [{"request": "31 01 FF 02"},)"
        R"( {"request": "14 FF FF FF", "functional": true}], )"};
    for (const char* row : rows) {
        SCOPED_TRACE(row);
        conversation_session::Session s;
        session_operation::PlanShape plan = session_operation::one_frame_plan();
        plan.extra = row;
        ASSERT_NO_FATAL_FAILURE(open(plan, &s));
        const ecuio_operation_request_t q = session_operation::request(
            ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR);
        EXPECT_EQ(
            ecuio_session_operation_start(s.get(), &q, folder_.str().c_str()),
            ECUIO_ERR_NOT_IMPLEMENTED);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "the plan ends by clearing every module's codes, a "
                     "functional request this ELM327 run doesn't send");
        EXPECT_EQ(files(), std::vector<std::string>{});
    }
}

TEST_F(Elm327OperationTest, ARunsOwnClearAndTheClosingsSweepSendOneClear)
{
    const EnvSet frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const LogDir logs("elm327-operation");
    {
        conversation_session::Session s;
        session_operation::PlanShape plan = session_operation::one_frame_plan();
        plan.extra = R"("closing": [{"request": "14 FF FF FF"}], )";
        ASSERT_NO_FATAL_FAILURE(open(plan, &s));
        const ecuio_operation_request_t q = session_operation::request(
            ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR);
        ASSERT_EQ(
            ecuio_session_operation_start(s.get(), &q, folder_.str().c_str()),
            ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = session_operation::ended(s.get());
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    }
    const std::string log = logs.only_log();
    size_t clears = 0;
    for (size_t at = log.find("> 14FFFFFF"); at != std::string::npos;
         at = log.find("> 14FFFFFF", at + 1)) {
        ++clears;
    }
    EXPECT_EQ(clears, 1u) << log;
}

TEST_F(Elm327OperationTest, TheBatteryIsReadThroughTheRun)
{
    {
        fake_elm327::with([](fake_elm327::adapter& a) {
            a.k.vbatt_sag = "10.9V";
            a.k.vbatt_sag_at = a.battery_reads + 3;
        });
        session_operation::PlanShape two = session_operation::one_frame_plan();
        two.more_steps =
            R"(, {"step": "read", "name": "again", "session": )"
            R"("extended", "address": "00011000", "bytes": 256, )"
            R"("address_bytes": 3, "size_bytes": 1, "chunk": 128})";
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(open(two, &s));
        ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = session_operation::ended(s.get());
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_VOLTS_SAG, 0u);
        EXPECT_EQ(v.volts_min_mv, 10900u);
    }
    fake_elm327::with([](fake_elm327::adapter& a) {
        a.k.vbatt_sag = nullptr;
        a.k.vbatt = "?";
    });
    const dump_file_test::Folder again;
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get(), again), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU, 0u);
    EXPECT_GT(v.volts_mv, 0u);
}

TEST_F(Elm327OperationTest, AResetAnsweringTheBatteryReadGetsItsSetupAgain)
{
    fake_elm327::with([](fake_elm327::adapter& a) { a.k.reset_on = "STVR"; });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    fake_elm327::with([](fake_elm327::adapter& a) {
        EXPECT_EQ(a.k.reset_on, nullptr) << "the battery read was asked";
        EXPECT_GE(a.resets, 2u) << "the setup ran again after the reset";
    });
}

TEST_F(Elm327OperationTest, AReadSlowerThanTheSetupsWaitIsHeardThenFitted)
{
    fake_elm327::with([](fake_elm327::adapter& a) { a.k.read_delay_ms = 150; });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(session_operation::image_at(folder_.at(v.name)),
              session_operation::memory_of(fake_ecu::kVin, kLowAt, kLowBytes));
    fake_elm327::with([](fake_elm327::adapter& a) {
        ASSERT_GE(a.reads, 2u);
        EXPECT_EQ(a.read_st_ms[0], 0xFFu * 4u) << "the first read waits most";
        const uint32_t fit = a.read_st_ms[a.reads - 1];
        EXPECT_GE(fit, 225u) << "half again the 150 ms answer";
        EXPECT_LT(fit, 0xFFu * 4u) << "fitted to the answers";
    });
}

TEST_F(Elm327OperationTest, AReadAnsweredNoDataIsListenedForThenAskedAgain)
{
    fake_elm327::with([](fake_elm327::adapter& a) {
        a.k.read_no_data = 1;
        a.k.read_no_data_at = 2;
    });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    fake_elm327::with([](fake_elm327::adapter& a) {
        ASSERT_GE(a.reads, 4u);
        EXPECT_LT(a.read_st_ms[2], 0xFFu * 4u) << "fitted before the NO DATA";
        const int64_t unheard = a.read_us[2] + int64_t{a.read_st_ms[2]} * 1000;
        int64_t listen = 0;
        for (uint32_t i = 0; i < a.requests && i < a.kRecordDepth; ++i) {
            if (a.request_sid[i] == 0x3E && a.request_us[i] > unheard) {
                listen = a.request_us[i];
                break;
            }
        }
        ASSERT_NE(listen, 0) << "listened for after NO DATA";
        EXPECT_LT((listen - unheard) / 1000, 500) << "no idle after NO DATA";
        const int64_t again_ms = (a.read_us[3] - a.read_us[2]) / 1000;
        EXPECT_GE(again_ms, 2500) << "asked again once its wait ran out";
        EXPECT_LT(again_ms, 2900) << "the listening ends with the wait";
        EXPECT_EQ(a.read_st_ms[3], 0xFFu * 4u) << "asked again waiting most";
    });
}

TEST_F(Elm327OperationTest, OnlyAMemoryReadWaitsPastTheAdaptersHundredMs)
{
    fake_elm327::with([](fake_elm327::adapter& a) { a.k.read_delay_ms = 150; });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    fake_elm327::with([](fake_elm327::adapter& a) {
        uint32_t others = 0;
        for (uint32_t i = 0; i < a.requests && i < a.kRecordDepth; ++i) {
            if (a.request_sid[i] != 0x23) {
                ++others;
                EXPECT_EQ(a.request_st_ms[i], 0x19u * 4u)
                    << "request " << i << " (service " << std::hex
                    << int{a.request_sid[i]} << ")";
            }
        }
        EXPECT_GT(others, 3u) << "the run's steps were checked";
    });
}

TEST_F(Elm327OperationTest, ANewRunsFirstReadWaitsMostAgain)
{
    fake_elm327::with([](fake_elm327::adapter& a) { a.k.read_delay_ms = 150; });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(session_operation::ended(s.get()).end, ECUIO_OPERATION_END_SAVED);
    uint32_t first_of_second = 0;
    fake_elm327::with([&](fake_elm327::adapter& a) {
        first_of_second = a.reads;
        ASSERT_LT(first_of_second, a.kReadDepth);
        EXPECT_LT(a.read_st_ms[first_of_second - 1], 0xFFu * 4u)
            << "the first run fitted its waits";
    });
    const dump_file_test::Folder again;
    ASSERT_EQ(begin(s.get(), again), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(session_operation::ended(s.get()).end, ECUIO_OPERATION_END_SAVED);
    fake_elm327::with([&](fake_elm327::adapter& a) {
        ASSERT_GT(a.reads, first_of_second);
        ASSERT_LT(first_of_second, a.kReadDepth);
        EXPECT_EQ(a.read_st_ms[first_of_second], 0xFFu * 4u)
            << "nothing carried over from the run before";
    });
}

namespace {
// trap: relaxed alone, so nothing orders the arm against the answer's read
void answer_heard(const ecuio_frame_t* f, void* user_data)
{
    auto* step = static_cast<std::atomic<uint32_t>*>(user_data);
    uint32_t armed = 1;
    if (f->data_length > 0 && f->data[0] == 0x7E) {
        step->compare_exchange_strong(armed, 2, std::memory_order_relaxed);
    }
}

void arm_with_an_answer(void* user)
{
    auto* step = static_cast<std::atomic<uint32_t>*>(user);
    step->store(1, std::memory_order_relaxed);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(4);
    uint32_t armed = 1;
    while (step->load(std::memory_order_relaxed) == 1) {
        if (std::chrono::steady_clock::now() >= deadline) {
            step->compare_exchange_strong(armed, 3, std::memory_order_relaxed);
        }
        std::this_thread::yield();
    }
}
}

TEST_F(Elm327OperationTest, AnAnswerTakenWhileARunIsArmingReadsNothingOfIt)
{
    std::atomic<uint32_t> step{0};
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(ecuio_register_frame_callback(s.get(), answer_heard, &step),
              ECUIO_OK);
    ecuio_test_operation_before_arm(arm_with_an_answer, &step);
    const ecuio_status_t st = begin(s.get());
    ecuio_test_operation_before_arm(nullptr, nullptr);
    ASSERT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(step.load(), 2u) << "no tester present answer within 4 s of "
                                  "arming (one is due each 2 s)";
    EXPECT_EQ(session_operation::ended(s.get()).end, ECUIO_OPERATION_END_SAVED);
}

TEST_F(Elm327OperationTest, AModulePastTheLongestWaitIsHeardWithoutAskingAgain)
{
    fake_elm327::with([](fake_elm327::adapter& a) {
        a.k.read_delay_ms = 1100;
        a.k.read_answers_past_st = true;
        a.k.late_waits_for_window = true;
        a.k.read_slow_reads = 3;
    });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(session_operation::image_at(folder_.at(v.name)),
              session_operation::memory_of(fake_ecu::kVin, kLowAt, kLowBytes));
    fake_elm327::with([](fake_elm327::adapter& a) {
        EXPECT_EQ(a.lates_heard, 3u) << "each slow answer heard late";
        EXPECT_EQ(a.reads, kLowBytes / 0x80) << "no block asked again";
    });
}

TEST_F(Elm327OperationTest, AnAnswerCutAtAListensPromptIsNeverJoinedToLaterFrames)
{
    fake_elm327::with([](fake_elm327::adapter& a) {
        a.k.read_delay_ms = 1100;
        a.k.read_answers_past_st = true;
        a.k.late_waits_for_window = true;
        a.k.read_slow_reads = 1;
        a.k.late_cut_lines = 2;
    });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(session_operation::image_at(folder_.at(v.name)),
              session_operation::memory_of(fake_ecu::kVin, kLowAt, kLowBytes));
    fake_elm327::with([](fake_elm327::adapter& a) {
        EXPECT_EQ(a.k.late_cut_lines, 0u) << "the late answer was cut";
        EXPECT_GT(a.reads, kLowBytes / 0x80)
            << "the cut block was joined, not asked again";
    });
}

TEST_F(Elm327OperationTest, ALateAnswerToAnEarlierReadIsNeverKeptAsTheNext)
{
    fake_elm327::with([](fake_elm327::adapter& a) {
        a.k.read_delay_ms = 3000;
        a.k.read_answers_past_st = true;
        a.k.late_waits_for_window = true;
    });
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(session_operation::one_frame_plan(), &s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_BAD_REPLY) << v.words;
    const std::string words = v.words;
    const std::string tail = " of \"low\", read twice after a request asked "
                             "again, did not match: nothing was kept";
    EXPECT_EQ(words.rfind("the block at offset ", 0), 0u) << words;
    EXPECT_EQ(words.find("offset 0 "), std::string::npos)
        << "the first block's own answer is kept: " << words;
    ASSERT_GE(words.size(), tail.size()) << words;
    EXPECT_EQ(words.substr(words.size() - tail.size()), tail) << words;
    EXPECT_TRUE(files().empty()) << "no copy kept from a shifted reply";
    fake_elm327::with([](fake_elm327::adapter& a) {
        EXPECT_GE(a.lates_heard, 3u)
            << "the first read's answer, then the one asked again in a "
               "later read's wait, then that read's own";
        a.clear();
        EXPECT_EQ(a.lates_heard, 0u) << "the next case counts from none";
    });
}
