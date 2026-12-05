// File/layer: tests/test_sim_memory_faults.cpp | C++17, Qt-free, every
//             platform
// Testing: UNIT: SimMemoryTest, FakeMemoryTest (test_obd2)
//
// The simulated memory's own faults (core/src/sim_memory.h, the URI's
// mem=): the grammar and its refusals, each fault's period and what it
// does to a read and to an upload, and the key through the unbound sim
// and the fakes' knob.

#include "case_rows.h"
#include "ecuio/profile.h"
#include "ecuio/signals.h"
#include "sim_memory_support.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace sim_memory_test;

const char kGrammar[] =
    " isn't <fault>:<n>: short, flip, relock, seq, refuse or ident with n "
    "from 1 to 10000, volatile with a hex offset into the region (0 to FFFF) "
    "or block with a hex length from 1 to FFF";

/* What mem=text parses to, the parse expected to pass */
ecuio_sim_memory_faults faults_of(const std::string& text)
{
    ecuio_sim_memory_faults f;
    char why[256] = {};
    EXPECT_TRUE(
        ecuio_sim_parse_memory(text.data(), text.size(), &f, why, sizeof why))
        << text << ": " << why;
    return f;
}

std::string refusal_of(const std::string& text)
{
    ecuio_sim_memory_faults f;
    char why[256] = {};
    EXPECT_FALSE(
        ecuio_sim_parse_memory(text.data(), text.size(), &f, why, sizeof why))
        << text;
    return why;
}

CASE_ROWS(relock_takes, case_rows::None);

CASE_ROW(relock_takes, the_mem_key_names_each_fault_and_its_number, no_fixture)
{
    const ecuio_sim_memory_faults f = faults_of(
        "short:2,flip:3,relock:4,seq:5,refuse:6,ident:7,volatile:1F,block:82");
    EXPECT_TRUE(f.given);
    EXPECT_EQ(f.cut, 2u);
    EXPECT_EQ(f.flip, 3u);
    EXPECT_EQ(f.relock, 4u);
    EXPECT_EQ(f.seq, 5u);
    EXPECT_EQ(f.refuse, 6u);
    EXPECT_EQ(f.ident, 7u);
    EXPECT_TRUE(f.moving);
    EXPECT_EQ(f.moving_at, 0x1Fu);
    EXPECT_EQ(f.block, 0x82);

    const ecuio_sim_memory_faults edge =
        faults_of("flip:10000,volatile:ffff,block:FFF,short:1");
    EXPECT_EQ(edge.flip, 10000u);
    EXPECT_EQ(edge.moving_at, 0xFFFFu);
    EXPECT_EQ(edge.block, 0xFFF);
    EXPECT_EQ(edge.cut, 1u);
    EXPECT_EQ(faults_of("volatile:0").moving_at, 0u);
    EXPECT_TRUE(faults_of("volatile:0").moving);
    EXPECT_EQ(faults_of("flip:2,flip:9").flip, 9u) << "a later item wins";
    EXPECT_FALSE(ecuio_sim_memory_faults{}.given);
    EXPECT_EQ(ecuio_sim_memory_faults{}.block, 0x402);

    /* A second mem= key adds to the first */
    ecuio_sim_config c;
    char why[256] = {};
    ASSERT_EQ(ecuio_sim_parse_uri("mock://x?mem=flip:2,short:3&mem=flip:5", &c,
                                  why, sizeof why),
              ecuio_sim_uri_result::ok)
        << why;
    EXPECT_EQ(c.memory.flip, 5u);
    EXPECT_EQ(c.memory.cut, 3u);
    ASSERT_EQ(ecuio_sim_parse_uri("mock://x", &c, why, sizeof why),
              ecuio_sim_uri_result::ok);
    EXPECT_FALSE(c.memory.given);
}

CASE_ROW(relock_takes, a_mem_refusal_names_its_item_and_the_grammar, no_fixture)
{
    for (const char* bad :
         {"flip", "flip:", "flip:0", "flip:10001", "flip:2x", "flip:-1",
          "flip:2@7E8", "bogus:1", ":3", "block:0", "block:1000",
          "block:", "volatile:10000", "volatile:xy",
          "volatile:", "short:99999999999", "Flip:2"}) {
        EXPECT_EQ(refusal_of(bad), std::string("mem: '") + bad + "'" + kGrammar)
            << bad;
    }
    EXPECT_EQ(refusal_of("flip:2,,short:3"), std::string("mem: ''") + kGrammar);
    EXPECT_EQ(refusal_of("flip:2,bogus:1"),
              std::string("mem: 'bogus:1'") + kGrammar)
        << "the item, not the whole key";
    EXPECT_EQ(refusal_of(""), "mem: names none");
    EXPECT_EQ(refusal_of("flip:2,"), "mem: names none");

    /* Through the URI: the key's own words, and the key is mock://'s */
    ecuio_sim_config c;
    char why[256] = {};
    EXPECT_EQ(ecuio_sim_parse_uri("mock://x?mem=flip:0", &c, why, sizeof why),
              ecuio_sim_uri_result::bad);
    EXPECT_EQ(std::string(why), std::string("mem: 'flip:0'") + kGrammar);
#ifdef _WIN32
    const char replay[] = "replay://C:/rec/frames.csv?mem=flip:2";
#else
    const char replay[] = "replay:///rec/frames.csv?mem=flip:2";
#endif
    EXPECT_EQ(ecuio_sim_parse_uri(replay, &c, why, sizeof why),
              ecuio_sim_uri_result::bad);
    EXPECT_NE(std::string(why).find("no query key 'mem' for replay://"),
              std::string::npos)
        << why;
    EXPECT_EQ(ecuio_sim_parse_uri("mock://x?bogus=1", &c, why, sizeof why),
              ecuio_sim_uri_result::bad);
    EXPECT_NE(
        std::string(why).find(
            "sa_delay, gwopt, mem, kernel, flash, boot, gated, vin, faults"),
        std::string::npos)
        << why;
}

CASE_ROW(relock_takes, relock_takes_the_unlock_once_the_nth_data_reply_is_made,
         no_fixture)
{
    Ecu e;
    e.m.faults.relock = 3;
    const Bytes read = read_of(kBase, 16);
    const Bytes whole = data_of(kBase, 16, e.m.vin);
    EXPECT_EQ(e.ask(read), whole);
    EXPECT_EQ(e.ask(read), whole);
    EXPECT_EQ(e.ask(read), whole) << "the nth is still answered";
    EXPECT_EQ(e.s.unlocked, 0);
    EXPECT_EQ(e.ask(read), nrc(0x23, 0x33));
    EXPECT_EQ(e.ask(read), nrc(0x23, 0x33));
    e.s.unlocked = 0x01;
    for (int i = 0; i < 6; ++i) {
        EXPECT_EQ(e.ask(read), whole) << "it strikes once";
    }

    Ecu u;
    u.m.faults.relock = 1;
    u.ask(upload_of(kBase, 3000));
    EXPECT_EQ(u.ask({0x36, 0x01}).size(), 0x402u);
    EXPECT_EQ(u.ask({0x36, 0x02}), nrc(0x36, 0x33));
}

CASE_ROW(relock_takes,
         refuse_answers_every_nth_data_reply_conditions_not_correct, no_fixture)
{
    Ecu e;
    e.m.faults.refuse = 2;
    const Bytes read = read_of(kBase, 16);
    EXPECT_EQ(e.ask(read), data_of(kBase, 16, e.m.vin));
    EXPECT_EQ(e.ask(read), nrc(0x23, 0x22));
    EXPECT_EQ(e.ask(read), data_of(kBase, 16, e.m.vin));
    EXPECT_EQ(e.ask(read), nrc(0x23, 0x22));

    /* A refused block leaves the upload where it was */
    e.ask(upload_of(kBase, 3000));
    EXPECT_EQ(e.ask({0x36, 0x01}).size(), 0x402u);
    EXPECT_EQ(e.ask({0x36, 0x02}), nrc(0x36, 0x22));
    EXPECT_EQ(e.m.left, 3000u - 1024u);
    const Bytes again = e.ask({0x36, 0x02});
    ASSERT_EQ(again.size(), 0x402u);
    const Bytes want = data_of(kBase + 1024, 1024, e.m.vin);
    EXPECT_EQ(Bytes(again.begin() + 2, again.end()),
              Bytes(want.begin() + 1, want.end()));

    /* Refused, a reply is neither cut nor changed, and still relocks */
    Ecu both;
    both.m.faults.refuse = 1;
    both.m.faults.cut = 1;
    both.m.faults.flip = 1;
    both.m.faults.relock = 1;
    EXPECT_EQ(both.ask(read), nrc(0x23, 0x22));
    EXPECT_EQ(both.s.unlocked, 0);
}

CASE_ROW(relock_takes, ident_changes_the_software_did_from_the_nth_data_reply,
         no_fixture)
{
    Node n;
    n.s.memory.faults.ident = 2;
    n.ask({0x10, 0x03});
    n.unlock();
    const Bytes software = ident_of(0xD221, "HAVNESIM-SW-0001");
    EXPECT_EQ(n.ask(kSoftware), software);
    n.ask(read_of(kBase, 16));
    EXPECT_EQ(n.ask(kSoftware), software);
    n.ask(read_of(kBase, 16));
    EXPECT_EQ(n.ask(kSoftware), ident_of(0xD221, "HAVNESIM-SW-0002"));
    EXPECT_EQ(n.ask(kHardware), ident_of(0xD220, "HAVNESIM-HW-0001"))
        << "the hardware's never changes";
    n.ask({0x10, 0x03});
    EXPECT_EQ(n.ask(kSoftware), ident_of(0xD221, "HAVNESIM-SW-0002"))
        << "a new session doesn't put it back";
}

CASE_ROW(relock_takes,
         a_mem_key_is_refused_where_a_profile_answers_for_the_engine_ecu,
         no_fixture)
{
    /* A set whose one module is the engine ECU's pair: its node answers
     * the set's DIDs and has no security access, so no memory */
    static ecuio_signal_def_t def{};
    static ecuio_channel_decl_t channel{};
    static ecuio_signal_set_t set{};
    def.id = 100;
    def.message_id = 0x7E8;
    def.mux_length = 3;
    def.mux_key = 0x621000u;
    def.kind = ECUIO_VALUE_UINT;
    def.byte_order = ECUIO_BYTE_ORDER_BE;
    def.start_byte = 3;
    def.bit_length = 8;
    def.scale = 1.0;
    std::snprintf(def.name, sizeof def.name, "Engine");
    channel.rx_id = 0x7E8;
    channel.tx_id = 0x7E0;
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = 1;
    set.defs = &def;
    set.channel_count = 1;
    set.channels = &channel;
    ecuio_validation_t v{};
    ASSERT_EQ(ecuio_profile_register("sim-memory-engine", &set, &v), ECUIO_OK)
        << v.code;
    ecuio_sim_t* sim = nullptr;
    EXPECT_EQ(ecuio_sim_create_unbound(
                  "mock://ask?profile=sim-memory-engine&mem=flip:2", 0, &sim),
              ECUIO_ERR_BAD_URI);
    EXPECT_EQ(sim, nullptr);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "mem: the engine ECU has no memory to break while a "
                 "profile's set answers for it");
    EXPECT_EQ(ecuio_sim_create_unbound(
                  "mock://ask?profile=sim-memory-engine&boot=1", 0, &sim),
              ECUIO_ERR_BAD_URI);
    EXPECT_EQ(sim, nullptr);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "boot: the engine ECU has no boot mode to enter while a "
                 "profile's set answers for it");
    {
        Unbound u("mock://ask?profile=sim-memory-engine");
        ASSERT_NE(u.sim, nullptr);
        EXPECT_EQ(u.ask(0x7E0, read_of(kBase, 16)), nrc(0x23, 0x11))
            << "and that engine ECU has none to read";
    }
    EXPECT_EQ(ecuio_profile_unregister("sim-memory-engine"), ECUIO_OK);
}

TEST(SimMemoryTest, RelockTakesTheUnlockOnceTheNthDataReplyIsMade)
{
    CASE_ROWS_RUN(relock_takes);
}

} // namespace
