#include "../case_rows.h"
#include "../plugin/plugin_kernel_support.h"
#include "../sim/sim_kernel_image.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace {
using namespace session_operation;
using kernel_test::Kernel;
constexpr int64_t kMs = engine_talk_test::kMs;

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

    Bench dvi;
    dvi.uri = "dvi://bench";
    ASSERT_EQ(dvi.write_max, ECUIO_ENGINE_WRITE_MAX);
    ASSERT_NO_FATAL_FAILURE(dvi.start(kernel_made()));
    EXPECT_EQ(start_kernel(dvi), ECUIO_ERR_NOT_IMPLEMENTED)
        << "refused by its link, not its write bound";
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan writes to the module, which Havne does over "
                 "J2534 only: dvi:// is proven against a simulated adapter "
                 "only");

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

CASE_ROW(kernel_read, a_started_kernel_is_read_with_no_tester_present, fixture)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.script = [&b](const Bytes& q, size_t, Answer* a) {
        if (q[0] != 0x35) {
            return false;
        }
        a->frames = {b.node.ask(q)};
        a->first_us = 2200 * kMs;
        return true;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(sim_kernel())));
    ASSERT_EQ(start_kernel(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const auto started =
        std::find_if(b.sent.begin(), b.sent.end(), [](const Bytes& q) {
            return q.size() >= 2 && q[0] == 0x31 && q[1] == 0x01;
        });
    ASSERT_LT(started + 1, b.sent.end());
    EXPECT_EQ((*(started + 1))[0], 0x35) << "the read follows the start";
    EXPECT_EQ(b.count(0x3E), 0u)
        << "the run's functional 3E 80 alone keeps its session";
}

CASE_ROW(kernel_read, a_block_out_wakes_the_worker_a_quarter_period_late,
         fixture)
{
    Bench b;
    b.node.s.kernel.on = true;
    size_t checked = 0;
    b.while_out = [&checked](Bench& x) {
        const ecuio_operation::session_run* o = x.s->operation.get();
        if (o == nullptr) {
            return;
        }
        const int64_t want = o->keep_at_us + 2000 * kMs / 4 - x.now;
        if (!o->out || o->keep_at_us == 0 || want <= 0 ||
            o->pause_until_us != 0 || o->quiet_next_us != 0 ||
            x.e->chans[o->talk_at].talk.result.end !=
                ecuio_talk_end::none) {
            return;
        }
        ++checked;
        EXPECT_EQ(ecuio_operation::wait_us(x.s, x.e.get(), x.now), want);
    };
    ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(sim_kernel())));
    ASSERT_EQ(start_kernel(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    EXPECT_GT(checked, 0u);
}

TEST(SessionOperationTest, AKernelReadKeepsToItsLinkItsQuietAndItsStarts)
{
    CASE_ROWS_RUN(kernel_read);
}
} // namespace

CASE_ROW(kernel_read, a_module_its_map_doesnt_list_gets_no_helper, b)
{
    Kernel k = sim_kernel();
    k.map.values = R"(["4841564E4553494D2D53572D30303032"])";
    b.node.s.kernel.on = true;
    ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(k)));
    ASSERT_EQ(start_kernel(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED) << v.words;
    EXPECT_STREQ(v.words, "the module's software id D221 is none the plan "
                          "lists: its memory map is for other software: "
                          "nothing was written");
    EXPECT_EQ(b.count(0x34), 0u) << "no download";
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), Bytes{0x22, 0xD2, 0x21}),
              1)
        << "its identifier read before the burst";
}

CASE_ROW(kernel_read, a_second_kernel_read_judges_its_module_again, b)
{
    b.node.s.kernel.on = true;
    ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(sim_kernel())));
    ASSERT_EQ(start_kernel(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    const Bytes ask = {0x22, 0xD2, 0x21};
    const auto first = std::find(b.sent.begin(), b.sent.end(), ask);
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), ask), 1)
        << "read once, never again after the last byte";
    const auto download =
        std::find_if(b.sent.begin(), b.sent.end(),
                     [](const Bytes& q) { return !q.empty() && q[0] == 0x34; });
    ASSERT_NE(download, b.sent.end()) << "no download was sent";
    EXPECT_LT(first, download) << "read before the download";
    const size_t before = b.sent.size();
    b.script = [&](const Bytes& q, size_t, Answer* a) {
        if (q != Bytes{0x22, 0xD2, 0x21}) {
            return false;
        }
        Bytes other = {0x62, 0xD2, 0x21};
        for (const char c : std::string("HAVNESIM-SW-0002")) {
            other.push_back(static_cast<uint8_t>(c));
        }
        a->frames = {other};
        return true;
    };
    ASSERT_EQ(start_kernel(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED) << v.words;
    EXPECT_EQ(b.count(0x34, before), 0u) << "no second download";
}

CASE_ROW(kernel_read, a_helper_download_cut_short_is_closed_by_its_37, fixture)
{
    const struct {
        const char* what;
        bool cancel;
        uint32_t end;
    } rows[] = {
        {"a bad block answer", false, ECUIO_OPERATION_END_BAD_REPLY},
        {"a cancel", true, ECUIO_OPERATION_END_CANCELED},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.what);
        Bench b;
        b.node.s.kernel.on = true;
        b.script = [&](const Bytes& q, size_t, Answer* a) {
            if (row.cancel || q.empty() || q[0] != 0x36) {
                return false;
            }
            a->frames = {Bytes{0x76, 0x09}};
            return true;
        };
        b.while_out = [&row](Bench& at) {
            if (row.cancel && at.count(0x36) == 1 && at.sent.back()[0] == 0x36) {
                EXPECT_EQ(ecuio_session_operation_cancel(at.s), ECUIO_OK);
            }
        };
        ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(sim_kernel())));
        ASSERT_EQ(start_kernel(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(b.count(0x36), 1u) << "cut after its first block";
        EXPECT_EQ(v.end, row.end) << v.words;
        EXPECT_EQ(b.count(0x37), 1u) << "the open download closed";
    }
}
