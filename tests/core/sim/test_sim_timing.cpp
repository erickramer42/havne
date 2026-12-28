#include "sim_gateway_support.h"
#include "sim/sim_timing.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace ecuio_sim_timing;
using namespace sim_gateway_test;

namespace {
void expect_each_refused(const std::vector<const char*>& queries)
{
    for (const char* q : queries) {
        const std::string why = refusal(std::string("mock://sim?") + q);
        const std::string key(q, std::strchr(q, '=') - q);
        EXPECT_EQ(why.rfind(key + ":", 0), 0u) << q << ": " << why;
    }
}

struct Timed : Sim {
    using Sim::Sim;

    std::vector<Reply> at(int64_t t, const Bytes& q = {0x01, 0x0C})
    {
        now = t;
        return ask(0x7E0, q);
    }
};
} // namespace

TEST(SimTimingTest, TheKeysBadFormsAreRefused)
{
    expect_each_refused(
        {"delay=0:10", "delay=10:5", "delay=5", "delay=1:10000001", "delay=a:b",
         "delay=10:20@800", "delay=10:20@7E8x", "delay=10:20@",
         "delay=", "delay=10:20,", "fc=1000001", "fc=-1", "cf=", "cf=1@",
         "seed=abc", "seed=18446744073709551616", "seed=-1"});
    EXPECT_EQ(refusal("mock://sim?delay=10:5"),
              "delay: '10:5' isn't <p50 us>:<p99 us>[@<reply ID>], p50 from "
              "1 to p99 and p99 at most 10000000, the reply ID 11-bit hex");
    EXPECT_EQ(refusal("mock://sim?fc=1000001"),
              "fc: '1000001' isn't <us>[@<reply ID>], from 0 to 1000000, the "
              "reply ID 11-bit hex");
}

TEST(SimTimingTest, TheAimsAreBounded)
{
    std::string items;
    for (int i = 0; i < 32; ++i) {
        items += (i == 0 ? "" : ",") + std::to_string(i) + "@7E8";
    }
    parsed("mock://sim?fc=" + items);
    EXPECT_EQ(refusal("mock://sim?fc=" + items + ",1@7E8"),
              "fc: more than 32 items aimed at a module");
    parsed("mock://sim?fc=" + items + "&cf=" + items + "&delay=1:2@7E8");
    EXPECT_EQ(refusal("mock://sim?fc=" + items + "&fc=1@7E8"),
              "fc: more than 32 items aimed at a module");
    EXPECT_EQ(refusal("mock://sim?cf=" + items + "&fc=" + items + "&cf=0@7E8"),
              "cf: more than 32 items aimed at a module");
    std::string delays = "1:2@7E8";
    std::string busy = "ignore@7E8";
    for (int i = 1; i < 32; ++i) {
        delays += ",1:2@7E8";
        busy += ",21@7E8";
    }
    const ecuio_sim_config full = parsed("mock://sim?fc=" + items + "&cf=" +
                                         items + "&delay=" + delays +
                                         "&busy=" + busy);
    EXPECT_EQ(full.timing.count, 128u) << "every key's 32 aims";
    EXPECT_EQ(for_node(full.timing, 0x7E8).busy, busy_mode::nrc21);
    EXPECT_EQ(refusal("mock://sim?busy=" + busy + ",21@7E8"),
              "busy: more than 32 items aimed at a module");
}

TEST(SimAskTest, ASeedChangesTheDraws)
{
    Sim s("mock://sim?delay=3460:10930&seed=7");
    for (const int64_t delay : {2689, 6248, 4034, 5173, 2489}) {
        EXPECT_EQ(s.ask(0x7E0, {0x01, 0x0C}).at(0).delay_us, delay);
    }
}

TEST(SimAskTest, APendingReplyWaitsItsPendingMs)
{
    constexpr int64_t held = 6000 * int64_t{1000};
    Sim s("mock://sim?faults=pending:1&pending_ms=6000");
    const std::vector<Reply> r = s.ask(0x7E0, {0x01, 0x0C});
    ASSERT_EQ(r.size(), 2u);
    EXPECT_NE(r[0].flags & ECUIO_SIM_REPLY_PENDING, 0u);
    EXPECT_EQ(r[1].delay_us, held);
    Sim one("mock://sim?faults=pending:1&pending_ms=6000:1");
    EXPECT_EQ(one.ask(0x7E0, {0x01, 0x0C}).at(1).delay_us, held);
    EXPECT_EQ(one.ask(0x7E0, {0x09, 0x02}).at(1).delay_us,
              ECUIO_SIM_PENDING_US);
    for (const char* bad : {"299", "30001", "6s", "", "99999999999", ":1",
                            "6000:", "6000:100", "6000:0", "6000:g"}) {
        EXPECT_EQ(refusal(std::string("mock://sim?pending_ms=") + bad),
                  std::string("pending_ms: '") + bad +
                      "' isn't <ms>[:<service>], the wait 300 to 30000 and "
                      "the service hex");
    }
    for (const char* good : {"300", "30000", "6000:36", "6000:3e"}) {
        EXPECT_EQ(refusal(std::string("mock://sim?pending_ms=") + good), "");
    }
}

TEST(SimTimingTest, TheBusyAndBusKeys)
{
    const ecuio_sim_config c =
        parsed("mock://sim?modules=2&busy=ignore,21@7E9&bus=500");
    EXPECT_EQ(for_node(c.timing, 0x7E8).busy, busy_mode::ignore);
    EXPECT_EQ(for_node(c.timing, 0x7E9).busy, busy_mode::nrc21);
    EXPECT_EQ(for_node(parsed("mock://sim").timing, 0x7E8).busy,
              busy_mode::unset);
    EXPECT_EQ(c.timing.bus_kbps, 500u);
    EXPECT_EQ(frame_us(500), 222);
    EXPECT_EQ(frame_us(125), 888);
    EXPECT_EQ(frame_us(1000), 111);
    EXPECT_EQ(frame_us(7), 15858) << "111000 / 7, rounded up";
    EXPECT_EQ(frame_us(0), 0);
    sim_timing t;
    t.fc_us = 4000;
    t.cf_us = 5000;
    EXPECT_EQ(frames_after_first_us(t, 7), 0);
    EXPECT_EQ(frames_after_first_us(t, 13), 4000);
    EXPECT_EQ(frames_after_first_us(t, 20), 9000);
    EXPECT_EQ(frames_after_first_us(t, 21), 14000);
    expect_each_refused({"busy=yes", "busy=", "busy=21@800", "busy=ignore,",
                         "bus=0", "bus=1001", "bus=x", "bus="});
    EXPECT_EQ(refusal("mock://sim?busy=yes"),
              "busy: 'yes' isn't ignore or 21, then [@<reply ID>], the reply "
              "ID 11-bit hex");
    EXPECT_EQ(refusal("mock://sim?bus=0"),
              "bus: the bus's rate in kbit/s, 1 to 1000");
}

TEST(SimTest, ABusNeedsABusAndAnAimItsModule)
{
    EXPECT_EQ(refused("mock://sim?bus=500"),
              "bus: times the frames on a bus, and an unbound sim has none: "
              "its caller times them");
    refused("mock://sim?profile=sim-timing-none&bus=500");
    EXPECT_EQ(refused("mock://sim?cf=800@7E9"),
              "cf: an item @7E9 aims at a module the simulated car hasn't; "
              "it answers on 7E8");
    EXPECT_EQ(refused("mock://sim?modules=2&cf=800@7E9", ECUIO_OK), "");
}

TEST(SimAskTest, ABusyModuleIgnoresOrRefuses)
{
    const Bytes vin_of = {0x09, 0x02};
    Timed ignore("mock://sim?delay=10000:10000&busy=ignore");
    ASSERT_EQ(ignore.at(0).size(), 1u);
    EXPECT_TRUE(ignore.at(5000).empty());
    EXPECT_TRUE(ignore.at(9999).empty());
    EXPECT_EQ(ignore.at(10000).size(), 1u) << "its reply is over";

    Timed refuse("mock://sim?delay=10000:10000&busy=21");
    ASSERT_EQ(refuse.at(0).size(), 1u);
    const std::vector<Reply> r = refuse.at(5000);
    ASSERT_EQ(r.size(), 1u);
    EXPECT_EQ(r[0].data, (Bytes{0x7F, 0x01, 0x21}));
    EXPECT_EQ(r[0].delay_us, 0);
    EXPECT_EQ(r[0].flags, 0u);
    const ecuio_sim_stats_t st = refuse.stats();
    EXPECT_EQ(st.requests, 2u);
    EXPECT_EQ(st.replies, 2u) << "the refusal is a reply";
    EXPECT_EQ(st.refused, 1u);

    Timed unset("mock://sim?delay=10000:10000");
    ASSERT_EQ(unset.at(0).size(), 1u);
    EXPECT_EQ(unset.at(5000).size(), 1u) << "unset answers";

    Timed vin("mock://sim?delay=1000:1000&fc=4000&cf=5000&busy=ignore");
    ASSERT_EQ(vin.at(0, vin_of).size(), 1u);
    EXPECT_TRUE(vin.at(9999).empty());
    EXPECT_EQ(vin.at(10000).size(), 1u);

    Timed stall("mock://sim?delay=1000:1000&fc=4000&cf=5000&busy=ignore"
                "&faults=stalled:1");
    ASSERT_EQ(stall.at(0, vin_of).size(), 1u);
    const int64_t held = 10000 + ECUIO_SIM_STALLED_US;
    EXPECT_TRUE(stall.at(held - 1).empty());
    EXPECT_EQ(stall.at(held).size(), 1u);

    const int64_t end = INT64_MAX;
    Timed last("mock://sim?delay=10000:10000&busy=21");
    ASSERT_EQ(last.at(end - 5000).size(), 1u);
    EXPECT_EQ(last.at(end - 1).at(0).data, (Bytes{0x7F, 0x01, 0x21}))
        << "still busy at the clock's end";

    Timed back("mock://sim?busy=ignore");
    ASSERT_EQ(back.at(0).size(), 1u);
    ASSERT_EQ(back.at(20000).size(), 1u);
    EXPECT_EQ(back.at(5000).size(), 1u);
}
