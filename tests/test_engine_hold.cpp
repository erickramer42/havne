// File/layer: tests/test_engine_hold.cpp | test_obd2, Qt-free
// Testing: UNIT: EngineTalkTest's read cases (core's own read of a module's
//          memory at the talk's door) and EngineHoldTest (what the request
//          engine sends under an operation's hold), with the time passed in

#include "engine_talk_support.h"

#include "../core/src/j2534_hold.h"
#include "../core/src/request_turns.h"
#include "../core/src/tier3_ceiling.h"

#include <cstdint>
#include <utility>
#include <vector>

using namespace engine_talk_test;

namespace {

constexpr uint8_t kRange = ECUIO_ENGINE_REASON_RANGE;
constexpr uint8_t kReadReason = ECUIO_ENGINE_REASON_READ;

/* A read of 256 bytes at 00010000: read memory by address, a 4-byte
 * address and a 2-byte size */
const Bytes kMemory = {0x23, 0x24, 0x00, 0x01, 0x00, 0x00, 0x01, 0x00};

/* A module that answers whatever a hold's cases ask */
Bytes answer(const Bytes& q)
{
    if (q.size() == 2 && q[0] == 0x10) {
        return {0x50, q[1], 0x00, 0x32, 0x01, 0xF4};
    }
    if (q == kKeep) {
        return {0x7E, 0x00};
    }
    if (q.size() == 3 && q[0] == 0x22) {
        return {0x62, q[1], q[2], 0x12, 0x34};
    }
    if (q.size() == 2 && q[0] == 0x01) {
        return {0x41, q[1], 0x00, 0x00};
    }
    if (q[0] == 0x23) {
        return {0x63, 0xAA, 0xBB};
    }
    if (q == Bytes{0x03}) {
        return {0x43, 0x00};
    }
    return {0x7F, q[0], 0x11};
}

/* Channels stepped side by side, 1 ms a step: each wait ended, each due
 * request sent and answered at once, the closes settled and the visits
 * stepped */
struct Side {
    ecuio_request_engine e;
    int64_t now = 0;
    std::vector<std::pair<uint32_t, Bytes>> sent;

    void step()
    {
        for (uint32_t c = 0; c < e.chan_count; ++c) {
            (void)ecuio_engine_expire(&e, c, now);
            const int32_t r = ecuio_engine_due(&e, c, now);
            if (r == ECUIO_ENGINE_NONE) {
                continue;
            }
            const Bytes q = wire(&e, c, r);
            sent.emplace_back(c, q);
            ecuio_engine_sent(&e, c, r, true, now);
            const Bytes a = answer(q);
            (void)ecuio_engine_on_frame(
                &e, c, a.data(), static_cast<uint16_t>(a.size()), now, nullptr);
        }
        if (ecuio_engine_modules_settle(&e, now) != 0) {
            ecuio_engine_modules_fill(&e);
        }
        ecuio_engine_visits_step(&e);
        now += kMs;
    }

    void until(int64_t t_us)
    {
        while (now < t_us) {
            step();
        }
    }

    /* How many of the requests from the ith on went to channel c */
    size_t on(uint32_t c, size_t from) const
    {
        size_t n = 0;
        for (size_t i = from; i < sent.size(); ++i) {
            n += sent[i].first == c ? 1u : 0u;
        }
        return n;
    }

};

} // namespace

/* A one-shot the module had taken when the hold began is still sent: its
 * reply settles it, and nothing after it is taken */
TEST(EngineHoldTest, AOneShotTakenBeforeTheHoldStillGoes)
{
    Side s;
    ASSERT_NO_FATAL_FAILURE(engine(&s.e, 1));
    ASSERT_TRUE(ecuio_engine_scan_add(&s.e, 0, 0xD301));
    ASSERT_TRUE(ecuio_engine_scan_add(&s.e, 0, 0xD302));
    int32_t r = ECUIO_ENGINE_NONE;
    for (int i = 0; i < 50 && !s.e.chans[0].scanning; ++i) {
        r = ecuio_engine_due(&s.e, 0, s.now);
        if (r != ECUIO_ENGINE_NONE && !s.e.chans[0].scanning) {
            ecuio_engine_sent(&s.e, 0, r, true, s.now);
            const Bytes a = answer(wire(&s.e, 0, r));
            (void)ecuio_engine_on_frame(&s.e, 0, a.data(),
                                        static_cast<uint16_t>(a.size()), s.now,
                                        nullptr);
        }
        s.now += s.e.chans[0].scanning ? 0 : kMs;
    }
    ASSERT_TRUE(s.e.chans[0].scanning) << "an entry taken and not yet sent";
    const Bytes first = wire(&s.e, 0, r);

    s.e.operation_hold = true;
    EXPECT_EQ(ecuio_engine_next_event_us(&s.e, s.now), 0);
    EXPECT_EQ(ecuio_engine_turn_own_us(&s.e, s.e.chans[0]),
              s.e.chans[0].next_send_us);
    const size_t from = s.sent.size();
    s.until(s.now + 300 * kMs);
    ASSERT_EQ(s.sent.size(), from + 1);
    EXPECT_EQ(s.sent[from].second, first);
    EXPECT_EQ(ecuio_engine_next_event_us(&s.e, s.now), INT64_MAX);
}

/* A closed module's visit (a diagnostics read) sends nothing under the
 * hold and goes on after it */
TEST(EngineHoldTest, AVisitingModuleSendsNothingUntilTheHoldEnds)
{
    Side s;
    ASSERT_TRUE(ecuio_engine_init(&s.e, 2));
    ecuio_engine_slots(&s.e, ECUIO_MAX_CHANNELS, ECUIO_MAX_CHANNELS);
    s.e.module_budget = 1;
    s.e.filters_most = 2;
    ecuio_engine_diagnose(&s.e, ecuio_obd2_signal_set());
    const uint8_t reasons[2] = {kRange | kReadReason, kReadReason};
    ecuio_engine_modules_apply(&s.e, reasons, nullptr, 0);
    ASSERT_EQ(s.e.chans[1].module_state, ECUIO_MODULE_STATE_NO_ROOM);
    s.until(500 * kMs);
    ecuio_engine_visit_want(&s.e, 1);
    ecuio_engine_visits_step(&s.e);
    ASSERT_TRUE(s.e.chans[1].visiting);

    s.e.operation_hold = true;
    size_t from = s.sent.size();
    s.until(s.now + 500 * kMs);
    EXPECT_EQ(s.on(1, from), 0u);
    EXPECT_TRUE(s.e.chans[1].visiting);
    EXPECT_EQ(ecuio_engine_next_event_us(&s.e, s.now), INT64_MAX);

    s.e.operation_hold = false;
    from = s.sent.size();
    s.until(s.now + 500 * kMs);
    EXPECT_GT(s.on(1, from), 0u);
}

/* J2534's turns around a segmented reply are for the rotation: under an
 * operation's hold the pass is the plain one */
TEST(EngineHoldTest, TheJ2534HoldStandsAsideForIt)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 2));
    j2534_hold h;
    ASSERT_TRUE(j2534_hold_applies(h, &e));
    e.operation_hold = true;
    EXPECT_FALSE(j2534_hold_applies(h, &e));
}
