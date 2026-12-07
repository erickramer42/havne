#include "case_rows.h"
#include "plugin_kernel_support.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace {
using namespace session_operation;
using kernel_test::Kernel;

ecuio_status_t start_kernel(Bench& b,
                            uint32_t flags = ECUIO_OPERATION_MAY_UNLOCK)
{
    const ecuio_operation_request_t q = request(flags);
    return ecuio_session_operation_start(b.s, &q, b.folder.str().c_str());
}

CASE_ROWS(kernel_read, Bench);

CASE_ROW(kernel_read, a_kernel_read_needs_j2534_or_vcan, elm)
{
    elm.uri = "elm327://bench";
    ASSERT_NO_FATAL_FAILURE(elm.start(kernel_made()));
    EXPECT_EQ(start_kernel(elm), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan writes to the module, which needs a J2534 "
                 "adapter: an ELM327 sends no request longer than a frame");

    Bench car;
    car.uri = "socketcan://can0";
    ASSERT_NO_FATAL_FAILURE(car.start(kernel_made()));
    EXPECT_EQ(start_kernel(car), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan writes to the module, which Havne does over "
                 "J2534 only: SocketCAN runs it on vcan alone");

    Bench vcan;
    vcan.uri = "socketcan://vcan0";
    vcan.write_max = 0;
    ASSERT_NO_FATAL_FAILURE(vcan.start(kernel_made()));
    vcan.s->no_car_bus = true;
    EXPECT_EQ(start_kernel(vcan), ECUIO_ERR_INVALID_ARGUMENT)
        << "past the link, to the adapter's bound";
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the helper's download is asked in 11 bytes: this adapter "
                 "carries no write that long");

    Bench dump;
    dump.uri = "elm327://bench";
    ASSERT_NO_FATAL_FAILURE(dump.start());
    ASSERT_EQ(dump.begin(), ECUIO_OK) << "a dump's link is any";
    EXPECT_EQ(dump.until_ended().end, ECUIO_OPERATION_END_SAVED);
}

CASE_ROW(kernel_read, a_helpers_dfi_is_a_claim_and_its_starts_status_is_shown,
         fixture)
{
    Kernel k = sim_kernel();
    ecuio_sim_kernel_scramble(k.blob.data(), 2000);
    k.download_extra = R"(, "dfi": "01")";
    k.routine_extra = R"(, "option": "A55A0FF0")";
    Bench b;
    b.node.s.kernel.on = true;
    ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(k)));
    ASSERT_EQ(start_kernel(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_DFI_CLAIMED, 0u);
    EXPECT_EQ(v.routine_status_given, 1);
    EXPECT_EQ(v.routine_status, ECUIO_SIM_KERNEL_STATUS);
    const ecuio_run_lines& l = b.s->run_lines;
    std::vector<std::string> lines(l.text, l.text + l.count);
    EXPECT_NE(std::find(lines.begin(), lines.end(),
                        "run helper  dfi 01: the plugin's claim, unchecked"),
              lines.end());
    EXPECT_NE(
        std::find(lines.begin(), lines.end(), "run helper  started, status 10"),
        lines.end());

    Bench plain;
    plain.node.s.kernel.on = true;
    const Kernel bare = sim_kernel();
    ASSERT_NO_FATAL_FAILURE(plain.start(kernel_made(bare)));
    ASSERT_EQ(start_kernel(plain), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t w = plain.until_ended();
    ASSERT_EQ(w.end, ECUIO_OPERATION_END_SAVED) << w.words;
    EXPECT_EQ(w.checks & ECUIO_OPERATION_CHECK_DFI_CLAIMED, 0u);
    EXPECT_EQ(w.routine_status_given, 0);
    EXPECT_EQ(w.routine_status, 0);
    for (uint32_t i = 0; i < plain.s->run_lines.count; ++i) {
        EXPECT_EQ(
            std::string(plain.s->run_lines.text[i]).rfind("run helper", 0),
            std::string::npos)
            << plain.s->run_lines.text[i];
    }
}

TEST(SessionOperationTest, AKernelReadKeepsToItsLinkItsQuietAndItsStarts)
{
    CASE_ROWS_RUN(kernel_read);
}
} // namespace
