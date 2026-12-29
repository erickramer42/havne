#include "sim_gateway_support.h"
#include "../../test_paths.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace sim_gateway_test;

namespace {
const Bytes kEntered = {0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};

bool lists(Sim& u, const Bytes& code)
{
    const Bytes d = u.one(0x7E1, {0x19, 0x02, 0xFF});
    EXPECT_FALSE(d.empty());
    for (size_t i = 3; i + 3 <= d.size(); i += 4) {
        if (Bytes(d.begin() + i, d.begin() + i + 3) == code) {
            return true;
        }
    }
    return false;
}
} // namespace

TEST(SimEcuTest, TheBootKeyAndItsFaultsTakeTheirItems)
{
    const ecuio_sim_boot defaults = parsed("mock://sim?boot=1").boot;
    EXPECT_TRUE(defaults.on);
    EXPECT_EQ(defaults.burst, ecuio_sim_boot{}.burst);
    EXPECT_FALSE(parsed("mock://sim").boot.on);
    const ecuio_sim_boot b =
        parsed("mock://sim?boot=burst:5,gap:10,switch:0,p2:25,p2star:4000,"
               "early:300")
            .boot;
    EXPECT_EQ(b.burst, 5u);
    EXPECT_EQ(b.gap_us, 10000);
    EXPECT_EQ(b.switch_us, 0);
    EXPECT_EQ(b.p2_ms, 25u);
    EXPECT_EQ(b.p2star_ms, 4000u);
    EXPECT_EQ(b.early_us, 300000);
    EXPECT_FALSE(b.restart.on);
    const ecuio_sim_boot r =
        parsed("mock://sim?boot=restart:1500,down:4000,short:200").boot;
    EXPECT_TRUE(r.restart.on);
    EXPECT_FALSE(r.restart.never);
    EXPECT_EQ(r.restart.up_us, 1500000);
    EXPECT_EQ(r.restart.down_us, 4000000);
    EXPECT_EQ(r.restart.short_us, 200000);
    EXPECT_TRUE(parsed("mock://sim?boot=norestart").boot.restart.never);
    const ecuio_sim_restart k =
        parsed("mock://sim?boot=keyoff:300").boot.restart;
    EXPECT_TRUE(k.on && k.keyoff);
    EXPECT_EQ(k.up_us, 300000);
    const std::string words =
        "boot takes 1, or burst:<n>, gap:<ms>, switch:<ms>, p2:<ms>, "
        "p2star:<ms> (in tens), early:<ms>, restart:<ms>, down:<ms>, "
        "short:<ms>, keyoff:<ms> and norestart, comma-separated";
    for (const char* bad :
         {"mock://sim?boot=p2star:4005", "mock://sim?boot=burst:0",
          "mock://sim?boot=on", "mock://sim?boot=down:0"}) {
        EXPECT_EQ(refusal(bad), words) << bad;
    }
    Sim u("mock://ask?modules=2&"
          "faults=entryunanswered:1,seeddelay:1,busyrepeat:1");
    EXPECT_EQ(u.one(0x7E1, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x11}));
    EXPECT_EQ(u.one(0x7E0, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x7F}));
    EXPECT_EQ(u.one(0x7E0, {0x10, 0x02}), Bytes{});
    EXPECT_EQ(u.one(0x7E0, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x37}));
    EXPECT_EQ(u.one(0x7E0, {0x22, 0xF1, 0x90}), (Bytes{0x7F, 0x22, 0x21}));
    EXPECT_EQ(u.one(0x7E0, {0x10, 0x02}).size(), 6u);
}

TEST(SimEcuTest, AnAimsRefusalsNameTheirCause)
{
    const std::string shape =
        "faults: 'late:3@' isn't <fault>:<n>[@<reply ID>], the fault one of "
        "silent, late, pending, bad_sequence, stalled, relock, sessionlost, "
        "sessionrefused, entryunanswered, seeddelay or busyrepeat, n from 1 "
        "to 10000 and the reply ID 11-bit hex";
    EXPECT_EQ(refusal("mock://sim?faults=late:3@"), shape);
    for (const char* bad :
         {"mock://sim?faults=late:3@800", "mock://sim?faults=late:3@7EG",
          "mock://sim?faults=late:3@0007E8", "mock://sim?faults=late@7E8:3",
          "mock://sim?faults=late:@7E8", "mock://sim?faults=late:3@7E8@7E9",
          "mock://sim?faults=late:0@7E8"}) {
        EXPECT_NE(refusal(bad).find("isn't <fault>:<n>[@<reply ID>]"),
                  std::string::npos)
            << bad;
    }
    std::string many = "mock://sim?faults=late:1@700";
    for (int i = 1; i < static_cast<int>(ECUIO_SIM_AIMED_MAX); ++i) {
        char item[32];
        std::snprintf(item, sizeof item, ",late:1@%X", 0x700 + i);
        many += item;
    }
    EXPECT_EQ(parsed(many.c_str()).aimed.count, ECUIO_SIM_AIMED_MAX);
    many += ",late:1@7FF";
    EXPECT_EQ(refusal(many.c_str()),
              "faults: more than 32 faults aimed at a module");
}

TEST(SimAskTest, ARequestIdThatIsAReplyIdIsRefused)
{
    for (const uint32_t second : {0x740u, 0x741u}) {
        char why[192];
        std::snprintf(why, sizeof why,
                      "profile 'sim-car-crossed': channel 1's request ID "
                      "0x%X is channel %u's reply ID: the simulated ECU would "
                      "take its requests for another node's replies",
                      second, second - 0x740);
        const Profile p("sim-car-crossed", {{0x740, 0x700}, {0x741, second}});
        EXPECT_EQ(refused("mock://ask?profile=sim-car-crossed",
                          ECUIO_ERR_INVALID_ARGUMENT),
                  why);
    }
}

TEST(SimAskTest, AnAimNoModuleAnswersIsRefused)
{
    EXPECT_EQ(refused("mock://ask?faults=late:3@7EA"),
              "faults: late:3@7EA aims at a module the simulated car "
              "hasn't; it answers on 7E8");
    const std::string never = " aims at a module it never strikes: ";
    EXPECT_EQ(refused("mock://ask?gateway=1&faults=sessionrefused:1@6F8"),
              "faults: sessionrefused:1@6F8" + never +
                  "sessionrefused acts only on a module with an extended "
                  "session");
    EXPECT_EQ(refused("mock://ask?modules=2&faults=busyrepeat:2@7E9"),
              "faults: busyrepeat:2@7E9" + never +
                  "busyrepeat acts only on mock://'s own engine ECU");
    EXPECT_EQ(refused("mock://ask?modules=2&faults=sessionlost:1@7E9"),
              "faults: sessionlost:1@7E9" + never +
                  "sessionlost acts only on a module with an extended "
                  "session");
    EXPECT_EQ(refused(std::string("replay://") + ECUIO_REPLAY_FIXTURES +
                      "/2026-10-25-engine-start?faults=sessionlost:1"),
              "faults: sessionlost acts only on a module with an extended "
              "session, and the simulated car has none");
    EXPECT_EQ(
        refused("mock://ask?modules=2&faults=bad_sequence:2@7E9", ECUIO_OK),
        "");
    EXPECT_EQ(refused(std::string("replay://") + ECUIO_REPLAY_FIXTURES +
                      "/no-such-recording?faults=sessionlost:1"),
              "faults: sessionlost acts only on a module with an extended "
              "session, and the simulated car has none")
        << "before the load";
    ecuio_sim_t* sim = nullptr;
    EXPECT_EQ(
        ecuio_sim_create_with("mock://ask?modules=2&faults=busyrepeat:2@7E9",
                              "vcan0", 0, &sim),
        ECUIO_ERR_BAD_URI)
        << "before the transport";
    EXPECT_EQ(sim, nullptr);

    const Profile p("sim-car-refused", modules(ECUIO_MAX_CHANNELS));
    EXPECT_EQ(
        refused("mock://ask?profile=sim-car-refused&faults=stalled:4@7EA"),
        "faults: stalled:4@7EA aims at a module the simulated car "
        "hasn't; it answers on 7E8, 740, 741, 742, 743, 744, 745, "
        "746 and 25 more");
    EXPECT_EQ(refused("mock://ask?profile=sim-car-refused&faults=late:2@75F",
                      ECUIO_OK),
              "");
}

TEST(SimAskTest, TheSessionsKeyGivesAProfilesModulesTheExtendedSession)
{
    EXPECT_TRUE(parsed("mock://ask?profile=x&sessions=1").sessions);
    EXPECT_FALSE(parsed("mock://ask?profile=x&sessions=0").sessions);
    EXPECT_FALSE(parsed("mock://ask?profile=x").sessions);
    EXPECT_EQ(refusal("mock://ask?sessions=1"),
              "sessions=1 gives a profile's modules the extended session: "
              "it needs profile=");
    EXPECT_EQ(refusal("mock://ask?profile=x&sessions=2"),
              "sessions: 0 or 1 (a profile's modules have the extended "
              "session too)");

    const Profile p("sim-car-sessions", modules(3));
    {
        Sim u("mock://ask?profile=sim-car-sessions");
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), (Bytes{0x7F, 0x10, 0x12}))
            << "no session without the key";
    }
    Sim u("mock://ask?profile=sim-car-sessions&sessions=1");
    for (uint32_t i = 0; i < 3; ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(u.one(0x700 + i, {0x10, 0x03}), kEntered);
        EXPECT_EQ(u.one(0x700 + i, {0x3E, 0x00}), (Bytes{0x7E, 0x00}));
        EXPECT_EQ(u.one(0x700 + i, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x11}))
            << "no security access";
        EXPECT_EQ(
            u.one(0x700 + i, {0x22, 0x10, static_cast<uint8_t>(i)}).size(), 4u)
            << "its DID still answers";
    }
    EXPECT_EQ(u.one(0x7E0, {0x10, 0x03}), kEntered)
        << "the engine ECU's own session";
}

TEST(SimAskTest, ADeclaredModulesDidsAnswerOnlyInItsSession)
{
    EXPECT_EQ(parsed("mock://ask?profile=x").gated_nrc, 0x31);
    EXPECT_EQ(parsed("mock://ask?profile=x&gated=7f").gated_nrc, 0x7F);
    EXPECT_EQ(refusal("mock://ask?profile=x&gated=22"),
              "gated: 31 or 7f (how a declared module refuses a DID outside "
              "its extended session)");
    const Profile p("sim-car-declared", modules(2), 1);
    for (const char* gated : {"", "&gated=7f"}) {
        SCOPED_TRACE(gated);
        const uint8_t nrc = std::string(gated).empty() ? 0x31 : 0x7F;
        Sim u(std::string("mock://ask?profile=sim-car-declared") + gated);
        EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}), (Bytes{0x7F, 0x22, nrc}));
        EXPECT_EQ(u.one(0x701, {0x22, 0xF1, 0x90}).size(), 4u)
            << "identification answers in default";
        EXPECT_EQ(u.one(0x700, {0x22, 0x10, 0x00}).size(), 4u)
            << "the undeclared module reads in default";
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), kEntered);
        EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
        EXPECT_EQ(u.one(0x701, {0x10, 0x01}).size(), 6u);
        EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}), (Bytes{0x7F, 0x22, nrc}))
            << "back in default";
        EXPECT_EQ(u.one(0x700, {0x10, 0x03}), (Bytes{0x7F, 0x10, 0x12}))
            << "the undeclared module has no session";
    }
}

TEST(SimAskTest, TheSessionFaultsStrikeTheirModule)
{
    const Profile p("sim-car-faults", modules(2), 1);
    {
        Sim u("mock://ask?profile=sim-car-faults&sessions=1&"
              "faults=sessionrefused:2@741");
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), kEntered);
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), (Bytes{0x7F, 0x10, 0x22}));
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), kEntered);
        EXPECT_EQ(u.one(0x700, {0x10, 0x03}), kEntered);
        EXPECT_EQ(u.one(0x700, {0x10, 0x03}), kEntered) << "aimed at 741 alone";
    }
    Sim u("mock://ask?profile=sim-car-faults&faults=sessionlost:3@741");
    EXPECT_EQ(u.one(0x701, {0x10, 0x03}), kEntered);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}), (Bytes{0x7F, 0x22, 0x31}))
        << "the third request in its session finds it lost";
    EXPECT_EQ(u.one(0x701, {0x10, 0x03}), kEntered);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
}

TEST(SimAskTest, ABootloadersQuieterLeavesALostCodeAClearTakes)
{
    Sim u("mock://sim?modules=2&boot=burst:1,switch:0");
    const auto lost = [&u] { return lists(u, {0xC1, 0x00, 0x00}); };
    EXPECT_FALSE(lost());
    (void)u.ask(0x7DF, {0x10, 0x82});
    EXPECT_TRUE(lost()) << "U0100 after the quieter";
    (void)u.ask(0x7DF, {0x04});
    EXPECT_FALSE(lost()) << "every module's clear";
    (void)u.ask(0x7DF, {0x10, 0x82});
    EXPECT_EQ(u.one(0x7E1, {0x14, 0xFF, 0xFF, 0xFF}), Bytes{0x54});
    EXPECT_FALSE(lost()) << "the module's own clear";
    EXPECT_EQ(u.one(0x7E0, {0x31, 0x01, 0xFF, 0x02}),
              (Bytes{0x71, 0x01, 0xFF, 0x02}))
        << "the bootloader's closing routine";
}

TEST(SimAskTest, ABootloaderRestartsAfterItsReset)
{
    const Bytes wake = {0x10, 0x01};
    const Bytes reset = {0x11, 0x01};
    const auto answered = [](const Bytes& r) {
        return !r.empty() && r[0] != 0x7F;
    };
    struct Row {
        const char* boot;
        int64_t left_ms;
        std::vector<std::pair<int64_t, bool>> polls;
        bool left;
        bool stored;
    };
    const Row rows[] = {
        {"restart:1000,down:3000,short:200",
         500,
         {{1200, false}, {3900, false}, {4200, true}},
         false,
         true},
        {"restart:1000,down:3000,short:200",
         500,
         {{1200, false}, {4200, true}},
         true,
         false},
        {"restart:1000,down:3000,short:200",
         150,
         {{200, false}, {800, true}, {1200, true}, {4200, true}},
         false,
         true},
        {"norestart", 150, {{1200, true}, {4200, true}}, false, false},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.boot);
        Sim u(std::string("mock://sim?modules=2&boot=burst:1,switch:0,") +
              row.boot);
        (void)u.ask(0x7DF, {0x10, 0x82});
        if (row.left) {
            (void)u.ask(0x7E1, wake);
        }
        u.now = 100000;
        u.one(0x7E0, {0x27, 0x01});
        ASSERT_EQ(u.one(0x7E0, key_for(0x01)), (Bytes{0x67, 0x02}));
        EXPECT_EQ(u.one(0x7E0, reset), (Bytes{0x51, 0x01}));
        u.now = row.left_ms * 1000;
        EXPECT_TRUE(answered(u.one(0x7E0, wake)));
        for (const auto& poll : row.polls) {
            u.now = poll.first * 1000;
            EXPECT_EQ(answered(u.one(0x7E0, wake)), poll.second) << poll.first;
        }
        u.now += 1000;
        EXPECT_EQ(lists(u, {0xC4, 0x02, 0x00}), row.stored);
    }
    Sim other("mock://sim?modules=2&boot=burst:1,switch:0,restart:1000");
    (void)other.ask(0x7DF, {0x10, 0x82});
    other.now = 100000;
    EXPECT_TRUE(answered(other.one(0x7E0, {0x31, 0x01, 0x02, 0x00})));
    other.now = 1500000;
    EXPECT_TRUE(answered(other.one(0x7E0, wake)))
        << "a routine restarts nothing";
    Sim u("mock://sim?modules=2&boot=burst:1,switch:0,restart:1000");
    (void)u.ask(0x7DF, {0x10, 0x82});
    u.now = ECUIO_SIM_S3_US;
    (void)u.ask(0x7E0, reset);
    u.now += 1500000;
    EXPECT_TRUE(answered(u.one(0x7E0, wake)))
        << "S3 of silence left the programming session: no restart";
}
