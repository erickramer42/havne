
#include "case_rows.h"
#include "session_operation_support.h"

#include <ecuio/dump.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
using engine_talk_test::Bytes;
using engine_talk_test::kKeep;
using engine_talk_test::kRow;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::kHighAt;
using session_operation::kHighBytes;
using session_operation::kLowAt;
using session_operation::kLowBytes;
using session_operation::made;
using session_operation::PlanShape;
using session_operation::request;
using sim_memory_test::nrc;

const std::vector<std::string> kNoFiles;

CASE_ROWS(run_keeps, Bench);

CASE_ROW(run_keeps, the_start_refuses_in_words, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ecuio_session_t* s = b.s;
    const std::string folder = b.folder.str();
    const size_t sent = b.sent.size();
    ecuio_operation_request_t q = request(ECUIO_OPERATION_MAY_UNLOCK);
    EXPECT_EQ(ecuio_session_operation_start(nullptr, &q, folder.c_str()),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_operation_start(s, nullptr, folder.c_str()),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_operation_start(s, &q, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    const auto refused = [&](ecuio_status_t status, const char* words) {
        EXPECT_EQ(ecuio_session_operation_start(s, &q, folder.c_str()), status)
            << words;
        EXPECT_STREQ(ecuio_last_error_detail(), words);
        EXPECT_EQ(b.files(), kNoFiles) << words;
        EXPECT_EQ(b.state().generation, 0u) << words;
    };
    q.struct_size = sizeof q - 1;
    refused(ECUIO_ERR_INVALID_ARGUMENT,
            "the request's struct_size is smaller than the struct");
    q = request(0x80000000u);
    refused(ECUIO_ERR_INVALID_ARGUMENT,
            "the request sets a flag this Havne doesn't know");
    q = request();
    q.reserved[4] = 1;
    refused(ECUIO_ERR_INVALID_ARGUMENT,
            "the request's reserved words are zero");
    q = request(ECUIO_OPERATION_MAY_UNLOCK);
    s->started = false;
    refused(ECUIO_ERR_INVALID_ARGUMENT, "a run starts on a started session");
    s->started = true;
    q.operation = 1;
    refused(ECUIO_ERR_INVALID_ARGUMENT, "the session's plugin declares 1 "
                                        "operations: there is no operation 1");
    q.operation = 0;
    s->info.flags &= ~ECUIO_SESSION_INFO_REQUESTS;
    refused(ECUIO_ERR_INVALID_ARGUMENT, "this session asks nothing: a run "
                                        "needs a transport that sends "
                                        "requests");
    s->info.flags |= ECUIO_SESSION_INFO_REQUESTS;
    s->module_tx[0] = 0x7E1;
    refused(ECUIO_ERR_INVALID_ARGUMENT,
            "the operation's module isn't one this session talks to");
    s->module_tx[0] = 0x7E0;
    ecuio_test_conversation_binding(0);
    refused(ECUIO_ERR_CONSENT_REQUIRED,
            "no consent was given to the plugin whose plan this is");
    s->consent_applied = true;
    q = request(ECUIO_OPERATION_MAY_UNLOCK, false);
    refused(ECUIO_ERR_INVALID_ARGUMENT,
            "confirm the vehicle is parked first: ignition on, not Ready; "
            "engine off by the key, not by start-stop; in P or neutral with "
            "the parking brake on");
    q = request(0);
    refused(ECUIO_ERR_INVALID_ARGUMENT, "unlock level 01 first, or start the "
                                        "run with the unlock allowed");
    q = request(ECUIO_OPERATION_MAY_UNLOCK);
    s->consent_applied = false;
    ecuio_test_conversation_binding(1);
    q.flags = ECUIO_OPERATION_PARKED;
    refused(ECUIO_ERR_INVALID_ARGUMENT, "unlock level 01 first, or start the "
                                        "run with the unlock allowed");
    q.flags = ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_PARKED;
    EXPECT_EQ(ecuio_session_operation_start(s, &q, b.folder.at("none").c_str()),
              ECUIO_ERR_LOAD_FAILED);
    const std::string words = ecuio_last_error_detail();
    EXPECT_EQ(words.rfind("the copy can't be started: ", 0), 0u) << words;
    EXPECT_EQ(words.find(folder), std::string::npos) << "no path";
    EXPECT_EQ(b.state().generation, 0u);
    b.passes(4);
    EXPECT_EQ(b.count(0x27), 0u) << "no refusal asked a seed";
    EXPECT_GE(b.sent.size(), sent);
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.begin(), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a run is under way in this session");
    b.passes(3);
    EXPECT_EQ(b.begin(), ECUIO_ERR_IN_USE);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(ecuio_session_close(s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_operation_start(s, &q, folder.c_str()),
              ECUIO_ERR_SESSION_CLOSED);
    EXPECT_EQ(b.state().end, ECUIO_OPERATION_END_SAVED)
        << "the last run's end stays readable";

    Bench early;
    ASSERT_NO_FATAL_FAILURE(
        early.start(made(), ECUIO_ENGINE_PDU_MAX, nullptr, false));
    EXPECT_EQ(early.begin(), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the module's code isn't talking on this channel");
    EXPECT_EQ(early.files(), kNoFiles);
    EXPECT_EQ(early.state().generation, 0u);
}

TEST(SessionOperationTest, TheRunKeepsItsCopyAndTheWireToItsPlan)
{
    CASE_ROWS_RUN(run_keeps);
}
} // namespace
