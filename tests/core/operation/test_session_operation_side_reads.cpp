#include "session_flash_support.h"

#include "../../../core/src/request/request_did_read.h"
#include "../../../core/src/request/request_monitor_read.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace {
using namespace session_operation;
using namespace session_flash;

enum class Side { dids, probe, monitors };
enum class At { armed, before_floor, past_floor };

const Side kSides[] = {Side::dids, Side::probe, Side::monitors};

const char* name_of(Side side)
{
    return side == Side::dids    ? "read_dids"
           : side == Side::probe ? "probe_module"
                                 : "read_monitors";
}

const char* name_of(At at)
{
    return at == At::armed          ? "armed"
           : at == At::before_floor ? "running before the first erase"
                                    : "running past the first erase";
}

bool is_block_two(const Bytes& q)
{
    return q.size() > 1 && q[0] == 0x36 && q[1] == 0x02;
}

ecuio_status_t ask(Bench& b, Side side, uint32_t* id)
{
    if (side == Side::probe) {
        return ecuio_session_probe_module(b.s, 0, id);
    }
    if (side == Side::monitors) {
        return ecuio_session_read_monitors(b.s, 0, id);
    }
    ecuio_did_read_t r{};
    r.length = 3;
    r.request[0] = 0x22;
    r.request[1] = 0xF1;
    r.request[2] = 0x86;
    return ecuio_session_read_dids(b.s, &r, id);
}

struct Seen {
    uint32_t id = 0;
    uint32_t state = 0;
    uint32_t outcome = 0;
    uint32_t nrc = 0;
    uint32_t flags = 0;
};

Seen seen(const Bench& b, Side side)
{
    Seen out;
    if (side == Side::monitors) {
        auto r = std::make_unique<ecuio_monitor_report_t>();
        r->struct_size = sizeof *r;
        EXPECT_EQ(ecuio_session_get_monitors(b.s, r.get()), ECUIO_OK);
        out.id = r->read_id;
        out.state = r->state;
        out.outcome = r->outcome;
        out.nrc = r->nrc;
        out.flags = r->flags;
        return out;
    }
    auto a = std::make_unique<ecuio_did_answer_t>();
    EXPECT_EQ(ecuio_session_get_did_answer(b.s, a.get()), ECUIO_OK);
    out.id = a->read_id;
    out.state = a->state;
    out.flags = a->flags;
    return out;
}

bool waiting(const Seen& s, Side side)
{
    return side == Side::monitors ? s.state == ECUIO_MONITOR_READ_WAITING
                                  : s.state == ECUIO_DID_READ_WAITING;
}

struct Sides {
    Bench& b;
    bool taking = true;
    bool busy_sent = false;
    size_t sent = 0;
    std::function<void(const Bytes&)> at;

    explicit Sides(Bench& bench) : b(bench)
    {
        b.each_pass = [this](Bench& x) {
            if (taking) {
                ecuio_take_did_read(x.s, x.e.get(), x.now);
                ecuio_take_monitor_read(x.s, x.e.get(), x.now);
            }
        };
        b.script = [this](const Bytes& q, size_t, Answer* a) {
            const ecuio_engine_talk_state& t = b.e->chans[0].talk;
            if (t.out && (t.kind == ecuio_talk_kind::dids ||
                          t.kind == ecuio_talk_kind::probe ||
                          t.kind == ecuio_talk_kind::monitors)) {
                ++sent;
                if (!run_holds()) {
                    return false;
                }
                a->frames = {Bytes{0x7F, q[0], 0x78}};
                return true;
            }
            if (at) {
                at(q);
            }
            if (!busy_sent && is_block_two(q)) {
                busy_sent = true;
                a->frames = {sim_memory_test::nrc(0x36, 0x21)};
                return true;
            }
            return false;
        };
    }
    Sides(const Sides&) = delete;
    Sides& operator=(const Sides&) = delete;

    bool run_holds() const
    {
        const ecuio_operation::session_run* o = b.s->operation.get();
        const uint8_t stage =
            o == nullptr ? ecuio_operation::kStageIdle : o->stage.load();
        return stage == ecuio_operation::kStageArmed ||
               stage == ecuio_operation::kStageRunning;
    }
};

bool at_point(At at, const Bytes& q)
{
    return at == At::before_floor ? q == Bytes{0x10, 0x02} : is_block_two(q);
}

void served_once_ended(Bench& b, Sides& sides, Side side)
{
    const size_t before = sides.sent;
    uint32_t id = 0;
    ASSERT_EQ(ask(b, side, &id), ECUIO_OK) << ecuio_last_error_detail();
    Seen s;
    for (int i = 0; i < 200; ++i) {
        b.pass();
        s = seen(b, side);
        if (s.id == id && !waiting(s, side)) {
            break;
        }
    }
    EXPECT_EQ(s.id, id);
    EXPECT_FALSE(waiting(s, side)) << "the ended run's session serves it";
    EXPECT_GT(sides.sent, before) << "it went out";
}

void lists_one(Bench& b, Sides& sides)
{
    const Bench::Script side_script = b.script;
    b.script = [&sides, side_script](const Bytes& q, size_t nth, Answer* a) {
        if (sides.run_holds()) {
            return side_script(q, nth, a);
        }
        if (q == Bytes{0x06, 0x00}) {
            ++sides.sent;
            a->frames = {Bytes{0x46, 0x00, 0x80, 0x00, 0x00, 0x00}};
            return true;
        }
        if (q == Bytes{0x06, 0x01}) {
            ++sides.sent;
            a->frames = {Bytes{0x46, 0x01, 0x01, 0x0A, 0x00, 0x05, 0x00, 0x00,
                               0x00, 0x10}};
            return true;
        }
        return side_script(q, nth, a);
    };
}
}

TEST(SessionOperationSideReadTest, ASideReadIsRefusedAtItsCallWhileARunHoldsTheModule)
{
    for (const At at : {At::armed, At::before_floor, At::past_floor}) {
        for (const Side side : kSides) {
            SCOPED_TRACE(std::string(name_of(at)) + ", " + name_of(side));
            Bench b;
            arm(b);
            ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
            Sides sides(b);
            bool asked = false;
            ecuio_status_t got = ECUIO_ERR_NOT_IMPLEMENTED;
            std::string words;
            uint32_t id = 77;
            const auto ask_now = [&] {
                asked = true;
                ecuio_detail_set("an earlier call's");
                got = ask(b, side, &id);
                words = ecuio_last_error_detail();
            };
            if (at != At::armed) {
                sides.at = [&](const Bytes& q) {
                    if (!asked && at_point(at, q)) {
                        ask_now();
                    }
                };
            }
            ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
            if (at == At::armed) {
                ask_now();
            }
            const ecuio_operation_state_t v = b.until_ended(20000);
            ASSERT_TRUE(asked);
            EXPECT_EQ(got, ECUIO_ERR_IN_USE);
            EXPECT_EQ(words, "a run is under way in this session");
            EXPECT_EQ(id, 77u) << "no read id was given";
            const Seen s = seen(b, side);
            EXPECT_EQ(s.id, 0u) << "the slot was never taken";
            EXPECT_EQ(s.state, 0u);
            EXPECT_EQ(sides.sent, 0u) << "nothing of it reached the module";
            EXPECT_TRUE(sides.busy_sent);
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
            if (at == At::past_floor) {
                served_once_ended(b, sides, side);
            }
        }
    }
}

TEST(SessionOperationSideReadTest, ASideReadThatRacedTheStartIsRefusedAtTheWorker)
{
    for (const At at : {At::armed, At::past_floor}) {
        for (const Side side : kSides) {
            SCOPED_TRACE(std::string(name_of(at)) + ", " + name_of(side));
            Bench b;
            arm(b);
            ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
            Sides sides(b);
            sides.taking = false;
            uint32_t id = 0;
            ASSERT_EQ(ask(b, side, &id), ECUIO_OK)
                << "asked while no run was armed: "
                << ecuio_last_error_detail();
            if (at == At::armed) {
                sides.taking = true;
            } else {
                sides.at = [&](const Bytes& q) {
                    sides.taking = sides.taking || is_block_two(q);
                };
            }
            ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
            const ecuio_operation_state_t v = b.until_ended(20000);
            EXPECT_TRUE(sides.taking);
            const Seen s = seen(b, side);
            EXPECT_EQ(s.id, id);
            if (side == Side::monitors) {
                EXPECT_EQ(s.state, ECUIO_MONITOR_READ_DONE);
                EXPECT_EQ(s.outcome, ECUIO_MONITOR_UNSENT);
                EXPECT_EQ(s.nrc, 0u);
                EXPECT_EQ(s.flags & ECUIO_MONITORS_PARTIAL, 0u);
            } else {
                EXPECT_EQ(s.state, ECUIO_DID_READ_BUSY);
            }
            EXPECT_EQ(sides.sent, 0u) << "nothing of it reached the module";
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        }
    }
}

TEST(SessionOperationSideReadTest, ASideTalkOfferedAndUnsentAtTheArmIsWithdrawn)
{
    for (const Side side : kSides) {
        SCOPED_TRACE(name_of(side));
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        Sides sides(b);
        uint32_t id = 0;
        ASSERT_EQ(ask(b, side, &id), ECUIO_OK) << ecuio_last_error_detail();
        ecuio_take_did_read(b.s, b.e.get(), b.now);
        ecuio_take_monitor_read(b.s, b.e.get(), b.now);
        ASSERT_TRUE(b.e->chans[0].talk.offered) << "in the slot, not yet sent";
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        const Seen s = seen(b, side);
        EXPECT_EQ(s.id, id);
        if (side == Side::monitors) {
            EXPECT_EQ(s.state, ECUIO_MONITOR_READ_DONE);
            EXPECT_EQ(s.outcome, ECUIO_MONITOR_UNSENT);
            EXPECT_EQ(s.nrc, 0u);
            EXPECT_EQ(s.flags & ECUIO_MONITORS_PARTIAL, 0u);
        } else {
            EXPECT_EQ(s.state, ECUIO_DID_READ_BUSY);
        }
        EXPECT_EQ(sides.sent, 0u) << "nothing of it reached the module";
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    }
}

TEST(SessionOperationSideReadTest, AMonitorWalkUnderWayAtTheArmStopsBeforeItsNextRequest)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    Sides sides(b);
    uint32_t id = 0;
    ASSERT_EQ(ecuio_session_read_monitors(b.s, 0, &id), ECUIO_OK)
        << ecuio_last_error_detail();
    bool under_way = false;
    for (int i = 0; i < 40 && !under_way; ++i) {
        b.pass();
        ecuio_monitor_slot& m = b.s->monitors;
        const std::lock_guard<std::mutex> lock(m.mutex);
        under_way = m.running && m.walk.count > 0;
    }
    ASSERT_TRUE(under_way) << "the walk listed its monitors";
    const size_t before = sides.sent;
    ASSERT_GT(before, 0u);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(sides.sent, before) << "no 06 went once the run was armed";
    const Seen s = seen(b, Side::monitors);
    EXPECT_EQ(s.id, id);
    EXPECT_EQ(s.state, ECUIO_MONITOR_READ_DONE);
    EXPECT_EQ(s.outcome, ECUIO_MONITOR_UNSENT);
    EXPECT_EQ(s.nrc, 0u);
    EXPECT_NE(s.flags & ECUIO_MONITORS_PARTIAL, 0u);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
}

TEST(SessionOperationSideReadTest, AWalkOfOneListedMonitorAtTheArmEndsUnsentAndPartial)
{
    for (const bool offered : {false, true}) {
        SCOPED_TRACE(offered ? "its 06 01 offered, unsent" : "not offered");
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        Sides sides(b);
        lists_one(b, sides);
        uint32_t id = 0;
        ASSERT_EQ(ecuio_session_read_monitors(b.s, 0, &id), ECUIO_OK)
            << ecuio_last_error_detail();
        for (int i = 0; i < 40 && sides.sent == 0; ++i) {
            b.pass();
        }
        ASSERT_EQ(sides.sent, 1u) << "the walk asked for its bitmap";
        {
            ecuio_monitor_slot& m = b.s->monitors;
            const std::lock_guard<std::mutex> lock(m.mutex);
            ecuio_monitor_settle(m, b.e.get());
            ASSERT_EQ(m.walk.count, 1u) << "one monitor listed";
            ASSERT_FALSE(ecuio_monitors::finished(m.walk));
            ASSERT_TRUE(m.running);
            ASSERT_FALSE(m.out.load());
        }
        if (offered) {
            ecuio_take_monitor_read(b.s, b.e.get(), b.now);
            ASSERT_TRUE(b.s->monitors.out.load());
            ASSERT_TRUE(b.e->chans[0].talk.offered) << "in the slot, not sent";
        }
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(sides.sent, 1u) << "no 06 went once the run was armed";
        EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), Bytes{0x06, 0x01}),
                  0);
        const Seen s = seen(b, Side::monitors);
        EXPECT_EQ(s.id, id);
        EXPECT_EQ(s.state, ECUIO_MONITOR_READ_DONE);
        EXPECT_EQ(s.outcome, ECUIO_MONITOR_UNSENT);
        EXPECT_EQ(s.nrc, 0u);
        EXPECT_NE(s.flags & ECUIO_MONITORS_PARTIAL, 0u);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
        served_once_ended(b, sides, Side::monitors);
        const Seen next = seen(b, Side::monitors);
        EXPECT_EQ(next.outcome, ECUIO_MONITOR_OK)
            << "the next read starts clean";
        EXPECT_EQ(next.flags & ECUIO_MONITORS_PARTIAL, 0u);
    }
}

TEST(SessionOperationSideReadTest, AWalksLastRequestAnsweredBeforeTheArmEndsOk)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    Sides sides(b);
    lists_one(b, sides);
    uint32_t id = 0;
    ASSERT_EQ(ecuio_session_read_monitors(b.s, 0, &id), ECUIO_OK)
        << ecuio_last_error_detail();
    for (int i = 0; i < 40 && sides.sent < 2; ++i) {
        b.pass();
    }
    ASSERT_EQ(sides.sent, 2u) << "its 06 00 and 06 01 were answered";
    ASSERT_TRUE(b.s->monitors.out.load()) << "the 06 01's answer not settled";
    ASSERT_EQ(b.e->chans[0].talk.result.end, ecuio_talk_end::answered);
    sides.taking = false;
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    b.pass();
    sides.taking = true;
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(sides.sent, 2u);
    const Seen s = seen(b, Side::monitors);
    EXPECT_EQ(s.id, id);
    EXPECT_EQ(s.state, ECUIO_MONITOR_READ_DONE);
    EXPECT_EQ(s.outcome, ECUIO_MONITOR_OK);
    EXPECT_EQ(s.flags & ECUIO_MONITORS_PARTIAL, 0u);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
}
