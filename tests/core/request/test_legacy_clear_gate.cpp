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
}
