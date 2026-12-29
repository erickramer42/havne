
#include <gtest/gtest.h>

#include "worker_turn.h"

#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

struct FakeWorker : ecuio_worker_turn {
    std::atomic<int32_t> state{ECUIO_OK};
    std::atomic<uint32_t> episodes{0};
    link_health h;
    std::vector<ecuio_pass> passes;
    size_t next = 0;
    bool stop = false;
    size_t rest_stops_at = 0;
    size_t rests = 0;
    size_t recover_at_pass = 0;
    std::string seen;

    FakeWorker(ecuio_session_t* s, ecuio_request_engine& e)
        : ecuio_worker_turn(s, e, false, false), h(state, episodes)
    {}

    int64_t now() const { return 0; }
    const isotp_rx* isotp() const { return nullptr; }
    uint32_t chan_count() const { return 0; }
    uint32_t rx_id(uint32_t) const { return 0; }
    bool stop_requested() const { return stop; }
    void follow_modules() { seen += 'f'; }
    void on_recovered() { seen += 'R'; }
    void serve_battery() { seen += 'b'; }
    void serve_run_lines() { seen += 'l'; }
    void send_aside() { seen += 'a'; }
    void leave() { seen += 'L'; }
    ecuio_pass pass()
    {
        seen += 'p';
        if (next >= passes.size()) {
            return ecuio_pass::stopped;
        }
        if (recover_at_pass != 0 && next + 1 == recover_at_pass) {
            h.recovered = true;
        }
        return passes[next++];
    }
    bool rest()
    {
        seen += 'r';
        return ++rests == rest_stops_at;
    }
};

struct WorkerTurnTest : ::testing::Test {
    std::unique_ptr<ecuio_session> s = std::make_unique<ecuio_session>();
    ecuio_request_engine e;
    FakeWorker w{s.get(), e};
};

TEST_F(WorkerTurnTest, APassThatGoesServesTheBatteryThenTheRunLinesThenRests)
{
    w.passes = {ecuio_pass::go, ecuio_pass::go};
    ecuio_worker_run(w);
    EXPECT_EQ(w.seen, "pblr" "pblr" "p" "l")
        << "two served passes, the pass that stopped, the end's run lines";
}

TEST_F(WorkerTurnTest, APassToRunAgainIsNeitherServedNorRested)
{
    w.passes = {ecuio_pass::again, ecuio_pass::go};
    ecuio_worker_run(w);
    EXPECT_EQ(w.seen, "p" "pblr" "p" "l");
    EXPECT_EQ(w.rests, 1u);
}

TEST_F(WorkerTurnTest, AStopAskedBeforeTheFirstPassRunsOnlyTheEnd)
{
    w.stop = true;
    w.passes = {ecuio_pass::go};
    ecuio_worker_run(w);
    EXPECT_EQ(w.seen, "l") << "the lines a run left are still written";
}

TEST_F(WorkerTurnTest, ARestThatSawTheStopEndsTheRunWithNoFurtherPass)
{
    w.passes = {ecuio_pass::go, ecuio_pass::go, ecuio_pass::go};
    w.rest_stops_at = 2;
    ecuio_worker_run(w);
    EXPECT_EQ(w.seen, "pblr" "pblr" "l");
}

TEST_F(WorkerTurnTest, ARecoveredLinkIsToldOnceBeforeThatPassIsServed)
{
    w.passes = {ecuio_pass::go, ecuio_pass::go, ecuio_pass::go};
    w.recover_at_pass = 2;
    ecuio_worker_run(w);
    EXPECT_EQ(w.seen, "pblr" "pRblr" "pblr" "p" "l");
    EXPECT_FALSE(w.h.recovered);
}

TEST_F(WorkerTurnTest, AWorkerThatAsksNothingTakesNoRequestTurn)
{
    w.passes = {ecuio_pass::go};
    ecuio_worker_run(w);
    EXPECT_EQ(w.seen.find_first_of("faL"), std::string::npos) << w.seen;
}

TEST(WorkerServeBattery, AnAskIsServedOnceWithItsReading)
{
    ecuio_battery_slot b;
    int reads = 0;
    const auto read = [&](uint32_t* mv) {
        ++reads;
        *mv = 12345;
        return true;
    };
    ecuio_serve_battery(b, read);
    EXPECT_EQ(reads, 0) << "nothing asked";
    b.want = 3;
    ecuio_serve_battery(b, read);
    ecuio_serve_battery(b, read);
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(b.served, 3u);
    EXPECT_TRUE(b.got);
    EXPECT_EQ(b.mv, 12345u);
}

TEST_F(WorkerTurnTest, ASessionNobodyAskedHasNoDidReadToTake)
{
    ecuio_take_did_read(s.get(), &e, 0);
    const ecuio_sync::lock lock(s->did_read.mutex);
    EXPECT_EQ(s->did_read.answer.state, uint32_t{ECUIO_DID_READ_NONE});
    EXPECT_EQ(s->did_read.asked, 0u) << "the first read's id is 1";
    EXPECT_EQ(s->did_read.taken, 0u);
}

TEST(WorkerServeBattery, AReadThatWroteNothingIsZeroMillivolts)
{
    ecuio_battery_slot b;
    b.mv = 12000;
    b.want = 1;
    ecuio_serve_battery(b, [](uint32_t*) { return true; });
    EXPECT_TRUE(b.got);
    EXPECT_EQ(b.mv, 0u);
}

TEST(WorkerServeBattery, AFailedReadIsServedAsNoReading)
{
    ecuio_battery_slot b;
    b.mv = 12000;
    b.got = true;
    b.want = 1;
    ecuio_serve_battery(b, [](uint32_t* mv) {
        *mv = 999;
        return false;
    });
    EXPECT_EQ(b.served, 1u);
    EXPECT_FALSE(b.got);
    EXPECT_EQ(b.mv, 0u) << "the reading before is not kept as this one";
}

TEST(WorkerServeRunLines, EachLineIsWrittenOnceInOrder)
{
    ecuio_run_lines l;
    std::snprintf(l.text[0], sizeof l.text[0], "first");
    std::snprintf(l.text[1], sizeof l.text[1], "second");
    l.count = 2;
    std::vector<std::string> wrote;
    const auto write = [&](const char* line) { wrote.emplace_back(line); };
    ecuio_serve_run_lines(l, write);
    ecuio_serve_run_lines(l, write);
    EXPECT_EQ(wrote, (std::vector<std::string>{"first", "second"}));
    EXPECT_EQ(l.count, 0u);
}

TEST(WorkerBackoffRest, NoBackoffIsNoSleep)
{
    std::atomic<int32_t> state{ECUIO_OK};
    std::atomic<uint32_t> episodes{0};
    link_health h(state, episodes);
    int slept = 0;
    EXPECT_FALSE(ecuio_backoff_rest(h, [&](uint32_t) {
        ++slept;
        return true;
    }));
    EXPECT_EQ(slept, 0);
    EXPECT_EQ(h.backoff_ms, 0u);
}

TEST(WorkerBackoffRest, ASleepThatRanOutLengthensTheNextOne)
{
    std::atomic<int32_t> state{ECUIO_OK};
    std::atomic<uint32_t> episodes{0};
    link_health h(state, episodes);
    h.backoff_ms = LINK_BACKOFF_BASE_MS;
    uint32_t asked = 0;
    EXPECT_FALSE(ecuio_backoff_rest(h, [&](uint32_t ms) {
        asked = ms;
        return false;
    }));
    EXPECT_EQ(asked, LINK_BACKOFF_BASE_MS);
    EXPECT_EQ(h.backoff_ms, link_backoff_next(LINK_BACKOFF_BASE_MS));
}

TEST(WorkerBackoffRest, ASleepTheStopEndedKeepsItsLength)
{
    std::atomic<int32_t> state{ECUIO_OK};
    std::atomic<uint32_t> episodes{0};
    link_health h(state, episodes);
    h.backoff_ms = LINK_BACKOFF_BASE_MS;
    EXPECT_TRUE(ecuio_backoff_rest(h, [](uint32_t) { return true; }));
    EXPECT_EQ(h.backoff_ms, LINK_BACKOFF_BASE_MS);
}

}
