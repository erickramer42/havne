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

const Bytes kClear = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kObdClear = {0x04};
const Bytes kWake = {0x10, 0x01};
const Bytes kRead = {0x19, 0x02, 0xAF};
const Bytes kRoutine = {0x31, 0x01, 0x02, 0x00};
constexpr int64_t kMs = engine_talk_test::kMs;

std::string rx_text(uint32_t i, uint32_t less = 0)
{
    char t[8];
    std::snprintf(t, sizeof t, "%X", 0x608u + 0x10u * i - less);
    return t;
}

std::string ecus_of(uint32_t n, bool no_reads)
{
    std::string out = R"([{"id": "pcm", "rx": "7E8"})";
    for (uint32_t i = 0; i < n; ++i) {
        out += R"(, {"id": "m)" + std::to_string(i) + R"(", "rx": ")" +
               rx_text(i) + R"(", "tx": ")" + rx_text(i, 8) + "\"" +
               (no_reads ? R"(, "reads": false)" : "") + "}";
    }
    return out + "]";
}

conversation_test::Made made_of(uint32_t n, bool no_reads,
                                const std::string& closing, uint32_t settle_ms,
                                const char* functional = nullptr,
                                uint32_t hold_ms = 0)
{
    kernel_test::Kernel k;
    if (functional != nullptr) {
        k.functional = functional;
    }
    k.blob.resize(2000);
    (void)ecuio_sim_kernel_image(k.blob.data(), 2000);
    k.plan_extra =
        R"(, "closing_settle_ms": )" + std::to_string(settle_ms) +
        R"(, "closing": )" + closing +
        (hold_ms == 0 ? std::string()
                      : R"(, "closing_hold_ms": )" + std::to_string(hold_ms));
    conversation_test::Made m = session_operation::made();
    m.ecus = ecus_of(n, no_reads);
    m.operations = k.json();
    m.files_extra = R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(k.blob) + "\"}";
    return m;
}

const char* const kEvery = R"([{"request": "04", "functional": true},)"
                           R"( {"request": "14 FF FF FF", "modules": "all"}])";
const char* const kModules =
    R"([{"request": "14 FF FF FF", "modules": "all"}])";

ecuio_status_t begin(Bench& b)
{
    const ecuio_operation_request_t q = session_operation::request(
        ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR);
    return ecuio_session_operation_start(b.s, &q, b.folder.str().c_str());
}

std::vector<std::string> closing_lines(const ecuio_session_t* s)
{
    std::vector<std::string> out;
    for (uint32_t i = 0; i < s->run_lines.count; ++i) {
        if (std::string(s->run_lines.text[i]).rfind("run closing", 0) == 0) {
            out.emplace_back(s->run_lines.text[i]);
        }
    }
    return out;
}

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
    const int64_t kept = b.s->operation->closing_keep_us;
    return (kept != 0 ? kept : left_at(b)) + 16000 * kMs;
}

int64_t read_back_at(const Beside& m)
{
    return m.heard_at[m.heard.size() - 2];
}

} // namespace

TEST(SessionOperationTest, AnAllModulesClearReachesEveryModuleInTurn)
{
    Bench b;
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
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_STREQ(v.words, "");
    EXPECT_FALSE(b.beside_live_in_silence());
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 35u) << joined(lines);
    EXPECT_EQ(lines[0], "run closing  7E8  19 02 AF  before the clear: no codes");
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
    const auto looked = std::find(b.sent.begin(), b.sent.end(), kRead);
    ASSERT_NE(looked, b.sent.end());
    const int64_t look = b.sent_at[looked - b.sent.begin()];
    EXPECT_GE(look, s3_at(b));
    EXPECT_LT(look, s3_at(b) + 600 * kMs) << "the poll after the S3 floor";
    EXPECT_GT(obd, look);
    const auto own_clear = std::find(b.sent.begin(), b.sent.end(), kClear);
    ASSERT_NE(own_clear, b.sent.end());
    int64_t cleared = b.sent_at[own_clear - b.sent.begin()];
    EXPECT_GE(cleared, obd + 2000 * kMs);
    for (uint32_t i = 0; i < 16; ++i) {
        const Beside& m = b.beside[i];
        EXPECT_EQ(count_of(m, reset), 0u) << i;
        EXPECT_FALSE(m.lost) << i;
        std::vector<Bytes> heard = {kRead, kClear, kRead, kRead};
        if (i == 0) {
            heard.insert(heard.begin() + 1, kClear);
        }
        EXPECT_EQ(m.heard, heard) << i;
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
    const auto own_last = std::find(b.sent.rbegin(), b.sent.rend(), kRead);
    int64_t before = b.sent_at[b.sent.rend() - own_last - 1];
    for (uint32_t i = 0; i < 16; ++i) {
        const Beside& m = b.beside[i];
        EXPECT_GT(read_back_at(m), before) << "read back in turn " << i;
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
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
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
        kModules, "[" + f + "]",
        "[" + f + "," + (kModules + 1),
        R"([{"request": "31 01 02 00"},)" + f + "]"};
    const std::vector<Bytes> none, swept = {kRead, kClear, kRead, kRead};
    for (int row = 0; row < 5; ++row) {
        Bench c;
        c.unsent = [row](const Bytes& q) { return row == 4 && q == kRoutine; };
        c.node.s.kernel.on = true;
        c.beside.resize(1);
        ASSERT_NO_FATAL_FAILURE(
            c.start(row == 0 ? made_of(1, false, closings[row], 0)
                             : made_of(1, false, closings[row], 0, no_burst)));
        ASSERT_EQ(begin(c), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(c.until_ended(20000).end, ECUIO_OPERATION_END_SAVED) << row;
        EXPECT_EQ(c.beside[0].heard,
                  row == 0 ? std::vector<Bytes>{kRead} : row == 4 ? none : swept)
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
        ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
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
        EXPECT_EQ(count_of(m, kWake), 0u) << "the burst's module is left be";
        EXPECT_EQ(b.beside_live_in_silence(), row.own_silent_ms > 16000)
            << row.own_silent_ms;
        if (row.line[0] == '(') {
            EXPECT_TRUE(m.heard.empty()) << "nothing beside a silent module";
            EXPECT_NE(joined(closing_lines(b.s))
                          .find("7E8  10 01  never came back: nothing read or "
                                "cleared: 7E8 608"),
                      std::string::npos)
                << joined(closing_lines(b.s));
            EXPECT_NE(std::string(v.words).find("7E8 never came back"),
                      std::string::npos)
                << v.words;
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
        size_t holds = 0;
        for (size_t i = 0; i < b.sent.size(); ++i) {
            if (hold != 0 && b.sent_at[i] > m.heard_at.back() &&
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
        std::vector<Bytes> heard;
        const char* line;
        const char* words;
    };
    const Bytes none;
    const std::vector<Bytes> clean_once = {kRead, kClear, kRead, kRead};
    const std::vector<Bytes> thrice = {kRead,  kClear, kRead, kClear,
                                       kRead, kClear, kRead};
    const Row rows[] = {
        {1,
         false,
         0,
         0,
         false,
         0,
         none,
         none,
         {kRead, kClear, kRead, kClear, kRead, kRead},
         "clean after 2 clears",
         ""},
        {0,
         true,
         0,
         0,
         false,
         0,
         none,
         none,
         {kRead, kClear, kRead, kRead, kClear, kRead, kRead},
         "clean after 2 clears",
         ""},
        {9, false, 0, 0, false, 0, none, none, thrice, "codes left: U0121-87",
         "the closing: codes left on 608"},
        {9, false, 0, 0, false, 0, four, none, thrice,
         "codes left: U0121-87 U0122-87 U0123-87 and 1 more",
         "the closing: codes left on 608"},
        {0,
         false,
         0x22,
         1,
         false,
         0,
         none,
         none,
         {kRead, kClear, kClear, kRead, kRead},
         "clean after 2 clears",
         ""},
        {0, false, 0x31, 9, false, 0, none, none, clean_once,
         "no codes read back, clear refused 31", ""},
        {0,
         false,
         0,
         0,
         1,
         0,
         none,
         none,
         {kRead, kClear, kClear, kRead, kRead},
         "clean after 1 clear",
         ""},
        {0,
         false,
         0,
         0,
         9,
         0,
         none,
         none,
         {kRead, kClear, kClear, kClear},
         "never answered",
         "the closing: never answered: 608"},
        {0, false, 0, 0, false, 0, none, stale, clean_once,
         "clean after 1 clear", ""},
        {0, false, 0, 0, false, 2, none, none, clean_once,
         "cleared, not read back", "the closing: not read back: 608"},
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
        ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
        EXPECT_STREQ(v.words, row.words) << row.line;
        EXPECT_EQ(m.heard, row.heard) << row.line;
        EXPECT_EQ(line_of(closing_lines(b.s), "608"), row.line);
        for (size_t i = 1; i < m.heard.size(); ++i) {
            const int64_t gap = m.heard_at[i] - m.heard_at[i - 1];
            if (m.heard[i] == kRead) {
                EXPECT_GE(gap, 1000 * kMs) << row.line << " " << i;
            }
            if (m.heard[i] == kClear && m.heard[i - 1] == kClear) {
                EXPECT_GE(gap, 500 * kMs) << row.line << " " << i;
            }
            if (m.heard[i] == kClear && m.heard[i - 1] == kRead) {
                EXPECT_LT(gap, 500 * kMs) << row.line << " " << i;
            }
        }
    }
}

TEST(SessionOperationTest, ASilentModuleEndsAloneAndTheOthersStillReadBack)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(2);
    b.beside[0].lost = true;
    b.beside[0].answer = [](const Bytes&, Answer*) { return true; };
    b.beside[1].lost = true;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(2, false, kModules, 3000)));
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_STREQ(v.words, "the closing: never answered: 608");
    const std::vector<std::string> lines = closing_lines(b.s);
    EXPECT_EQ(line_of(lines, "608"), "never answered");
    EXPECT_EQ(line_of(lines, "618"), "clean after 1 clear");
    EXPECT_EQ(count_of(b.beside[0], kClear), 1u)
        << "no re-ask past the ceiling";
    const Beside& m = b.beside[1];
    EXPECT_EQ(m.heard, (std::vector<Bytes>{kRead, kClear, kRead, kRead}));
    EXPECT_GE(first_at(m, kClear), s3_at(b));
    EXPECT_FALSE(m.lost);
}

TEST(SessionOperationTest, AModulesRefusalOrSilenceStopsNoneOfTheRest)
{
    Bench b;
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
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    const uint8_t held[3] = {0x22, 0xF1, 0x90};
    ecuio_talk_request q;
    q.pdu = held;
    q.len = 3;
    q.echo = 3;
    ASSERT_EQ(ecuio_engine_offer_talk(b.e.get(), 6, q, b.now),
              ecuio_talk_offer::taken)
        << "a talk nobody takes leaves the channel's talk busy";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 17u) << joined(lines);
    EXPECT_NE(joined(lines).find("618  19 02 AF  before the clear: refused 11"),
              std::string::npos);
    EXPECT_EQ(line_of(lines, "608"), "clean after 1 clear");
    EXPECT_EQ(line_of(lines, "618"), "refused 22, not read back");
    EXPECT_EQ(line_of(lines, "628"), "never answered");
    EXPECT_EQ(line_of(lines, "638"), "never answered");
    EXPECT_EQ(count_of(b.beside[3], kClear), 1u);
    EXPECT_EQ(line_of(lines, "648"), "clean after 1 clear");
    EXPECT_EQ(line_of(lines, "658"), "never answered");
    EXPECT_EQ(line_of(lines, "668"), "cleared, not read back");
    EXPECT_STREQ(v.words, "the closing: never answered: 628, 638, 658; not "
                          "read back: 618, 668");
    EXPECT_FALSE(b.beside[4].lost || b.beside[6].lost);
}

TEST(SessionOperationTest, APartWrittenOrUnopenedModuleIsSkippedAlone)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(3);
    for (Beside& m : b.beside) {
        m.no_reads = true;
    }
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(3, true, kModules, 0)));
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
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
    ASSERT_EQ(begin(f), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = f.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_LT(f.now, s3_at(f) + 5000 * kMs) << "no ceiling waited for";
    EXPECT_STREQ(v.words, "the closing: never answered: 608");
    lines = closing_lines(f.s);
    ASSERT_EQ(lines.size(), 4u) << joined(lines);
    EXPECT_NE(joined(lines).find("608  19 02 AF  before the clear: not opened"),
              std::string::npos);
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
    ASSERT_EQ(begin(g), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t w = g.until_ended(20000);
    EXPECT_EQ(w.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_STREQ(w.words, "the closing: not read back: 608");
    EXPECT_EQ(line_of(closing_lines(g.s), "608"), "cleared, not read back")
        << joined(closing_lines(g.s));
    EXPECT_EQ(count_of(g.beside[0], kRead), 1u) << "before the clear alone";
}

TEST(SessionOperationTest, EveryEndClearsTheModules)
{
    for (int row = 0; row < 3; ++row) {
        Bench b;
        b.node.s.kernel.on = true;
        b.beside.resize(2);
        for (Beside& m : b.beside) {
            m.no_reads = true;
            m.lost = true;
        }
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(2, true, kEvery, 5000)));
        ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
        if (row == 1) {
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        if (row == 2) {
            for (int i = 0; i < 20000 && left_at(b) == 0; ++i) {
                b.pass();
            }
            ASSERT_NE(left_at(b), 0);
            (void)ecuio_session_operation_cancel(b.s);
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row == 0   ? ECUIO_OPERATION_END_SAVED
                         : row == 1 ? ECUIO_OPERATION_END_CANCELED
                                    : v.end)
            << row << ": " << v.words;
        for (const Beside& m : b.beside) {
            EXPECT_FALSE(m.lost) << row;
            EXPECT_EQ(count_of(m, kClear), 1u) << row;
            EXPECT_EQ(count_of(m, kRead), row == 0 ? 3u : 2u)
                << "a cancel skips the read before the clear " << row;
        }
    }
}

/* The setup marks a module that reads false: no identification, no
 * diagnostics, and the worker's take leaves it closed whatever reads the
 * table or the probe found; a signal-less module beside it reads as any */
TEST(SessionOperationTest, AModuleThatReadsFalseIsNeitherAskedNorOpened)
{
    Bench b;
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
    bool probe = false;
    bool identify = false;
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

/* A module the hold caught closing (its 10 01 owed) still takes its
 * clear, and the run ends */
TEST(SessionOperationTest, AModuleCaughtClosingStillTakesItsClear)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, false, kModules, 0)));
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_engine_channel& ch = b.e->chans[1];
    ch.module_state = ECUIO_MODULE_STATE_CLOSING;
    ch.session_asked = ECUIO_SESSION_EXTENDED;
    ch.session_step = ECUIO_SESSION_STATE_ENTERED;
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(count_of(b.beside[0], kClear), 1u);
}

/* In the quiet a module in its session is due nothing, and the worker
 * isn't woken for its keep-alive either */
TEST(SessionOperationTest, TheQuietWakesTheWorkerForNoSession)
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
