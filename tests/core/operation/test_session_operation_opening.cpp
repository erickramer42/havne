#include "../case_rows.h"
#include "../plugin/plugin_kernel_support.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {
using engine_talk_test::Bytes;
using engine_talk_test::kMs;
using kernel_test::Kernel;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::conversation_of;
using session_operation::from_default;
using session_operation::kernel_made;
using session_operation::made;
using session_operation::PlanShape;
using session_operation::sim_kernel;
using session_operation::TempStore;

const Bytes kEntry = {0x10, 0x02};
const Bytes kLeave = {0x10, 0x01};
const Bytes kSeed = {0x27, 0x01};

void boot(Bench& b, uint32_t burst, int64_t switch_us)
{
    b.node.s.kernel.on = true;
    b.node.s.boot.on = true;
    b.node.s.boot.burst = burst;
    b.node.s.boot.switch_us = switch_us;
}

size_t first_of(const std::vector<Bytes>& sent, const Bytes& q, size_t from = 0)
{
    for (size_t i = from; i < sent.size(); ++i) {
        if (sent[i] == q) {
            return i;
        }
    }
    return sent.size();
}

size_t count_of(const std::vector<Bytes>& sent, const Bytes& q, size_t from = 0,
                size_t to = SIZE_MAX)
{
    size_t n = 0;
    for (size_t i = from; i < to && i < sent.size(); ++i) {
        n += sent[i] == q ? 1u : 0u;
    }
    return n;
}

size_t last_of(const std::vector<Bytes>& sent, uint8_t service)
{
    size_t at = 0;
    for (size_t i = 0; i < sent.size(); ++i) {
        at = !sent[i].empty() && sent[i][0] == service ? i : at;
    }
    return at;
}

PlanShape programming_plan(const std::string& extra = "")
{
    PlanShape p;
    p.session = "programming";
    p.address = "00080000";
    p.upload = false;
    p.ident = false;
    p.extra = extra;
    return p;
}

CASE_ROWS(programming_run, Bench);

CASE_ROW(programming_run, a_programming_run_takes_the_conversations_session, b)
{
    b.node.s.kernel.on = true;
    ASSERT_NO_FATAL_FAILURE(
        b.start(kernel_made(sim_kernel(R"(, "settle_ms": 3000)"))));
    ASSERT_TRUE(b.node.s.extended);
    const size_t armed = b.sent.size();
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const size_t entry = first_of(b.sent, kEntry, armed);
    ASSERT_LT(entry, b.sent.size());
    const size_t bound = first_of(b.sent, Bytes{0x22, 0xD2, 0x21}, armed) + 1;
    ASSERT_LE(bound, entry) << "its map's identifier is read before the burst";
    EXPECT_EQ(count_of(b.sent, Bytes{0x3E, 0x00}, bound, entry), 0u)
        << "no keep-alive of the conversation's through the settle";
    EXPECT_EQ(count_of(b.sent, Bytes{0x10, 0x03}, bound, entry), 0u);
    EXPECT_EQ(b.count(0x27, armed) - b.count(0x27, entry), 0u);
    EXPECT_EQ(b.count(0x27, entry), 2u) << "the seed and the key, in 02";
    ASSERT_FALSE(b.functional_at.empty());
    EXPECT_GE(b.sent_at[entry] - b.functional_at[0], 3000 * kMs)
        << "the settle a floor";
}

CASE_ROW(programming_run, the_entry_is_sent_again_until_the_module_answers,
         fixture)
{
    const struct {
        const char* extra;
        uint32_t end;
        size_t entries_least;
        size_t entries_most;
    } rows[] = {
        {"", ECUIO_OPERATION_END_NO_ANSWER, 1, 1},
        {R"(, "entry_wait_ms": 1000)", ECUIO_OPERATION_END_SAVED, 2, 4},
        {R"(, "settle_ms": 250)", ECUIO_OPERATION_END_SAVED, 1, 1},
    };
    for (const auto& row : rows) {
        Bench b;
        boot(b, 1, 200 * kMs);
        ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(sim_kernel(row.extra))));
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, row.end) << row.extra << ": " << v.words;
        const size_t entries = count_of(b.sent, kEntry);
        EXPECT_GE(entries, row.entries_least) << row.extra;
        EXPECT_LE(entries, row.entries_most) << row.extra;
        const size_t entry = first_of(b.sent, kEntry);
        ASSERT_LT(entry, b.sent.size());
        EXPECT_LT(first_of(b.sent, kLeave, entry), b.sent.size())
            << row.extra << ": the leave goes whatever the end";
        for (size_t i = entry + 1; i < b.sent.size(); ++i) {
            if (b.sent[i] == kEntry) {
                EXPECT_GE(b.sent_at[i] - b.sent_at[i - 1], ECUIO_ENGINE_WAIT_US)
                    << "again once its wait ran out";
            }
        }
    }
    Bench b;
    b.node.s.kernel.on = true;
    b.node.s.boot.entry_unanswered = 2;
    ASSERT_NO_FATAL_FAILURE(
        b.start(kernel_made(sim_kernel(R"(, "entry_wait_ms": 1000)"))));
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(count_of(b.sent, kEntry), 3u) << "two unanswered, then the 50 02";
}

CASE_ROW(programming_run, a_burst_switches_a_module_that_wants_one, fixture)
{
    const struct {
        const char* functional;
        uint32_t end;
    } rows[] = {
        {R"([{"request": "10 82"}])", ECUIO_OPERATION_END_REFUSED},
        {R"([{"request": "10 82", "every_ms": 5, "for_ms": 400}])",
         ECUIO_OPERATION_END_SAVED},
    };
    for (const auto& row : rows) {
        Kernel k = sim_kernel();
        k.functional = row.functional;
        Bench b;
        boot(b, 10, 0);
        ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(k)));
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, row.end) << row.functional << ": " << v.words;
        size_t quieters = 0;
        for (const auto& f : b.functional) {
            quieters += f.second == Bytes{0x10, 0x82} ? 1u : 0u;
        }
        ASSERT_GE(quieters, 1u);
        if (row.end == ECUIO_OPERATION_END_SAVED) {
            EXPECT_GE(quieters, 10u);
            const int64_t span =
                b.functional_at[quieters - 1] - b.functional_at[0];
            EXPECT_LT(span, 400 * kMs) << "the burst stops at its for_ms";
            EXPECT_GT(span, 300 * kMs);
        } else {
            EXPECT_EQ(quieters, 1u);
            EXPECT_EQ(v.nrc, 0x22);
        }
        const size_t entry = first_of(b.sent, kEntry);
        ASSERT_LT(entry, b.sent.size());
        EXPECT_GE(b.sent_at[entry], b.functional_at[quieters - 1])
            << "the entry after the last of the burst";
    }
}

CASE_ROW(programming_run, a_pending_answer_is_waited_for_the_modules_p2_star,
         fixture)
{
    const struct {
        uint8_t star_hi;
        uint8_t star_lo;
        uint32_t end;
    } rows[] = {
        {0x01, 0xF4, ECUIO_OPERATION_END_NO_ANSWER},
        {0x03, 0x20, ECUIO_OPERATION_END_SAVED},
    };
    for (const auto& row : rows) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start(from_default(programming_plan())));
        b.script = [&](const Bytes& q, size_t, Answer* a) {
            if (q == kEntry) {
                (void)b.node.ask(q);
                a->frames = {
                    {0x50, 0x02, 0x00, 0x32, row.star_hi, row.star_lo}};
                return true;
            }
            if (q[0] == 0x23) {
                a->frames = {sim_memory_test::nrc(0x23, 0x78), b.node.ask(q)};
                a->pending_us = 6000 * kMs;
                a->timed = true;
                b.node.s.heard_us = b.now + a->pending_us;
                return true;
            }
            return false;
        };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row.end)
            << static_cast<int>(row.star_hi) << ": " << v.words;
    }
}

TEST(SessionOperationTest, ThePausesAreFloorsBeforeTheSeedAndTheFirstStep)
{
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(from_default(programming_plan(
        R"("unlock_pause_ms": 350, "step_pause_ms": 340, )"))));
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const size_t entry = first_of(b.sent, kEntry);
    const size_t seed = first_of(b.sent, kSeed, entry);
    ASSERT_LT(seed + 2, b.sent.size());
    const size_t key = seed + 1;
    ASSERT_EQ(b.sent[key][0], 0x27);
    ASSERT_EQ(b.sent[key][1], 0x02);
    const size_t step = key + 1;
    ASSERT_EQ(b.sent[step][0], 0x23) << "the first step after the key";
    const struct {
        int64_t gap;
        int64_t pause;
    } gaps[] = {{b.sent_at[seed] - b.sent_at[entry], 350 * kMs},
                {b.sent_at[step] - b.sent_at[key], 340 * kMs}};
    for (const auto& g : gaps) {
        EXPECT_GE(g.gap, g.pause);
        EXPECT_LT(g.gap, g.pause + 4 * ECUIO_ENGINE_GAP_US);
    }

    Bench c;
    ASSERT_NO_FATAL_FAILURE(
        c.start(from_default(programming_plan(R"("step_pause_ms": 5000, )"))));
    size_t canceled_at = 0;
    c.while_out = [&canceled_at](Bench& bench) {
        if (bench.count(0x27) >= 2 && canceled_at == 0 &&
            bench.sent.back() == Bytes{0x3E, 0x00}) {
            canceled_at = bench.sent.size() - 1;
            EXPECT_EQ(ecuio_session_operation_cancel(bench.s), ECUIO_OK);
        }
    };
    ASSERT_EQ(c.begin(), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(c.until_ended(20000).end, ECUIO_OPERATION_END_CANCELED);
    ASSERT_NE(canceled_at, 0u) << "a keep-alive went inside the pause";
    const size_t left = first_of(c.sent, kLeave, canceled_at);
    ASSERT_LT(left, c.sent.size());
    EXPECT_LT(c.sent_at[left] - c.sent_at[canceled_at], 1000 * kMs)
        << "a cancel ends the pause at once";
}

TEST(SessionOperationTest, ASeedAnsweredDelayIsAskedAgainUnderOneMark)
{
    const struct {
        const char* what;
        uint32_t retry_ms;
        uint32_t seed_delay;
        int64_t early_us;
        uint32_t end;
        size_t seeds;
        uint8_t flip;
        uint8_t nrc;
        bool no_delay;
        int64_t gap_least;
    } rows[] = {
        {"delayed", 3000, 1, 0, ECUIO_OPERATION_END_SAVED, 2, 0, 0, false, 0},
        {"too early", 3000, 0, 300 * kMs, ECUIO_OPERATION_END_SAVED, 2, 0, 0,
         false, 0},
        {"the module's delay outlasts retry_ms", 500, 1, 0,
         ECUIO_OPERATION_END_SAVED, 2, 0, 0, false, 1000 * kMs},
        {"delayed twice", 500, 2, 0, ECUIO_OPERATION_END_UNLOCK_REFUSED, 2, 0,
         0x37, false, 0},
        {"retried, then a wrong key", 3000, 1, 0,
         ECUIO_OPERATION_END_UNLOCK_REFUSED, 2, 1, 0x35, false, 0},
        {"no delay of its own: P2*", 8000, 1, 0, ECUIO_OPERATION_END_SAVED, 2,
         0, 0, true, 5000 * kMs},
    };
    for (const auto& row : rows) {
        TempStore file("session_operation_seed_retry.json");
        Bench b;
        const std::string retry =
            "\"retry_ms\": " + std::to_string(row.retry_ms) + ", ";
        if (row.early_us != 0) {
            boot(b, 1, 0);
            b.node.s.boot.early_us = row.early_us;
            ASSERT_NO_FATAL_FAILURE(
                b.start(kernel_made(sim_kernel(", \"retry_ms\": " +
                                               std::to_string(row.retry_ms))),
                        ECUIO_ENGINE_PDU_MAX, file.path.c_str()));
        } else {
            ASSERT_NO_FATAL_FAILURE(
                b.start(from_default(programming_plan(retry), row.flip),
                        ECUIO_ENGINE_PDU_MAX, file.path.c_str()));
        }
        b.node.s.boot.seed_delay = row.seed_delay;
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        if (row.no_delay) {
            ecuio_security::module_access& a =
                ecuio_bound_channel_of(b.s, 0)->conversation.access;
            a.levels[ecuio_security::find_level(a, 0x01)].delay_us = 0;
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row.end) << row.what << ": " << v.words;
        EXPECT_EQ(count_of(b.sent, kSeed), row.seeds) << row.what;
        const size_t one = first_of(b.sent, kSeed);
        const size_t two = first_of(b.sent, kSeed, one + 1);
        if (row.gap_least != 0 && two < b.sent.size()) {
            EXPECT_GE(b.sent_at[two] - b.sent_at[one], row.gap_least)
                << row.what;
        }
        b.passes(4);
        EXPECT_EQ(ecuio_bound_channel_of(b.s, 0)->box.posted.load(), 1u)
            << row.what << ": the retries settle once, under one mark";
        uint32_t wait_ms = 0;
        const ecuio_status_t again = ecuio_session_security_unlock(
            b.s, 0, 0x01, conversation_of(b.s).generation, &wait_ms);
        EXPECT_TRUE(again == ECUIO_OK || again == ECUIO_ERR_TOO_SOON)
            << row.what << ": " << ecuio_last_error_detail();
        EXPECT_EQ(conversation_of(b.s).failed, row.flip != 0 ? 1u : 0u)
            << row.what;
        if (row.end != ECUIO_OPERATION_END_SAVED) {
            EXPECT_EQ(v.nrc, row.nrc) << row.what;
        }
    }
}

CASE_ROW(programming_run, a_run_stopped_with_its_seed_out_settles_the_mark_once,
         fixture)
{
    TempStore file("session_operation_seed_out.json");
    Bench b;
    ASSERT_NO_FATAL_FAILURE(
        b.start(from_default(programming_plan(R"("retry_ms": 3000, )")),
                ECUIO_ENGINE_PDU_MAX, file.path.c_str()));
    b.node.s.boot.seed_delay = 1;
    b.while_out = [](Bench& bench) {
        if (bench.sent.back() == kSeed) {
            EXPECT_EQ(ecuio_session_operation_cancel(bench.s), ECUIO_OK);
        }
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    b.passes(4);
    const ecuio_bound_channel* bound = ecuio_bound_channel_of(b.s, 0);
    EXPECT_FALSE(bound->hold_settle);
    EXPECT_EQ(bound->box.posted.load(), 1u) << "no mark left pending";
}

CASE_ROWS(busy_answer, Bench);

CASE_ROW(busy_answer, a_busy_answer_is_waited_out_and_sent_again, fixture)
{
    const struct {
        const char* extra;
        uint32_t end;
        size_t downloads;
    } rows[] = {
        {"", ECUIO_OPERATION_END_SAVED, 3},
        {R"(, "retry_ms": 25)", ECUIO_OPERATION_END_REFUSED, 2},
    };
    for (const auto& row : rows) {
        Bench b;
        b.node.s.kernel.on = true;
        ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(sim_kernel(row.extra))));
        b.node.s.boot.busy = 2;
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, row.end) << row.extra << ": " << v.words;
        EXPECT_EQ(b.count(0x34), row.downloads) << row.extra;
        if (row.end != ECUIO_OPERATION_END_SAVED) {
            EXPECT_EQ(v.nrc, 0x21);
        }
    }
}

CASE_ROW(busy_answer, each_busy_answer_has_its_own_ceiling, b)
{
    b.node.s.kernel.on = true;
    ASSERT_NO_FATAL_FAILURE(
        b.start(kernel_made(sim_kernel(R"(, "retry_ms": 50)"))));
    bool download = false;
    bool block = false;
    b.script = [&](const Bytes& q, size_t, Answer* a) {
        const bool first = q[0] == 0x34 && !download;
        const bool second = q[0] == 0x36 && q[1] == 0x02 && !block;
        download = download || first;
        block = block || second;
        if (first || second) {
            a->frames = {sim_memory_test::nrc(q[0], 0x21)};
            return true;
        }
        return false;
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    size_t at = b.sent.size();
    for (size_t i = 0; i < b.sent.size(); ++i) {
        at = at == b.sent.size() && b.sent[i].size() > 1 &&
                     b.sent[i][0] == 0x36 && b.sent[i][1] == 0x02
                 ? i
                 : at;
    }
    ASSERT_LT(at + 1, b.sent.size());
    EXPECT_EQ(b.sent[at + 1], b.sent[at]) << "the block again as it was";
    size_t first = 0;
    while (first < b.sent.size() && b.sent[first][0] != 0x34) {
        ++first;
    }
    EXPECT_GT(b.sent_at[at] - b.sent_at[first], 50 * kMs)
        << "the second busy answer past one ceiling from the first";
}

CASE_ROW(busy_answer, a_cancel_in_the_busy_gap_sends_nothing_again, b)
{
    b.node.s.kernel.on = true;
    ASSERT_NO_FATAL_FAILURE(b.start(kernel_made(sim_kernel(""))));
    b.script = [](const Bytes& q, size_t, Answer* a) {
        if (q[0] == 0x34) {
            a->frames = {sim_memory_test::nrc(q[0], 0x21)};
            return true;
        }
        return false;
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    for (int i = 0; i < 4000 && !b.s->operation->resend; ++i) {
        b.pass();
    }
    ASSERT_TRUE(b.s->operation->resend) << "the busy gap began";
    EXPECT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    EXPECT_EQ(b.count(0x34), 1u) << "the busy request is never sent again";
}

CASE_ROW(busy_answer, a_conversations_poll_due_at_the_start_never_goes, b)
{
    session_operation::GuestShape g;
    g.polls = true;
    ASSERT_NO_FATAL_FAILURE(b.start(made(g, PlanShape{})));
    const Bytes poll = {0x22, 0xD2, 0x10};
    ASSERT_GT(count_of(b.sent, poll), 0u) << "the guest polls before the run";
    b.now += ECUIO_CONVERSATION_POLL_US;
    const size_t armed = b.sent.size();
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(count_of(b.sent, poll, armed, last_of(b.sent, 0x37) + 1), 0u)
        << "none while the run holds the module";
}

TEST(SessionOperationTest, AKeyPastItsWindowAsksItsSeedAgainOnce)
{
    const struct {
        const char* what;
        bool after_offer;
        int stalls;
        uint32_t end;
        size_t keys;
    } rows[] = {
        {"stalled with the key offered", true, 1, ECUIO_OPERATION_END_SAVED, 1},
        {"stalled before the key's offer", false, 1, ECUIO_OPERATION_END_SAVED,
         1},
        {"stalled twice", true, 2, ECUIO_OPERATION_END_UNLOCK_REFUSED, 0},
    };
    for (const auto& row : rows) {
        TempStore file("session_operation_key_late.json");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            b.start(made(), ECUIO_ENGINE_PDU_MAX, file.path.c_str()));
        int left = row.stalls;
        const auto stall = [&left](Bench& x) {
            const ecuio_key_window& w = x.e->chans[0].key;
            if (left > 0 && w.until_us != 0) {
                --left;
                x.now = w.until_us + 10 * kMs;
            }
        };
        const auto key_waits = [](const Bench& x) {
            return ecuio_talk_key_waits(x.e->chans[0].talk);
        };
        b.after_answer = [&](Bench& x) {
            if (!row.after_offer && !x.sent.empty() && x.sent.back() == kSeed) {
                stall(x);
            }
        };
        b.each_pass = [&](Bench& x) {
            if (row.after_offer && key_waits(x)) {
                stall(x);
            }
        };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, row.end) << row.what << ": " << v.words;
        EXPECT_EQ(left, 0) << row.what;
        EXPECT_EQ(count_of(b.sent, kSeed), 2u) << row.what;
        size_t keys = 0;
        for (const Bytes& q : b.sent) {
            keys += q.size() > 2 && q[0] == 0x27 && q[1] == 0x02 ? 1u : 0u;
        }
        EXPECT_EQ(keys, row.keys) << row.what;
        b.passes(4);
        EXPECT_EQ(ecuio_bound_channel_of(b.s, 0)->box.posted.load(), 1u)
            << row.what << ": the late key settles once, under one mark";
        EXPECT_EQ(conversation_of(b.s).failed, 0u) << row.what;
    }
}

TEST(SessionOperationTest, AKeyWindowClosedByALossNeverAsksItsSeedAgain)
{
    for (const bool session : {true, false}) {
        const char* what = session ? "session lost" : "link lost";
        TempStore file("session_operation_key_lost.json");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            b.start(made(), ECUIO_ENGINE_PDU_MAX, file.path.c_str()));
        bool closed = false;
        b.each_pass = [&](Bench& x) {
            if (!closed && ecuio_talk_key_waits(x.e->chans[0].talk)) {
                closed = true;
                if (session) {
                    ecuio_engine_session_step(x.e->chans[0],
                                              ECUIO_SESSION_STATE_ENTERING);
                } else {
                    ecuio_engine_key_windows_end(x.e.get());
                }
            }
        };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_TRUE(closed) << what;
        EXPECT_EQ(count_of(b.sent, kSeed), 1u) << what << ": " << v.words;
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_UNLOCK_REFUSED)
            << what << ": " << v.words;
    }
}

TEST(SessionOperationTest, EachBusyAnswerHasItsOwnCeiling)
{
    CASE_ROWS_RUN(busy_answer);
}

CASE_ROW(programming_run, an_extended_session_lost_mid_run_ends_it, b)
{
    PlanShape plan;
    plan.upload = false;
    ASSERT_NO_FATAL_FAILURE(b.start(made({}, plan)));
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    b.until_phase(ECUIO_OPERATION_PHASE_READING);
    const size_t lost = b.sent.size();
    ecuio_engine_session_step(b.e->chans[0], ECUIO_SESSION_STATE_ENTERING);
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SESSION_LOST) << v.words;
    EXPECT_EQ(count_of(b.sent, Bytes{0x10, 0x03}, lost, last_of(b.sent, 0x23)),
              0u)
        << "none while the run holds the module";
}

TEST(SessionOperationTest, AProgrammingRunTakesTheConversationsSession)
{
    CASE_ROWS_RUN(programming_run);
}
} // namespace
