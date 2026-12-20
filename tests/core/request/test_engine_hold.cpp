
#include "engine_talk_support.h"

#include "../../../core/src/transports/j2534_hold.h"
#include "../../../core/src/request/request_turns.h"
#include "../../../core/src/tier3_ceiling.h"

#include <cstdint>
#include <utility>
#include <vector>

using namespace engine_talk_test;

namespace {
constexpr uint8_t kRange = ECUIO_ENGINE_REASON_RANGE;
constexpr uint8_t kReadReason = ECUIO_ENGINE_REASON_READ;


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

TEST(EngineHoldTest, APartWrittenModuleIsNeverWokenToAsk)
{
    ecuio_request_engine open;
    ASSERT_NO_FATAL_FAILURE(engine(&open, 1));
    open.chans[0].part_written = true;
    EXPECT_EQ(ecuio_engine_next_event_us(&open, 0), INT64_MAX) << "its row";

    ecuio_request_engine closing;
    ASSERT_NO_FATAL_FAILURE(engine(&closing, 1));
    ecuio_engine_channel& c = closing.chans[0];
    c.module_state = ECUIO_MODULE_STATE_CLOSING;
    c.diag_pending = 1;
    c.part_written = true;
    EXPECT_EQ(ecuio_engine_turn_next_us(&closing, c), INT64_MAX)
        << "its closing read";

    closing.operation_hold = true;
    c.closing_visit = true;
    c.talk.offered = true;
    EXPECT_EQ(ecuio_engine_turn_next_us(&closing, c), INT64_MAX)
        << "its closing visit's talk";
}

TEST(EngineHoldTest, AFreeSlotGoesToUntimedChannelsFromWhereItLeftOff)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 3));
    for (uint32_t k = 0; k < 3; ++k) {
        const uint8_t did[3] = {0x22, 0x1E, static_cast<uint8_t>(k)};
        ASSERT_EQ(ecuio_engine_add(&e, k, did, 3),
                  ecuio_engine_add_result::added);
    }
    const int64_t now = 10 * kMs;
    e.chans[0].next_send_us = 0;
    for (uint32_t k = 1; k < 3; ++k) {
        e.chans[k].talk.out = true;
        e.chans[k].key.until_us = now + 100 * kMs;
    }
    uint32_t c = UINT32_MAX;

    const int32_t first = ecuio_engine_next_slot(&e, now, 0, &c);
    ASSERT_GE(first, 0);
    EXPECT_EQ(c, 0u) << "the channel its time names goes first";
    ecuio_engine_sent(&e, c, first, true, now);

    EXPECT_EQ(ecuio_engine_next_slot(&e, now, 0, &c), ECUIO_ENGINE_ONCE);
    EXPECT_EQ(c, 1u) << "then the next channel after it, its time not due";

    EXPECT_EQ(ecuio_engine_next_slot(&e, now, 0, &c), ECUIO_ENGINE_ONCE);
    EXPECT_EQ(c, 2u) << "the next search starts after the one it gave";

    EXPECT_EQ(ecuio_engine_next_slot(&e, now, 1u << 2, &c), ECUIO_ENGINE_ONCE);
    EXPECT_EQ(c, 1u) << "a channel in skip is passed by";
}
