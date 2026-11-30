#include "test_obd2_support.h"

#include "request_setup.h"
#include "session.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace {

class ClearRequestTest : public DiagnosticsTest
{};

/* What a channel sent, and when */
struct Sent {
    uint32_t c;
    int64_t at;
    Bytes bytes;
    bool once;
};

const Bytes kRpm = {0x01, 0x0C};
const Bytes kSpeed = {0x01, 0x0D};
const Bytes kClear = {0x04};
const Bytes kAll = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kCount = {0x19, 0x01, 0xAF};
const Bytes kList = {0x19, 0x02, 0xAF};

/* Modules side by side with the time passed in, 1 ms a step, each due
 * request answered through respond 4 ms later ({}: silence). Channel 0
 * reads PID 0C (the engine module); every channel reads diagnostics.
 * The default answers: 0 rpm, 0 km/h, 44, and the fake ECU's report. */
struct Clears {
    ecuio_request_engine e;
    int64_t now = 0;
    std::vector<Sent> sent;
    std::vector<int64_t> reply_at;
    std::vector<Bytes> reply;
    std::vector<Bytes> follow; /* a second reply, follow_us after the first */
    int64_t follow_us = 0;
    std::function<Bytes(uint32_t, const Bytes&)> respond =
        [](uint32_t, const Bytes& q) { return answer(q); };

    static Bytes answer(const Bytes& q)
    {
        if (q == kRpm) {
            return {0x41, 0x0C, 0x00, 0x00};
        }
        if (q == kSpeed) {
            return {0x41, 0x0D, 0x00};
        }
        if (q == kClear) {
            return {0x44};
        }
        if (!q.empty() && q[0] == 0x14) {
            return {0x54};
        }
        if (q == kCount) {
            return {0x59, 0x01, 0xFF, 0x00, 0x00, 0x01};
        }
        if (q == kList) {
            return {0x59, 0x02, 0xFF, 0x01, 0x28, 0x00, 0x2F};
        }
        return fake_reply(q);
    }

    void make(uint32_t chans, bool engine_row = true)
    {
        ASSERT_TRUE(ecuio_engine_init(&e, chans));
        ecuio_engine_slots(&e, ECUIO_MAX_CHANNELS, ECUIO_MAX_CHANNELS);
        reply_at.assign(chans, INT64_MAX);
        reply.assign(chans, {});
        follow.assign(chans, {});
        if (engine_row) {
            const uint8_t q[2] = {0x01, 0x0C};
            ASSERT_EQ(ecuio_engine_add(&e, 0, q, 2),
                      ecuio_engine_add_result::added);
        }
        ecuio_engine_diagnose(&e, ecuio_obd2_signal_set());
        until(now + 3000 * kMs);
        for (uint32_t c = 0; c < chans; ++c) {
            ASSERT_TRUE(e.chans[c].diag.flags & ECUIO_DIAG_COMPLETE) << c;
        }
        sent.clear();
    }

    void step()
    {
        for (uint32_t c = 0; c < e.chan_count; ++c) {
            if (reply_at[c] <= now) {
                reply_at[c] = INT64_MAX;
                (void)ecuio_engine_on_frame(
                    &e, c, reply[c].data(),
                    static_cast<uint16_t>(reply[c].size()), now, nullptr);
                take_follow(c);
            }
            (void)ecuio_engine_expire(&e, c, now);
        }
        for (uint32_t c = 0; c < e.chan_count; ++c) {
            const int32_t r = ecuio_engine_due(&e, c, now);
            if (r == ECUIO_ENGINE_NONE) {
                continue;
            }
            const ecuio_request& q = ecuio_engine_request_of(&e, c, r);
            const Bytes b(q.bytes, q.bytes + q.len);
            sent.push_back({c, now, b, r == ECUIO_ENGINE_ONCE});
            ecuio_engine_sent(&e, c, r, true, now);
            reply[c] = respond(c, b);
            reply_at[c] = reply[c].empty() ? INT64_MAX : now + 4 * kMs;
            if (reply[c].empty()) {
                take_follow(c);
            }
        }
        (void)ecuio_engine_modules_settle(&e, now);
        now += kMs;
    }

    void take_follow(uint32_t c)
    {
        if (!follow[c].empty()) {
            reply[c].swap(follow[c]);
            follow[c].clear();
            reply_at[c] = now + follow_us;
        }
    }

    void until(int64_t t_us)
    {
        while (now < t_us) {
            step();
        }
    }

    /* Runs the request over the channels named, each at its report's
     * generation now; the request's answer */
    bool request(const std::vector<uint32_t>& chans, uint32_t flags = 0)
    {
        std::vector<ecuio_clear_target_t> t;
        for (uint32_t c : chans) {
            t.push_back({c, e.chans[c].diag.generation, {0, 0}});
        }
        return ecuio_engine_clear_request(
            &e, t.data(), static_cast<uint32_t>(t.size()), flags);
    }

    /* The channels that sent q through the one-shot, in order */
    std::vector<uint32_t> senders(const Bytes& q) const
    {
        std::vector<uint32_t> out;
        for (const Sent& s : sent) {
            if (s.once && s.bytes == q) {
                out.push_back(s.c);
            }
        }
        return out;
    }

    /* The channels that sent q through the one-shot, in channel order */
    std::vector<uint32_t> set_of(const Bytes& q) const
    {
        std::vector<uint32_t> out = senders(q);
        std::sort(out.begin(), out.end());
        return out;
    }

    /* When q was first sent, INT64_MAX for never */
    int64_t first(const Bytes& q) const
    {
        for (const Sent& s : sent) {
            if (s.once && s.bytes == q) {
                return s.at;
            }
        }
        return INT64_MAX;
    }

    uint8_t clear_of(uint32_t c) const { return e.chans[c].diag.clear; }

    const ecuio_module_codes_t& codes(uint32_t c) const
    {
        return e.chans[c].codes.report;
    }

    void read_codes(const std::vector<uint32_t>& chans)
    {
        for (uint32_t c : chans) {
            ecuio_engine_read_codes(&e, c, 0, 1);
        }
        until(now + 1000 * kMs);
        sent.clear();
    }

    /* Each channel's own 14 at its codes report's generation now, less
     * behind */
    bool own(const std::vector<uint32_t>& chans,
             uint32_t group = ECUIO_MODULE_CLEAR_ALL, uint32_t flags = 0,
             uint32_t behind = 0)
    {
        std::vector<ecuio_module_clear_t> t;
        for (uint32_t c : chans) {
            t.push_back({c, codes(c).generation - behind, group, 0});
        }
        return ecuio_engine_module_clear_request(
            &e, t.data(), static_cast<uint32_t>(t.size()), flags);
    }

    /* How often channel c sent q through the one-shot at or after t */
    size_t sent_on(uint32_t c, const Bytes& q, int64_t t = 0) const
    {
        return static_cast<size_t>(
            std::count_if(sent.begin(), sent.end(), [&](const Sent& s) {
                return s.once && s.c == c && s.bytes == q && s.at >= t;
            }));
    }
};

using Chans = std::vector<uint32_t>;

/* Polls pred every 10 ms until it holds or ms pass */
template <typename Pred> bool poll(Pred pred, int ms)
{
    for (int waited = 0; waited < ms; waited += 10) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

} // namespace

/* Four targets: one 01 0C to the engine module, one 01 0D, then a 04 to
 * each; every target holds the readings */
TEST_F(ClearRequestTest, TheRpmAndSpeedAreJudgedOnceForAllTargets)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(4));
    ASSERT_TRUE(m.request({0, 1, 2, 3}, ECUIO_CLEAR_ALLOW_RUNNING));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kRpm), Chans{0});
    EXPECT_EQ(m.senders(kSpeed), Chans{0});
    EXPECT_EQ(m.set_of(kClear), (Chans{0, 1, 2, 3}));
    for (uint32_t c = 0; c < 4; ++c) {
        EXPECT_EQ(m.clear_of(c), ECUIO_CLEAR_CLEARED) << c;
        EXPECT_EQ(m.e.chans[c].diag.flags &
                      (ECUIO_DIAG_CLEAR_RPM | ECUIO_DIAG_CLEAR_KMH),
                  ECUIO_DIAG_CLEAR_RPM | ECUIO_DIAG_CLEAR_KMH)
            << c;
    }
}

/* No 04 goes out before the vehicle speed's answer has settled */
TEST_F(ClearRequestTest, NoTargetsZeroFourBeforeTheJudgmentEnds)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(3));
    ASSERT_TRUE(m.request({1, 2}, ECUIO_CLEAR_ALLOW_RUNNING));
    m.until(m.now + 3000 * kMs);
    const int64_t speed = m.first(kSpeed);
    ASSERT_NE(speed, INT64_MAX);
    for (const Sent& s : m.sent) {
        if (s.bytes == kClear) {
            EXPECT_GE(s.at, speed + 4 * kMs) << "on " << s.c;
        }
    }
    EXPECT_EQ(m.set_of(kClear), (Chans{1, 2}));
}

/* A request of 7E9 alone: the rpm is still the engine module's */
TEST_F(ClearRequestTest, TheRpmComesFromTheEngineModuleWhenItIsNoTarget)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    ASSERT_TRUE(m.request({1}));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kRpm), Chans{0});
    EXPECT_EQ(m.set_of(kClear), Chans{1});
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(m.clear_of(0), ECUIO_CLEAR_NONE) << "no target";
}

/* ecuio_engine_clear is a request of one: the same judgment */
TEST_F(ClearRequestTest, ClearWithIsARequestOfOne)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    ASSERT_TRUE(ecuio_engine_clear(&m.e, 1, m.e.chans[1].diag.generation));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kRpm), Chans{0});
    EXPECT_EQ(m.set_of(kClear), Chans{1});
}

/* The engine module refuses 01 0D: the first target answering it gives
 * the speed, and every 04 goes */
TEST_F(ClearRequestTest, TheSpeedComesFromTheFirstModuleAnsweringOneD)
{
    static Clears m;
    m.respond = [](uint32_t c, const Bytes& q) {
        return c == 0 && q == kSpeed ? Bytes{0x7F, 0x01, 0x12}
                                     : Clears::answer(q);
    };
    ASSERT_NO_FATAL_FAILURE(m.make(3));
    ASSERT_TRUE(m.request({1, 2}, ECUIO_CLEAR_ALLOW_RUNNING));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kSpeed), (Chans{0, 1}));
    EXPECT_EQ(m.set_of(kClear), (Chans{1, 2}));
    EXPECT_EQ(m.clear_of(2), ECUIO_CLEAR_CLEARED);
}

/* No module gives a speed: every target ends NO_VEHICLE_SPEED, nothing
 * sent; the last refusal's code kept */
TEST_F(ClearRequestTest, NoSpeedFromAnyModuleSendsNothing)
{
    static Clears m;
    m.respond = [](uint32_t, const Bytes& q) {
        return q == kSpeed ? Bytes{0x7F, 0x01, 0x31} : Clears::answer(q);
    };
    ASSERT_NO_FATAL_FAILURE(m.make(3));
    ASSERT_TRUE(m.request({1, 2}, ECUIO_CLEAR_ALLOW_RUNNING));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kSpeed), (Chans{0, 1, 2}));
    EXPECT_TRUE(m.senders(kClear).empty());
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_NO_VEHICLE_SPEED);
    EXPECT_EQ(m.e.chans[2].diag.clear_nrc, 0x31u);
}

/* An engine module that never answers: every target NO_ENGINE_SPEED,
 * nothing sent; with no engine module ALLOW_RUNNING clears */
TEST_F(ClearRequestTest, NoEngineModuleMeansNoRpmForEveryTarget)
{
    static Clears silent;
    silent.respond = [](uint32_t c, const Bytes& q) {
        return c == 0 && q == kRpm ? Bytes{} : Clears::answer(q);
    };
    ASSERT_NO_FATAL_FAILURE(silent.make(3));
    ASSERT_TRUE(silent.request({1, 2}));
    silent.until(silent.now + 3000 * kMs);
    EXPECT_EQ(silent.senders(kRpm), Chans{0}) << "never the targets";
    EXPECT_TRUE(silent.senders(kClear).empty());
    EXPECT_EQ(silent.clear_of(2), ECUIO_CLEAR_NO_ENGINE_SPEED);

    static Clears allowed;
    ASSERT_NO_FATAL_FAILURE(allowed.make(3, false));
    ASSERT_TRUE(allowed.request({1, 2}, ECUIO_CLEAR_ALLOW_RUNNING));
    allowed.until(allowed.now + 3000 * kMs);
    EXPECT_EQ(allowed.senders(kSpeed), Chans{1});
    EXPECT_EQ(allowed.set_of(kClear), (Chans{1, 2}));
}

/* Running: every target ENGINE_RUNNING without ALLOW_RUNNING; moving:
 * every target MOVING without ALLOW_MOVING, and cleared with it */
TEST_F(ClearRequestTest, TheAllowFlagsApplyToTheWholeRequest)
{
    const auto driving = [](uint32_t, const Bytes& q) {
        if (q == kRpm) {
            return Bytes{0x41, 0x0C, 0x1F, 0x40}; /* 2000 rpm */
        }
        return q == kSpeed ? Bytes{0x41, 0x0D, 30} : Clears::answer(q);
    };
    static Clears running;
    running.respond = driving;
    ASSERT_NO_FATAL_FAILURE(running.make(3));
    ASSERT_TRUE(running.request({1, 2}));
    running.until(running.now + 3000 * kMs);
    EXPECT_TRUE(running.senders(kClear).empty());
    for (uint32_t c : {1u, 2u}) {
        EXPECT_EQ(running.clear_of(c), ECUIO_CLEAR_ENGINE_RUNNING) << c;
        EXPECT_EQ(running.e.chans[c].diag.clear_rpm, 2000u) << c;
    }

    static Clears moving;
    moving.respond = driving;
    ASSERT_NO_FATAL_FAILURE(moving.make(3));
    ASSERT_TRUE(moving.request({1, 2}, ECUIO_CLEAR_ALLOW_RUNNING));
    moving.until(moving.now + 3000 * kMs);
    EXPECT_TRUE(moving.senders(kClear).empty());
    for (uint32_t c : {1u, 2u}) {
        EXPECT_EQ(moving.clear_of(c), ECUIO_CLEAR_MOVING) << c;
        EXPECT_EQ(moving.e.chans[c].diag.clear_kmh, 30u) << c;
    }

    static Clears allowed;
    allowed.respond = driving;
    ASSERT_NO_FATAL_FAILURE(allowed.make(3));
    ASSERT_TRUE(allowed.request({1, 2}, ECUIO_CLEAR_ALLOW_RUNNING |
                                            ECUIO_CLEAR_ALLOW_MOVING));
    allowed.until(allowed.now + 3000 * kMs);
    EXPECT_EQ(allowed.set_of(kClear), (Chans{1, 2}));
}

/* A target whose report moved ends REPORT_CHANGED; the rest go on */
TEST_F(ClearRequestTest, ATargetWhoseReportMovedIsReportChangedAndTheRestGo)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(3));
    const ecuio_clear_target_t t[2] = {
        {1, m.e.chans[1].diag.generation - 1, {0, 0}},
        {2, m.e.chans[2].diag.generation, {0, 0}},
    };
    ASSERT_TRUE(ecuio_engine_clear_request(&m.e, t, 2, 0));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_REPORT_CHANGED);
    EXPECT_EQ(m.clear_of(2), ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(m.set_of(kClear), Chans{2});
}

/* A module that never answered and one refusing every OBD service read
 * to the end, but neither answered 01 00 or 03: NOT_EMISSIONS, nothing
 * sent to them */
TEST_F(ClearRequestTest, ATargetWithNoPositiveEmissionsAnswerIsNotCleared)
{
    static Clears m;
    m.respond = [](uint32_t c, const Bytes& q) {
        if (c == 2) {
            return Bytes{};
        }
        if (c == 3) {
            return Bytes{0x7F, q[0], 0x11};
        }
        return Clears::answer(q);
    };
    ASSERT_NO_FATAL_FAILURE(m.make(4));
    ASSERT_TRUE(m.request({1, 2, 3}));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(m.clear_of(2), ECUIO_CLEAR_NOT_EMISSIONS);
    EXPECT_EQ(m.clear_of(3), ECUIO_CLEAR_NOT_EMISSIONS);
    EXPECT_EQ(m.set_of(kClear), Chans{1});

    m.sent.clear();
    EXPECT_FALSE(m.request({2, 3})) << "no target passed its gate";
    m.until(m.now + 1000 * kMs);
    EXPECT_TRUE(m.senders(kRpm).empty());
}

/* A second request while one runs is refused; the first goes on */
TEST_F(ClearRequestTest, ASecondRequestWhileOneRunsIsRefused)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(3));
    ASSERT_TRUE(m.request({1}));
    const uint32_t g2 = m.e.chans[2].diag.generation;
    EXPECT_FALSE(m.request({2}));
    EXPECT_EQ(m.e.chans[2].diag.generation, g2) << "untouched";
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.set_of(kClear), Chans{1});
    EXPECT_TRUE(m.request({2})) << "once it has ended";
}

/* A target open for a read alone stays open through its 04 and the read
 * after it, both lists COMPLETE, then closes */
TEST_F(ClearRequestTest, AModuleStaysOpenUntilItsAfterReadEnds)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    ASSERT_TRUE(m.request({1}));
    ecuio_engine_module_want(&m.e, 1, 0);
    const ecuio_engine_channel& ch = m.e.chans[1];
    EXPECT_EQ(ch.module_state, ECUIO_MODULE_STATE_CLOSING);
    for (int i = 0; i < 3000 && ch.diag.clear != ECUIO_CLEAR_CLEARED; ++i) {
        m.step();
    }
    ASSERT_EQ(ch.diag.clear, ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(ch.module_state, ECUIO_MODULE_STATE_CLOSING)
        << "the read after it still to come";
    EXPECT_EQ(ch.diag.flags & ECUIO_DIAG_COMPLETE, 0u);
    m.until(m.now + 3000 * kMs);
    EXPECT_NE(ch.diag.flags & ECUIO_DIAG_COMPLETE, 0u);
    EXPECT_EQ(ch.module_state, ECUIO_MODULE_STATE_CLOSED);
}

/* A closed module never read has no report to clear */
TEST_F(ClearRequestTest, AClearOfAClosedNeverReadModuleIsReportChanged)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    ecuio_engine_module_want(&m.e, 1, 0);
    m.until(m.now + 100 * kMs);
    ASSERT_EQ(m.e.chans[1].module_state, ECUIO_MODULE_STATE_CLOSED);
    ecuio_engine_diagnose_again(&m.e);
    m.until(m.now + 1000 * kMs);
    ASSERT_EQ(m.e.chans[1].diag.flags & ECUIO_DIAG_COMPLETE, 0u)
        << "a closed module's read waits";
    m.sent.clear();
    EXPECT_FALSE(m.request({1}));
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_REPORT_CHANGED);
    m.until(m.now + 1000 * kMs);
    EXPECT_TRUE(m.senders(kClear).empty());
}

/* The call's refusals, before the worker sees anything: a NULL list, a
 * bad list, any other flag, a report not the caller's, and a second
 * request before the first has ended (the worker not started here) */
TEST_F(ClearRequestTest, ARequestRefusesABadTargetList)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    ecuio_channel_diagnostics_t d{};
    ASSERT_EQ(ecuio_session_get_channel_diagnostics(s, 0, &d), ECUIO_OK);
    ASSERT_TRUE(d.flags & ECUIO_DIAG_COMPLETE);
    const ecuio_clear_target_t ok = {0, d.generation, {0, 0}};
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, nullptr, 1, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &ok, 0, 0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "count 0";
    std::vector<ecuio_clear_target_t> many(ECUIO_MAX_CHANNELS + 1, ok);
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, many.data(),
                                                  ECUIO_MAX_CHANNELS + 1, 0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "past the cap";
    const ecuio_clear_target_t twice[2] = {ok, ok};
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, twice, 2, 0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a channel twice";
    const ecuio_clear_target_t past = {1, d.generation, {0, 0}};
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &past, 1, 0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "past module_count";
    const ecuio_clear_target_t dirty = {0, d.generation, {0, 1}};
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &dirty, 1, 0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "reserved room not zero";
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &ok, 1, 0x4u),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a flag core doesn't know";
    const ecuio_clear_target_t old = {0, d.generation - 1, {0, 0}};
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &old, 1, 0),
              ECUIO_ERR_REPORT_CHANGED);

    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &ok, 1, 0), ECUIO_OK);
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &ok, 1, 0),
              ECUIO_ERR_IN_USE)
        << "the first not yet ended";
    EXPECT_EQ(ecuio_session_clear_diagnostics_with(s, 0, d.generation, 0),
              ECUIO_ERR_IN_USE)
        << "_with is a request too";
    ASSERT_EQ(ecuio_session_close(s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &ok, 1, 0),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_session_destroy(s);
}

/* Through the worker: the request ends, and the session takes the next */
TEST_F(ClearRequestTest, TheSessionTakesTheNextRequestOnceOneEnds)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    ecuio_channel_diagnostics_t d{};
    ASSERT_EQ(ecuio_session_get_channel_diagnostics(s, 0, &d), ECUIO_OK);
    const ecuio_clear_target_t first = {0, d.generation, {0, 0}};
    ASSERT_EQ(ecuio_session_clear_diagnostics_set(s, &first, 1, 0), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    ecuio_status_t again = ECUIO_ERR_IN_USE;
    EXPECT_TRUE(poll(
        [&] {
            if (ecuio_session_get_channel_diagnostics(s, 0, &d) != ECUIO_OK ||
                d.clear != ECUIO_CLEAR_CLEARED ||
                (d.flags & ECUIO_DIAG_COMPLETE) == 0) {
                return false;
            }
            const ecuio_clear_target_t next = {0, d.generation, {0, 0}};
            again = ecuio_session_clear_diagnostics_set(s, &next, 1, 0);
            return again != ECUIO_ERR_IN_USE;
        },
        3000));
    EXPECT_EQ(again, ECUIO_OK);
    ecuio_session_destroy(s);
}

/* Each target's own 14 on its own channel after the one judgment, never
 * a 04; a read asked meanwhile waits for the settle; the codes and the
 * J1979 report are read again, the outcome kept */
TEST_F(ClearRequestTest, AModulesOwnClearSendsFourteenAndReadsAgain)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(3));
    m.read_codes({1, 2});
    const uint32_t diag = m.e.chans[1].diag.generation;
    ASSERT_TRUE(m.own({1, 2}));
    ecuio_engine_read_codes(&m.e, 1, 0, 2);
    for (int i = 0; i < 3000 && m.codes(1).clear != ECUIO_CLEAR_CLEARED; ++i) {
        m.step();
    }
    EXPECT_EQ(m.codes(1).flags & (ECUIO_MODULE_CODES_READING |
                                  ECUIO_MODULE_CODES_COMPLETE),
              ECUIO_MODULE_CODES_READING)
        << "the settle's report is no read after";
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kRpm), Chans{0});
    EXPECT_TRUE(m.senders(kClear).empty());
    EXPECT_EQ(m.set_of(kAll), (Chans{1, 2}));
    const int64_t at = m.first(kAll);
    EXPECT_EQ(m.sent_on(1, kList), m.sent_on(1, kList, at))
        << "the read asked meanwhile waited";
    for (uint32_t c : {1u, 2u}) {
        const ecuio_module_codes_t& r = m.codes(c);
        EXPECT_EQ(r.clear, ECUIO_CLEAR_CLEARED) << c;
        EXPECT_EQ(r.clear_group, ECUIO_MODULE_CLEAR_ALL) << c;
        EXPECT_EQ(r.flags & (ECUIO_MODULE_CODES_COMPLETE |
                             ECUIO_MODULE_CODES_CLEARING |
                             ECUIO_MODULE_CODES_CLEAR_RPM),
                  ECUIO_MODULE_CODES_COMPLETE | ECUIO_MODULE_CODES_CLEAR_RPM)
            << c;
        EXPECT_EQ(m.sent_on(c, kList, at), 1u) << c << ": read again";
        EXPECT_EQ(m.clear_of(c), ECUIO_CLEAR_NONE) << c << ": no 04";
    }
    EXPECT_EQ(m.codes(1).read_id, 2u);
    EXPECT_GT(m.e.chans[1].diag.generation, diag) << "J1979's read again";
    EXPECT_NE(m.e.chans[1].diag.flags & ECUIO_DIAG_COMPLETE, 0u);
    ecuio_engine_read_codes(&m.e, 1, 0, 3);
    m.until(m.now + 1000 * kMs);
    EXPECT_EQ(m.codes(1).read_id, 3u);
    EXPECT_EQ(m.codes(1).clear, ECUIO_CLEAR_NONE) << "a later read's own";
    EXPECT_EQ(m.codes(1).flags & ECUIO_MODULE_CODES_CLEAR_RPM, 0u);
}

/* The group's three bytes, high first; past 24 bits is no request */
TEST_F(ClearRequestTest, AModulesClearCarriesItsGroup)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    m.read_codes({1});
    EXPECT_FALSE(m.own({1}, 0x1000000u));
    EXPECT_EQ(m.codes(1).clear, ECUIO_CLEAR_REPORT_CHANGED);
    ASSERT_TRUE(m.own({1}, 0x123456u));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.set_of({0x14, 0x12, 0x34, 0x56}), Chans{1});
    EXPECT_EQ(m.codes(1).clear_group, 0x123456u);
    EXPECT_EQ(m.senders(kRpm), Chans{0})
        << "one judgment, the second request's";
}

/* A target's gate: nothing of the request goes for a module whose codes
 * report moved or reads, whose 19 02 wasn't answered, part-written or
 * functional */
TEST_F(ClearRequestTest, AModulesClearPassesItsGateOrSendsNothing)
{
    struct Row {
        const char* name;
        Bytes list_reply;
        std::function<void(Clears&)> before;
        uint32_t behind;
        uint8_t outcome;
        bool read_later;
    };
    const Bytes listed = Clears::answer(kList);
    const auto none = [](Clears&) {};
    const Row rows[] = {
        {"moved", listed, none, 1, ECUIO_CLEAR_REPORT_CHANGED, true},
        {"reading", listed,
         [](Clears& m) { ecuio_engine_read_codes(&m.e, 1, 0, 2); }, 0,
         ECUIO_CLEAR_REPORT_CHANGED, true},
        {"refused", {0x7F, 0x19, 0x11}, none, 0, ECUIO_CLEAR_NOT_READ, true},
        {"silent", {}, none, 0, ECUIO_CLEAR_NOT_READ, true},
        {"asked again", listed,
         [](Clears& m) { m.e.chans[1].codes.again = true; }, 0,
         ECUIO_CLEAR_REPORT_CHANGED, true},
        {"part-written", listed,
         [](Clears& m) { m.e.chans[1].part_written = true; }, 0,
         ECUIO_CLEAR_REPORT_CHANGED, false},
        {"functional", listed,
         [](Clears& m) { m.e.chans[1].functional = true; }, 0,
         ECUIO_CLEAR_REPORT_CHANGED, false},
    };
    for (const Row& row : rows) {
        const auto held = std::make_unique<Clears>();
        Clears& m = *held;
        m.respond = [&row](uint32_t c, const Bytes& q) {
            return c == 1 && q == kList ? row.list_reply : Clears::answer(q);
        };
        ASSERT_NO_FATAL_FAILURE(m.make(2));
        m.read_codes({1});
        row.before(m);
        EXPECT_FALSE(m.own({1}, ECUIO_MODULE_CLEAR_ALL, 0, row.behind))
            << row.name;
        m.until(m.now + 1000 * kMs);
        EXPECT_TRUE(m.senders(kRpm).empty()) << row.name;
        EXPECT_TRUE(m.senders(kAll).empty()) << row.name;
        EXPECT_EQ(m.codes(1).clear, row.outcome) << row.name;
        EXPECT_EQ(m.codes(1).flags & ECUIO_MODULE_CODES_CLEARING, 0u)
            << row.name;
        if (row.read_later) {
            ecuio_engine_read_codes(&m.e, 1, 0, 9);
            m.until(m.now + 1000 * kMs);
            EXPECT_EQ(m.codes(1).read_id, 9u) << row.name;
            EXPECT_EQ(m.codes(1).clear, ECUIO_CLEAR_NONE)
                << row.name << ": a read it doesn't owe";
        }
    }
}

/* With no row asking 0C, the engine is the module on J1979's reply ID */
TEST_F(ClearRequestTest, AModulesClearWaitsOnTheEngine)
{
    const uint32_t both =
        ECUIO_MODULE_CODES_CLEAR_RPM | ECUIO_MODULE_CODES_CLEAR_KMH;
    const uint8_t none = ECUIO_CLEAR_NO_ENGINE_SPEED;
    const std::pair<bool, uint32_t> rows[] = {
        {true, 0x760}, {false, 0x7E8}, {false, 0x18DAF110}, {false, 0x760}};
    for (const auto& [engine_row, rx0] : rows) {
        const bool engine = engine_row || rx0 != 0x760;
        const auto held = std::make_unique<Clears>();
        Clears& m = *held;
        Bytes rpm = {0x41, 0x0C, 0x1F, 0x40};
        m.respond = [&rpm](uint32_t, const Bytes& q) {
            return q == kRpm ? rpm : Clears::answer(q);
        };
        ASSERT_NO_FATAL_FAILURE(m.make(2, engine_row));
        const uint32_t rx[] = {rx0, 0x7E9}, tx[] = {0x7E0, 0x7E1};
        ecuio_setup_channels(&m.e, rx, tx, 2);
        m.read_codes({1});
        std::vector<uint8_t> got;
        for (const uint32_t flags :
             {0u, 0u, ECUIO_CLEAR_ALLOW_RUNNING | ECUIO_CLEAR_ALLOW_MOVING}) {
            ASSERT_TRUE(m.own({1}, ECUIO_MODULE_CLEAR_ALL, flags));
            m.until(m.now + 2000 * kMs);
            got.push_back(m.codes(1).clear);
            rpm = {0x41, 0x0C, 0x00, 0x00};
        }
        const uint8_t first = engine ? ECUIO_CLEAR_ENGINE_RUNNING : none,
                      then = engine ? ECUIO_CLEAR_CLEARED : none;
        EXPECT_EQ(got,
                  (std::vector<uint8_t>{first, then, ECUIO_CLEAR_CLEARED}));
        EXPECT_EQ(m.set_of(kRpm), (engine ? Chans{0, 0, 0} : Chans{})) << rx0;
        EXPECT_EQ(m.codes(1).flags & both,
                  engine ? both : ECUIO_MODULE_CODES_CLEAR_KMH)
            << rx0;
    }
}

/* A 54 or no answer reads the codes and the J1979 report again; a
 * refusal reads nothing */
TEST_F(ClearRequestTest, AModulesClearsAnswerSaysWhetherItsReadAgain)
{
    struct Row {
        const char* name;
        Bytes reply;
        Bytes then;
        int64_t then_ms;
        uint8_t outcome;
        uint8_t nrc;
        size_t reads;
    };
    const Bytes pending = {0x7F, 0x14, 0x78};
    const Row rows[] = {
        {"54", {0x54}, {}, 0, ECUIO_CLEAR_CLEARED, 0, 1},
        {"refused", {0x7F, 0x14, 0x22}, {}, 0, ECUIO_CLEAR_REFUSED, 0x22, 0},
        {"silent", {}, {}, 0, ECUIO_CLEAR_UNANSWERED, 0, 1},
        {"78 then 54", pending, {0x54}, 3000, ECUIO_CLEAR_CLEARED, 0, 1},
        {"78 alone", pending, {}, 0, ECUIO_CLEAR_UNANSWERED, 0, 1},
        {"a 44", {0x44}, {}, 0, ECUIO_CLEAR_UNANSWERED, 0, 1},
        {"54 past the wait", {}, {0x54}, 2000, ECUIO_CLEAR_UNANSWERED, 0, 1},
    };
    for (const Row& row : rows) {
        const auto held = std::make_unique<Clears>();
        Clears& m = *held;
        m.follow_us = row.then_ms * kMs;
        m.respond = [&row, &m](uint32_t c, const Bytes& q) {
            if (q != kAll) {
                return Clears::answer(q);
            }
            m.follow[c] = row.then;
            return row.reply;
        };
        ASSERT_NO_FATAL_FAILURE(m.make(2));
        m.read_codes({1});
        const uint32_t diag = m.e.chans[1].diag.generation;
        ASSERT_TRUE(m.own({1}));
        m.until(m.now + 9000 * kMs);
        const int64_t at = m.first(kAll);
        EXPECT_EQ(m.codes(1).clear, row.outcome) << row.name;
        EXPECT_EQ(m.codes(1).clear_nrc, row.nrc) << row.name;
        EXPECT_EQ(m.sent_on(1, kList, at), row.reads) << row.name;
        EXPECT_EQ(m.e.chans[1].diag.generation > diag, row.reads > 0)
            << row.name;
        ecuio_engine_read_codes(&m.e, 1, 0, 9);
        m.until(m.now + 1000 * kMs);
        EXPECT_EQ(m.codes(1).clear, ECUIO_CLEAR_NONE) << row.name;
    }
}

/* The call's refusals for a module's own clear, then one through the
 * mock's worker: 54, the codes gone, a second request refused while it
 * runs */
TEST_F(ClearRequestTest, AModulesClearCallRefusesThenClearsTheMock)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    ecuio_module_codes_t r{};
    const ecuio_module_clear_t unread = {0, 0, ECUIO_MODULE_CLEAR_ALL, 0};
    EXPECT_EQ(ecuio_session_clear_module_codes(s, nullptr, 1, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_clear_module_codes(s, &unread, 1, 0),
              ECUIO_ERR_REPORT_CHANGED)
        << "never read";
    const ecuio_module_clear_t bad[] = {
        {1, 0, ECUIO_MODULE_CLEAR_ALL, 0},
        {0, 0, 0x1000000u, 0},
        {0, 0, ECUIO_MODULE_CLEAR_ALL, 1},
    };
    for (const ecuio_module_clear_t& t : bad) {
        EXPECT_EQ(ecuio_session_clear_module_codes(s, &t, 1, 0),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << t.channel << " " << t.group << " " << t.reserved;
    }
    EXPECT_EQ(ecuio_session_clear_module_codes(s, &unread, 1, 0x4u),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_channel_diagnostics_t d{};
    ASSERT_EQ(ecuio_session_get_channel_diagnostics(s, 0, &d), ECUIO_OK);
    {
        const std::lock_guard<std::mutex> lock(s->clear_mutex);
        ++s->clear_requests;
    }
    EXPECT_EQ(ecuio_session_clear_module_codes(s, &unread, 1, 0),
              ECUIO_ERR_REPORT_CHANGED)
        << "a clear still counted as running: the stale report first";
    EXPECT_EQ(ecuio_session_clear_diagnostics(s, 0, d.generation + 1),
              ECUIO_ERR_REPORT_CHANGED);
    {
        const std::lock_guard<std::mutex> lock(s->clear_mutex);
        s->clear_ended = s->clear_requests;
    }
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    uint32_t id = 0;
    ASSERT_EQ(ecuio_session_read_module_codes(s, 0, 0, &id), ECUIO_OK);
    ASSERT_TRUE(poll(
        [&] {
            return ecuio_session_get_module_codes(s, 0, &r) == ECUIO_OK &&
                   (r.flags & ECUIO_MODULE_CODES_COMPLETE) != 0 &&
                   r.read_id >= id;
        },
        3000));
    ASSERT_GT(r.held, 0u);
    const ecuio_module_clear_t ok = {0, r.generation, ECUIO_MODULE_CLEAR_ALL,
                                     0};
    s->part_written.fetch_or(1u);
    EXPECT_EQ(ecuio_session_clear_module_codes(s, &ok, 1, 0), ECUIO_ERR_IN_USE)
        << "part-written";
    s->part_written.fetch_and(~1u);
    const uint32_t tx = s->module_tx[0];
    s->module_tx[0] = 0x7DF;
    EXPECT_EQ(ecuio_session_clear_module_codes(s, &ok, 1, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a module's own clear goes to its physical ID: channel 0 is "
                 "functional");
    s->module_tx[0] = tx;
    s->codes.askable = false;
    EXPECT_EQ(ecuio_session_clear_module_codes(s, &ok, 1, 0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a session that asks nothing";
    s->codes.askable = true;
    ASSERT_EQ(
        ecuio_session_clear_module_codes(s, &ok, 1, ECUIO_CLEAR_ALLOW_RUNNING),
        ECUIO_OK);
    EXPECT_EQ(ecuio_session_clear_module_codes(s, &ok, 1, 0), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a clear of trouble codes is under way in this session");
    EXPECT_TRUE(poll(
        [&] {
            return ecuio_session_get_module_codes(s, 0, &r) == ECUIO_OK &&
                   r.clear == ECUIO_CLEAR_CLEARED &&
                   (r.flags & ECUIO_MODULE_CODES_COMPLETE) != 0;
        },
        3000));
    EXPECT_EQ(r.held, 0u) << "the mock's codes gone";
    ecuio_session_destroy(s);
}
