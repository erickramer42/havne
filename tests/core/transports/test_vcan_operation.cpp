
#include "../case_rows.h"
#include "../../dump_file_support.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/sim.h"
#include "../operation/operation_plan_support.h"
#include "../plugin/plugin_kernel_support.h"
#include "../sim/sim_kernel_image.h"
#include "test_vcan_fixture_support.h"
#include "vcan_sim.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <vector>

namespace {
using session_operation::kHighAt;
using session_operation::kHighBytes;
using session_operation::kLowAt;
using session_operation::kLowBytes;

constexpr char kSimVin[] = "ZZZFAKE11M0000001";

class SocketCanOperationTest : public vcan_bus::RequireBus
{};

void saved_run(const std::string& package, uint32_t flags,
               ecuio_operation_state_t* out, std::vector<uint8_t>* image)
{
    conversation_test::Plugin plugin = conversation_test::load_packed(package);
    ASSERT_NE(plugin, nullptr) << ecuio_last_error_detail();
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(plugin.get(), 0, name, sizeof name),
              ECUIO_OK);
    const dump_file_test::Folder folder;
    {
        conversation_session::Session s;
        ASSERT_NO_FATAL_FAILURE(conversation_session::create_session(
            &s, std::string("socketcan://") + vcan_bus::interface_name() +
                    "?profile=" + name + "&identify=0&diagnose=0"));
        ASSERT_EQ(ecuio_session_start(s.get()), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_NO_FATAL_FAILURE(session_operation::talking(s.get()));
        const ecuio_operation_request_t q = session_operation::request(flags);
        ASSERT_EQ(
            ecuio_session_operation_start(s.get(), &q, folder.str().c_str()),
            ECUIO_OK)
            << ecuio_last_error_detail();
        *out = session_operation::ended(s.get());
        ASSERT_EQ(out->end, ECUIO_OPERATION_END_SAVED) << out->words;
        *image = session_operation::image_at(folder.at(out->name));
        EXPECT_EQ(ecuio_session_close(s.get()), ECUIO_OK);
    }
    EXPECT_EQ(ecuio_profile_unregister(name), ECUIO_OK);
}

void kernel_read(const kernel_test::Kernel& k, ecuio_operation_state_t* out)
{
    const vcan_bus::Sim sim("mock://sim?values=parked&kernel=1");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    conversation_test::Made m = session_operation::made();
    m.operations = k.json();
    m.memory = k.map.json();
    m.files_extra = R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(k.blob) + "\"}";
    std::vector<uint8_t> image;
    ASSERT_NO_FATAL_FAILURE(saved_run(
        m.json(), ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR, out,
        &image));
    EXPECT_EQ(image, session_operation::memory_of(kSimVin, 0x00080000, 4096));
}

kernel_test::Kernel sim_helper()
{
    kernel_test::Kernel k;
    k.functional = "";
    k.blob.resize(2000);
    EXPECT_EQ(ecuio_sim_kernel_image(k.blob.data(), 2000), 2000u);
    return k;
}

CASE_ROWS(run_copies, case_rows::None);

CASE_ROW(run_copies, a_run_copies_the_simulated_ecus_memory, no_fixture)
{
    const vcan_bus::Sim sim("mock://sim?values=parked");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    ecuio_sim_test_set_strict(sim.get(), 1);
    conversation_session::DoorOpen open;
    ecuio_operation_state_t v{};
    std::vector<uint8_t> image;
    ASSERT_NO_FATAL_FAILURE(saved_run(session_operation::made().json(),
                                      ECUIO_OPERATION_MAY_UNLOCK, &v, &image));
    EXPECT_EQ(v.bytes_done, kLowBytes + kHighBytes);
    std::vector<uint8_t> want =
        session_operation::memory_of(kSimVin, kLowAt, kLowBytes);
    const std::vector<uint8_t> high =
        session_operation::memory_of(kSimVin, kHighAt, kHighBytes);
    want.insert(want.end(), high.begin(), high.end());
    EXPECT_EQ(image, want);
}

CASE_ROW(run_copies, a_helpers_dfi_and_start_option_go_over_iso_tp, no_fixture)
{
    ecuio_operation_state_t plain{};
    ASSERT_NO_FATAL_FAILURE(kernel_read(sim_helper(), &plain));
    EXPECT_EQ(plain.routine_status_given, 0);

    kernel_test::Kernel k = sim_helper();
    ecuio_sim_kernel_scramble(k.blob.data(), 2000);
    k.download_extra = R"(, "dfi": "01")";
    k.routine_extra = R"(, "option": "A55A0FF0")";
    k.functional = R"([{"request": "3E 80", "every_ms": 2000}])";
    k.plan_extra = R"(, "closing": [{"request": "14 FF FF FF"}])";
    ecuio_operation_state_t v{};
    testing::internal::CaptureStderr();
    ASSERT_NO_FATAL_FAILURE(kernel_read(k, &v));
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_NE(err.find("socketcan: run closing  7E8  14 FF FF FF  "),
              std::string::npos)
        << err;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_DFI_CLAIMED, 0u);
    EXPECT_EQ(v.routine_status_given, 1);
    EXPECT_EQ(v.routine_status, ECUIO_SIM_KERNEL_STATUS);
}

TEST_F(SocketCanOperationTest, ARunCopiesTheSimulatedEcusMemory)
{
    CASE_ROWS_RUN(run_copies);
}
} // namespace
