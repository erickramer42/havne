// File/layer: tests/test_j2534_operation.cpp | GTest, HARNESS tier,
//             Windows only (cross-arch too)
// Testing: HARNESS: J2534OperationTest (test_j2534_health)
//
// A plugin's dump run in a J2534 session behind the test door (ADR-0066
// section 4), end to end through the public calls and the surrogate
// against the fake DLL's engine ECU, whose memory is the simulated ECU's:
// the copy saved is the memory's bytes and none of them is in the
// surrogate's session log, a read that differs between the two passes
// keeps nothing, a cancel leaves the folder empty, and a module a flash
// left part-written gets no 10 01 at the close.

#include <gtest/gtest.h>

#include "dump_file_support.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "fake_ecu.h"
#include "j2534_backend_fixture.h"
#include "operation_plan_support.h"
#include "plugin_kernel_support.h"
#include "session_flash_support.h"
#include "session_log_dir.h"
#include "sim_kernel.h" /* core/src */
#include "sha256.h" /* core/src */

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace {

using session_operation::kHighAt;
using session_operation::kHighBytes;
using session_operation::kLowAt;
using session_operation::kLowBytes;

class J2534OperationTest : public j2534_backends::BackendTest
{
protected:
    conversation_session::DoorOpen door_;
    conversation_test::Plugin plugin_;
    char name_[64] = {};
    dump_file_test::Folder folder_;

    void SetUp() override
    {
        j2534_backends::BackendTest::SetUp();
        if (IsSkipped() || HasFatalFailure()) {
            return;
        }
        knob("ECUIO_FAKE_ENGINE_OFF", "1");
        plugin_ =
            conversation_test::load_packed(session_operation::made().json());
        ASSERT_NE(plugin_, nullptr) << ecuio_last_error_detail();
        ASSERT_EQ(ecuio_plugin_register(plugin_.get(), 0, name_, sizeof name_),
                  ECUIO_OK);
    }

    void TearDown() override
    {
        if (name_[0] != '\0') {
            EXPECT_EQ(ecuio_profile_unregister(name_), ECUIO_OK);
        }
        j2534_backends::BackendTest::TearDown();
    }

    /* A started session over the plugin (profile, else this one's), its
     * module talking; identified, its car's identification in, as a
     * flash needs */
    void open(conversation_session::Session* s, const char* profile = nullptr,
              bool identified = false)
    {
        const std::string u = uri(
            (std::string("?profile=") + (profile != nullptr ? profile : name_) +
             (identified ? "" : "&identify=0") + "&diagnose=0")
                .c_str());
        ecuio_session_t* raw = nullptr;
        ASSERT_EQ(ecuio_session_create(u.c_str(), &raw), ECUIO_OK)
            << ecuio_last_error_detail();
        s->reset(raw);
        ASSERT_EQ(ecuio_session_start(raw), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_NO_FATAL_FAILURE(session_operation::talking(raw));
        if (!identified) {
            return;
        }
        ecuio_channel_identity_t id{};
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (ecuio_session_get_channel_identity(raw, 0, &id) != ECUIO_OK ||
               (id.flags & ECUIO_IDENTITY_COMPLETE) == 0) {
            ASSERT_LT(std::chrono::steady_clock::now(), deadline)
                << "the identification never completed";
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    ecuio_status_t begin(ecuio_session_t* s)
    {
        const ecuio_operation_request_t q =
            session_operation::request(ECUIO_OPERATION_MAY_UNLOCK);
        return ecuio_session_operation_start(s, &q, folder_.str().c_str());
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

TEST_F(J2534OperationTest, ARunCopiesTheModulesMemoryThroughTheSurrogate)
{
    const j2534_backends::EnvSwap frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const SessionLogDir logs;
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(&s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(begin(s.get()), ECUIO_ERR_IN_USE);
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(v.bytes_done, kLowBytes + kHighBytes);
    ASSERT_EQ(files(), std::vector<std::string>{v.name});
    std::vector<uint8_t> want =
        session_operation::memory_of(fake_ecu::kVin, kLowAt, kLowBytes);
    const std::vector<uint8_t> high =
        session_operation::memory_of(fake_ecu::kVin, kHighAt, kHighBytes);
    want.insert(want.end(), high.begin(), high.end());
    EXPECT_EQ(session_operation::image_at(folder_.at(v.name)), want);
    EXPECT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
    EXPECT_EQ(files(), std::vector<std::string>{v.name})
        << "the close keeps a sealed copy";
    s.reset();
    /* The session log holds neither the memory's bytes nor their SHA-256 */
    const std::string cut_read = "07 E8 63 00 00 00 00";
    const std::string first_chunk = "(256 bytes cut)";
    const std::string first_sum = ecuio_sha256::hex_of(want.data(), 256);
    std::string eight;
    for (size_t i = 0; i < 8; ++i) {
        char b[4];
        std::snprintf(b, sizeof b, i > 0 ? " %02X" : "%02X", want[i]);
        eight += b;
    }
    const std::string log = logs.text();
    EXPECT_EQ(log.find(eight), std::string::npos) << eight;
    EXPECT_EQ(log.find(first_sum), std::string::npos) << first_sum;
    for (const std::string& line :
         {cut_read, first_chunk, std::string("07 E8 76 01 00 00 00"),
          std::string("run envelope  7E8  battery 13800 mV  rpm 0  km/h 0  "
                      "checks ")}) {
        EXPECT_NE(log.find(line), std::string::npos)
            << "no session log holds " << line;
    }
}

/* The fake's memory gives its second block the wrong counter: the block
 * check ends the run, and nothing is kept */
TEST_F(J2534OperationTest, ABlockWithTheWrongCounterKeepsNothing)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_MEM", "seq:2"));
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(&s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_BAD_REPLY) << v.words;
    EXPECT_STREQ(v.words, "the block at offset 1024 of \"high\" came back "
                          "with counter 3, not 2: nothing was kept");
    EXPECT_STREQ(v.name, "");
    EXPECT_EQ(files(), std::vector<std::string>{});
}

TEST_F(J2534OperationTest, ACancelMidRunLeavesTheFolderEmpty)
{
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(&s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_session_operation_cancel(s.get()), ECUIO_OK);
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    EXPECT_EQ(files(), std::vector<std::string>{});
    /* and the session takes the next run */
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t again = session_operation::ended(s.get());
    EXPECT_EQ(again.end, ECUIO_OPERATION_END_SAVED) << again.words;
    EXPECT_EQ(again.generation, v.generation + 1);
    EXPECT_EQ(files(), std::vector<std::string>{again.name});
}

/* READ_VBATT between the run's requests: the start's warns */
TEST_F(J2534OperationTest, ALowBatteryAtTheStartWarns)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VBATT", "11700"));
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(&s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(v.volts_mv, 11700u);
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_VOLTS_LOW, 0u);
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU, 0u);
}

/* A reading under the floor through the run ends it with nothing kept:
 * the connect's reading is the first, the run's start the second */
TEST_F(J2534OperationTest, ASagThroughTheRunWarns)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VBATT_SAG", "10900:3"));
    conversation_session::Session s;
    ASSERT_NO_FATAL_FAILURE(open(&s));
    ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = session_operation::ended(s.get());
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_VOLTS_SAG, 0u);
    EXPECT_EQ(v.volts_min_mv, 10900u);
    EXPECT_EQ(files().size(), 1u);
}

TEST_F(J2534OperationTest, AKernelReadCopiesTheCodeThroughItsHelper)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_KERNEL", "1"));
    kernel_test::Kernel k;
    k.functional = "";
    k.blob.resize(2000);
    ASSERT_EQ(ecuio_sim_kernel_image(k.blob.data(), 2000), 2000u);
    conversation_test::Made m = session_operation::made();
    m.operations = k.json();
    m.files_extra = R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(k.blob) + "\"}";
    const conversation_test::Plugin helper =
        conversation_test::load_packed(m.json());
    ASSERT_NE(helper, nullptr) << ecuio_last_error_detail();
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(helper.get(), 0, name, sizeof name),
              ECUIO_OK);
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(open(&s, name));
        ASSERT_EQ(begin(s.get()), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = session_operation::ended(s.get());
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(v.bytes_done, 4096u);
        ASSERT_EQ(files(), std::vector<std::string>{v.name});
        EXPECT_EQ(
            session_operation::image_at(folder_.at(v.name)),
            session_operation::memory_of(fake_ecu::kVin, 0x00080000, 4096));
    }
    EXPECT_EQ(ecuio_profile_unregister(name), ECUIO_OK);
}

TEST_F(J2534OperationTest, AModuleLeftPartWrittenGetsNo1001AtTheClose)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_FLASH", "silent"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VIN", "ZZZFAKE11M0000001"));
    const j2534_backends::EnvSwap frame_logging("ECUIO_SUR_LOG_FRAMES", "1");
    const SessionLogDir logs;
    const conversation_test::Plugin flash =
        conversation_test::load_packed(session_flash::flash_made().json());
    ASSERT_NE(flash, nullptr) << ecuio_last_error_detail();
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(flash.get(), 0, name, sizeof name),
              ECUIO_OK);
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(open(&s, name, true));
        const ecuio_operation_request_t q = session_operation::request(
            session_flash::kFlags | ECUIO_OPERATION_OWN_RESTORE);
        ASSERT_EQ(ecuio_session_operation_start_from(
                      s.get(), &q, folder_.str().c_str(), nullptr),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = session_operation::ended(s.get());
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
        EXPECT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
    }
    EXPECT_EQ(ecuio_profile_unregister(name), ECUIO_OK);
    const std::string log = logs.text();
    EXPECT_NE(log.find("07 E0 10 02"), std::string::npos) << "frames logged";
    EXPECT_EQ(log.find("07 E0 10 01"), std::string::npos);
}
