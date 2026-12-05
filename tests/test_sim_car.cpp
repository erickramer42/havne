// File/layer: tests/test_sim_car.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SimEcuTest, SimAskTest, SimTest (test_obd2)
//
// The simulated car's faults for each module (ADR-0065 section 10): the
// faults= grammar's aim at one module (@<reply ID>), each module's own
// periods and counts, through the unbound sim, and the order create
// judges an aim in; sessions=1, a profile's modules in the extended
// session.

#include "ecuio/profile.h"
#include "ecuio/signals.h"
#include "ecuio/sim.h"
#include "sim_ecu.h"
#include "test_paths.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

ecuio_sim_config parsed(const char* uri)
{
    ecuio_sim_config c;
    char why[256] = {};
    EXPECT_EQ(ecuio_sim_parse_uri(uri, &c, why, sizeof why),
              ecuio_sim_uri_result::ok)
        << uri << ": " << why;
    return c;
}

std::string refusal(const char* uri)
{
    ecuio_sim_config c;
    char why[256] = {};
    EXPECT_EQ(ecuio_sim_parse_uri(uri, &c, why, sizeof why),
              ecuio_sim_uri_result::bad)
        << uri;
    return why;
}

/* A def keyed 62 <did> at offset 0 on rx, one byte at byte 3 */
ecuio_signal_def_t did_def(uint16_t id, uint32_t rx, uint16_t did)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_length = 3;
    d.mux_key = 0x620000u | did;
    d.kind = ECUIO_VALUE_UINT;
    d.byte_order = ECUIO_BYTE_ORDER_BE;
    d.start_byte = 3;
    d.bit_length = 8;
    d.scale = 1.0;
    std::snprintf(d.name, sizeof d.name, "Module %X", rx);
    return d;
}

/* A profile of n modules (request 0x700 + i, reply 0x740 + i), each with
 * DID 0x1000 + i, registered under name until the scope ends */
struct Modules {
    std::string name;
    std::vector<ecuio_signal_def_t> defs;
    std::vector<ecuio_channel_decl_t> channels;
    ecuio_signal_set_t set{};

    Modules(const char* n, uint32_t count, uint32_t declared = UINT32_MAX)
        : name(n)
    {
        for (uint32_t i = 0; i < count; ++i) {
            ecuio_channel_decl_t c{};
            c.rx_id = 0x740u + i;
            c.tx_id = 0x700u + i;
            if (i == declared) {
                c.session = ECUIO_CHANNEL_SESSION_EXTENDED;
            }
            channels.push_back(c);
            defs.push_back(did_def(static_cast<uint16_t>(100 + i), c.rx_id,
                                   static_cast<uint16_t>(0x1000 + i)));
        }
        if (declared < count) {
            defs.push_back(did_def(99, 0x740u + declared, 0xF190));
        }
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = static_cast<uint32_t>(defs.size());
        set.defs = defs.data();
        set.channel_count = static_cast<uint32_t>(channels.size());
        set.channels = channels.data();
        ecuio_validation_t why{};
        EXPECT_EQ(ecuio_profile_register(name.c_str(), &set, &why), ECUIO_OK)
            << why.code << " at " << why.index;
    }
    ~Modules() { EXPECT_EQ(ecuio_profile_unregister(name.c_str()), ECUIO_OK); }
    Modules(const Modules&) = delete;
    Modules& operator=(const Modules&) = delete;
};

struct Unbound {
    ecuio_sim_t* sim = nullptr;
    int64_t t = ECUIO_SIM_NOW;
    explicit Unbound(const std::string& uri)
    {
        EXPECT_EQ(ecuio_sim_create_unbound(uri.c_str(), 0, &sim), ECUIO_OK)
            << uri << ": " << ecuio_last_error_detail();
    }
    ~Unbound() { ecuio_sim_destroy(sim); }
    Unbound(const Unbound&) = delete;
    Unbound& operator=(const Unbound&) = delete;

    std::vector<ecuio_sim_reply_t> ask(uint32_t id, const Bytes& q)
    {
        std::vector<ecuio_sim_reply_t> out(ECUIO_SIM_MAX_REPLIES);
        uint32_t n = 0;
        EXPECT_EQ(ecuio_sim_ask(sim, id, q.data(),
                                static_cast<uint32_t>(q.size()), t, out.data(),
                                static_cast<uint32_t>(out.size()), &n),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        out.resize(n);
        return out;
    }

    Bytes one(uint32_t id, const Bytes& q)
    {
        const std::vector<ecuio_sim_reply_t> r = ask(id, q);
        return r.size() == 1 ? Bytes(r[0].data, r[0].data + r[0].length)
                             : Bytes{};
    }
};

std::string refused(const std::string& uri)
{
    ecuio_sim_t* sim = nullptr;
    EXPECT_EQ(ecuio_sim_create_unbound(uri.c_str(), 0, &sim), ECUIO_ERR_BAD_URI)
        << uri;
    EXPECT_EQ(sim, nullptr);
    return ecuio_last_error_detail();
}

} // namespace

// boot= is the engine ECU's bootloader: 1 its defaults, each item its own;
// the counts beside it are faults=, the engine ECU's alone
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
    const std::string words =
        "boot takes 1, or burst:<n>, gap:<ms>, switch:<ms>, p2:<ms>, "
        "p2star:<ms> (in tens), early:<ms>, restart:<ms>, down:<ms>, "
        "short:<ms> and norestart, comma-separated";
    for (const char* bad :
         {"mock://sim?boot=p2star:4005", "mock://sim?boot=burst:0",
          "mock://sim?boot=on", "mock://sim?boot=down:0"}) {
        EXPECT_EQ(refusal(bad), words) << bad;
    }
    Unbound u("mock://ask?modules=2&"
              "faults=entryunanswered:1,seeddelay:1,busyrepeat:1");
    EXPECT_EQ(u.one(0x7E1, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x11}));
    EXPECT_EQ(u.one(0x7E0, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x7F}));
    EXPECT_EQ(u.one(0x7E0, {0x10, 0x02}), Bytes{});
    EXPECT_EQ(u.one(0x7E0, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x37}));
    EXPECT_EQ(u.one(0x7E0, {0x22, 0xF1, 0x90}), (Bytes{0x7F, 0x22, 0x21}));
    EXPECT_EQ(u.one(0x7E0, {0x10, 0x02}).size(), 6u);
}

// Each refusal of an aim, in words that say what an item may be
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

// A module asked on a reply ID, another module's or its own, is refused
// at create: the sim would hear its own replies as another node's and
// yield at the first request
TEST(SimAskTest, ARequestIdThatIsAReplyIdIsRefused)
{
    struct Shape {
        std::vector<ecuio_channel_decl_t> channels;
        const char* why;
    };
    const Shape shapes[] = {
        {{{0x740, 0x700, 0, 0, {}}, {0x741, 0x740, 0, 0, {}}},
         "profile 'sim-car-crossed': channel 1's request ID 0x740 is "
         "channel 0's reply ID: the simulated ECU would take its requests "
         "for another node's replies"},
        {{{0x740, 0x700, 0, 0, {}}, {0x741, 0x741, 0, 0, {}}},
         "profile 'sim-car-crossed': channel 1's request ID 0x741 is "
         "channel 1's reply ID: the simulated ECU would take its requests "
         "for another node's replies"},
    };
    for (const Shape& shape : shapes) {
        std::vector<ecuio_channel_decl_t> channels = shape.channels;
        std::vector<ecuio_signal_def_t> defs;
        for (const ecuio_channel_decl_t& c : channels) {
            defs.push_back(did_def(static_cast<uint16_t>(100 + defs.size()),
                                   c.rx_id, 0x1000));
        }
        ecuio_signal_set_t set{};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = static_cast<uint32_t>(defs.size());
        set.defs = defs.data();
        set.channel_count = static_cast<uint32_t>(channels.size());
        set.channels = channels.data();
        ecuio_validation_t v{};
        ASSERT_EQ(ecuio_profile_register("sim-car-crossed", &set, &v), ECUIO_OK)
            << v.code << " at " << v.index;
        ecuio_sim_t* sim = nullptr;
        EXPECT_EQ(ecuio_sim_create_unbound("mock://ask?profile=sim-car-crossed",
                                           0, &sim),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(sim, nullptr);
        EXPECT_STREQ(ecuio_last_error_detail(), shape.why);
        ecuio_sim_destroy(sim);
        EXPECT_EQ(ecuio_profile_unregister("sim-car-crossed"), ECUIO_OK);
    }
}

// An aim at a reply ID no ECU of the sim answers on is refused with the
// IDs it does answer on; modules=2's and a profile's modules are aimed at.
// A fault is refused where it never strikes: a session fault on a
// recording or the gateway, a count on any module but the engine ECU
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
    ecuio_sim_t* sim = nullptr;
    EXPECT_EQ(ecuio_sim_create_unbound(
                  "mock://ask?modules=2&faults=bad_sequence:2@7E9", 0, &sim),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_sim_destroy(sim);
    sim = nullptr;

    Modules m("sim-car-refused", ECUIO_MAX_CHANNELS);
    EXPECT_EQ(
        refused("mock://ask?profile=sim-car-refused&faults=stalled:4@7EA"),
        "faults: stalled:4@7EA aims at a module the simulated car "
        "hasn't; it answers on 7E8, 740, 741, 742, 743, 744, 745, "
        "746 and 25 more");
    EXPECT_EQ(
        ecuio_sim_create_unbound(
            "mock://ask?profile=sim-car-refused&faults=late:2@75F", 0, &sim),
        ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_sim_destroy(sim);
}

// The refusal comes from the URI alone: a bound create answers BAD_URI on
// every platform, before NO_TRANSPORT, and a recording that can't load is
// never read for a fault no module takes
TEST(SimAskTest, AFaultNoModuleTakesIsRefusedBeforeTheTransportAndTheLoad)
{
    ecuio_sim_t* sim = nullptr;
    EXPECT_EQ(
        ecuio_sim_create_with("mock://ask?modules=2&faults=busyrepeat:2@7E9",
                              "vcan0", 0, &sim),
        ECUIO_ERR_BAD_URI);
    EXPECT_EQ(sim, nullptr);
    EXPECT_EQ(refused(std::string("replay://") + ECUIO_REPLAY_FIXTURES +
                      "/no-such-recording?faults=sessionlost:1"),
              "faults: sessionlost acts only on a module with an extended "
              "session, and the simulated car has none");
}

// sessions=1 gives a profile's modules the extended session: 10 03
// enters it and 3E 00 is answered, with no security access (27 refused
// as any service a module lacks); without the key 10 03 is refused, and
// the key needs a profile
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

    const Bytes entered = {0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};
    Modules m("sim-car-sessions", 3);
    {
        Unbound u("mock://ask?profile=sim-car-sessions");
        ASSERT_NE(u.sim, nullptr);
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), (Bytes{0x7F, 0x10, 0x12}))
            << "no session without the key";
    }
    Unbound u("mock://ask?profile=sim-car-sessions&sessions=1");
    ASSERT_NE(u.sim, nullptr);
    for (uint32_t i = 0; i < 3; ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(u.one(0x700 + i, {0x10, 0x03}), entered);
        EXPECT_EQ(u.one(0x700 + i, {0x3E, 0x00}), (Bytes{0x7E, 0x00}));
        EXPECT_EQ(u.one(0x700 + i, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x11}))
            << "no security access";
        EXPECT_EQ(
            u.one(0x700 + i, {0x22, 0x10, static_cast<uint8_t>(i)}).size(), 4u)
            << "its DID still answers";
    }
    EXPECT_EQ(u.one(0x7E0, {0x10, 0x03}), entered)
        << "the engine ECU's own session";
}

// A module its set declares extended answers its DIDs only in that
// session, but identification's F1xx in both; gated= picks the refusal
TEST(SimAskTest, ADeclaredModulesDidsAnswerOnlyInItsSession)
{
    EXPECT_EQ(parsed("mock://ask?profile=x").gated_nrc, 0x31);
    EXPECT_EQ(parsed("mock://ask?profile=x&gated=7f").gated_nrc, 0x7F);
    EXPECT_EQ(refusal("mock://ask?profile=x&gated=22"),
              "gated: 31 or 7f (how a declared module refuses a DID outside "
              "its extended session)");
    Modules m("sim-car-declared", 2, 1);
    for (const char* gated : {"", "&gated=7f"}) {
        SCOPED_TRACE(gated);
        const uint8_t nrc = std::string(gated).empty() ? 0x31 : 0x7F;
        Unbound u(std::string("mock://ask?profile=sim-car-declared") + gated);
        ASSERT_NE(u.sim, nullptr);
        EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}), (Bytes{0x7F, 0x22, nrc}));
        EXPECT_EQ(u.one(0x701, {0x22, 0xF1, 0x90}).size(), 4u)
            << "identification answers in default";
        EXPECT_EQ(u.one(0x700, {0x22, 0x10, 0x00}).size(), 4u)
            << "the undeclared module reads in default";
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}),
                  (Bytes{0x50, 0x03, 0x00, 0x32, 0x01, 0xF4}));
        EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
        EXPECT_EQ(u.one(0x701, {0x10, 0x01}).size(), 6u);
        EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}), (Bytes{0x7F, 0x22, nrc}))
            << "back in default";
        EXPECT_EQ(u.one(0x700, {0x10, 0x03}), (Bytes{0x7F, 0x10, 0x12}))
            << "the undeclared module has no session";
    }
}

// sessionrefused answers a module's Nth 10 03 7F 10 22; sessionlost
// leaves its session before the Nth request heard in it; each on the
// module it is aimed at alone
TEST(SimAskTest, TheSessionFaultsStrikeTheirModule)
{
    const Bytes entered = {0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};
    Modules m("sim-car-faults", 2, 1);
    {
        Unbound u("mock://ask?profile=sim-car-faults&sessions=1&"
                  "faults=sessionrefused:2@741");
        ASSERT_NE(u.sim, nullptr);
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), entered);
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), (Bytes{0x7F, 0x10, 0x22}));
        EXPECT_EQ(u.one(0x701, {0x10, 0x03}), entered);
        EXPECT_EQ(u.one(0x700, {0x10, 0x03}), entered);
        EXPECT_EQ(u.one(0x700, {0x10, 0x03}), entered) << "aimed at 741 alone";
    }
    Unbound u("mock://ask?profile=sim-car-faults&faults=sessionlost:3@741");
    ASSERT_NE(u.sim, nullptr);
    EXPECT_EQ(u.one(0x701, {0x10, 0x03}), entered);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}), (Bytes{0x7F, 0x22, 0x31}))
        << "the third request in its session finds it lost";
    EXPECT_EQ(u.one(0x701, {0x10, 0x03}), entered);
    EXPECT_EQ(u.one(0x701, {0x22, 0x10, 0x01}).size(), 4u);
}

// boot=: a bootloader's functional 10 82 leaves the other modules a lost
// communication code; every module's 04, or a 14 FF FF FF to the module,
// clears it, and the bootloader answers a closing routine 71 01
TEST(SimAskTest, ABootloadersQuieterLeavesALostCodeAClearTakes)
{
    Unbound u("mock://sim?modules=2&boot=burst:1,switch:0");
    const auto lost = [&u]() {
        const Bytes d = u.one(0x7E1, {0x19, 0x02, 0xFF});
        EXPECT_FALSE(d.empty());
        for (size_t i = 3; i + 3 <= d.size(); i += 4) {
            if (d[i] == 0xC1 && d[i + 1] == 0x00 && d[i + 2] == 0x00) {
                return true;
            }
        }
        return false;
    };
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

TEST(SimAskTest, ABootloaderRestartsAfterItsClosingRoutine)
{
    const Bytes wake = {0x10, 0x01};
    const Bytes routine = {0x31, 0x01, 0x02, 0x00};
    const auto answered = [](const std::vector<ecuio_sim_reply_t>& r) {
        return !r.empty() && r[0].length > 0 && r[0].data[0] != 0x7F;
    };
    const auto stored = [](Unbound& u, uint32_t id) {
        const std::vector<ecuio_sim_reply_t> r = u.ask(id, {0x19, 0x02, 0xFF});
        const Bytes d =
            r.empty() ? Bytes{} : Bytes(r[0].data, r[0].data + r[0].length);
        for (size_t i = 3; i + 3 <= d.size(); i += 4) {
            if (d[i] == 0xC4 && d[i + 1] == 0x02 && d[i + 2] == 0x00) {
                return true;
            }
        }
        return false;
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
    const auto unlocked = [&answered](Unbound& u) {
        (void)u.ask(0x7E0, {0x27, 0x01});
        const ecuio_sim_security_level* l = ecuio_sim_security_find(0x01);
        Bytes key = {0x27, 0x02};
        key.resize(2u + l->bytes);
        ecuio_sim_security_key(l->seed, l->bytes, key.data() + 2);
        return answered(u.ask(0x7E0, key));
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.boot);
        Unbound u(std::string("mock://sim?modules=2&boot=burst:1,switch:0,") +
                  row.boot);
        u.t = 0;
        (void)u.ask(0x7DF, {0x10, 0x82});
        if (row.left) {
            (void)u.ask(0x7E1, wake);
        }
        u.t = 100000;
        ASSERT_TRUE(unlocked(u));
        const std::vector<ecuio_sim_reply_t> r = u.ask(0x7E0, routine);
        ASSERT_EQ(r.size(), 1u);
        EXPECT_EQ(Bytes(r[0].data, r[0].data + r[0].length),
                  (Bytes{0x71, 0x01, 0x02, 0x00}));
        u.t = row.left_ms * 1000;
        EXPECT_TRUE(answered(u.ask(0x7E0, wake)));
        for (const auto& poll : row.polls) {
            u.t = poll.first * 1000;
            EXPECT_EQ(answered(u.ask(0x7E0, wake)), poll.second) << poll.first;
        }
        u.t += 1000;
        EXPECT_EQ(stored(u, 0x7E1), row.stored);
    }
    Unbound locked("mock://sim?modules=2&boot=burst:1,switch:0,restart:1000");
    locked.t = 0;
    (void)locked.ask(0x7DF, {0x10, 0x82});
    locked.t = 100000;
    const std::vector<ecuio_sim_reply_t> refused = locked.ask(0x7E0, routine);
    ASSERT_EQ(refused.size(), 1u);
    EXPECT_EQ(Bytes(refused[0].data, refused[0].data + refused[0].length),
              (Bytes{0x7F, 0x31, 0x33}))
        << "the restart's routine needs the unlock";
    locked.t = 1500000;
    EXPECT_TRUE(answered(locked.ask(0x7E0, wake)));
    Unbound other("mock://sim?modules=2&boot=burst:1,switch:0,restart:1000");
    other.t = 0;
    (void)other.ask(0x7DF, {0x10, 0x82});
    other.t = 100000;
    EXPECT_TRUE(answered(other.ask(0x7E0, {0x31, 0x01, 0x03, 0x04})));
    other.t = 1500000;
    EXPECT_TRUE(answered(other.ask(0x7E0, wake)))
        << "another routine restarts nothing";
    Unbound u("mock://sim?modules=2&boot=burst:1,switch:0,norestart");
    u.t = 0;
    (void)u.ask(0x7DF, {0x10, 0x82});
    u.t = ECUIO_SIM_S3_US;
    EXPECT_FALSE(answered(u.ask(0x7E0, routine)))
        << "S3 of silence left the programming session";
}
