
#include <gtest/gtest.h>

#include "../core/src/request_engine.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
constexpr int64_t kMs = 1000;

struct Ecu {
    bool refuse = false;
    bool quiet = false;
    bool quiet_entry = false;
    uint8_t did_nrc = 0;
    std::vector<Bytes> heard;

    Bytes operator()(const Bytes& q)
    {
        heard.push_back(q);
        if (q.size() == 2 && q[0] == 0x10) {
            if (refuse && q[1] == 0x03) {
                return {0x7F, 0x10, 0x22};
            }
            if (quiet_entry && q[1] == 0x03) {
                quiet_entry = false;
                return {};
            }
            return {0x50, q[1], 0x00, 0x32, 0x01, 0xF4};
        }
        if (q == Bytes{0x3E, 0x00}) {
            return quiet ? Bytes{} : Bytes{0x7E, 0x00};
        }
        if (q.size() == 3 && q[0] == 0x22) {
            return did_nrc != 0 ? Bytes{0x7F, 0x22, did_nrc}
                                : Bytes{0x62, q[1], q[2], 0x12};
        }
        return {0x7F, q.empty() ? uint8_t{0} : q[0], 0x11};
    }
};

void step(ecuio_request_engine* e, uint32_t c, int64_t* now, Ecu* ecu)
{
    const int32_t r = ecuio_engine_due(e, c, *now);
    if (r == ECUIO_ENGINE_NONE) {
        *now += ECUIO_ENGINE_GAP_US;
        return;
    }
    const ecuio_request& q = ecuio_engine_request_of(e, c, r);
    const Bytes sent(q.bytes, q.bytes + q.len);
    ecuio_engine_sent(e, c, r, true, *now);
    const Bytes reply = (*ecu)(sent);
    if (reply.empty()) {
        *now = e->chans[c].deadline_us;
        (void)ecuio_engine_expire(e, c, *now);
        *now += ECUIO_ENGINE_GAP_US;
        return;
    }
    *now += 4 * kMs;
    (void)ecuio_engine_on_frame(
        e, c, reply.data(), static_cast<uint16_t>(reply.size()), *now, nullptr);
    *now += ECUIO_ENGINE_GAP_US;
}

void engine(ecuio_request_engine* e, uint32_t channels)
{
    ASSERT_TRUE(ecuio_engine_init(e, channels));
    for (uint32_t c = 0; c < channels; ++c) {
        const uint8_t did[3] = {0x22, 0x1E, static_cast<uint8_t>(0x1C + c)};
        ASSERT_EQ(ecuio_engine_add(e, c, did, 3),
                  ecuio_engine_add_result::added);
    }
}

size_t count_of(const std::vector<Bytes>& v, const Bytes& want)
{
    size_t n = 0;
    for (const Bytes& b : v) {
        n += b == want ? 1 : 0;
    }
    return n;
}
} // namespace

TEST(SessionControlTest, ARunsOwnSessionIsKeptAndNeverEnteredAgain)
{
    {
        static ecuio_request_engine e;
        ASSERT_NO_FATAL_FAILURE(engine(&e, 1));
        for (uint32_t r = 0; r < e.count; ++r) {
            e.requests[r].parked = 1;
        }
        ecuio_engine_recount(&e);
        int64_t now = kMs;
        const uint16_t handed = e.chans[0].session_handed;
        ecuio_engine_session_handed(&e, 0, now);
        EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
        EXPECT_NE(e.chans[0].session_handed, handed);
        Ecu ecu;
        const int64_t until = now + 3 * ECUIO_ENGINE_KEEPALIVE_US;
        while (now < until) {
            step(&e, 0, &now, &ecu);
        }
        EXPECT_GE(count_of(ecu.heard, {0x3E, 0x00}), 2u);
        now += ECUIO_ENGINE_S3_US;
        for (int i = 0; i < 20; ++i) {
            step(&e, 0, &now, &ecu);
        }
        EXPECT_EQ(count_of(ecu.heard, {0x10, 0x03}), 0u)
            << "a quiet past S3 enters nothing of the engine's";
        EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
        e.requests[0].parked = 0;
        ecuio_engine_recount(&e);
        const int32_t r = ecuio_engine_due(&e, 0, now);
        ASSERT_NE(r, ECUIO_ENGINE_NONE);
        ecuio_engine_sent(&e, 0, r, true, now);
        e.chans[0].session_fresh = false;
        EXPECT_FALSE(ecuio_engine_session_reenter(&e, 0, r, 0x7F, now))
            << "a 7F in a run's session is the run's to judge";

        ecuio_request leave;
        e.chans[0].part_written = true;
        EXPECT_FALSE(ecuio_engine_session_leave(&e, 0, &leave))
            << "a part-written module is asked nothing, 10 01 included";
        e.chans[0].part_written = false;
        ASSERT_TRUE(ecuio_engine_session_leave(&e, 0, &leave));
        EXPECT_EQ(Bytes(leave.bytes, leave.bytes + leave.len),
                  (Bytes{0x10, 0x01}));
        ecuio_engine_session_returned(&e, 0);
        EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
        EXPECT_FALSE(e.chans[0].handed);
    }
    {
        static ecuio_request_engine e;
        ASSERT_NO_FATAL_FAILURE(engine(&e, 1));
        for (uint32_t r = 0; r < e.count; ++r) {
            e.requests[r].parked = 1;
        }
        ecuio_engine_recount(&e);
        int64_t now = kMs;
        ecuio_engine_session_handed(&e, 0, now);
        Ecu ecu;
        ecu.quiet = true;
        const int64_t until = now + 3 * ECUIO_ENGINE_KEEPALIVE_US;
        while (now < until) {
            step(&e, 0, &now, &ecu);
        }
        EXPECT_GE(count_of(ecu.heard, {0x3E, 0x00}), 1u);
        EXPECT_EQ(count_of(ecu.heard, {0x10, 0x03}), 0u);
        EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_UNANSWERED);
    }
}

TEST(SessionControlTest, ARunsSessionUnansweredIsNotEnteredAgain)
{
    static ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(engine(&e, 1));
    for (uint32_t r = 0; r < e.count; ++r) {
        e.requests[r].parked = 1;
    }
    ecuio_engine_recount(&e);
    int64_t now = kMs;
    ecuio_engine_session_handed(&e, 0, now);
    Ecu ecu;
    ecu.quiet = true;
    const int64_t until = now + 3 * ECUIO_ENGINE_KEEPALIVE_US;
    while (now < until) {
        step(&e, 0, &now, &ecu);
    }
    EXPECT_GE(count_of(ecu.heard, {0x3E, 0x00}), 1u);
    EXPECT_EQ(count_of(ecu.heard, {0x10, 0x03}), 0u);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_UNANSWERED);
}

TEST(SessionControlTest, EnteringAChannelAskedAlreadyChangesNothing)
{
    static ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(engine(&e, 2));
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, 2500 * kMs));
    Ecu entered;
    Ecu refusing;
    refusing.refuse = true;
    int64_t now = 0;
    for (int i = 0; i < 4; ++i) {
        step(&e, 0, &now, &entered);
        step(&e, 1, &now, &refusing);
    }
    ASSERT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    ASSERT_EQ(e.chans[1].session_step, ECUIO_SESSION_STATE_REFUSED);
    const uint32_t gen0 = e.chans[0].generation;
    const uint32_t gen1 = e.chans[1].generation;
    EXPECT_TRUE(ecuio_engine_session_enter(&e, 0));
    EXPECT_FALSE(ecuio_engine_session_enter(&e, 1));
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_EQ(e.chans[1].session_step, ECUIO_SESSION_STATE_REFUSED);
    EXPECT_EQ(e.chans[1].session_nrc, 0x22);
    EXPECT_EQ(e.chans[0].generation, gen0);
    EXPECT_EQ(e.chans[1].generation, gen1);
    EXPECT_EQ(e.keepalive_us, 2500 * kMs);
    entered.heard.clear();
    for (int i = 0; i < 8; ++i) {
        step(&e, 0, &now, &entered);
    }
    EXPECT_EQ(count_of(entered.heard, {0x10, 0x03}), 0u);
}

TEST(SessionControlTest, AFunctionalChannelIsNeverEnteredAlone)
{
    static ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(engine(&e, 2));
    e.chans[1].functional = true;
    EXPECT_FALSE(ecuio_engine_session_enter(&e, 1));
    EXPECT_FALSE(ecuio_engine_session_enter(&e, 2));
    EXPECT_EQ(e.chans[1].session_asked, 0);
    EXPECT_EQ(e.chans[1].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
    EXPECT_FALSE(ecuio_engine_functional_session(&e));
    EXPECT_TRUE(ecuio_engine_session_enter(&e, 0));
    EXPECT_FALSE(ecuio_engine_functional_session(&e));
}

TEST(SessionControlTest, ASessionEnteredAloneIsEnteredAgainWhenLost)
{
    struct Row {
        const char* name;
        uint8_t code;
        bool entry_unanswered;
        bool never_answered;
    };
    const Row rows[] = {
        {"7F: the session left", 0x7F, false, false},
        {"31: the session left unseen", 0x31, false, false},
        {"31: the first entry unanswered", 0x31, true, false},
        {"31: a read never answered", 0x31, false, true},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        auto e = std::make_unique<ecuio_request_engine>();
        ASSERT_NO_FATAL_FAILURE(engine(e.get(), 2));
        e->probe = true;
        ASSERT_TRUE(ecuio_engine_session_enter(e.get(), 0));
        Ecu ecu;
        ecu.quiet_entry = row.entry_unanswered;
        ecu.did_nrc = row.never_answered ? 0x31 : 0;
        Ecu other;
        int64_t now = 0;
        for (int i = 0; i < 4; ++i) {
            step(e.get(), 0, &now, &ecu);
            step(e.get(), 1, &now, &other);
        }
        if (row.never_answered) {
            EXPECT_EQ(e->requests[0].dropped, ECUIO_DROP_NOT_SUPPORTED);
            EXPECT_EQ(count_of(ecu.heard, Bytes{0x10, 0x03}), 1u);
            continue;
        }
        ASSERT_EQ(e->chans[0].session_step, row.entry_unanswered
                                                ? ECUIO_SESSION_STATE_UNANSWERED
                                                : ECUIO_SESSION_STATE_ENTERED);
        ASSERT_EQ(ecuio_engine_due(e.get(), 0, now), 0);
        ecuio_engine_sent(e.get(), 0, 0, true, now);
        const uint8_t lost[3] = {0x7F, 0x22, row.code};
        (void)ecuio_engine_on_frame(e.get(), 0, lost, 3, now + 4 * kMs,
                                    nullptr);
        EXPECT_EQ(e->chans[0].session_step, ECUIO_SESSION_STATE_ENTERING);
        EXPECT_EQ(e->chans[0].session_lost, row.entry_unanswered ? 0u : 1u);
        EXPECT_EQ(e->chans[1].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
        now += 10 * kMs;
        ecu.heard.clear();
        ecu.did_nrc = row.code == 0x31 ? 0x31 : 0;
        for (int i = 0; i < 6 && ecu.heard.size() < 2; ++i) {
            step(e.get(), 0, &now, &ecu);
        }
        ASSERT_EQ(ecu.heard.size(), 2u);
        EXPECT_EQ(ecu.heard[0], (Bytes{0x10, 0x03}));
        EXPECT_EQ(ecu.heard[1], (Bytes{0x22, 0x1E, 0x1C}));
        EXPECT_EQ(e->requests[0].dropped,
                  row.code == 0x31 ? ECUIO_DROP_NOT_SUPPORTED : 0);
        EXPECT_EQ(e->chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    }
}
