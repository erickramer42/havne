#include "../case_rows.h"
#include "../request/session_modules_support.h"
#include "session_operation_support.h"

#include "../../../core/src/request/request_operation_codes.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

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
        implied,
        own_silent,
        many,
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
        unjudged,
        busy,
        after_all,
        set_again,
        untouched,
        pended,
        pended_edge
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
    Bytes over = {0x59, 2, 0xFF, 0xC1, 0x22, 0x87, 0x10};
    for (uint8_t i = 0; i < 16; ++i) {
        over.insert(over.end(),
                    {0xC1, static_cast<uint8_t>(0x40 + i), 0x87, 9});
    }
    Bytes later = many;
    later[4] = 0x50;
    const Row rows[] = {
        {kind::refused, "RRCR", held, 0, left, true, kept, 1, 0,
         "run codes  608  19 02 AF  caused: U0121-87 left"},
        {kind::silent, nullptr, silent_after, 0, unread, true,
         "codes the run caused: not read after: 608"},
        {kind::implied, "RRCRR", cleared, whole, caused, false, one},
        {kind::own_silent, "R", silent_after, 0, unread, true,
         "codes the run caused: not read after: 7E8"},
        {kind::many, "RR", ECUIO_OPERATION_CODE_LEFT, 0, left | unread, true,
         "codes the run caused: left: 608 U0121-87; not judged, so not "
         "cleared: 608",
         2},
        {kind::stored, "RRCRR", cleared, whole, caused, false,
         "codes the run caused: 1 cleared; 15 earlier codes cleared with them",
         16, whole, "run codes  608  19 02 AF  caused: U0121-87 cleared"},
        {kind::stayed, "RRCRR", held, 0, left, false,
         "codes the run caused: left: 608 U0121-87; 15 earlier codes cleared "
         "without them",
         16, whole},
        {kind::torn, nullptr, silent_after, 0, unread, true,
         "codes the run caused: not read after: 608"},
        {kind::gone, "RRCRR", cleared, whole, caused, false, one},
        {kind::faint, "RRCRR", cleared, whole, caused, false,
         "codes the run caused: 1 cleared; 1 earlier codes cleared with them",
         2, whole},
        {kind::late, "RRCRR", held, 0, left, true, kept, 2},
        {kind::withdrawn, "RRR", held, 0, left, true, kept},
        {kind::unsent, "RRCR", held, 0, left, true, kept},
        {kind::over, "RRCRR", held, unknown, left | unread, false, unsure, 2},
        {kind::unread_back, "RRCRR", held, unknown, left | unread, false,
         unsure, 1, 0,
         "run codes  608  19 02 AF  not read back: U0121-87 cleared or not"},
        {kind::unjudged, "RR", ECUIO_OPERATION_CODE_NOT_JUDGED, 0, unread, true,
         "codes the run caused: not judged, so not cleared: 608"},
        {kind::busy, "RRCCRR", cleared, whole, caused, false, one, 1, 0,
         "run codes  608  19 02 AF  caused: U0121-87 cleared"},
        {kind::after_all, "RRRCR", cleared, whole, caused, false, one, 1, 0,
         "run codes  608  19 02 AF  caused: U0121-87 cleared"},
        {kind::set_again, "RRCRR", held, ECUIO_OPERATION_CODE_SET_AGAIN, left,
         false,
         "codes the run caused: set again after its clear, so not cleared "
         "again: 608 U0121-87",
         1, 0, "run codes  608  19 02 AF  set again after its clear: U0121-87"},
        {kind::pended, "RRCRR", cleared, whole, caused, false, one, 1, 0,
         "run codes  608  14 FF FF FF  answered"},
        {kind::pended_edge, "RRCRR", cleared, whole, caused, false, one, 1, 0,
         "run codes  608  14 FF FF FF  answered"},
        {kind::untouched, "RRR", 0, 0, 0, true, "", 0, 0,
         "run codes  608  19 02 AF  again: U0402-00"},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(static_cast<int>(row.k));
        Bench b;
        b.restart_ms = row.k == kind::own_silent ? 40000 : 0;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        Beside& m = b.beside[0];
        bool offered = false;
        bool overed = false;
        uint32_t reads = 0;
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
            reads += q == kRead ? 1u : 0u;
            if ((row.k == kind::after_all && reads == 2) ||
                (row.k == kind::set_again && reads == 4)) {
                a->frames = {reads == 2
                                 ? Bytes{0x59, 2, 0xFF}
                                 : Bytes{0x59, 2, 0xFF, 0xC1, 0x21, 0x87, 9}};
                return true;
            }
            if (row.k == kind::untouched && q == kRead) {
                a->frames = {clears > 0 ? Bytes{0x59, 2, 0xFF}
                                        : Bytes{0x59, 2, 0xFF, 0xC4, 2, 0, 9}};
                return true;
            }
            if (q == kRead && clears > 0 &&
                ((row.k == kind::withdrawn && offered) ||
                 row.k == kind::unread_back)) {
                return true;
            }
            if (row.k == kind::late && q == kClear) {
                return true;
            }
            if (row.k == kind::busy && q == kClear && clears == 1) {
                a->frames = {Bytes{0x7F, 0x14, 0x21}};
                return true;
            }
            if (row.k == kind::stayed && q == kRead) {
                a->frames = {clears > 0
                                 ? Bytes(sixteen.begin(), sixteen.begin() + 7)
                             : m.lost ? sixteen
                                      : old};
                return true;
            }
            if (q == kRead && clears > 0 && row.k == kind::over && !overed) {
                overed = true;
                a->frames = {over};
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
            if ((row.k == kind::pended || row.k == kind::pended_edge) &&
                q == kClear) {
                m.lost = false;
                a->frames = {Bytes{0x7F, 0x14, 0x78}, Bytes{0x54}};
                a->pending_us = (row.k == kind::pended ? 150 : 5049) * kMs;
                return true;
            }
            if (row.k == kind::gone && q == kClear) {
                m.lost = false;
                return true;
            }
            if (q == kClear && row.k == kind::refused) {
                a->frames = {Bytes{0x7F, 0x14, 0x31}};
                return true;
            }
            if ((row.k == kind::many || row.k == kind::stored ||
                 row.k == kind::unjudged ||
                 ((row.k == kind::faint || row.k == kind::over) && m.lost)) &&
                q == kRead && clears == 0) {
                a->frames = {row.k == kind::faint || row.k == kind::over ? faint
                             : row.k == kind::unjudged ? (m.lost ? later : many)
                             : !m.lost                 ? old
                             : row.k == kind::many     ? many
                                                       : sixteen};
                return true;
            }
            return false;
        };
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, false, "")));
        ASSERT_EQ(b.begin(row.k == kind::implied
                              ? kMayClear & ~ECUIO_OPERATION_MAY_CLEAR_CAUSED
                              : kMayClear),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_STREQ(v.words, row.words);
        std::string heard = heard_of(m);
        heard.erase(std::remove(heard.begin(), heard.end(), 'W'), heard.end());
        EXPECT_EQ(heard,
                  row.heard != nullptr
                      ? std::string(row.heard)
                      : std::string((std::max)(heard.size(), size_t{3}), 'R'))
            << "a silent module is asked again to the ceiling";
        EXPECT_EQ(m.lost, row.lost);
        EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), kClear), 0)
            << "the run's own module, with no caused code, is never cleared";
        std::string lines;
        for (uint32_t i = 0; i < b.s->run_lines.count; ++i) {
            const std::string text = b.s->run_lines.text[i];
            lines += text.rfind("run codes", 0) == 0 ? text + "|" : "";
        }
        if (row.line != nullptr) {
            EXPECT_NE(lines.find(std::string(row.line) + "|"),
                      std::string::npos)
                << lines;
        }
        EXPECT_EQ(v.checks & (left | unread), row.checks);
        ASSERT_EQ(v.codes, row.n);
        ecuio_operation_code_t c{};
        c.struct_size = sizeof c;
        if (row.n == 0) {
            EXPECT_EQ(ecuio_session_get_operation_code(b.s, 0, &c),
                      ECUIO_ERR_INVALID_ARGUMENT);
            continue;
        }
        ASSERT_EQ(ecuio_session_get_operation_code(b.s, 0, &c), ECUIO_OK);
        const bool silent = row.outcome == silent_after ||
                            row.outcome == ECUIO_OPERATION_CODE_NOT_JUDGED;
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

TEST(SessionOperationTest, ARunArmedAgainReadsAndClearsAsItsFirst)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(1);
    Beside& m = b.beside[0];
    size_t from = 0;
    m.answer = [&](const Bytes& q, Answer* a) {
        if (q != kRead) {
            return false;
        }
        const auto reads = std::count(m.heard.begin() + from, m.heard.end(), q);
        a->frames = {reads == 2 ? Bytes{0x59, 2, 0xFF, 0xC4, 2, 0, 9}
                                : Bytes{0x59, 2, 0xFF}};
        return true;
    };
    EXPECT_FALSE(
        std::make_unique<ecuio_operation::session_run>()->clear_by_codes);
    uint32_t clears = 0;
    uint32_t mislabeled = 0;
    bool cleared = false;
    bool read = false;
    const auto base = m.answer;
    m.answer = [&](const Bytes& q, Answer* a) {
        const bool own = b.s->operation->clear_by_codes;
        mislabeled += (q == kRead && !read && own) ? 1u : 0u;
        mislabeled += (q == kClear && !own) ? 1u : 0u;
        mislabeled += (q == kRead && cleared && !own) ? 1u : 0u;
        clears += q == kClear ? 1u : 0u;
        cleared = cleared || q == kClear;
        read = read || q == kRead;
        return base(q, a);
    };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, false, "")));
    for (int run = 0; run < 2; ++run) {
        SCOPED_TRACE(run);
        from = m.heard.size();
        cleared = read = false;
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        std::string heard = heard_of(m).substr(from);
        heard.erase(std::remove(heard.begin(), heard.end(), 'W'), heard.end());
        EXPECT_EQ(heard, "RRCRR");
    }
    EXPECT_EQ(clears, 2u);
    EXPECT_EQ(mislabeled, 0u)
        << "a re-read keeps the label of the clear it follows";
}

TEST(SessionOperationTest, ALateClearAnswerDuringTheReReadIsTheCodes)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(1);
    Beside& m = b.beside[0];
    m.answer = [&](const Bytes& q, Answer* a) {
        const bool cleared = count_of(m, kClear) > 0;
        if (q == kClear) {
            return true;
        }
        if (q != kRead) {
            return false;
        }
        a->frames =
            cleared ? std::vector<Bytes>{Bytes{0x54}, Bytes{0x59, 2, 0xFF}}
            : count_of(m, kRead) == 1
                ? std::vector<Bytes>{Bytes{0x59, 2, 0xFF}}
                : std::vector<Bytes>{Bytes{0x59, 2, 0xFF, 0xC4, 2, 0, 9}};
        return true;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, false, "")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    b.until_ended(20000);
    std::string lines;
    for (uint32_t i = 0; i < b.s->run_lines.count; ++i) {
        lines += std::string(b.s->run_lines.text[i]) + "|";
    }
    EXPECT_NE(lines.find("run codes  608  54  late: no request open|"),
              std::string::npos)
        << lines;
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
TEST(SessionOperationTest, ACodeListIsNeverRecordedPastTheCausedCeiling)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    s->module_rx = {0x608};
    for (const uint32_t before : {kCausedMost - 6, kCausedMost - 5}) {
        SCOPED_TRACE(before);
        const auto o = std::make_unique<session_run>();
        o->codes_n = static_cast<uint8_t>(before);
        o->clear_caused = true;
        o->got_found = 6;
        for (uint8_t i = 0; i < 6; ++i) {
            o->got_codes[i] = 0xC12100u + i;
            o->got_status[i] = 9;
        }
        module_codes& d = o->cmods[0];
        d.before_read = true;
        d.before_n = 2;
        d.before[0] = o->got_codes[4];
        d.before[1] = o->got_codes[5];
        codes_judge(s.get(), *o, 0);
        const bool fits = before == kCausedMost - 6;
        EXPECT_EQ(o->codes_n, kCausedMost);
        EXPECT_EQ(d.count, fits ? 6u : 5u);
        EXPECT_EQ(o->codes_unkept, !fits);
        EXPECT_EQ(d.at, codes_next::clear);
    }
}

TEST(SessionOperationTest, AClearsAnswerNoRequestTakesIsLogged)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    s->module_rx = {0x7E8, 0x7E9};
    static ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 2));
    const auto o = std::make_unique<session_run>();
    o->out = true;
    o->talk_at = 0;
    o->sid = 0x14;
    const int64_t sent = 1000 * kMs;
    const char* const late = "run closing  7E9  44  late: no request open";
    const struct {
        uint32_t c;
        Bytes b;
        const char* line;
        uint8_t functional = 0;
        int64_t after_ms = 0;
        bool codes = false;
    } rows[] = {
        {1, {0x44}, late},
        {0, {0x44}, "run closing  7E8  44  late: no request open"},
        {1,
         {0x7F, 0x14, 0x78},
         "run closing  7E9  7F 14 78  late: no request open"},
        {1, {0x44, 0xA5}, "run closing  7E9  44 A5  late: no request open"},
        {1,
         {0x54, 0x01, 0x02, 0x03},
         "run closing  7E9  54 01 02  late: no request open"},
        {0, {0x54}, nullptr},
        {0, {0x7F, 0x14, 0x78}, nullptr},
        {1, {0x62, 0xF1, 0x90}, nullptr},
        {1, {0x7F, 0x04}, nullptr},
        {1, {0x44}, nullptr, 0x04, 10},
        {1, {0x44}, late, 0x04, 200},
        {1, {0x44}, late, 0x14, 10},
        {1, {0x54}, "run codes  7E9  54  late: no request open", 0, 0, true},
    };
    for (const auto& row : rows) {
        s->run_lines.count = 0;
        o->functional_sent_us = row.functional != 0 ? sent : 0;
        o->clear_by_codes = row.codes;
        e.functional_sid = row.functional;
        e.chans[row.c].heard_us = sent + row.after_ms * kMs;
        late_clear_line(s.get(), *o, &e, row.c, row.b.data(),
                        static_cast<uint32_t>(row.b.size()));
        ASSERT_EQ(s->run_lines.count, row.line != nullptr ? 1u : 0u)
            << row.c << " " << row.b.size() << " " << row.after_ms;
        if (row.line != nullptr) {
            EXPECT_STREQ(s->run_lines.text[0], row.line);
        }
    }
}

TEST(SessionOperationTest, OnlyAModuleWithACausedCodeIsClearedUnderConsent)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    s->module_rx = {0x608};
    struct Row {
        bool consent, again, caused, more_before;
        uint8_t found;
        bool clear;
        uint8_t recorded;
        bool cleared_before = false;
    };
    const Row rows[] = {
        {true, true, true, false, 2, false, 2, true},
        {true, false, false, false, 2, false, 0},
        {true, false, true, false, 2, true, 2},
        {false, false, false, false, 2, false, 0},
        {false, false, true, false, 2, false, 1},
        {true, true, false, false, 2, false, 0},
        {true, true, true, false, 2, true, 2},
        {true, false, false, true, 2, false, 1},
        {true, false, false, false, 17, false, 15},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(&row - rows);
        const auto o = std::make_unique<session_run>();
        o->clear_caused = row.consent;
        o->codes_again = row.again;
        o->got_found = row.found;
        for (uint8_t i = 0; i < kCodesKept; ++i) {
            o->got_codes[i] = 0xC12100u + i;
            o->got_status[i] = 9;
        }
        if (row.cleared_before) {
            ecuio_operation_code_t& c = o->codes_list[o->codes_n++];
            c.rx = 0x608;
            c.dtc = o->got_codes[1];
            c.outcome = ECUIO_OPERATION_CODE_CLEARED;
        }
        module_codes& d = o->cmods[0];
        d.before_read = true;
        d.before_more = row.more_before;
        d.before_n = row.caused ? 1 : 2;
        d.before[0] = o->got_codes[1];
        d.before[1] = o->got_codes[0];
        codes_judge(s.get(), *o, 0);
        EXPECT_EQ(d.at, row.clear ? codes_next::clear : codes_next::done);
        EXPECT_EQ(o->codes_n, row.recorded);
    }
}

TEST(SessionOperationTest, AWriteClearsOnlyOnceItIsWhole)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    s->module_rx = {0x608};
    const char* const kept =
        "the write didn't end whole: its clear of the modules' codes wasn't "
        "sent";
    const struct {
        bool write;
        bool recover;
        flash_end result;
        bool read;
        bool clear;
    } rows[] = {
        {false, false, flash_end::none, true, true},
        {true, false, flash_end::written, true, true},
        {true, true, flash_end::written, true, true},
        {true, false, flash_end::canceled, true, false},
        {true, false, flash_end::refused, true, false},
        {true, false, flash_end::canceled, false, false},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(&row - rows);
        plan p;
        p.has_flash = row.write;
        const auto o = std::make_unique<session_run>();
        o->p = &p;
        o->recover = row.recover;
        o->f.result = row.result;
        o->clear_caused = true;
        o->got_found = 2;
        o->got_codes[0] = 0xC12100u;
        o->got_codes[1] = 0xC12101u;
        o->got_status[0] = o->got_status[1] = 9;
        module_codes& d = o->cmods[0];
        d.before_read = row.read;
        d.before_n = 1;
        d.before[0] = o->got_codes[0];
        d.before[1] = o->got_codes[1];
        codes_judge(s.get(), *o, 0);
        EXPECT_EQ(d.at, row.clear ? codes_next::clear : codes_next::done);
        char words[256];
        codes_summary(*o, words, sizeof words);
        EXPECT_EQ(std::string(words).find(kept) != std::string::npos,
                  row.read && !row.clear)
            << words;
    }
    const auto o = std::make_unique<session_run>();
    o->codes_withheld = true;
    char words[256];
    codes_summary(*o, words, sizeof words);
    EXPECT_EQ(std::string(words), kept);
    o->codes_over = 1;
    codes_summary(*o, words, sizeof words);
    EXPECT_EQ(std::string(words),
              std::string("codes the run caused: 1 more not kept; ") + kept);
}
TEST(SessionOperationTest,
     ACleanCodesRunNamesWhoAnsweredWhoWasSilentAndWhoWasNot)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    s->module_rx = {0x608, 0x618, 0x7E8, 0x628};
    const auto o = std::make_unique<session_run>();
    char words[256];
    codes_coverage(s.get(), *o, words, sizeof words);
    EXPECT_STREQ(words, "");
    o->codes = codes_stage::done;
    o->cmods[0].before_read = o->cmods[0].after_read = true;
    o->cmods[1].before_silent = true;
    o->cmods[3].before_read = true;
    codes_coverage(s.get(), *o, words, sizeof words);
    EXPECT_STREQ(words,
                 "codes the run caused: unknown; read 608; not read after "
                 "628; silent 618; not asked 7E8");
    o->cmods[3].after_read = true;
    codes_coverage(s.get(), *o, words, sizeof words);
    EXPECT_STREQ(words,
                 "codes the run caused: none; read 608, 628; silent 618; not "
                 "asked 7E8");
    o->codes_withheld = true;
    codes_coverage(s.get(), *o, words, sizeof words);
    EXPECT_STREQ(words, "");
}
TEST(SessionOperationTest, ACleanCodesRunWithManyModulesCutsNoAddress)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    const auto o = std::make_unique<session_run>();
    o->codes = codes_stage::done;
    for (uint32_t m = 0; m < 20; ++m) {
        s->module_rx.push_back(0x600 + m);
        o->cmods[m].before_read = o->cmods[m].after_read = true;
    }
    char words[160];
    codes_coverage(s.get(), *o, words, sizeof words);
    const std::string w = words;
    EXPECT_LT(w.size(), 120u);
    EXPECT_NE(w.find("+"), std::string::npos) << w;
    EXPECT_EQ(w.compare(w.size() - 5, 5, " more"), 0) << w;
}
TEST(SessionOperationTest, ACleanCodesRunEndsInAWholeAddressOrACountAtAnyCap)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    const auto o = std::make_unique<session_run>();
    o->codes = codes_stage::done;
    std::vector<std::string> ids;
    for (uint32_t m = 0; m < 12; ++m) {
        s->module_rx.push_back(0x18DA0000 + m);
        char id[16];
        std::snprintf(id, sizeof id, "%X", 0x18DA0000 + m);
        ids.push_back(id);
        module_codes& d = o->cmods[m];
        d.before_read = m < 9;
        d.after_read = m < 3;
        d.before_silent = m == 9 || m == 10;
    }
    for (size_t cap = 50; cap <= 120; ++cap) {
        std::string buf(cap, 'x');
        codes_coverage(s.get(), *o, buf.data(), cap);
        const std::string w = buf.c_str();
        SCOPED_TRACE(w);
        const size_t cut = w.find_last_of(' ');
        const std::string last = cut == std::string::npos ? w : w.substr(cut + 1);
        EXPECT_TRUE(last == "modules" ||
                    std::find(ids.begin(), ids.end(), last) != ids.end());
        EXPECT_LT(w.size(), cap);
    }
}
TEST(SessionOperationTest, AnUncountedTailNeverSitsUnderAnotherGroupsHead)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    const auto o = std::make_unique<session_run>();
    o->codes = codes_stage::done;
    for (uint32_t m = 0; m < 14; ++m) {
        s->module_rx.push_back(0x18DA0000 + m);
        o->cmods[m].before_read = m < 9;
        o->cmods[m].after_read = m < 9;
        o->cmods[m].before_silent = m >= 9 && m < 12;
    }
    const auto whole = [](const std::string& word) {
        return word == "modules" ||
               (word.size() == 8 && word.compare(0, 7, "18DA000") == 0);
    };
    bool crossed = false;
    bool in_group = false;
    for (size_t cap = 50; cap <= 120; ++cap) {
        std::string buf(cap, 'x');
        codes_coverage(s.get(), *o, buf.data(), cap);
        const std::string w = buf.c_str();
        SCOPED_TRACE(w);
        crossed = crossed || w.find("more modules") != std::string::npos;
        EXPECT_EQ(w.find("; read +"), std::string::npos);
        EXPECT_EQ(w.find("; silent +"), std::string::npos);
        EXPECT_EQ(w.find(", +"), std::string::npos);
        EXPECT_TRUE(whole(w.substr(w.find_last_of(' ') + 1)))
            << "an address is never cut";
        EXPECT_LT(w.size(), cap);
    }
    s->module_rx.resize(9);
    for (size_t cap = 50; cap <= 120; ++cap) {
        std::string buf(cap, 'x');
        codes_coverage(s.get(), *o, buf.data(), cap);
        const std::string w = buf.c_str();
        in_group = in_group || (w.find("; read ") != std::string::npos &&
                                w.find(" more") != std::string::npos &&
                                w.find("modules") == std::string::npos);
    }
    EXPECT_TRUE(crossed);
    EXPECT_TRUE(in_group);
}
TEST(SessionOperationTest, ACapThatNamesAndCountsNoModuleGivesNoWords)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    const auto o = std::make_unique<session_run>();
    o->codes = codes_stage::done;
    for (uint32_t m = 0; m < 4; ++m) {
        s->module_rx.push_back(0x18DA0000 + m);
        o->cmods[m].before_read = m < 2;
        o->cmods[m].after_read = m < 2;
        o->cmods[m].before_silent = m == 2;
    }
    const size_t lead = std::strlen("codes the run caused: none");
    for (size_t cap = 1; cap < lead + 8; ++cap) {
        std::string buf(cap, 'x');
        codes_coverage(s.get(), *o, buf.data(), cap);
        SCOPED_TRACE(cap);
        EXPECT_STREQ(buf.c_str(), "");
    }
}
TEST(SessionOperationTest, TheCoverageWordsFitWhatTheEndsOtherWordsLeave)
{
    using namespace ecuio_operation;
    EXPECT_EQ(words_room(160, {"", "", ""}), 160u);
    EXPECT_EQ(words_room(160, {"abc", "", "de"}), 160u - 5 - 4);
    EXPECT_EQ(words_room(10, {"abcdefgh", "", ""}), 0u);
    EXPECT_EQ(words_room(10, {"abcdefghijkl", "", ""}), 0u);
    EXPECT_EQ(words_room(10, {"abcdefg", "", ""}), 1u);
    const auto s = std::make_unique<ecuio_session_t>();
    const auto o = std::make_unique<session_run>();
    o->codes = codes_stage::done;
    std::vector<std::string> ids;
    for (uint32_t m = 0; m < 5; ++m) {
        s->module_rx.push_back(0x18DA0000 + m);
        char id[16];
        std::snprintf(id, sizeof id, "%X", 0x18DA0000 + m);
        ids.push_back(id);
        o->cmods[m].before_read = o->cmods[m].after_read = true;
    }
    const std::string words(60, 'w');
    const char* late = "the unlock never ended: the module takes no other "
                       "until it does";
    for (size_t more = 0; more < 40; ++more) {
        const std::string closing(more, 'c');
        char caused[160];
        codes_coverage(s.get(), *o, caused,
                       words_room(sizeof caused,
                                  {words.c_str(), closing.c_str(), late}));
        char joined[160];
        size_t at = 0;
        for (const char* part : {words.c_str(), closing.c_str(), late,
                                 static_cast<const char*>(caused)}) {
            if (part[0] != '\0') {
                ecuio_append_text(joined, sizeof joined, at, "%s%s",
                                  at == 0 ? "" : "; ", part);
            }
        }
        const std::string w = joined;
        SCOPED_TRACE(more);
        const size_t from = w.find("codes the run caused");
        if (from == std::string::npos) {
            continue;
        }
        const std::string tail = w.substr(from);
        EXPECT_EQ(tail, std::string(caused));
        const size_t cut = tail.find_last_of(' ');
        const std::string last = tail.substr(cut + 1);
        EXPECT_TRUE(last == "none" || last == "more" || last == "modules" ||
                    std::find(ids.begin(), ids.end(), last) != ids.end())
            << tail;
    }
}
TEST(SessionOperationTest, ACapTooSmallForTheLeadGivesNoWords)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    s->module_rx = {0x7E8};
    const auto o = std::make_unique<session_run>();
    o->codes = codes_stage::done;
    o->cmods[0].before_read = o->cmods[0].after_read = true;
    const std::string lead = "codes the run caused: none";
    for (size_t cap = 1; cap <= lead.size() + 1; ++cap) {
        std::string buf(cap, 'x');
        codes_coverage(s.get(), *o, buf.data(), cap);
        EXPECT_STREQ(buf.c_str(), "") << cap;
    }
}
TEST(SessionOperationTest, TheRoomForAnAddressAndATailIsPinnedAtTheCapEdge)
{
    using namespace ecuio_operation;
    const auto s = std::make_unique<ecuio_session_t>();
    const auto o = std::make_unique<session_run>();
    o->codes = codes_stage::done;
    std::vector<std::string> ids;
    for (uint32_t m = 0; m < 20; ++m) {
        s->module_rx.push_back(0x18DA0000 + m);
        char id[16];
        std::snprintf(id, sizeof id, "%X", 0x18DA0000 + m);
        ids.push_back(id);
        o->cmods[m].before_read = o->cmods[m].after_read = true;
    }
    const struct {
        size_t cap;
        size_t kept;
    } rows[] = {{117, 5}, {118, 6}};
    for (const auto& row : rows) {
        std::string want = "codes the run caused: none; read ";
        for (size_t i = 0; i < row.kept; ++i) {
            want += (i == 0 ? "" : ", ") + ids[i];
        }
        want += ", +" + std::to_string(20 - row.kept) + " more";
        std::string buf(row.cap, 'x');
        codes_coverage(s.get(), *o, buf.data(), row.cap);
        EXPECT_STREQ(buf.c_str(), want.c_str()) << row.cap;
    }
}
TEST(SessionOperationTest, TheCleanCodesWordsKeepToTheirBudgetOfExactly120Bytes)
{
    using namespace ecuio_operation;
    const auto at_cap = [](const ecuio_session_t& s, const session_run& o,
                           size_t cap) {
        std::string buf(cap, 'x');
        codes_coverage(&s, o, buf.data(), cap);
        return std::string(buf.c_str());
    };
    bool one_less_byte_changes_it = false;
    uint32_t seed = 12345;
    const auto next = [&seed](uint32_t below) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % below;
    };
    for (uint32_t trial = 0; trial < 4000; ++trial) {
        ecuio_session_t s;
        const auto o = std::make_unique<session_run>();
        o->codes = codes_stage::done;
        const uint32_t n = 2 + next(31);
        for (uint32_t m = 0; m < n; ++m) {
            const uint32_t digits = 1 + next(8);
            s.module_rx.push_back((1u << (4 * (digits - 1))) + next(8));
            module_codes& d = o->cmods[m];
            const uint32_t group = next(4);
            d.before_read = group < 2;
            d.after_read = group == 0;
            d.before_silent = group == 2;
        }
        SCOPED_TRACE(trial);
        const std::string at120 = at_cap(s, *o, 120);
        for (const size_t cap : {121u, 122u, 400u}) {
            EXPECT_EQ(at_cap(s, *o, cap), at120) << cap;
        }
        EXPECT_LT(at120.size(), 120u);
        one_less_byte_changes_it =
            one_less_byte_changes_it || at_cap(s, *o, 119) != at120;
    }
    EXPECT_TRUE(one_less_byte_changes_it);
}
} // namespace
