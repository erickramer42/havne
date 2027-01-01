#include "../case_rows.h"
#include "test_obd2_support.h"

#include "request/request_setup.h"
#include "session.h"
#include "transports/elm327_legacy.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
const Bytes kRpm = {0x01, 0x0C};
const Bytes kSpeed = {0x01, 0x0D};
const Bytes kClear = {0x04};
const Bytes kAll = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kCount = {0x19, 0x01, 0xAF};
const Bytes kList = {0x19, 0x02, 0xAF};

struct Clears : EngineSteps {
    std::vector<Bytes> follow;
    int64_t follow_us = 0;

    Clears()
    {
        respond = [](uint32_t, const Bytes& q) { return answer(q); };
    }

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
        ASSERT_TRUE(init(chans));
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

    void next_reply(uint32_t c) override
    {
        if (!follow[c].empty()) {
            reply[c].swap(follow[c]);
            follow[c].clear();
            reply_at[c] = now + follow_us;
        }
    }

    bool request(const std::vector<uint32_t>& chans, uint32_t flags = 0)
    {
        std::vector<ecuio_clear_target_t> t;
        for (uint32_t c : chans) {
            t.push_back({c, e.chans[c].diag.generation, {0, 0}});
        }
        return ecuio_engine_clear_request(
            &e, t.data(), static_cast<uint32_t>(t.size()), flags);
    }

    std::vector<uint32_t> senders(const Bytes& q) const
    {
        std::vector<uint32_t> out;
        for (const EngineSent& s : sent) {
            if (s.once && s.bytes == q) {
                out.push_back(s.c);
            }
        }
        return out;
    }

    std::vector<uint32_t> set_of(const Bytes& q) const
    {
        std::vector<uint32_t> out = senders(q);
        std::sort(out.begin(), out.end());
        return out;
    }

    int64_t first(const Bytes& q) const
    {
        for (const EngineSent& s : sent) {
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

    size_t sent_on(uint32_t c, const Bytes& q, int64_t t = 0) const
    {
        return static_cast<size_t>(
            std::count_if(sent.begin(), sent.end(), [&](const EngineSent& s) {
                return s.once && s.c == c && s.bytes == q && s.at >= t;
            }));
    }
};

using Chans = std::vector<uint32_t>;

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

CASE_ROWS(speeds_are, DiagnosticsFx);

CASE_ROW(speeds_are, the_rpm_and_speed_are_judged_once_for_all_targets, fixture)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(4));
    ASSERT_TRUE(m.request({0, 1, 2, 3}, ECUIO_CLEAR_ALLOW_RUNNING));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kRpm), Chans{0});
    EXPECT_EQ(m.senders(kSpeed), Chans{0});
    EXPECT_EQ(m.set_of(kClear), (Chans{0, 1, 2, 3}));
    for (const EngineSent& s : m.sent) {
        if (s.bytes == kClear) {
            EXPECT_GE(s.at, m.first(kSpeed) + 4 * kMs) << "on " << s.c;
        }
    }
    for (uint32_t c = 0; c < 4; ++c) {
        EXPECT_EQ(m.clear_of(c), ECUIO_CLEAR_CLEARED) << c;
        EXPECT_EQ(m.e.chans[c].diag.flags &
                      (ECUIO_DIAG_CLEAR_RPM | ECUIO_DIAG_CLEAR_KMH),
                  ECUIO_DIAG_CLEAR_RPM | ECUIO_DIAG_CLEAR_KMH)
            << c;
    }
}

CASE_ROW(speeds_are, the_rpm_comes_from_the_engine_module_when_it_is_no_target,
         fixture)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    ASSERT_TRUE(ecuio_engine_clear(&m.e, 1, m.e.chans[1].diag.generation));
    m.until(m.now + 3000 * kMs);
    EXPECT_EQ(m.senders(kRpm), Chans{0});
    EXPECT_EQ(m.set_of(kClear), Chans{1});
    EXPECT_EQ(m.clear_of(1), ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(m.clear_of(0), ECUIO_CLEAR_NONE) << "no target";
}

CASE_ROW(speeds_are, the_speed_comes_from_the_first_module_answering_one_d,
         fixture)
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

CASE_ROW(speeds_are, no_speed_from_any_module_sends_nothing, fixture)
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

CASE_ROW(speeds_are, no_engine_module_means_no_rpm_for_every_target, fixture)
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

    static Clears held;
    ASSERT_NO_FATAL_FAILURE(held.make(2));
    held.e.chans[0].part_written = true;
    EXPECT_FALSE(held.request({0})) << "a part-written target";
    ASSERT_TRUE(held.request({1}));
    held.until(held.now + 3000 * kMs);
    EXPECT_TRUE(held.senders(kRpm).empty()) << "a part-written engine module";
    EXPECT_EQ(held.clear_of(1), ECUIO_CLEAR_NO_ENGINE_SPEED);
    held.sent.clear();
    ASSERT_TRUE(held.request({1}, ECUIO_CLEAR_ALLOW_RUNNING))
        << "the first ended: none under way";
    held.until(held.now + 3000 * kMs);
    EXPECT_EQ(held.senders(kSpeed), Chans{1}) << "never the part-written one";
    EXPECT_EQ(held.set_of(kClear), Chans{1});
}

CASE_ROW(speeds_are, a_functional_or_unpaired_channel_is_never_cleared_or_asked,
         fixture)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(3));
    m.e.chans[1].functional = true;
    m.e.chans[2].unpaired = true;
    EXPECT_FALSE(m.request({1})) << "a functional 04";
    EXPECT_FALSE(m.request({2})) << "an unpaired 04";
    m.until(m.now + 3000 * kMs);
    EXPECT_TRUE(m.senders(kRpm).empty());
    EXPECT_TRUE(m.senders(kClear).empty());

    static Clears f;
    ASSERT_NO_FATAL_FAILURE(f.make(2));
    f.e.chans[0].functional = true;
    ASSERT_TRUE(f.request({1}));
    f.until(f.now + 3000 * kMs);
    EXPECT_TRUE(f.senders(kRpm).empty()) << "a functional 01 0C";
    EXPECT_TRUE(f.senders(kClear).empty());
    EXPECT_EQ(f.clear_of(1), ECUIO_CLEAR_NO_ENGINE_SPEED);
}

CASE_ROW(speeds_are, the_allow_flags_apply_to_the_whole_request, fixture)
{
    const auto driving = [](uint32_t, const Bytes& q) {
        if (q == kRpm) {
            return Bytes{0x41, 0x0C, 0x1F, 0x40};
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

TEST(ClearRequestTest, TheSpeedsAreJudgedOnceAndTheFlagsApplyToAllTargets)
{
    CASE_ROWS_RUN(speeds_are);
}

CASE_ROWS(target_or, DiagnosticsFx);

CASE_ROW(target_or,
         a_target_whose_report_moved_is_report_changed_and_the_rest_go, fixture)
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

CASE_ROW(target_or, a_target_with_no_positive_emissions_answer_is_not_cleared,
         fixture)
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

CASE_ROW(target_or, a_second_request_while_one_runs_is_refused, fixture)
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

CASE_ROW(target_or, a_module_stays_open_until_its_after_read_ends, fixture)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    ASSERT_TRUE(m.request({1}));
    want_module(&m.e, 1, 0);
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

CASE_ROW(target_or, a_clear_of_a_closed_never_read_module_is_report_changed,
         fixture)
{
    static Clears m;
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    want_module(&m.e, 1, 0);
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

CASE_ROW(target_or, a_request_refuses_a_bad_target_list, fixture)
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

TEST(ClearRequestTest, ATargetOrASessionNotReadyIsLeftOutOrRefused)
{
    CASE_ROWS_RUN(target_or);
}

CASE_ROWS(modules_own, DiagnosticsFx);

CASE_ROW(modules_own, a_modules_own_clear_sends_fourteen_and_reads_again,
         fixture)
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

CASE_ROW(modules_own, a_modules_clear_carries_its_group, fixture)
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

CASE_ROW(modules_own, a_modules_clear_passes_its_gate_or_sends_nothing, fixture)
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
        {"asked again", listed,
         [](Clears& m) { m.e.chans[1].codes.again = true; }, 0,
         ECUIO_CLEAR_REPORT_CHANGED, true},
        {"part-written", listed,
         [](Clears& m) { m.e.chans[1].part_written = true; }, 0,
         ECUIO_CLEAR_REPORT_CHANGED, false},
        {"functional", listed,
         [](Clears& m) { m.e.chans[1].functional = true; }, 0,
         ECUIO_CLEAR_REPORT_CHANGED, false},
        {"unpaired", listed, [](Clears& m) { m.e.chans[1].unpaired = true; }, 0,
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

CASE_ROW(modules_own, a_modules_clear_goes_whatever_its_read_answered,
         fixture)
{
    const struct {
        const char* name;
        Bytes count, list;
    } rows[] = {
        {"listed", Clears::answer(kCount), Clears::answer(kList)},
        {"list refused", Clears::answer(kCount), {0x7F, 0x19, 0x11}},
        {"list silent", Clears::answer(kCount), {}},
        {"count and list silent", {}, {}},
    };
    for (const auto& row : rows) {
        const auto held = std::make_unique<Clears>();
        Clears& m = *held;
        m.respond = [&row](uint32_t c, const Bytes& q) {
            return c == 1 && q == kCount  ? row.count
                   : c == 1 && q == kList ? row.list
                                          : Clears::answer(q);
        };
        ASSERT_NO_FATAL_FAILURE(m.make(2));
        m.read_codes({1});
        EXPECT_TRUE(m.own({1})) << row.name;
        m.until(m.now + 3000 * kMs);
        EXPECT_EQ(m.set_of(kAll), Chans{1}) << row.name;
        EXPECT_EQ(m.codes(1).clear, ECUIO_CLEAR_CLEARED) << row.name;
    }
}

CASE_ROW(modules_own, a_modules_clear_waits_on_the_engine, fixture)
{
    const uint32_t both =
        ECUIO_MODULE_CODES_CLEAR_RPM | ECUIO_MODULE_CODES_CLEAR_KMH;
    const uint8_t none = ECUIO_CLEAR_NO_ENGINE_SPEED;
    constexpr uint32_t kNone = UINT32_MAX;
    const struct {
        bool engine_row;
        uint32_t rx0, rx1, tx0, engine;
    } rows[] = {{true, 0x760, 0x7E9, 0x740, 0},
                {true, 0x760, 0x7E9, 0x7E0, kNone},
                {false, 0x7E8, 0x7E9, 0x7E0, 0},
                {false, 0x18DAF110, 0x7E9, 0x7E0, kNone},
                {false, 0x760, 0x7E9, 0x7E0, kNone},
                {false, 0x7E8, 0x7E9, 0x7DF, kNone},
                {false, 0x7E8, 0x7E9, 0x7E1, kNone},
                {false, 0x7E8, 0x7E8, 0x7E0, 0},
                {true, 0x760, 0x7E8, 0x740, 0}};
    for (const auto& row : rows) {
        const bool engine = row.engine != kNone;
        const auto held = std::make_unique<Clears>();
        Clears& m = *held;
        Bytes rpm = {0x41, 0x0C, 0x1F, 0x40};
        m.respond = [&rpm](uint32_t, const Bytes& q) {
            return q == kRpm ? rpm : Clears::answer(q);
        };
        ASSERT_NO_FATAL_FAILURE(m.make(2, row.engine_row));
        const uint32_t rx[] = {row.rx0, row.rx1}, tx[] = {row.tx0, row.rx1 - 8};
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
        EXPECT_EQ(
            m.set_of(kRpm),
            (engine ? Chans{row.engine, row.engine, row.engine} : Chans{}))
            << row.rx0 << " " << row.tx0;
        EXPECT_EQ(m.codes(1).flags & both,
                  engine ? both : ECUIO_MODULE_CODES_CLEAR_KMH)
            << row.rx0;
    }
}

CASE_ROW(modules_own, a_modules_clears_answer_says_whether_its_read_again,
         fixture)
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
        {"78 then 54 at 150 ms",
         pending,
         {0x54},
         150,
         ECUIO_CLEAR_CLEARED,
         0,
         1},
        {"78 then 54 at the edge",
         pending,
         {0x54},
         5049,
         ECUIO_CLEAR_CLEARED,
         0,
         1},
        {"78 then 54 past",
         pending,
         {0x54},
         5051,
         ECUIO_CLEAR_UNANSWERED,
         0,
         1},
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

CASE_ROW(modules_own, a_modules_clear_call_refuses_then_clears_the_mock,
         fixture)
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
    EXPECT_EQ(ecuio_session_read_module_codes(s, 0, 0, &id), ECUIO_ERR_IN_USE)
        << "a held module gets no read";
    EXPECT_EQ(ecuio_session_read_diagnostics_channel(s, 0), ECUIO_ERR_IN_USE);
    s->part_written.fetch_and(~1u);
    const uint32_t tx = s->module_tx[0];
    const ecuio_clear_target_t obd = {0, d.generation, {0, 0}};
    for (const uint32_t other : {0x7DFu, 0x18DB10F1u, s->module_rx[0]}) {
        s->module_tx[0] = other;
        EXPECT_EQ(ecuio_session_clear_module_codes(s, &ok, 1, 0),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << other;
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "channel 0's request ID isn't one module's own (a "
                     "functional ID, or not its reply ID's pair): it is "
                     "never unlocked, written, reset or cleared");
        EXPECT_EQ(ecuio_session_clear_diagnostics_set(s, &obd, 1, 0),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << "a functional or unpaired 04: " << other;
    }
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

TEST(ClearRequestTest, AModulesOwnClearIsGatedAndReadsAgain)
{
    CASE_ROWS_RUN(modules_own);
}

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
} // namespace
