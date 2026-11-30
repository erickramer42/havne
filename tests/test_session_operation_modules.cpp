#include "plugin_kernel_support.h"
#include "session_operation_support.h"

#include "../core/src/request_setup.h"

#include <gtest/gtest.h>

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

const Bytes kClear = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kObdClear = {0x04};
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
                                const std::string& closing, uint32_t settle_ms)
{
    kernel_test::Kernel k;
    k.blob.resize(2000);
    (void)ecuio_sim_kernel_image(k.blob.data(), 2000);
    k.plan_extra = R"(, "closing_settle_ms": )" + std::to_string(settle_ms) +
                   R"(, "closing": )" + closing;
    conversation_test::Made m = session_operation::made();
    m.ecus = ecus_of(n, no_reads);
    m.operations = k.json();
    m.files_extra = R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(k.blob) + "\"}";
    return m;
}

const char* const kEvery = R"([{"request": "04", "functional": true},)"
                           R"( {"request": "14 FF FF FF", "modules": "all"}])";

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
        const std::string line = s->run_lines.text[i];
        if (line.rfind("run closing", 0) == 0) {
            out.push_back(line);
        }
    }
    return out;
}

size_t at_of(const std::vector<Bytes>& sent, const Bytes& q)
{
    for (size_t i = 0; i < sent.size(); ++i) {
        if (sent[i] == q) {
            return i;
        }
    }
    return sent.size();
}

std::string joined(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& l : lines) {
        out += l + '\n';
    }
    return out;
}

int64_t settle_from(const Bench& b, size_t own)
{
    int64_t at = 0;
    for (size_t i = 0; i < b.functional.size(); ++i) {
        if (b.functional[i].second == Bytes{0x3E, 0x80}) {
            at = b.functional_at[i];
        }
    }
    return at != 0 ? at : b.sent_at[own - 1];
}

} // namespace

/* Sixteen modules that are never read, more than the filters: nothing
 * reaches them before the closing; the burst leaves each its lost code,
 * and the close, after its settle and the functional 04, clears each in
 * turn, the visits freeing the filters, the run's own module first */
TEST(SessionOperationTest, AnAllModulesClearReachesEveryModuleInTurn)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(16);
    for (Beside& m : b.beside) {
        m.no_reads = true;
    }
    b.filters = 4;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(16, true, kEvery, 3000)));
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const size_t own = at_of(b.sent, kClear);
    ASSERT_LT(own, b.sent.size());
    ASSERT_GT(own, 0u);
    EXPECT_GE(b.sent_at[own] - settle_from(b, own), 3000 * kMs) << "the settle";
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 18u) << joined(lines);
    EXPECT_EQ(lines[0], "run closing  7E8  04  sent to every module");
    EXPECT_EQ(lines[1].rfind("run closing  7E8  14 FF FF FF  ", 0), 0u);
    for (uint32_t i = 0; i < 16; ++i) {
        const Beside& m = b.beside[i];
        EXPECT_FALSE(m.lost) << i;
        ASSERT_EQ(m.heard.size(), 1u) << i << ": nothing but the clear";
        EXPECT_EQ(m.heard[0], kClear) << i;
        EXPECT_GE(m.heard_at[0], b.sent_at[own]) << i;
        EXPECT_EQ(lines[2 + i],
                  "run closing  " + rx_text(i) + "  14 FF FF FF  answered");
    }
}

/* From the leave to the first clear nothing goes on any channel: no
 * keep-alive and no entry for a module in its session, past S3 too; the
 * 04 waits out the settle */
TEST(SessionOperationTest, NothingGoesBetweenTheLeaveAndTheClears)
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
    const size_t own = at_of(b.sent, kClear);
    ASSERT_LT(own, b.sent.size());
    const Bytes leave = b.sent[own - 1];
    EXPECT_TRUE(leave == (Bytes{0x10, 0x01}) || leave == (Bytes{0x11, 0x01}));
    const int64_t left = b.sent_at[own - 1];
    for (size_t i = 0; i < b.functional.size(); ++i) {
        if (b.functional_at[i] > left) {
            EXPECT_EQ(b.functional[i].second, kObdClear) << i;
            EXPECT_GE(b.functional_at[i] - settle_from(b, own), 6000 * kMs);
        }
    }
    for (const Beside& m : b.beside) {
        for (size_t i = 0; i < m.heard.size(); ++i) {
            EXPECT_TRUE(m.heard_at[i] <= left ||
                        m.heard_at[i] >= b.sent_at[own])
                << "a request in the settle";
        }
    }
}

/* A module's 78 is waited out, a refusal, a silence and an unsent clear
 * are logged, and none stops the modules after it */
TEST(SessionOperationTest, AModulesRefusalOrSilenceStopsNoneOfTheRest)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(7);
    b.beside[0].answer = [](const Bytes&, Answer* a) {
        a->frames = {Bytes{0x7F, 0x14, 0x78}, Bytes{0x54}};
        a->pending_us = 400 * kMs;
        return true;
    };
    b.beside[1].answer = [](const Bytes&, Answer* a) {
        a->frames = {Bytes{0x7F, 0x14, 0x22}};
        return true;
    };
    b.beside[2].answer = [](const Bytes&, Answer*) { return true; };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(7, true, kEvery, 0)));
    for (size_t i = 0; i < b.beside.size(); ++i) {
        b.e->chans[i + 1].no_reads = true;
    }
    b.unsent = [&b](const Bytes& q) {
        return q == kClear && b.beside[3].heard.size() == 0 &&
               !b.beside[2].heard.empty();
    };
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    const uint8_t held[3] = {0x22, 0xF1, 0x90};
    ecuio_talk_request q;
    q.pdu = held;
    q.len = 3;
    q.echo = 3;
    ASSERT_EQ(ecuio_engine_offer_talk(b.e.get(), 6, q, b.now),
              ecuio_talk_offer::taken)
        << "a talk nobody takes leaves the channel's talk busy";
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 9u) << joined(lines);
    EXPECT_EQ(lines[2], "run closing  608  14 FF FF FF  answered");
    EXPECT_EQ(lines[3], "run closing  618  14 FF FF FF  refused 22");
    EXPECT_EQ(lines[4], "run closing  628  14 FF FF FF  unanswered");
    EXPECT_EQ(lines[5], "run closing  638  14 FF FF FF  unsent");
    EXPECT_EQ(lines[6], "run closing  648  14 FF FF FF  answered");
    EXPECT_EQ(lines[7], "run closing  658  14 FF FF FF  unsent");
    EXPECT_EQ(lines[8], "run closing  668  14 FF FF FF  answered");
    EXPECT_FALSE(b.beside[4].lost || b.beside[6].lost);
}

/* A part-written module is skipped, the others still cleared; a module
 * no filter can open is logged so */
TEST(SessionOperationTest, APartWrittenOrUnopenedModuleIsSkippedAlone)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(3);
    for (Beside& m : b.beside) {
        m.no_reads = true;
    }
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(
        3, true, R"([{"request": "14 FF FF FF", "modules": "all"}])", 0)));
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    b.e->chans[2].part_written = true;
    b.s->part_written.fetch_or(1u << 2);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 4u) << joined(lines);
    EXPECT_EQ(lines[1], "run closing  608  14 FF FF FF  answered");
    EXPECT_EQ(lines[2], "run closing  618  14 FF FF FF  skipped: the module "
                        "was left part-written");
    EXPECT_EQ(lines[3], "run closing  628  14 FF FF FF  answered");
    EXPECT_TRUE(b.beside[1].heard.empty());
    EXPECT_FALSE(b.beside[0].lost || b.beside[2].lost);

    Bench f;
    f.node.s.kernel.on = true;
    f.beside.resize(1);
    f.beside[0].no_reads = true;
    f.filters = 1;
    ASSERT_NO_FATAL_FAILURE(f.start(made_of(
        1, true, R"([{"request": "14 FF FF FF", "modules": "all"}])", 0)));
    ASSERT_EQ(begin(f), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(f.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    lines = closing_lines(f.s);
    ASSERT_EQ(lines.size(), 2u) << joined(lines);
    EXPECT_EQ(lines[1], "run closing  608  14 FF FF FF  skipped: it couldn't "
                        "be opened for the clear");
    EXPECT_TRUE(f.beside[0].heard.empty());
}

/* Every end settles and clears the modules: a saved run, a cancel at
 * the start and a cancel in the settle */
TEST(SessionOperationTest, EveryEndSettlesAndClearsTheModules)
{
    for (int row = 0; row < 3; ++row) {
        Bench b;
        b.node.s.kernel.on = true;
        b.beside.resize(2);
        for (Beside& m : b.beside) {
            m.no_reads = true;
            m.lost = true;
        }
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(2, true, kEvery, 2000)));
        ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
        if (row == 1) {
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        if (row == 2) {
            for (int i = 0; i < 20000 && b.s->operation->closing_left_us == 0;
                 ++i) {
                b.pass();
            }
            ASSERT_NE(b.s->operation->closing_left_us, 0);
            (void)ecuio_session_operation_cancel(b.s);
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row == 0   ? ECUIO_OPERATION_END_SAVED
                         : row == 1 ? ECUIO_OPERATION_END_CANCELED
                                    : v.end)
            << row << ": " << v.words;
        for (const Beside& m : b.beside) {
            EXPECT_FALSE(m.lost) << row;
            ASSERT_FALSE(m.heard.empty()) << row;
            EXPECT_EQ(m.heard.back(), kClear) << row;
        }
        const size_t own = at_of(b.sent, kClear);
        ASSERT_LT(own, b.sent.size()) << row;
        EXPECT_GE(b.sent_at[own] - settle_from(b, own), 2000 * kMs) << row;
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
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(
        1, false, R"([{"request": "14 FF FF FF", "modules": "all"}])", 0)));
    ASSERT_EQ(begin(b), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_engine_channel& ch = b.e->chans[1];
    ch.module_state = ECUIO_MODULE_STATE_CLOSING;
    ch.session_asked = ECUIO_SESSION_EXTENDED;
    ch.session_step = ECUIO_SESSION_STATE_ENTERED;
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    ASSERT_FALSE(b.beside[0].heard.empty());
    EXPECT_EQ(b.beside[0].heard.back(), kClear);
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
