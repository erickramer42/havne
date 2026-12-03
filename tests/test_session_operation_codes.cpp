#include "plugin_kernel_support.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::Beside;
using session_operation::kCodesRead;

const Bytes kOwnClear = {0x14, 0xC1, 0x21, 0x87};
const Bytes kWhole = {0x14, 0xFF, 0xFF, 0xFF};

std::string heard_of(const Beside& m)
{
    std::string out;
    for (const Bytes& q : m.heard) {
        out += q == kCodesRead  ? 'R'
               : q == kOwnClear ? '1'
               : q == kWhole    ? 'C'
                                : '?';
    }
    return out;
}

TEST(SessionOperationTest, TheRunClearsTheCodesItCausedAndNamesTheRest)
{
    enum class kind { cleared, whole, left, silent, no_consent, own_silent };
    struct Row {
        kind k;
        const char* heard;
        uint32_t outcome, flags, checks;
        bool lost;
        const char* words;
    };
    const uint32_t caused = ECUIO_OPERATION_CHECK_CODES_CAUSED;
    const uint32_t left = caused | ECUIO_OPERATION_CHECK_CODES_LEFT;
    const Row rows[] = {
        {kind::cleared, "RR1R", ECUIO_OPERATION_CODE_CLEARED, 0, caused, false,
         "codes the run caused: 1 cleared"},
        {kind::whole, "RR1CR", ECUIO_OPERATION_CODE_CLEARED,
         ECUIO_OPERATION_CODE_MODULE_CLEARED, caused, false,
         "codes the run caused: 1 cleared"},
        {kind::left, "RR1R", ECUIO_OPERATION_CODE_LEFT, 0, left, true,
         "codes the run caused: left: 608 U0121-87"},
        {kind::silent, nullptr, ECUIO_OPERATION_CODE_SILENT_AFTER, 0,
         ECUIO_OPERATION_CHECK_CODES_UNREAD, true,
         "codes the run caused: not read after: 608"},
        {kind::no_consent, "RR", ECUIO_OPERATION_CODE_NO_CONSENT, 0, left, true,
         "codes the run caused: left with no consent to clear: 608 "
         "U0121-87"},
        {kind::own_silent, "R", ECUIO_OPERATION_CODE_SILENT_AFTER, 0,
         ECUIO_OPERATION_CHECK_CODES_UNREAD, true,
         "codes the run caused: not read after: 7E8"},
    };
    for (const Row& row : rows) {
        Bench b;
        b.restart_ms = row.k == kind::own_silent ? 40000 : 0;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        Beside& m = b.beside[0];
        m.sets_again = row.k == kind::left ? 9u : 0u;
        m.answer = [&b, &m, row](const Bytes& q, Answer* a) {
            const bool after = b.s->operation->closing_left_us != 0;
            if (row.k == kind::silent && after && q == kCodesRead) {
                return true;
            }
            if (row.k == kind::whole && q == kOwnClear) {
                a->frames = {Bytes{0x7F, 0x14, 0x31}};
                return true;
            }
            return false;
        };
        conversation_test::Made made =
            session_operation::kernel_made(session_operation::sim_kernel());
        made.ecus = R"([{"id": "pcm", "rx": "7E8"},)"
                    R"( {"id": "m0", "rx": "608", "tx": "600"}])";
        ASSERT_NO_FATAL_FAILURE(b.start(made));
        const ecuio_operation_request_t q = session_operation::request(
            ECUIO_OPERATION_MAY_UNLOCK |
            (row.k == kind::no_consent ? 0u : ECUIO_OPERATION_MAY_CLEAR));
        ASSERT_EQ(
            ecuio_session_operation_start(b.s, &q, b.folder.str().c_str()),
            ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        const int at = static_cast<int>(row.k);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << at << ": " << v.words;
        EXPECT_STREQ(v.words, row.words) << at;
        const std::string heard = heard_of(m);
        if (row.heard == nullptr) {
            EXPECT_GT(heard.size(), 2u) << "asked again to the ceiling";
            EXPECT_EQ(heard, std::string(heard.size(), 'R'));
        } else {
            EXPECT_EQ(heard, row.heard) << at;
        }
        EXPECT_EQ(m.lost, row.lost) << at;
        EXPECT_EQ(v.checks & (left | ECUIO_OPERATION_CHECK_CODES_UNREAD),
                  row.checks)
            << at;
        ASSERT_EQ(v.codes, 1u) << at;
        ecuio_operation_code_t c{};
        c.struct_size = sizeof c;
        ASSERT_EQ(ecuio_session_get_operation_code(b.s, 0, &c), ECUIO_OK);
        const bool silent = row.k == kind::silent || row.k == kind::own_silent;
        EXPECT_EQ(c.rx, row.k == kind::own_silent ? 0x7E8u : 0x608u) << at;
        EXPECT_EQ(c.dtc, silent ? 0u : 0xC12187u) << at;
        EXPECT_EQ(c.outcome, row.outcome) << at;
        EXPECT_EQ(c.flags, row.flags) << at;
        EXPECT_EQ(ecuio_session_get_operation_code(b.s, 1, &c),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << at;
    }
}

} // namespace
