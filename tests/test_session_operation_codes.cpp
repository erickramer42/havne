#include "case_rows.h"
#include "session_modules_support.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>

namespace {

using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::Beside;

using namespace session_modules;

CASE_ROWS(caused_codes, Bench);

CASE_ROW(caused_codes, the_run_clears_the_codes_it_caused_and_names_the_rest,
         fixture)
{
    enum class kind {
        cleared,
        refused,
        left,
        silent,
        no_consent,
        own_silent,
        many,
        busy,
        stored,
        torn,
        gone,
        faint,
        late,
        refused_moved,
        withdrawn
    };
    struct Row {
        kind k;
        const char* heard;
        uint32_t outcome, flags, checks;
        bool lost;
        const char* words;
        uint32_t n = 1;
    };
    const uint32_t whole = ECUIO_OPERATION_CODE_MODULE_CLEARED;
    Bytes old = {0x59, 0x02, 0xFF};
    for (uint8_t i = 0; i < 15; ++i) {
        old.insert(old.end(), {0xC1, static_cast<uint8_t>(0x22 + i), 0x87, 9});
    }
    Bytes many = {0x59, 0x02, 0xFF, 0xC1, 0x21, 0x87, 9};
    many.insert(many.end(), old.begin() + 3, old.end());
    const Bytes sixteen = many;
    many.insert(many.end(), {0xC1, 0x31, 0x87, 9});
    const uint32_t caused = ECUIO_OPERATION_CHECK_CODES_CAUSED;
    const uint32_t left = caused | ECUIO_OPERATION_CHECK_CODES_LEFT;
    const uint32_t unread = ECUIO_OPERATION_CHECK_CODES_UNREAD;
    const uint32_t silent_after = ECUIO_OPERATION_CODE_SILENT_AFTER;
    const uint32_t cleared = ECUIO_OPERATION_CODE_CLEARED;
    const char* const one = "codes the run caused: 1 cleared";
    const char* const kept = "codes the run caused: left: 608 U0121-87";
    const char* const unsure = "codes the run caused: cleared or not, the "
                               "clear unanswered: 608 U0121-87";
    const uint32_t unknown = ECUIO_OPERATION_CODE_CLEAR_UNKNOWN;
    const Bytes faint = {0x59, 2,    0xFF, 0xC1, 0x21, 0x87,
                         9,    0xC1, 0x22, 0x87, 0x10};
    const Row rows[] = {
        {kind::cleared, "RRCR", cleared, whole, caused, false, one},
        {kind::refused, "RRCR", ECUIO_OPERATION_CODE_LEFT, 0, left, true,
         "codes the run caused: left: 608 U0121-87"},
        {kind::left, "RRCR", ECUIO_OPERATION_CODE_LEFT, 0, left, true,
         "codes the run caused: left: 608 U0121-87"},
        {kind::silent, nullptr, silent_after, 0, unread, true,
         "codes the run caused: not read after: 608"},
        {kind::no_consent, "RR", ECUIO_OPERATION_CODE_NO_CONSENT, 0, left, true,
         "codes the run caused: left with no consent to clear: 608 "
         "U0121-87"},
        {kind::own_silent, "R", silent_after, 0, unread, true,
         "codes the run caused: not read after: 7E8"},
        {kind::many, "RR", ECUIO_OPERATION_CODE_LEFT, 0, left | unread, true,
         "codes the run caused: left: 608 U0121-87; not judged, so not "
         "cleared: 608",
         2},
        {kind::busy, "RRCRCR", cleared, whole, caused, false, one},
        {kind::stored, "RRCR", cleared, whole, caused, false,
         "codes the run caused: 1 cleared; 15 earlier codes cleared with them",
         16},
        {kind::torn, nullptr, silent_after, 0, unread, true,
         "codes the run caused: not read after: 608"},
        {kind::gone, "RRCR", ECUIO_OPERATION_CODE_LEFT,
         ECUIO_OPERATION_CODE_CLEAR_UNKNOWN, left | unread, false,
         "codes the run caused: cleared or not, the clear unanswered: 608 "
         "U0121-87"},
        {kind::faint, "RRCR", cleared, whole, caused, false,
         "codes the run caused: 1 cleared; 1 earlier codes cleared with them",
         2},
        {kind::late, "RRCRCRCR", ECUIO_OPERATION_CODE_LEFT, unknown,
         left | unread, false, unsure, 2},
        {kind::refused_moved, "RRCR", ECUIO_OPERATION_CODE_LEFT, 0, left, true,
         kept},
        {kind::withdrawn, "RR", ECUIO_OPERATION_CODE_LEFT, 0, left, true, kept},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(static_cast<int>(row.k));
        Bench b;
        b.restart_ms = row.k == kind::own_silent ? 40000 : 0;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        Beside& m = b.beside[0];
        m.sets_again = row.k == kind::left ? 9u : 0u;
        bool offered = false;
        m.idle = [&] {
            const bool clear =
                row.k == kind::withdrawn && b.s->operation &&
                b.s->operation->ask == ecuio_operation::closing_ask::caused;
            offered = offered || clear;
            b.now += clear ? 200 * kMs : 0;
            return clear;
        };
        m.answer = [&](const Bytes& q, Answer* a) {
            const bool after = b.s->operation->closing_left_us != 0;
            if (row.k == kind::withdrawn && offered && q == kRead) {
                return true;
            }
            if (row.k == kind::late &&
                (q == kClear || (m.lost && q == kRead))) {
                m.lost = m.lost && count_of(m, kClear) < 3;
                a->frames.assign(q == kRead, faint);
                return true;
            }
            if (row.k == kind::refused_moved && q == kRead &&
                count_of(m, kClear) > 0) {
                a->frames = {Bytes{0x59, 2, 0xFF, 0xC1, 0x21, 0x87, 9, 0xC1,
                                   0x23, 0x87, 9}};
                return true;
            }
            if ((row.k == kind::silent || row.k == kind::torn) && after &&
                q == kRead) {
                a->frames.assign(row.k == kind::torn, Bytes{0x59, 2, 0xFF, 1});
                return true;
            }
            if (row.k == kind::gone && q == kClear) {
                m.lost = false;
                return true;
            }
            if (q == kClear &&
                (row.k == kind::refused || row.k == kind::refused_moved ||
                 (row.k == kind::busy && count_of(m, q) == 1))) {
                a->frames = {
                    Bytes{0x7F, 0x14,
                          row.k == kind::busy ? uint8_t{0x21} : uint8_t{0x31}}};
                return true;
            }
            if ((row.k == kind::many || row.k == kind::stored ||
                 (row.k == kind::faint && m.lost)) &&
                q == kRead && count_of(m, kClear) == 0) {
                a->frames = {row.k == kind::faint  ? faint
                             : !m.lost             ? old
                             : row.k == kind::many ? many
                                                   : sixteen};
                return true;
            }
            return false;
        };
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, false, "", 0)));
        ASSERT_EQ(b.begin(row.k == kind::no_consent
                              ? kMayClear & ~ECUIO_OPERATION_MAY_CLEAR_CAUSED
                              : kMayClear),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_STREQ(v.words, row.words);
        const std::string heard = heard_of(m);
        EXPECT_EQ(heard,
                  row.heard != nullptr
                      ? std::string(row.heard)
                      : std::string((std::max)(heard.size(), size_t{3}), 'R'))
            << "a silent module is asked again to the ceiling";
        EXPECT_EQ(m.lost, row.lost);
        EXPECT_EQ(v.checks & (left | unread), row.checks);
        ASSERT_EQ(v.codes, row.n);
        ecuio_operation_code_t c{};
        c.struct_size = sizeof c;
        ASSERT_EQ(ecuio_session_get_operation_code(b.s, 0, &c), ECUIO_OK);
        const bool silent = row.outcome == silent_after;
        EXPECT_EQ(c.rx, row.k == kind::own_silent ? 0x7E8u : 0x608u);
        EXPECT_EQ(c.dtc, silent ? 0u : 0xC12187u);
        EXPECT_EQ(c.outcome, row.outcome);
        EXPECT_EQ(c.flags, row.flags);
        EXPECT_EQ(c.status, silent ? 0u : 9u);
        for (uint32_t i = 1; row.k != kind::many && i < row.n; ++i) {
            ASSERT_EQ(ecuio_session_get_operation_code(b.s, i, &c), ECUIO_OK);
            EXPECT_EQ(c.dtc, 0xC12187u + (i << 8)) << i;
            EXPECT_EQ(c.outcome, ECUIO_OPERATION_CODE_STORED) << i;
            EXPECT_EQ(c.flags, row.flags) << i;
            EXPECT_EQ(c.status,
                      row.k == kind::faint || row.k == kind::late ? 0x10u : 9u)
                << i;
        }
        EXPECT_EQ(ecuio_session_get_operation_code(b.s, row.n, &c),
                  ECUIO_ERR_INVALID_ARGUMENT);
    }
}

TEST(SessionOperationTest, TheRunClearsTheCodesItCausedAndNamesTheRest)
{
    CASE_ROWS_RUN(caused_codes);
}

} // namespace
