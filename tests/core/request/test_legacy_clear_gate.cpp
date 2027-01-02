#include "test_obd2_support.h"

#include "clears_support.h"
#include "request/request_setup.h"
#include "transports/elm327_legacy.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {
std::string typed_of(const Bytes& q)
{
    char cmd[32] = {};
    (void)elm327_format_request(q.data(), q.size(), 0, cmd, sizeof cmd);
    return cmd;
}

bool sends(const Clears& m, uint32_t c, int32_t r, const std::string& cmd)
{
    return elm327_legacy_sends(&m.e, c, r, cmd.c_str());
}

ecuio_engine_channel& at_the_clears_four(Clears& m)
{
    ecuio_engine_channel& ch = m.e.chans[0];
    ch.once = ecuio_request{};
    ch.once.len = 1;
    ch.once.bytes[0] = 0x04;
    ch.clearing = true;
    ch.clear_step = ECUIO_CLEAR_STEP_CLEAR;
    ch.clear_service = ECUIO_CLEAR_SERVICE;
    ch.judge_step = ECUIO_CLEAR_STEP_NONE;
    ch.talk.out = false;
    return ch;
}

TEST(LegacyClearGateTest, OnlyTheClearsOwnFourPassesALegacyBus)
{
    auto m = std::make_unique<Clears>();
    ASSERT_NO_FATAL_FAILURE(m->make(1));
    EXPECT_FALSE(sends(*m, 0, ECUIO_ENGINE_ONCE, "04\r")) << "no clear running";
    EXPECT_FALSE(sends(*m, 0, 0, "04\r")) << "a table row";
    EXPECT_TRUE(sends(*m, 0, 0, "050101\r")) << "an oxygen sensor test";
    EXPECT_TRUE(sends(*m, 0, 0, "0600\r")) << "a monitor test";
    struct Seen {
        Bytes q;
        bool passed;
    };
    std::vector<Seen> seen;
    bool wider = false;
    Clears& k = *m;
    k.respond = [&](uint32_t c, const Bytes& q) {
        const int32_t r = k.sent.back().once ? ECUIO_ENGINE_ONCE : 0;
        seen.push_back({q, sends(k, c, r, typed_of(q))});
        if (q == kClear) {
            wider = sends(k, c, r, "0400\r") || sends(k, c, r, "14FFFFFF\r") ||
                    sends(k, c, 0, "04\r");
        }
        return Clears::answer(q);
    };
    ASSERT_TRUE(m->request({0}, ECUIO_CLEAR_ALLOW_RUNNING));
    m->until(m->now + 3000 * kMs);
    ASSERT_EQ(m->clear_of(0), ECUIO_CLEAR_CLEARED);
    size_t fours = 0;
    for (const Seen& s : seen) {
        SCOPED_TRACE(typed_of(s.q));
        EXPECT_TRUE(s.passed) << "the clear's 04 and the reads around it";
        fours += s.q == kClear ? 1 : 0;
    }
    EXPECT_EQ(fours, 1u);
    EXPECT_GE(m->senders(kRpm).size(), 1u);
    EXPECT_EQ(m->senders(kSpeed).size(), 1u);
    EXPECT_FALSE(wider) << "only 04 alone, only as the clear's one-shot";
    EXPECT_FALSE(sends(*m, 0, ECUIO_ENGINE_ONCE, "04\r"))
        << "the clear has settled";
    size_t fourteens = 0;
    bool fourteen_passed = false;
    k.respond = [&](uint32_t c, const Bytes& q) {
        if (k.sent.back().once && q == kAll) {
            ++fourteens;
            fourteen_passed = fourteen_passed ||
                              sends(k, c, ECUIO_ENGINE_ONCE, typed_of(q)) ||
                              sends(k, c, ECUIO_ENGINE_ONCE, "04\r");
        }
        return Clears::answer(q);
    };
    m->read_codes({0});
    ASSERT_TRUE(m->own({0}));
    m->until(m->now + 3000 * kMs);
    EXPECT_EQ(m->codes(0).clear, ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(fourteens, 1u) << "an accepted module clear's 14 is the one-shot";
    EXPECT_FALSE(fourteen_passed)
        << "neither its 14 nor a 04 is typed on a legacy bus";
}

TEST(LegacyClearGateTest, TheJudgmentsStepsDoNotPassAFour)
{
    auto m = std::make_unique<Clears>();
    ASSERT_NO_FATAL_FAILURE(m->make(1));
    size_t judged = 0;
    bool passed = false;
    Clears& k = *m;
    k.respond = [&](uint32_t c, const Bytes& q) {
        if (k.sent.back().once && (q == kRpm || q == kSpeed)) {
            ++judged;
            passed = passed || sends(k, c, ECUIO_ENGINE_ONCE, "04\r");
            EXPECT_TRUE(sends(k, c, ECUIO_ENGINE_ONCE, typed_of(q)));
        }
        return Clears::answer(q);
    };
    ASSERT_TRUE(m->request({0}, ECUIO_CLEAR_ALLOW_RUNNING));
    m->until(m->now + 3000 * kMs);
    EXPECT_GE(judged, 2u) << "01 0C and 01 0D as the clear's one-shot";
    EXPECT_FALSE(passed);
    ecuio_engine_channel& ch = at_the_clears_four(*m);
    ASSERT_TRUE(sends(*m, 0, ECUIO_ENGINE_ONCE, "04\r")) << "past the judgment";
    for (const uint8_t step :
         {ECUIO_CLEAR_STEP_SPEED, ECUIO_CLEAR_STEP_VEHICLE}) {
        ch.judge_step = step;
        EXPECT_FALSE(sends(*m, 0, ECUIO_ENGINE_ONCE, "04\r"))
            << "a {04} one-shot while judging at step " << int{step};
    }
}

TEST(LegacyClearGateTest, APlainFourTalkNeverPassesALegacyBus)
{
    auto m = std::make_unique<Clears>();
    ASSERT_NO_FATAL_FAILURE(m->make(1));
    const uint8_t four[1] = {0x04};
    ecuio_talk_request t;
    t.pdu = four;
    t.len = 1;
    t.echo = 1;
    t.kind = ecuio_talk_kind::plain;
    EXPECT_EQ(ecuio_engine_offer_talk(&m->e, 0, t, m->now),
              ecuio_talk_offer::refused)
        << "a plugin's plain 04 stops at the engine's door";
    t.kind = ecuio_talk_kind::closing;
    ASSERT_EQ(ecuio_engine_offer_talk(&m->e, 0, t, m->now),
              ecuio_talk_offer::taken)
        << "a plan's closing step is the one talk that carries a 04";
    bool out = false;
    bool passed = false;
    Clears& k = *m;
    k.respond = [&](uint32_t c, const Bytes& q) {
        if (k.e.chans[c].talk.out) {
            out = true;
            passed = passed || sends(k, c, ECUIO_ENGINE_ONCE, typed_of(q));
        }
        return Clears::answer(q);
    };
    m->until(m->now + 2000 * kMs);
    EXPECT_TRUE(out) << "the talk went out";
    EXPECT_FALSE(passed) << "a plain 04 is never typed on a legacy bus";
    ecuio_engine_channel& ch = at_the_clears_four(*m);
    ASSERT_TRUE(sends(*m, 0, ECUIO_ENGINE_ONCE, "04\r")) << "the clear's own";
    ch.talk.out = true;
    EXPECT_FALSE(sends(*m, 0, ECUIO_ENGINE_ONCE, "04\r"))
        << "a talk's {04} one-shot in a clear's CLEAR step";
}

void clear_behind_a_read(Clears& m, uint32_t reader = 0)
{
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    m.e.clear_reaches_bus = true;
    m.e.rpm_module = 1 - reader;
    ecuio_engine_channel& ch = m.e.chans[reader];
    ecuio_engine_take_diag_at(&m.e, reader, 0);
    ch.diag_step = true;
    ecuio_engine_sent(&m.e, reader, ECUIO_ENGINE_ONCE, true, m.now);
    m.reply[reader].assign(ch.once.bytes, ch.once.bytes + ch.once.len);
    m.reply[reader][0] = static_cast<uint8_t>(m.reply[reader][0] + 0x40);
    m.reply[reader].resize(6, 0x00);
    m.reply_at[reader] = INT64_MAX;
    ASSERT_TRUE(m.request({0, 1}));
}

void each_answers_the_four(Clears& k)
{
    k.respond = [&k](uint32_t c, const Bytes& q) {
        if (c == 0 && q == kClear) {
            k.reply[1] = {0x44};
            k.reply_at[1] = k.now + 4 * kMs;
        }
        return Clears::answer(q);
    };
}

void both_cleared_by_one_four(Clears& m)
{
    m.until(m.now + 2000 * kMs);
    EXPECT_EQ(m.clear_of(0), ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(m.senders(kClear), std::vector<uint32_t>{0}) << "one 04";
}

template <class At> void step_until(Clears& m, At at)
{
    for (int i = 0; i < 90 && !at(); ++i) {
        m.step();
    }
    ASSERT_TRUE(at());
    ASSERT_EQ(m.e.chans[0].outstanding, ECUIO_ENGINE_ONCE) << "its item out";
}

void ended_unsent(Clears& m, uint8_t first)
{
    EXPECT_EQ(m.clear_of(0), first);
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_REPORT_CHANGED);
    m.until(m.now + 1000 * kMs);
    for (uint32_t c = 0; c < 2; ++c) {
        EXPECT_EQ(m.e.chans[c].diag.flags & ECUIO_DIAG_CLEARING, 0u) << c;
    }
    EXPECT_FALSE(ecuio_engine_clear_running(&m.e));
    EXPECT_TRUE(m.senders(kClear).empty()) << "no 04 typed";
}

void four_over_a_read(Clears& m)
{
    ASSERT_NO_FATAL_FAILURE(clear_behind_a_read(m, 1));
    each_answers_the_four(m);
    ASSERT_NO_FATAL_FAILURE(
        step_until(m, [&m] { return !m.senders(kClear).empty(); }));
    const ecuio_engine_channel& shared = m.e.chans[1];
    ASSERT_EQ(shared.clear_step, ECUIO_CLEAR_STEP_CLEAR) << "the 04 reached it";
    EXPECT_FALSE(shared.diagnosing || shared.diag_step)
        << "the 04 took its read's place";
}

void settled_by_each_answer(Clears& m)
{
    for (uint32_t c = 0; c < 2; ++c) {
        EXPECT_NE(m.clear_of(c), ECUIO_CLEAR_REPORT_CHANGED) << c;
    }
    EXPECT_TRUE(ecuio_engine_clear_running(&m.e)) << "the 04 is out";
    ASSERT_NO_FATAL_FAILURE(both_cleared_by_one_four(m));
}

TEST(LegacyClearGateTest, EveryTargetEndsTogetherBeforeTheFourIsOut)
{
    {
        SCOPED_TRACE("module 0's report changes between the judgment and "
                     "the 04");
        auto m = std::make_unique<Clears>();
        ASSERT_NO_FATAL_FAILURE(clear_behind_a_read(*m));
        ASSERT_NO_FATAL_FAILURE(step_until(*m, [&] {
            return m->e.chans[1].clear_step == ECUIO_CLEAR_STEP_SHARED;
        }));
        ASSERT_EQ(m->e.chans[0].clear_step, ECUIO_CLEAR_STEP_CLEAR);
        m->reply_at[0] = m->now;
        m->step();
        ASSERT_NO_FATAL_FAILURE(ended_unsent(*m, ECUIO_CLEAR_REPORT_CHANGED));
        each_answers_the_four(*m);
        EXPECT_TRUE(m->request({0, 1})) << "a fresh clear of both";
        ASSERT_NO_FATAL_FAILURE(both_cleared_by_one_four(*m));
    }
    {
        SCOPED_TRACE("module 0's report changes while the judgment's 01 0C "
                     "is out");
        auto m = std::make_unique<Clears>();
        ASSERT_NO_FATAL_FAILURE(clear_behind_a_read(*m));
        ASSERT_NO_FATAL_FAILURE(step_until(*m, [&] {
            return m->e.chans[1].judge_step == ECUIO_CLEAR_STEP_SPEED &&
                   m->e.chans[1].outstanding == ECUIO_ENGINE_ONCE;
        }));
        m->reply_at[0] = m->now;
        m->step();
        EXPECT_TRUE(m->e.chans[1].clearing)
            << "the 01 0C out settles as the judgment's";
        ASSERT_NO_FATAL_FAILURE(ended_unsent(*m, ECUIO_CLEAR_REPORT_CHANGED));
        EXPECT_EQ(m->e.chans[1].judge_step, ECUIO_CLEAR_STEP_NONE);
    }
    {
        SCOPED_TRACE("module 0 can't be opened for its 04");
        auto m = std::make_unique<Clears>();
        ASSERT_NO_FATAL_FAILURE(clear_behind_a_read(*m));
        ASSERT_NO_FATAL_FAILURE(step_until(*m, [&] {
            return m->e.chans[1].clear_step == ECUIO_CLEAR_STEP_SHARED;
        }));
        ecuio_engine_clear_not_opened(&m->e, 0);
        ASSERT_NO_FATAL_FAILURE(ended_unsent(*m, ECUIO_CLEAR_NOT_OPENED));
    }
    {
        SCOPED_TRACE("a target's quiet read settles as changed with the 04 "
                     "out");
        auto m = std::make_unique<Clears>();
        ASSERT_NO_FATAL_FAILURE(four_over_a_read(*m));
        ecuio_engine_diag_step_settled(&m->e, m->e.chans[1], false);
        ASSERT_NO_FATAL_FAILURE(settled_by_each_answer(*m));
    }
    {
        SCOPED_TRACE("the other target can't be opened with the 04 out");
        auto m = std::make_unique<Clears>();
        ASSERT_NO_FATAL_FAILURE(four_over_a_read(*m));
        ecuio_engine_clear_not_opened(&m->e, 1);
        ASSERT_NO_FATAL_FAILURE(settled_by_each_answer(*m));
    }
}
}
