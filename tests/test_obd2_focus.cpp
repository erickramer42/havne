// File/layer: tests/test_obd2_focus.cpp | GTest, UNIT tier, headless, all
//             platforms (pure data + decoder + request engine: no
//             transport)
// Testing: UNIT (test_obd2): this file's suites

#include "test_obd2_support.h"

namespace {

/* Starts channel 0's clock over, for a helper that counts time from 0
 * (rotation_of, packing_turns) run again on an engine that has run:
 * nothing is out, so only the floor stands in the way */
void clock_over(ecuio_request_engine* e)
{
    ASSERT_EQ(e->chans[0].outstanding, ECUIO_ENGINE_NONE);
    e->chans[0].next_send_us = 0;
    e->chans[0].deadline_us = 0;
}

} // namespace

namespace {

/* One request out on channel 0: when, and what it asked */
struct Asked {
    int64_t at;
    Bytes request;
};

/* Channel 0's rotation up to until_us on the engine's own clock, each
 * request answered 4 ms later through respond, the clock stepped by
 * ecuio_engine_next_event_us alone: a wait it doesn't report fails here,
 * where a worker would spin */
std::vector<Asked> paced_run(ecuio_request_engine* e, int64_t until_us,
                             const Responder& respond)
{
    std::vector<Asked> out;
    int64_t now = 0;
    while (now < until_us) {
        (void)ecuio_engine_expire(e, 0, now);
        const int32_t r = ecuio_engine_due(e, 0, now);
        if (r == ECUIO_ENGINE_NONE) {
            const int64_t next = ecuio_engine_next_event_us(e, now);
            if (next <= 0 || next == INT64_MAX) {
                ADD_FAILURE() << "nothing due, and next event " << next
                              << " us, at " << now;
                break;
            }
            now += next;
            continue;
        }
        const ecuio_request& q = ecuio_engine_request_of(e, 0, r);
        const Bytes req(q.bytes, q.bytes + q.len);
        out.push_back({now, req});
        ecuio_engine_sent(e, 0, r, true, now);
        now += 4 * kMs;
        const Bytes reply = respond(req);
        if (!reply.empty()) {
            (void)ecuio_engine_on_frame(e, 0, reply.data(),
                                        static_cast<uint16_t>(reply.size()),
                                        now, nullptr);
        }
    }
    return out;
}

/* Keeps every row of a table one_channel_of made */
void focus_all(ecuio_request_engine* e, int64_t min_sweep_us)
{
    uint8_t keep[ECUIO_PROFILE_MAX_REQUESTS] = {};
    for (uint32_t i = 0; i < e->count; ++i) {
        keep[i] = 1;
    }
    ecuio_engine_focus(e, keep, min_sweep_us);
}

} // namespace

/* Eight picks at six PIDs a pack: a sweep is two requests, whose rows
 * run past the eight, and the count starts over, so every sweep asks
 * every pick, sweeps start a floor apart and the wait falls only
 * between requests */
TEST(RequestEngineTest, AMinimumTimeCountsAPacksRowsAndEveryPickIsAsked)
{
    ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(packing_engine(&e));
    (void)packing_turns(&e, 200, packed_from(fake_reply));
    uint8_t keep[ECUIO_PROFILE_MAX_REQUESTS] = {};
    std::set<uint8_t> picks;
    for (uint32_t i = 0; i < e.count && picks.size() < 8; ++i) {
        if (ecuio_engine_packable(&e, 0, i)) {
            keep[i] = 1;
            picks.insert(e.requests[i].bytes[1]);
        }
    }
    ASSERT_EQ(picks.size(), 8u);
    ecuio_engine_focus(&e, keep, 300 * kMs);
    ASSERT_NO_FATAL_FAILURE(clock_over(&e));
    const std::vector<Asked> sent =
        paced_run(&e, 3000 * kMs, packed_from(fake_reply));
    ASSERT_EQ(sent.size(), 20u) << "ten sweeps of two requests";
    for (size_t k = 0; k < sent.size(); k += 2) {
        EXPECT_EQ(sent[k].at, int64_t(k / 2) * 300 * kMs) << "sweep " << k / 2;
        EXPECT_EQ(sent[k + 1].at - sent[k].at, ECUIO_ENGINE_GAP_US);
        EXPECT_EQ(sent[k].request.size(), 7u) << "six PIDs in the pack";
        std::set<uint8_t> asked;
        for (size_t r = 0; r < 2; ++r) {
            asked.insert(sent[k + r].request.begin() + 1,
                         sent[k + r].request.end());
        }
        EXPECT_EQ(asked, picks) << "sweep " << k / 2;
    }
}

/* A pick refused and dropped after it was asked still leaves the sweep
 * to ask every pick left, and the next sweep counts from the first
 * request's time; one refused 33 and brought back by an unlock in the
 * same sweep counts as asked once */
TEST(RequestEngineTest, APickDroppedInASweepStillLeavesTheRestAsked)
{
    struct Row {
        uint8_t code;
        bool unlocked;
        int32_t next_sweep_first;
    };
    for (const Row& row : {Row{0x12, false, 1}, Row{0x33, true, 0}}) {
        SCOPED_TRACE(row.code);
        ecuio_request_engine e;
        ASSERT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0C, 0x0D, 0x0F}));
        e.probe = true; /* an explicit refusal drops its request */
        focus_all(&e, 500 * kMs);
        EXPECT_EQ(ecuio_engine_due(&e, 0, 0), 0);
        ecuio_engine_sent(&e, 0, 0, true, 0);
        const uint8_t refused[3] = {0x7F, 0x01, row.code};
        (void)ecuio_engine_on_frame(&e, 0, refused, sizeof refused, 4 * kMs,
                                    nullptr);
        ASSERT_NE(e.requests[0].dropped, 0) << "0C dropped";
        if (row.unlocked) {
            ecuio_engine_unlocked(&e);
            ASSERT_EQ(e.requests[0].dropped, 0) << "0C back";
        }

        int64_t now = 20 * kMs;
        for (const int32_t r : {1, 2}) {
            ASSERT_EQ(ecuio_engine_due(&e, 0, now), r)
                << "row " << r << " in the sweep the drop happened in";
            ecuio_engine_sent(&e, 0, r, true, now);
            const uint8_t ok[4] = {0x41, e.requests[r].bytes[1], 0x12, 0x34};
            (void)ecuio_engine_on_frame(&e, 0, ok, sizeof ok, now + 4 * kMs,
                                        nullptr);
            now += ECUIO_ENGINE_GAP_US;
        }
        EXPECT_EQ(ecuio_engine_due(&e, 0, now), ECUIO_ENGINE_NONE);
        EXPECT_EQ(ecuio_engine_next_event_us(&e, now), 500 * kMs - now)
            << "the next sweep is a minimum after the first request";
        EXPECT_EQ(ecuio_engine_due(&e, 0, 500 * kMs), row.next_sweep_first);
    }
}
