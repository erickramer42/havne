#include "case_rows.h"
#include "plugin_kernel_support.h"
#include "session_operation_support.h"

#include "../core/src/request_setup.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::Beside;
using session_operation::closing_lines;
using session_operation::sim_kernel;

const Bytes kClear = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kObdClear = {0x04};
const Bytes kWake = {0x10, 0x01};
const Bytes kRead = {0x19, 0x02, 0xAF};
const Bytes kRoutine = {0x31, 0x01, 0x02, 0x00};
const Bytes kQuiet = {0x10, 0x82};
const Bytes kKeep = {0x3E, 0x80};
constexpr uint32_t kMayClear = ECUIO_OPERATION_MAY_UNLOCK |
                               ECUIO_OPERATION_MAY_CLEAR |
                               ECUIO_OPERATION_MAY_CLEAR_CAUSED;
constexpr int64_t kMs = engine_talk_test::kMs;

std::string rx_text(uint32_t i, uint32_t less = 0)
{
    char t[8];
    std::snprintf(t, sizeof t, "%X", 0x608u + 0x10u * i - less);
    return t;
}

conversation_test::Made made_of(uint32_t n, bool no_reads,
                                const std::string& closing, uint32_t settle_ms,
                                const char* functional = nullptr,
                                uint32_t hold_ms = 0, const char* more = "")
{
    kernel_test::Kernel k = sim_kernel();
    if (functional != nullptr) {
        k.functional = functional;
    }
    k.plan_extra =
        more + (closing.empty()
                    ? std::string()
                    : R"(, "closing_settle_ms": )" + std::to_string(settle_ms) +
                          R"(, "closing": )" + closing +
                          (hold_ms == 0 ? std::string()
                                        : R"(, "closing_hold_ms": )" +
                                              std::to_string(hold_ms)));
    conversation_test::Made m = session_operation::kernel_made(k);
    m.ecus = R"([{"id": "pcm", "rx": "7E8"})";
    for (uint32_t i = 0; i < n; ++i) {
        m.ecus += R"(, {"id": "m)" + std::to_string(i) + R"(", "rx": ")" +
                  rx_text(i) + R"(", "tx": ")" + rx_text(i, 8) + "\"" +
                  (no_reads ? R"(, "reads": false)" : "") + "}";
    }
    m.ecus += "]";
    return m;
}

const char* const kEvery = R"([{"request": "04", "functional": true},)"
                           R"( {"request": "14 FF FF FF", "modules": "all"}])";
const char* const kModules =
    R"([{"request": "14 FF FF FF", "modules": "all"}])";

std::string joined(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& l : lines) {
        out += l + '\n';
    }
    return out;
}

std::string line_of(const std::vector<std::string>& lines,
                    const std::string& rx)
{
    const std::string head = "run closing  " + rx + "  14 FF FF FF  ";
    const auto at =
        std::find_if(lines.begin(), lines.end(), [&head](const std::string& l) {
            return l.rfind(head, 0) == 0;
        });
    return at == lines.end() ? "(no line)" : at->substr(head.size());
}

int64_t first_at(const Beside& m, const Bytes& q)
{
    const auto at = std::find(m.heard.begin(), m.heard.end(), q);
    return at == m.heard.end() ? -1 : m.heard_at[at - m.heard.begin()];
}

size_t count_of(const Beside& m, const Bytes& q)
{
    return static_cast<size_t>(std::count(m.heard.begin(), m.heard.end(), q));
}

int64_t left_at(const Bench& b)
{
    return b.s->operation->closing_left_us;
}

int64_t s3_at(const Bench& b)
{
    return left_at(b) + 16000 * kMs;
}

Beside closing_part(const Bench& b, const Beside& m)
{
    const int64_t from = left_at(b);
    const int64_t after = b.s->operation->codes_from_us;
    const int64_t to = after > from ? after : INT64_MAX;
    Beside out;
    out.lost = m.lost;
    for (size_t i = 0; i < m.heard.size(); ++i) {
        if (m.heard_at[i] >= from && m.heard_at[i] < to) {
            out.heard.push_back(m.heard[i]);
            out.heard_at.push_back(m.heard_at[i]);
        }
    }
    return out;
}

std::string heard_of(const Beside& m)
{
    std::string out;
    for (const Bytes& q : m.heard) {
        out += q == kRead ? 'R' : q == kClear ? 'C' : q == kWake ? 'W' : '?';
    }
    return out;
}

bool has(const Bench& b, const std::string& text)
{
    return joined(closing_lines(b.s)).find(text) != std::string::npos;
}

CASE_ROWS(all_modules, Bench);

CASE_ROW(all_modules, an_all_modules_clear_reaches_every_module_in_turn, b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(16);
    for (Beside& m : b.beside) {
        m.no_reads = true;
    }
    b.filters = 4;
    bool busy = true;
    b.beside[0].answer = [&busy](const Bytes& q, Answer* a) {
        if (q != kClear || !busy) {
            return false;
        }
        busy = false;
        a->frames = {Bytes{0x7F, 0x14, 0x21}};
        return true;
    };
    b.restart_ms = 6600;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(16, true, kEvery, 30000)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_STREQ(v.words, "");
    EXPECT_FALSE(b.beside_live_in_silence());
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 35u) << joined(lines);
    EXPECT_EQ(lines[0],
              "run closing  7E8  19 02 AF  before the clear: no codes");
    EXPECT_EQ(lines[1],
              "run closing  608  19 02 AF  before the clear: U0121-87");
    EXPECT_EQ(lines[17], "run closing  7E8  04  sent to every module");
    EXPECT_NE(line_of(lines, "7E8"), "(no line)");
    ASSERT_FALSE(b.functional.empty());
    EXPECT_EQ(b.functional.back().second, kObdClear);
    const int64_t obd = b.functional_at.back();
    const Bytes reset = {0x11, 0x01};
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), reset), 0);
    EXPECT_GE(std::count(b.sent.begin(), b.sent.end(), kWake), 1 + 15000 / 700)
        << "the leave, then the poll to the S3 floor";
    EXPECT_LT(first_at(b.beside[0], kRead), s3_at(b) + 600 * kMs)
        << "the poll after the S3 floor";
    const auto own_clear = std::find(b.sent.begin(), b.sent.end(), kClear);
    ASSERT_NE(own_clear, b.sent.end());
    int64_t cleared = b.sent_at[own_clear - b.sent.begin()];
    EXPECT_GE(cleared, obd + 2000 * kMs);
    for (uint32_t i = 0; i < 16; ++i) {
        const Beside m = closing_part(b, b.beside[i]);
        EXPECT_FALSE(m.lost) << i;
        EXPECT_EQ(heard_of(m), i == 0 ? "RCCRR" : "RCRR") << i;
        EXPECT_GE(first_at(m, kRead), s3_at(b)) << i;
        EXPECT_LT(first_at(m, kRead), obd) << i;
        EXPECT_GT(first_at(m, kClear), cleared) << "the clears in turn " << i;
        cleared = m.heard_at[i == 0 ? 2 : 1];
        EXPECT_EQ(line_of(lines, rx_text(i)),
                  i == 0 ? "clean after 2 clears" : "clean after 1 clear")
            << i;
    }
    EXPECT_LT(cleared - left_at(b), 30000 * kMs)
        << "every clear in the ceiling";
    const auto own_read = std::find(own_clear, b.sent.end(), kRead);
    ASSERT_NE(own_read, b.sent.end());
    EXPECT_GT(b.sent_at[own_read - b.sent.begin()], cleared);
    int64_t before = 0;
    for (size_t i = 0; i < b.sent.size(); ++i) {
        if (b.sent[i] == kRead &&
            b.sent_at[i] < b.s->operation->codes_from_us) {
            before = b.sent_at[i];
        }
    }
    for (uint32_t i = 0; i < 16; ++i) {
        const Beside m = closing_part(b, b.beside[i]);
        EXPECT_GT(m.heard_at[m.heard.size() - 2], before)
            << "read back in turn " << i;
        before = m.heard_at.back();
    }
}

TEST(SessionOperationTest, OnlyThePollAndTheReadGoBetweenTheLeaveAndTheClears)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(2);
    b.beside[0].answer = [](const Bytes& q, Answer* a) {
        if (q == Bytes{0x3E, 0x00} || q == Bytes{0x10, 0x03}) {
            a->frames = {q == Bytes{0x3E, 0x00} ? Bytes{0x7E, 0x00}
                                                : Bytes{0x50, 0x03}};
            return true;
        }
        return false;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(2, false, kEvery, 6000)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_engine_channel& kept = b.e->chans[1];
    kept.session_asked = ECUIO_SESSION_EXTENDED;
    kept.session_step = ECUIO_SESSION_STATE_ENTERED;
    kept.last_sent_us = b.now;
    b.e->keepalive_us = ECUIO_ENGINE_KEEPALIVE_US;
    b.until_ended(20000);
    const int64_t left = left_at(b);
    ASSERT_GT(left, 0);
    int64_t cleared = INT64_MAX;
    for (const Beside& m : b.beside) {
        ASSERT_GE(first_at(m, kClear), 0);
        cleared = (std::min)(cleared, first_at(m, kClear));
    }
    EXPECT_GE(cleared, s3_at(b) + 2000 * kMs) << "the S3 floor, then the 04's";
    EXPECT_LT(cleared, s3_at(b) + 3000 * kMs);
    for (size_t i = 0; i < b.functional.size(); ++i) {
        if (b.functional_at[i] > left) {
            EXPECT_EQ(b.functional[i].second, kObdClear) << i;
        }
    }
    for (const Beside& m : b.beside) {
        for (size_t i = 0; i < m.heard.size(); ++i) {
            if (m.heard_at[i] >= left && m.heard_at[i] < cleared) {
                EXPECT_EQ(m.heard[i], kRead) << "a request before the clears";
            }
        }
    }

    const char* const no_burst = R"([{"request": "3E 80", "every_ms": 2000}])";
    const std::string f = R"({"request": "14 FF FF FF", "functional": true})";
    const std::string closings[] = {
        "[" + std::string(R"({"request": "04", "functional": true})") +
            R"(, {"request": "14 FF FF FF"}])",
        kModules, "[" + f + "]", "[" + f + "," + (kModules + 1),
        R"([{"request": "31 01 02 00"},)" + f + "]"};
    const char* const heard[] = {"RRRCR", "RRCRRR", "RRCRRR", "RRCRRR", "RR"};
    for (int row = 0; row < 5; ++row) {
        Bench c;
        c.unsent = [row](const Bytes& q) { return row == 4 && q == kRoutine; };
        c.node.s.kernel.on = true;
        c.beside.resize(1);
        ASSERT_NO_FATAL_FAILURE(
            c.start(row == 0 ? made_of(1, false, closings[row], 0)
                             : made_of(1, false, closings[row], 0, no_burst)));
        ASSERT_EQ(c.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(c.until_ended(20000).end, ECUIO_OPERATION_END_SAVED) << row;
        EXPECT_EQ(heard_of(c.beside[0]), heard[row])
            << "every module read before a functional 04 " << row;
        EXPECT_EQ(std::count(c.sent.begin(), c.sent.end(), kClear), row < 4)
            << row;
        EXPECT_NE(c.functional.empty() ? 0 : c.functional.back().second[0],
                  0x14)
            << row;
        EXPECT_EQ(closing_lines(c.s).size(), row == 4 ? 2u : 4u) << row;
    }
}

TEST(SessionOperationTest, TheClosingWaitsForEachModuleWithTheSettleAsCeiling)
{
    struct Row {
        int64_t silent_ms;
        uint32_t settle_ms;
        int64_t cancel_ms;
        const char* line;
        int64_t clear_from_ms, clear_before_ms;
        size_t polls_least, polls_most;
        int64_t own_silent_ms;
        uint32_t hold_ms;
        uint8_t busy;
    };
    const Row rows[] = {
        {0, 0, 0, "clean after 1 clear", 15000, 17000, 21, 33, 0, 0, 0},
        {20000, 0, 0, "never answered", 15000, 17000, 21, 33, 0, 0, 0},
        {0, 0, 0, "clean after 1 clear", 20000, 21000, 28, 41, 20000, 0, 0},
        {0, 16000, 0, "(no line)", 0, 0, 0, 0, 20000, 0, 0},
        {20000, 0, 2000, "never answered", 15000, 17000, 3, 9, 3000, 3000, 0},
        {10000, 3000, 0, "clean after 1 clear", 15000, 17000, 4, 7, 0, 0, 0},
        {0, 0, 0, "clean after 1 clear", 15000, 17000, 21, 33, 6000, 0, 0},
        {0, 0, 0, "clean after 1 clear", 15000, 17000, 21, 33, 0, 3000, 0},
        {10000, 3000, 0, "clean after 2 clears", 15000, 17000, 4, 7, 0, 0,
         0x21},
    };
    for (const Row& row : rows) {
        Bench b;
        b.restart_ms = row.own_silent_ms;
        b.restart_after_ms = row.line[0] == '(' ? 1000 : 0;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        b.beside[0].lost = true;
        b.beside[0].answer = [&b, row](const Bytes& q, Answer* a) {
            const int64_t left = left_at(b);
            if (row.busy != 0 && q == kClear &&
                first_at(b.beside[0], kClear) == b.now) {
                a->frames = {Bytes{0x7F, 0x14, row.busy}};
                return true;
            }
            return left != 0 && b.now - left < row.silent_ms * kMs;
        };
        ASSERT_NO_FATAL_FAILURE(b.start(
            made_of(1, false, kModules, row.settle_ms, nullptr, row.hold_ms)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        if (row.cancel_ms != 0) {
            for (int i = 0;
                 i < 20000 &&
                 (left_at(b) == 0 || b.now - left_at(b) < row.cancel_ms * kMs);
                 ++i) {
                b.pass();
            }
            (void)ecuio_session_operation_cancel(b.s);
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_NE(v.end, ECUIO_OPERATION_END_NONE) << row.silent_ms;
        const Beside& m = b.beside[0];
        EXPECT_EQ(line_of(closing_lines(b.s), "608"), row.line)
            << row.silent_ms << " " << row.settle_ms;
        EXPECT_EQ(b.beside_live_in_silence(), row.own_silent_ms > 16000)
            << row.own_silent_ms;
        if (row.line[0] == '(') {
            EXPECT_EQ(
                heard_of(m) + v.words,
                "Rthe closing: 7E8 never came back, so no module was read "
                "or cleared: turn the ignition off and on, then clear "
                "the codes");
            EXPECT_TRUE(has(b, "10 01  never came back: nothing read or "
                               "cleared: 7E8 608"));
            continue;
        }
        const int64_t clear = first_at(m, kClear) - left_at(b);
        EXPECT_GE(clear, row.clear_from_ms * kMs) << row.settle_ms;
        EXPECT_LT(clear, row.clear_before_ms * kMs) << row.settle_ms;
        size_t own_wakes = 0;
        int64_t polled = 0;
        for (size_t i = 0; i < b.sent.size(); ++i) {
            if (b.sent[i] == kWake && b.sent_at[i] >= left_at(b) &&
                b.sent_at[i] < left_at(b) + clear) {
                EXPECT_GE(b.sent_at[i] - polled, 500 * kMs) << i;
                polled = b.sent_at[i];
                ++own_wakes;
            }
        }
        EXPECT_GE(own_wakes, row.polls_least)
            << "the run's own module is polled back";
        EXPECT_LE(own_wakes, row.polls_most) << "not past the ceiling";
        const int64_t held = b.s->operation->closing_hold_from_us;
        const uint32_t hold = row.cancel_ms == 0 ? row.hold_ms : 0;
        int64_t swept = 0;
        for (const int64_t at : m.heard_at) {
            swept = at < held ? at : swept;
        }
        size_t holds = 0;
        for (size_t i = 0; i < b.sent.size(); ++i) {
            if (hold != 0 && b.sent_at[i] > swept &&
                b.sent_at[i] < held + int64_t{hold} * kMs) {
                EXPECT_EQ(b.sent[i], kWake) << "nothing else under the hold";
                ++holds;
            }
        }
        EXPECT_GE(holds, size_t{hold / 700});
        EXPECT_LE(holds, size_t{hold / 500 + 1});
        EXPECT_EQ(joined(closing_lines(b.s)).find("7E8  10 01  held") !=
                      std::string::npos,
                  hold != 0)
            << "no hold after a cancel";
        EXPECT_EQ(m.lost, row.silent_ms != 0 && row.line[0] == 'n')
            << row.settle_ms;
    }
}

TEST(SessionOperationTest, ACodeThatComesBackIsClearedAgainUpToThreeTimes)
{
    const Bytes four = {0x59, 0x02, 0xFF, 0xC1, 0x21, 0x87, 0x09,
                        0xC1, 0x22, 0x87, 0x09, 0xC1, 0x23, 0x87,
                        0x09, 0xC1, 0x24, 0x87, 0x09};
    const Bytes stale = {0x59, 0x02, 0xFF, 0xC1, 0x21, 0x87, 0x40};
    struct Row {
        uint32_t sets_again;
        bool after_a_clean_read;
        uint8_t refusal;
        int refusals;
        int unsents;
        int silent_read;
        Bytes read_lost, read_clean;
        const char* heard;
        const char* line;
        const char* words;
    };
    const Bytes none;
    const char* const left = "the closing: codes left on 608";
    const Row rows[] = {
        {1, false, 0, 0, 0, 0, none, none, "RCRCRR", "clean after 2 clears",
         ""},
        {0, true, 0, 0, 0, 0, none, none, "RCRRCRR", "clean after 2 clears",
         ""},
        {9, false, 0, 0, 0, 0, none, none, "RCRCRCR", "codes left: U0121-87",
         left},
        {9, false, 0, 0, 0, 0, four, none, "RCRCRCR",
         "codes left: U0121-87 U0122-87 U0123-87 and 1 more",
         "the closing: codes left on 608; codes the run caused: left: 608 "
         "U0122-87, 608 U0123-87, 608 U0124-87"},
        {0, false, 0x22, 1, 0, 0, none, none, "RCCRR", "clean after 2 clears",
         ""},
        {0, false, 0x31, 9, 0, 0, none, none, "RCRR",
         "no codes read back, clear refused 31", ""},
        {0, false, 0, 0, 1, 0, none, none, "RCCRR", "clean after 1 clear", ""},
        {0, false, 0, 0, 9, 0, none, none, "RCCC", "never answered",
         "the closing: never answered: 608"},
        {0, false, 0, 0, 0, 0, none, stale, "RCRR", "clean after 1 clear", ""},
        {0, false, 0, 0, 0, 2, none, none, "RCRR", "cleared, not read back",
         "the closing: not read back: 608"},
    };
    for (const Row& row : rows) {
        Bench b;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        Beside& m = b.beside[0];
        m.lost = true;
        m.sets_again = row.sets_again;
        int reads = 0;
        int refused = 0;
        m.answer = [&m, &reads, &refused, row](const Bytes& q, Answer* a) {
            if (q == kClear && refused < row.refusals) {
                ++refused;
                a->frames = {Bytes{0x7F, 0x14, row.refusal}};
                return true;
            }
            if (q != kRead || count_of(m, kClear) == 0) {
                return false;
            }
            m.lost = m.lost && row.refusals != 9;
            ++reads;
            if (reads == row.silent_read) {
                return true;
            }
            const Bytes& own = m.lost ? row.read_lost : row.read_clean;
            if (reads == 2 && row.after_a_clean_read) {
                m.lost = true;
            }
            if (own.empty()) {
                return false;
            }
            a->frames = {own};
            return true;
        };
        int unsent = row.unsents;
        m.unsent = [&unsent](const Bytes& q) {
            return q == kClear && unsent-- > 0;
        };
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, false, kModules, 0)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
        EXPECT_STREQ(v.words, row.words) << row.line;
        const Beside c = closing_part(b, m);
        EXPECT_EQ(heard_of(c), row.heard) << row.line;
        EXPECT_EQ(line_of(closing_lines(b.s), "608"), row.line);
        const std::string heard = heard_of(c);
        for (size_t i = 1; i < heard.size(); ++i) {
            const int64_t gap = (c.heard_at[i] - c.heard_at[i - 1]) / kMs;
            const std::string two = heard.substr(i - 1, 2);
            EXPECT_TRUE(two == "RC" ? gap < 500
                                    : gap >= (two == "CC" ? 500 : 1000))
                << row.line << " " << i;
        }
    }
}

CASE_ROW(all_modules,
         a_silent_module_ends_alone_and_the_others_still_read_back, b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(2);
    b.beside[0].lost = true;
    b.beside[0].answer = [](const Bytes&, Answer*) { return true; };
    b.beside[1].lost = true;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(2, false, kModules, 3000)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    b.e->chans[2].module_state = ECUIO_MODULE_STATE_CLOSING;
    b.e->chans[2].session_asked = ECUIO_SESSION_EXTENDED;
    b.e->chans[2].session_step = ECUIO_SESSION_STATE_ENTERED;
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_STREQ(v.words, "the closing: never answered: 608");
    const std::vector<std::string> lines = closing_lines(b.s);
    EXPECT_EQ(line_of(lines, "608"), "never answered");
    EXPECT_EQ(line_of(lines, "618"), "clean after 1 clear");
    EXPECT_EQ(count_of(b.beside[0], kClear), 1u)
        << "no re-ask past the ceiling";
    const Beside m = closing_part(b, b.beside[1]);
    EXPECT_EQ(heard_of(m), "RCRR");
    EXPECT_GE(first_at(m, kClear), s3_at(b));
    EXPECT_FALSE(m.lost);
}

CASE_ROW(all_modules, a_modules_refusal_or_silence_stops_none_of_the_rest, b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(7);
    b.beside[0].answer = [&b](const Bytes& q, Answer* a) {
        if (q != kClear) {
            return false;
        }
        b.beside[0].lost = false;
        a->frames = {Bytes{0x7F, 0x14, 0x78}, Bytes{0x54}};
        a->pending_us = 400 * kMs;
        return true;
    };
    b.beside[1].answer = [](const Bytes& q, Answer* a) {
        if (q == kClear || q == kRead) {
            a->frames = {
                Bytes{0x7F, q[0], q == kClear ? uint8_t{0x22} : uint8_t{0x11}}};
            return true;
        }
        return false;
    };
    b.beside[2].answer = [](const Bytes&, Answer*) { return true; };
    b.beside[3].unsent = [](const Bytes& q) { return q == kClear; };
    b.beside[6].answer = [](const Bytes& q, Answer*) { return q == kRead; };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(7, true, kEvery, 5000)));
    for (size_t i = 0; i < b.beside.size(); ++i) {
        b.e->chans[i + 1].no_reads = true;
    }
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const uint8_t held[3] = {0x22, 0xF1, 0x90};
    ecuio_talk_request q;
    q.pdu = held;
    q.len = q.echo = 3;
    ASSERT_EQ(ecuio_engine_offer_talk(b.e.get(), 6, q, b.now),
              ecuio_talk_offer::taken)
        << "a talk nobody takes leaves the channel's talk busy";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 17u) << joined(lines);
    EXPECT_TRUE(has(b, "618  19 02 AF  before the clear: refused 11"));
    EXPECT_EQ(line_of(lines, "608"), "clean after 1 clear");
    EXPECT_EQ(line_of(lines, "618"), "refused 22, not read back");
    EXPECT_EQ(line_of(lines, "628"), "never answered");
    EXPECT_EQ(line_of(lines, "638"), "never answered");
    EXPECT_EQ(count_of(closing_part(b, b.beside[3]), kClear), 1u);
    EXPECT_EQ(line_of(lines, "648"), "clean after 1 clear");
    EXPECT_EQ(line_of(lines, "658"), "never answered");
    EXPECT_EQ(line_of(lines, "668"), "cleared, not read back");
    EXPECT_STREQ(v.words, "the closing: never answered: 628, 638, 658; not "
                          "read back: 618, 668; codes the run caused: left: "
                          "638 U0121-87");
    EXPECT_FALSE(b.beside[4].lost || b.beside[6].lost);
}

CASE_ROW(all_modules, a_part_written_or_unopened_module_is_skipped_alone, b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(3);
    for (Beside& m : b.beside) {
        m.no_reads = true;
    }
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(3, true, kModules, 0)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    b.e->chans[2].part_written = true;
    b.s->part_written.fetch_or(1u << 2);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 7u) << joined(lines);
    EXPECT_EQ(line_of(lines, "608"), "clean after 1 clear");
    EXPECT_EQ(line_of(lines, "618"),
              "skipped: the module was left part-written");
    EXPECT_EQ(line_of(lines, "628"), "clean after 1 clear");
    EXPECT_TRUE(b.beside[1].heard.empty());
    EXPECT_FALSE(b.beside[0].lost || b.beside[2].lost);

    Bench f;
    f.node.s.kernel.on = true;
    f.beside.resize(1);
    f.beside[0].no_reads = true;
    f.filters = 1;
    ASSERT_NO_FATAL_FAILURE(f.start(made_of(1, true, kModules, 0)));
    ASSERT_EQ(f.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = f.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_LT(f.now, s3_at(f) + 5000 * kMs) << "no ceiling waited for";
    EXPECT_STREQ(v.words, "the closing: never answered: 608");
    lines = closing_lines(f.s);
    ASSERT_EQ(lines.size(), 4u) << joined(lines);
    EXPECT_TRUE(has(f, "608  19 02 AF  before the clear: not opened"));
    EXPECT_EQ(line_of(lines, "608"),
              "skipped: it couldn't be opened for the clear");
    EXPECT_TRUE(f.beside[0].heard.empty());

    Bench g;
    g.node.s.kernel.on = true;
    g.beside.resize(1);
    g.beside[0].no_reads = true;
    g.filters = 4;
    g.beside[0].answer = [&g](const Bytes& q, Answer*) {
        if (q == kClear) {
            g.e->filters_most = 1;
            g.e->module_budget = 0;
        }
        return false;
    };
    ASSERT_NO_FATAL_FAILURE(g.start(made_of(1, true, kModules, 0)));
    ASSERT_EQ(g.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t w = g.until_ended(20000);
    EXPECT_EQ(w.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_STREQ(w.words, "the closing: not read back: 608; codes the run "
                          "caused: not read after: 608");
    EXPECT_EQ(line_of(closing_lines(g.s), "608"), "cleared, not read back")
        << joined(closing_lines(g.s));
    EXPECT_EQ(count_of(g.beside[0], kRead), 2u)
        << "the run's codes and before the clear alone";
}

CASE_ROW(all_modules, every_end_closes_under_the_quiet_to_the_floor, fixture)
{
    const char* const burst =
        R"([{"request": "10 82", "every_ms": 100, "for_ms": 300},)"
        R"( {"request": "3E 80", "every_ms": 2000}])";
    const char* const routine = R"([{"request": "31 01 02 00"}])";
    enum class end {
        saved,
        cancel_first,
        cancel_closing,
        cancel_burst,
        refused,
        no_closing,
        slow_leave,
        cancel_settle
    };
    const end rows[] = {end::cancel_first, end::cancel_closing, end::saved,
                        end::cancel_burst, end::refused,        end::no_closing,
                        end::slow_leave,   end::cancel_settle};
    const std::vector<Bytes> plan = {kWake, kRead, kClear, kObdClear, kRoutine};
    for (const end row : rows) {
        const bool clears =
            row == end::cancel_first || row == end::cancel_closing;
        const int at = static_cast<int>(row);
        Bench b;
        b.node.s.kernel.on = true;
        b.beside.resize(2);
        for (Beside& m : b.beside) {
            m.no_reads = true;
            m.lost = true;
        }
        b.now = row == end::no_closing ? 20000 * kMs : 0;
        b.functional_a_step_late = row == end::cancel_burst;
        b.script = [row](const Bytes& q, size_t, Answer* a) {
            if (row == end::refused && q == Bytes{0x10, 0x02}) {
                a->frames = {Bytes{0x7F, 0x10, 0x22}};
            } else if (row == end::slow_leave && q == kRoutine) {
                a->frames = {Bytes{0x7F, 0x31, 0x78},
                             Bytes{0x71, 0x01, 0x02, 0x00}};
                a->pending_us = 3000 * kMs;
            } else if (row == end::slow_leave && q == kWake) {
                a->frames = {Bytes{0x7F, 0x10, 0x78},
                             Bytes{0x50, 0x01, 0x00, 0x32, 0x01, 0xF4}};
                a->pending_us = 3000 * kMs;
            }
            return !a->frames.empty();
        };
        ASSERT_NO_FATAL_FAILURE(b.start(
            clears
                ? made_of(2, true, kEvery, 5000)
                : made_of(2, true, row == end::no_closing ? "" : routine, 5000,
                          burst, 0,
                          row == end::cancel_settle ? R"(, "settle_ms": 3000)"
                                                    : "")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        if (row == end::cancel_first) {
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        if (row == end::cancel_closing) {
            for (int i = 0; i < 20000 && left_at(b) == 0; ++i) {
                b.pass();
            }
            ASSERT_NE(left_at(b), 0);
            (void)ecuio_session_operation_cancel(b.s);
        }
        int64_t canceled = INT64_MAX;
        if (row == end::cancel_burst || row == end::no_closing) {
            for (int i = 0;
                 i < 200 && !(row == end::cancel_burst ? b.e->aside_due
                                                       : !b.functional.empty());
                 ++i) {
                b.pass();
            }
            ASSERT_FALSE(row == end::no_closing && b.functional.empty());
            ASSERT_FALSE(row == end::cancel_burst && !b.e->aside_due);
            canceled = b.now;
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        if (row == end::cancel_settle) {
            const ecuio_operation::session_run& o = *b.s->operation;
            for (int i = 0; i < 400 && o.pause_until_us <= b.now + 1000 * kMs;
                 ++i) {
                b.pass();
            }
            ASSERT_GT(o.pause_until_us, b.now) << "inside the settle";
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        if (row == end::saved || row == end::slow_leave) {
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        } else if (row != end::cancel_closing) {
            EXPECT_EQ(v.end, row == end::refused ? ECUIO_OPERATION_END_REFUSED
                                                 : ECUIO_OPERATION_END_CANCELED)
                << at << ": " << v.words;
        }
        const int64_t s3 = s3_at(b);
        const int64_t after = (std::max)(s3, b.now) + 2000 * kMs;
        for (int i = 0; i < 20000 && b.now < after; ++i) {
            b.pass();
        }
        const size_t wake = static_cast<size_t>(
            std::find(b.sent.begin(), b.sent.end(), kWake) - b.sent.begin());
        size_t late = 0;
        for (size_t i = 0; i < b.functional.size(); ++i) {
            const Bytes& q = b.functional[i].second;
            late += b.functional_at[i] > canceled && q == kQuiet ? 1u : 0u;
            EXPECT_FALSE(b.functional_after[i] > wake && q == kKeep)
                << "the keep-alive stops at the run's 10 01 " << at;
            EXPECT_FALSE(b.functional_after_leave[i] &&
                         (q == kQuiet || q == kKeep))
                << "nothing functional of the run's on the wire after the "
                   "leave "
                << at;
        }
        EXPECT_LE(late, row == end::cancel_burst ? 1u : 0u)
            << "the burst ends at the cancel, the one queued before it "
               "written "
            << at;
        bool back = false;
        for (size_t i = 0; i < b.sent.size(); ++i) {
            const bool held = b.sent_at[i] >= left_at(b) && b.sent_at[i] < s3;
            EXPECT_TRUE(!held || std::find(plan.begin(), plan.end(),
                                           b.sent[i]) != plan.end())
                << "nothing but the plan's own before the floor " << at;
            back = back ||
                   (b.sent_at[i] >= s3 && b.sent[i] == engine_talk_test::kRow);
        }
        EXPECT_TRUE(back) << "the engine's rotation after the floor " << at;
        for (const Beside& m : b.beside) {
            EXPECT_EQ(m.lost, !clears) << at;
            EXPECT_EQ(count_of(m, kClear), clears ? 1u : 0u) << at;
            EXPECT_EQ(count_of(closing_part(b, m), kRead), clears ? 2u : 0u)
                << "no read before the clear " << at;
        }
    }
}

CASE_ROW(all_modules, a_module_that_reads_false_is_neither_asked_nor_opened, b)
{
    b.node.s.kernel.on = true;
    conversation_test::Made m = made_of(0, false, kEvery, 0);
    m.ecus = R"([{"id": "pcm", "rx": "7E8"}, {"id": "m0", "rx": "608", )"
             R"("tx": "600", "reads": false}, {"id": "m1", "rx": "618", )"
             R"("tx": "610"}])";
    ASSERT_NO_FATAL_FAILURE(b.start(m, ECUIO_ENGINE_PDU_MAX, nullptr, false));
    ASSERT_EQ(b.s->module_rx.size(), 3u);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(b.s);
    request_params params;
    auto e = std::make_unique<ecuio_request_engine>();
    bool probe = false, identify = false;
    ASSERT_EQ(ecuio_build_requests(b.s, set, params, b.s->module_rx.data(),
                                   b.s->module_tx.data(), 3, e.get(), &probe,
                                   &identify),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_TRUE(e->chans[1].no_reads);
    EXPECT_FALSE(e->chans[2].no_reads);
    EXPECT_EQ(e->chans[1].ident_count, 0u);
    EXPECT_EQ(e->chans[1].diag_count, 0u);
    EXPECT_GT(e->chans[2].ident_count, 0u);
    b.s->module_range = 0x7u;
    ecuio_modules_seen seen;
    (void)ecuio_take_modules(b.s, e.get(), seen, 0);
    EXPECT_EQ(e->chans[1].module_state, ECUIO_MODULE_STATE_CLOSED);
    EXPECT_EQ(e->chans[2].module_state, ECUIO_MODULE_STATE_OPEN);
    for (int64_t now = 0; now < 2000 * kMs; now += 50 * kMs) {
        EXPECT_EQ(ecuio_engine_due(e.get(), 1, now), ECUIO_ENGINE_NONE);
    }
}

CASE_ROW(all_modules, the_quiet_wakes_the_worker_for_no_session, fixture)
{
    auto e = std::make_unique<ecuio_request_engine>();
    ASSERT_NO_FATAL_FAILURE(engine_talk_test::engine(e.get()));
    ecuio_engine_channel& ch = e->chans[0];
    ch.session_asked = ECUIO_SESSION_EXTENDED;
    ch.session_step = ECUIO_SESSION_STATE_ENTERED;
    e->operation_hold = true;
    e->closing_quiet = true;
    const int64_t now = 3 * ECUIO_ENGINE_KEEPALIVE_US;
    EXPECT_EQ(ecuio_engine_due(e.get(), 0, now), ECUIO_ENGINE_NONE);
    EXPECT_GT(ecuio_engine_next_event_us(e.get(), now), 0);
}

CASE_ROW(all_modules, the_run_clears_the_codes_it_caused_and_names_the_rest,
         fixture)
{
    enum class kind {
        cleared, refused, left, silent, no_consent, own_silent, many, busy,
        stored, torn, gone, faint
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
        {kind::many, "RR", ECUIO_OPERATION_CODE_LEFT, 0,
         left | unread, true,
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
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(static_cast<int>(row.k));
        Bench b;
        b.restart_ms = row.k == kind::own_silent ? 40000 : 0;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        Beside& m = b.beside[0];
        m.sets_again = row.k == kind::left ? 9u : 0u;
        m.answer = [&](const Bytes& q, Answer* a) {
            const bool after = b.s->operation->closing_left_us != 0;
            if ((row.k == kind::silent || row.k == kind::torn) && after &&
                q == kRead) {
                a->frames.assign(row.k == kind::torn, Bytes{0x59, 2, 0xFF, 1});
                return true;
            }
            if (row.k == kind::gone && q == kClear) {
                m.lost = false;
                return true;
            }
            if (q == kClear && (row.k == kind::refused ||
                                (row.k == kind::busy && count_of(m, q) == 1))) {
                a->frames = {
                    Bytes{0x7F, 0x14,
                          row.k == kind::busy ? uint8_t{0x21} : uint8_t{0x31}}};
                return true;
            }
            if ((row.k == kind::many || row.k == kind::stored ||
                 (row.k == kind::faint && m.lost)) &&
                q == kRead && count_of(m, kClear) == 0) {
                a->frames = {row.k == kind::faint
                                 ? Bytes{0x59, 2, 0xFF, 0xC1, 0x21, 0x87, 9,
                                         0xC1, 0x22, 0x87, 0x10}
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
        EXPECT_EQ(heard, row.heard != nullptr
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
            EXPECT_EQ(c.flags, whole) << i;
            EXPECT_EQ(c.status, row.k == kind::faint ? 0x10u : 9u) << i;
        }
        EXPECT_EQ(ecuio_session_get_operation_code(b.s, row.n, &c),
                  ECUIO_ERR_INVALID_ARGUMENT);
    }
}

TEST(SessionOperationTest, AnAllModulesClearReachesEveryModuleInTurn)
{
    CASE_ROWS_RUN(all_modules);
}

} // namespace
