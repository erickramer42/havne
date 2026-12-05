// File/layer: tests/test_request_modules.cpp | test_obd2, Qt-free
// Testing: UNIT: RequestModulesTest (a module open while a reason holds it,
//          closing once what it began settles, and what a reopen keeps:
//          request_engine_modules.h; ADR-0065 step 5), RequestQuietTest's and
//          RequestTurnsTest's closed-module cases

#include "case_rows.h"
#include "test_obd2_support.h"

#include "../core/src/request_turns.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace {

constexpr uint8_t kRange = ECUIO_ENGINE_REASON_RANGE;
constexpr uint8_t kRead = ECUIO_ENGINE_REASON_READ;

struct Modules : EngineSteps {
    void make(uint32_t chans) { ASSERT_TRUE(init(chans)); }

    void row(uint32_t c, uint8_t pid)
    {
        const uint8_t q[2] = {0x01, pid};
        ASSERT_EQ(ecuio_engine_add(&e, c, q, 2),
                  ecuio_engine_add_result::added);
    }

    uint8_t state(uint32_t c) const { return e.chans[c].module_state; }
};

CASE_ROWS(module_stays, Modules);

CASE_ROW(module_stays, a_closed_modules_frame_is_not_taken, m)
{
    ASSERT_NO_FATAL_FAILURE(m.make(2));
    ASSERT_NO_FATAL_FAILURE(m.row(1, 0x0C));
    ecuio_engine_module_want(&m.e, 1, 0);
    (void)ecuio_engine_modules_settle(&m.e, 0);
    const Bytes rpm = {0x41, 0x0C, 0x1A, 0xF8};
    EXPECT_EQ(ecuio_engine_on_frame(&m.e, 1, rpm.data(), 4, 0, nullptr),
              ecuio_reply::none);
    EXPECT_EQ(m.e.answering & (1u << 1), 0u);
    EXPECT_FALSE(m.e.chans[1].heard);
}

CASE_ROW(module_stays, reasons_add_up_and_each_drop_closes_only_the_last, m)
{
    ASSERT_NO_FATAL_FAILURE(m.make(1));
    ASSERT_NO_FATAL_FAILURE(m.row(0, 0x0C));
    ecuio_engine_module_want(&m.e, 0, kRange);
    (void)ecuio_engine_modules_settle(&m.e, 0);
    EXPECT_EQ(m.state(0), ECUIO_MODULE_STATE_OPEN) << "RANGE still holds it";
    ecuio_engine_module_want(&m.e, 0, 0);
    (void)ecuio_engine_modules_settle(&m.e, 0);
    EXPECT_EQ(m.state(0), ECUIO_MODULE_STATE_CLOSED);
    ecuio_engine_module_want(&m.e, 0, kRead);
    EXPECT_EQ(m.state(0), ECUIO_MODULE_STATE_OPEN);
}

CASE_ROW(module_stays, a_module_stays_open_while_its_clear_runs, m)
{
    fake_ecu::reset_diagnostics();
    ASSERT_NO_FATAL_FAILURE(m.make(1));
    m.respond = [](uint32_t, const Bytes& q) {
        return q == Bytes{0x01, 0x0C} ? Bytes{0x41, 0x0C, 0x00, 0x00}
                                      : fake_reply(q);
    };
    ecuio_engine_diagnose(&m.e, ecuio_obd2_signal_set());
    m.until(2000 * kMs);
    ecuio_channel_diagnostics_t d;
    ecuio_engine_diagnostics(&m.e, 0, &d);
    ASSERT_TRUE(d.flags & ECUIO_DIAG_COMPLETE);
    m.e.rpm_module = 0; /* the engine module */
    ASSERT_TRUE(ecuio_engine_clear(&m.e, 0, d.generation));
    ecuio_engine_module_want(&m.e, 0, 0);
    bool closed_mid_clear = false;
    bool cleared = false;
    while (m.now < 6000 * kMs) {
        m.step();
        ecuio_engine_diagnostics(&m.e, 0, &d);
        cleared = cleared || d.clear == ECUIO_CLEAR_CLEARED;
        const bool reading = (d.flags & ECUIO_DIAG_COMPLETE) == 0;
        closed_mid_clear = closed_mid_clear ||
                           (m.state(0) == ECUIO_MODULE_STATE_CLOSED &&
                            (reading || !cleared));
    }
    EXPECT_TRUE(cleared);
    EXPECT_FALSE(closed_mid_clear) << "closed before the read after the clear";
    EXPECT_TRUE(d.flags & ECUIO_DIAG_COMPLETE);
    EXPECT_EQ(m.state(0), ECUIO_MODULE_STATE_CLOSED);
}

CASE_ROW(module_stays,
         a_closing_module_leaves_its_session_and_only_a_read_enters_it, m)
{
    ASSERT_NO_FATAL_FAILURE(m.make(1));
    ASSERT_NO_FATAL_FAILURE(m.row(0, 0x0C));
    m.respond = [](uint32_t, const Bytes& q) {
        if (q[0] == 0x10) {
            return Bytes{0x50, q[1], 0x00, 0x32, 0x01, 0xF4};
        }
        return fake_reply(q);
    };
    ASSERT_TRUE(ecuio_engine_session(&m.e, ECUIO_SESSION_EXTENDED,
                                      ECUIO_ENGINE_KEEPALIVE_US));
    m.until(200 * kMs);
    ASSERT_EQ(m.e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    ecuio_engine_module_want(&m.e, 0, 0);
    const size_t at = m.sent.size();
    m.until(m.now + 200 * kMs);
    ASSERT_EQ(m.sent.size(), at + 1);
    EXPECT_EQ(m.sent[at].bytes, (Bytes{0x10, 0x01}));
    EXPECT_EQ(m.state(0), ECUIO_MODULE_STATE_CLOSED);
    ecuio_engine_module_want(&m.e, 0, kRange);
    EXPECT_EQ(m.e.chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
    ecuio_engine_module_want(&m.e, 0, 0);
    m.until(m.now + 200 * kMs);
    ASSERT_EQ(m.state(0), ECUIO_MODULE_STATE_CLOSED);
    ecuio_engine_module_want(&m.e, 0, kRange | kRead);
    EXPECT_EQ(m.e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERING);
}

} // namespace

TEST(RequestModulesTest, AModuleStaysOpenWhileItsClearRuns)
{
    CASE_ROWS_RUN(module_stays);
}
