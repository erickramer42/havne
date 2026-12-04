#include "case_rows.h"
#include "session_modules_support.h"
#include "session_operation_support.h"

#include "../core/src/request_operation_codes.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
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
        refused,
        silent,
        no_consent,
        own_silent,
        many,
        busy,
        stored,
        stayed,
        torn,
        gone,
        faint,
        late,
        withdrawn,
        unsent,
        over,
        unread_back,
        untaken,
        reordered,
        not_a_list
    };
    struct Row {
        kind k;
        const char* heard;
        uint32_t outcome, flags, checks;
        bool lost;
        const char* words;
        uint32_t n = 1;
        uint32_t earlier = 0;
        const char* line = nullptr;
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
    const char* const unsure = "codes the run caused: cleared or not: 608 "
                               "U0121-87";
    const uint32_t unknown = ECUIO_OPERATION_CODE_CLEAR_UNKNOWN;
    const uint32_t held = ECUIO_OPERATION_CODE_LEFT;
    const Bytes faint = {0x59, 2,    0xFF, 0xC1, 0x21, 0x87,
                         9,    0xC1, 0x22, 0x87, 0x10};
    const Bytes moved = {0x59, 2,    0xFF, 0xC1, 0x21, 0x87,
                         9,    0xC1, 0x23, 0x87, 9};
    const Bytes swapped = {0x59, 2,    0xFF, 0xC1, 0x22, 0x87,
                           0x10, 0xC1, 0x21, 0x87, 9};
    Bytes over = {0x59, 2, 0xFF, 0xC1, 0x22, 0x87, 0x10};
    for (uint8_t i = 0; i < 16; ++i) {
        over.insert(over.end(),
                    {0xC1, static_cast<uint8_t>(0x40 + i), 0x87, 9});
    }
    const Row rows[] = {
        {kind::refused, "RRCR", held, 0, left, true, kept},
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
         16, whole},
        {kind::stayed, "RRCR", held, 0, left, false,
         "codes the run caused: left: 608 U0121-87; 15 earlier codes cleared "
         "without them",
         16, whole},
        {kind::torn, nullptr, silent_after, 0, unread, true,
         "codes the run caused: not read after: 608"},
        {kind::gone, "RRCR", held, unknown, left | unread, false, unsure},
        {kind::faint, "RRCR", cleared, whole, caused, false,
         "codes the run caused: 1 cleared; 1 earlier codes cleared with them",
         2, whole},
        {kind::late, "RRCRCRCR", held, unknown, left | unread, false, unsure, 2,
         unknown},
        {kind::withdrawn, "RR", held, 0, left, true, kept},
        {kind::unsent, "RRCR", held, unknown, left | unread, true, unsure},
        {kind::over, "RRCR", held, unknown, left | unread, false, unsure, 2},
        {kind::unread_back, "RRCRRR", held, unknown, left | unread, false,
         unsure},
        {kind::untaken, "RRR", held, 0, left, true, kept},
        {kind::reordered, "RRCRCR", cleared, whole, caused, false,
         "codes the run caused: 1 cleared; 1 earlier codes cleared with them",
         2, whole},
        {kind::not_a_list, "RRCRR", held, unknown, left | unread, true, unsure,
         1, 0, "again: not a code list"},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(static_cast<int>(row.k));
        Bench b;
        b.restart_ms = row.k == kind::own_silent ? 40000 : 0;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        Beside& m = b.beside[0];
        bool offered = false;
        m.idle = [&] {
            const bool clear =
                row.k == kind::withdrawn && b.s->operation &&
                b.s->operation->ask == ecuio_operation::closing_ask::caused;
            offered = offered || clear;
            b.now += clear ? 1000 * kMs : 0;
            return clear;
        };
        m.unsent = [&](const Bytes& q) {
            return row.k == kind::unsent && q == kClear;
        };
        m.answer = [&](const Bytes& q, Answer* a) {
            const bool after = b.s->operation->closing_left_us != 0;
            const size_t clears = count_of(m, kClear);
            if (row.k == kind::reordered && q == kRead && m.lost) {
                a->frames = {clears == 0 ? faint : swapped};
                return true;
            }
            if (row.k == kind::not_a_list && q == kRead && clears > 0) {
                a->frames = {Bytes{0x59, 2, 0xFF, 1}};
                return true;
            }
            if (row.k == kind::untaken && q == kRead) {
                const size_t reads = count_of(m, kRead);
                b.e->pdu_max = reads == 2 ? 3 : b.e->pdu_max;
                a->frames.assign(reads > 2, moved);
                return reads > 2;
            }
            if (q == kRead && clears > 0 &&
                ((row.k == kind::withdrawn && offered) ||
                 row.k == kind::unread_back)) {
                return true;
            }
            if (row.k == kind::late && q == kClear) {
                m.lost = m.lost && clears < 3;
                a->frames.assign(clears == 3, Bytes{0x7F, 0x14, 0x31});
                return true;
            }
            if (row.k == kind::stayed && q == kRead) {
                a->frames = {clears > 0
                                 ? Bytes(sixteen.begin(), sixteen.begin() + 7)
                             : m.lost ? sixteen
                                      : old};
                return true;
            }
            if (q == kRead && clears > 0 &&
                (row.k == kind::refused || row.k == kind::unsent ||
                 row.k == kind::over)) {
                a->frames = {row.k == kind::over ? over : moved};
                return true;
            }
            if (row.k == kind::late && q == kRead && m.lost) {
                a->frames = {faint};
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
            const bool busy = row.k == kind::busy || row.k == kind::reordered ||
                              row.k == kind::not_a_list;
            if (q == kClear &&
                (row.k == kind::refused || (busy && clears == 1))) {
                a->frames = {Bytes{0x7F, 0x14,
                                   row.k == kind::refused ? uint8_t{0x31}
                                                          : uint8_t{0x21}}};
                return true;
            }
            if ((row.k == kind::many || row.k == kind::stored ||
                 ((row.k == kind::faint || row.k == kind::over) && m.lost)) &&
                q == kRead && clears == 0) {
                a->frames = {row.k == kind::faint || row.k == kind::over ? faint
                             : !m.lost                                   ? old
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
        bool told = row.line == nullptr;
        std::string lines;
        for (uint32_t i = 0; i < b.s->run_lines.count; ++i) {
            lines += std::string(b.s->run_lines.text[i]) + "\n";
            told = told || lines.find(row.line) != std::string::npos;
        }
        EXPECT_TRUE(told) << row.line << " among\n" << lines;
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
            EXPECT_EQ(c.flags, row.earlier) << i;
            EXPECT_EQ(c.status, row.k == kind::stored || row.k == kind::stayed
                                    ? 9u
                                    : 0x10u)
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

TEST(SessionOperationTest, AClearThatNeverWentByItsLastTryIsSettledInALine)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, false, "", 0)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).codes, 1u);
    ecuio_operation::session_run& o = *b.s->operation;
    ecuio_operation::module_codes& d = o.cmods[1];
    o.codes_list[0].outcome = ECUIO_OPERATION_CODE_LEFT;
    o.codes_list[0].flags = 0;
    o.codes = ecuio_operation::codes_stage::after;
    d.at = ecuio_operation::codes_next::clear;
    d.clear = ecuio_operation::codes_clear::busy;
    d.clears = 2;
    d.read_us = b.now - 1;
    const uint32_t lines = b.s->run_lines.count;
    EXPECT_FALSE(ecuio_operation::codes_after(b.s, o, b.e.get(), b.now));
    ASSERT_EQ(b.s->run_lines.count, lines + 2);
    EXPECT_STREQ(b.s->run_lines.text[lines],
                 "run codes  608  14 FF FF FF  not sent");
    EXPECT_STREQ(b.s->run_lines.text[lines + 1],
                 "run codes  608  19 02 AF  caused: U0121-87 cleared or not");
    EXPECT_EQ(o.codes_list[0].flags, ECUIO_OPERATION_CODE_CLEAR_UNKNOWN);
    EXPECT_EQ(o.codes_checks & ECUIO_OPERATION_CHECK_CODES_UNREAD,
              ECUIO_OPERATION_CHECK_CODES_UNREAD);
}

TEST(SessionOperationTest, OneTableSettlesEachCodeByItsClearAndReadBack)
{
    using ecuio_operation::codes_clear;
    using ecuio_operation::codes_read;
    struct Cell {
        codes_clear clear;
        codes_read read;
        uint32_t caused, caused_flags, gone_flags, kept_flags;
    };
    const uint32_t l = ECUIO_OPERATION_CODE_LEFT;
    const uint32_t mc = ECUIO_OPERATION_CODE_MODULE_CLEARED;
    const uint32_t uk = ECUIO_OPERATION_CODE_CLEAR_UNKNOWN;
    const codes_read same = codes_read::unchanged;
    const codes_read changed = codes_read::changed;
    const codes_read over = codes_read::over;
    const codes_read unread = codes_read::unread;
    const Cell cells[] = {
        {codes_clear::none, same, l, 0, 0, 0},
        {codes_clear::none, changed, l, 0, 0, 0},
        {codes_clear::none, over, l, 0, 0, 0},
        {codes_clear::none, unread, l, 0, 0, 0},
        {codes_clear::whole, same, l, 0, 0, 0},
        {codes_clear::whole, changed, ECUIO_OPERATION_CODE_CLEARED, mc, mc, 0},
        {codes_clear::whole, over, l, uk, uk, 0},
        {codes_clear::whole, unread, l, uk, uk, uk},
        {codes_clear::busy, same, l, 0, 0, 0},
        {codes_clear::busy, changed, l, uk, uk, uk},
        {codes_clear::busy, over, l, uk, uk, uk},
        {codes_clear::busy, unread, l, uk, uk, uk},
        {codes_clear::unanswered, same, l, 0, 0, 0},
        {codes_clear::unanswered, changed, l, uk, uk, uk},
        {codes_clear::unanswered, over, l, uk, uk, uk},
        {codes_clear::unanswered, unread, l, uk, uk, uk},
        {codes_clear::unsent, same, l, 0, 0, 0},
        {codes_clear::unsent, changed, l, uk, uk, uk},
        {codes_clear::unsent, over, l, uk, uk, uk},
        {codes_clear::unsent, unread, l, uk, uk, uk},
        {codes_clear::refused, same, l, 0, 0, 0},
        {codes_clear::refused, changed, l, 0, 0, 0},
        {codes_clear::refused, over, l, 0, 0, 0},
        {codes_clear::refused, unread, l, 0, 0, 0},
        {codes_clear::withdrawn, same, l, 0, 0, 0},
        {codes_clear::withdrawn, changed, l, 0, 0, 0},
        {codes_clear::withdrawn, over, l, 0, 0, 0},
        {codes_clear::withdrawn, unread, l, 0, 0, 0},
    };
    for (const Cell& cell : cells) {
        SCOPED_TRACE(std::to_string(static_cast<int>(cell.clear)) + " " +
                     std::to_string(static_cast<int>(cell.read)));
        const auto verdict =
            ecuio_operation::codes_verdict_of(cell.clear, cell.read);
        ecuio_operation_code_t c[3] = {};
        c[0].outcome = l;
        c[1].outcome = c[2].outcome = ECUIO_OPERATION_CODE_STORED;
        for (uint32_t i = 0; i < 3; ++i) {
            const bool present =
                cell.read == same || (cell.read != unread && i == 2);
            ecuio_operation::codes_settle(c[i], verdict, present);
        }
        EXPECT_EQ(c[0].outcome, cell.caused);
        EXPECT_EQ(c[0].flags, cell.caused_flags);
        EXPECT_EQ(c[1].outcome, ECUIO_OPERATION_CODE_STORED);
        EXPECT_EQ(c[1].flags, cell.gone_flags);
        EXPECT_EQ(c[2].flags, cell.kept_flags);
    }
}

TEST(SessionOperationTest, EarlierCodesGoWithTheirOwnModulesClear)
{
    using namespace ecuio_operation;
    const auto o = std::make_unique<session_run>();
    const auto put = [&o](uint32_t rx, uint32_t outcome, uint32_t flags) {
        ecuio_operation_code_t& c = o->codes_list[o->codes_n++];
        c.rx = rx;
        c.dtc = 0xC12187;
        c.outcome = outcome;
        c.flags = flags;
    };
    const uint32_t whole = ECUIO_OPERATION_CODE_MODULE_CLEARED;
    put(0x608, ECUIO_OPERATION_CODE_CLEARED, whole);
    put(0x608, ECUIO_OPERATION_CODE_STORED, whole);
    put(0x618, ECUIO_OPERATION_CODE_LEFT, whole);
    put(0x618, ECUIO_OPERATION_CODE_STORED, whole);
    char words[256];
    codes_summary(*o, words, sizeof words);
    EXPECT_STREQ(words, "codes the run caused: 1 cleared; 1 earlier codes "
                        "cleared with them; left: 618 U0121-87; 1 earlier "
                        "codes cleared without them");
}

} // namespace
