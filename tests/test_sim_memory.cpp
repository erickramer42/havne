// File/layer: tests/test_sim_memory.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SimMemoryTest, FakeMemoryTest (test_obd2)
//
// The simulated ECU's memory (core/src/sim_memory.h, ADR-0066 section 4):
// the header by itself (the region's bytes, a read's refusals in their
// order, the region's edges), then in the engine ECU's session
// (sim_ecu.h), through the unbound sim, and as the fakes' ECU answers it
// (tests/fake_ecus.h).

#include "case_rows.h"
#include "sim_memory_support.h"

#include <gtest/gtest.h>

#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "test_paths.h"

namespace {

using namespace sim_memory_test;

CASE_ROWS(vin_sits, case_rows::None);

CASE_ROW(vin_sits, the_vin_sits_at_its_place, no_fixture)
{
    Ecu e;
    const Bytes r = e.ask(read_of(kVinAt - 1, 19));
    ASSERT_EQ(r.size(), 20u);
    EXPECT_EQ(r[1], ecuio_sim_memory_fill(kVinAt - 1));
    EXPECT_EQ(std::string(r.begin() + 2, r.begin() + 19),
              ECUIO_SIM_DEFAULT_VIN);
    EXPECT_EQ(r[19], ecuio_sim_memory_fill(kVinAt + 17));
    /* Neither neighbor is a letter or a digit, so the VIN is a run of
     * exactly 17 a finder can count */
    EXPECT_FALSE(std::isalnum(r[1]));
    EXPECT_FALSE(std::isalnum(r[19]));

    const char other[] = "ZZZFAKE22N0000002";
    e.m.vin = other;
    const Bytes o = e.ask(read_of(kVinAt, 17));
    EXPECT_EQ(std::string(o.begin() + 1, o.end()), other)
        << "the node's VIN, not a fixed one";
}

CASE_ROW(vin_sits, each_refusal_comes_in_its_order, no_fixture)
{
    Ecu e;
    e.s.unlocked = 0;
    e.extended = false;
    EXPECT_EQ(e.ask({0x23}), nrc(0x23, 0x7F))
        << "the session is judged before the length";
    EXPECT_EQ(e.ask(read_of(kBase, 16)), nrc(0x23, 0x7F));

    e.extended = true;
    EXPECT_EQ(e.ask({0x23}), nrc(0x23, 0x13));
    EXPECT_EQ(e.ask({0x23, 0x24}), nrc(0x23, 0x13)) << "under 3 bytes";
    Bytes shorter = read_of(kBase, 16);
    shorter.pop_back();
    EXPECT_EQ(e.ask(shorter), nrc(0x23, 0x13)) << "not the identifier's";
    Bytes longer = read_of(kBase, 16);
    longer.push_back(0x00);
    EXPECT_EQ(e.ask(longer), nrc(0x23, 0x13));
    /* A length judged before the identifier's own range: 5 address
     * bytes with one missing is 13, with all five 31 */
    EXPECT_EQ(e.ask({0x23, 0x15, 0x00, 0x00, 0x01, 0x00, 0x10}),
              nrc(0x23, 0x13));

    /* Locked, each range refusal still comes first */
    EXPECT_EQ(e.ask({0x23, 0x15, 0x00, 0x00, 0x01, 0x00, 0x00, 0x10}),
              nrc(0x23, 0x31))
        << "an address of 5 bytes";
    EXPECT_EQ(e.ask({0x23, 0x10, 0x10}), nrc(0x23, 0x31))
        << "an address of no bytes";
    EXPECT_EQ(e.ask({0x23, 0x04, 0x00, 0x01, 0x00, 0x00}), nrc(0x23, 0x31))
        << "a size of no bytes";
    EXPECT_EQ(e.ask({0x23, 0x54, 0x00, 0x01, 0x00, 0x00, 0, 0, 0, 0, 0x10}),
              nrc(0x23, 0x31))
        << "a size of 5 bytes";
    EXPECT_EQ(e.ask(read_of(kBase, 0)), nrc(0x23, 0x31)) << "a zero size";
    EXPECT_EQ(e.ask(read_of(kBase - 1, 16)), nrc(0x23, 0x31));
    EXPECT_EQ(e.ask(read_of(kBase, 16)), nrc(0x23, 0x33)) << "locked";
    EXPECT_EQ(e.ask(read_of(kBase, 4095)), nrc(0x23, 0x33))
        << "locked is judged before the reply's length";

    e.s.unlocked = 0x01;
    EXPECT_EQ(e.ask(read_of(kBase, 4095)), nrc(0x23, 0x14));
    EXPECT_EQ(e.ask(read_of(kBase, 4094)).size(), 4095u);
    e.s.unlocked = 0x03;
    EXPECT_EQ(e.ask(read_of(kBase, 16)), data_of(kBase, 16, e.m.vin))
        << "either level unlocks it";
}

CASE_ROW(vin_sits, a_read_ends_at_the_regions_end_and_not_one_byte_past,
         no_fixture)
{
    Ecu e;
    const uint32_t end = kBase + kSize;
    EXPECT_EQ(e.ask(read_of(end - 1, 1)),
              (Bytes{0x63, ecuio_sim_memory_fill(end - 1)}));
    EXPECT_EQ(e.ask(read_of(end - 16, 16)), data_of(end - 16, 16, e.m.vin));
    EXPECT_EQ(e.ask(read_of(end - 16, 17)), nrc(0x23, 0x31));
    EXPECT_EQ(e.ask(read_of(end - 1, 2)), nrc(0x23, 0x31));
    EXPECT_EQ(e.ask(read_of(end, 1)), nrc(0x23, 0x31));
    EXPECT_EQ(e.ask(read_of(kBase, 1)),
              (Bytes{0x63, ecuio_sim_memory_fill(kBase)}));
    EXPECT_EQ(e.ask(read_of(kBase - 1, 1)), nrc(0x23, 0x31));
    EXPECT_EQ(e.ask(read_of(kBase - 1, 2)), nrc(0x23, 0x31))
        << "a read that starts outside";

    /* The whole region is inside it, and only too long to answer */
    EXPECT_EQ(e.ask(read_of(kBase, kSize, 4, 3)), nrc(0x23, 0x14));
    EXPECT_EQ(e.ask(read_of(kBase, kSize + 1, 4, 3)), nrc(0x23, 0x31));
    /* Sums that would wrap 32 bits stay outside */
    EXPECT_EQ(e.ask(read_of(0xFFFFFFFFu, 0xFFFFFFFFu, 4, 4)), nrc(0x23, 0x31));
    EXPECT_EQ(e.ask(read_of(kBase + 1, 0xFFFFFFFFu, 4, 4)), nrc(0x23, 0x31));
    EXPECT_EQ(e.ask(read_of(0xFFFFFFF0u, 0x00010020u, 4, 4)), nrc(0x23, 0x31));
}

CASE_ROW(vin_sits, the_identification_dids_answer_in_the_session_with_no_unlock,
         no_fixture)
{
    Node n;
    EXPECT_EQ(n.ask(kHardware), kNoDid) << "the default session";
    EXPECT_EQ(n.ask(kSoftware), kNoDid);
    n.ask({0x10, 0x03});
    EXPECT_EQ(n.ask(kHardware), ident_of(0xD220, "HAVNESIM-HW-0001"));
    EXPECT_EQ(n.ask(kSoftware), ident_of(0xD221, "HAVNESIM-SW-0001"));
    EXPECT_EQ(n.s.security.unlocked, 0);
    EXPECT_EQ(n.ask({0x22, 0xD2, 0x22}), kNoDid);
    EXPECT_EQ(n.ask({0x22, 0xD2, 0x00}), (Bytes{0x62, 0xD2, 0x00, 0x1A, 0x2C}))
        << "the session's other DIDs are untouched";
    EXPECT_EQ(n.ask(kHardware, true).size(), 19u)
        << "a functional read of a DID is answered as any DID";
}

CASE_ROW(vin_sits, a_recordings_ecu_has_no_memory, no_fixture)
{
    const std::string uri = std::string("replay://") + ECUIO_REPLAY_FIXTURES +
                            "/2026-10-25-engine-start";
    Unbound u(uri.c_str());
    ASSERT_NE(u.sim, nullptr);
    u.ask(0x7E0, {0x10, 0x03});
    EXPECT_EQ(u.ask(0x7E0, read_of(kBase, 16)), nrc(0x23, 0x11))
        << "a recording answers only what the car answered";
    EXPECT_EQ(u.ask(0x7E0, kHardware), kNoDid);
}

TEST(SimMemoryTest, TheVinSitsAtItsPlace)
{
    CASE_ROWS_RUN(vin_sits);
}

TEST_F(FakeMemoryTest, TheEngineEcuReadsItsMemoryOnceUnlockedByItsReplyId)
{
    const Bytes read = read_of(kVinAt - 4, 32);
    EXPECT_EQ(ask(0x7E8, read), nrc(0x23, 0x7F));
    EXPECT_EQ(ask(0x7E8, kHardware), kNoDid);
    ask(0x7E8, {0x10, 0x03});
    ask(0x7E9, {0x10, 0x03});
    EXPECT_EQ(ask(0x7E8, kHardware), ident_of(0xD220, "HAVNESIM-HW-0001"));
    EXPECT_EQ(ask(0x7E8, kSoftware), ident_of(0xD221, "HAVNESIM-SW-0001"));
    EXPECT_EQ(ask(0x7E8, read), nrc(0x23, 0x33));
    ask(0x7E8, {0x27, 0x01});
    EXPECT_EQ(ask(0x7E8, key_for(0x01)), (Bytes{0x67, 0x02}));
    EXPECT_EQ(ask(0x7E8, read), data_of(kVinAt - 4, 32, fake_ecu::kVin))
        << "the fakes' VIN is the one in the region";
    EXPECT_EQ(ask(0x7E9, read), nrc(0x23, 0x33)) << "the unlock is the ECU's";
    EXPECT_EQ(ask(0x7E8, read_of(kBase, 4094)).size(), 4095u);
    EXPECT_EQ(ask(0x7E8, read_of(kBase, 4095)), nrc(0x23, 0x14));

    ask(0x7E8, {0x10, 0x03});
    EXPECT_EQ(ask(0x7E8, read), nrc(0x23, 0x33)) << "the session entered anew";
    ask(0x7E8, {0x10, 0x01});
    EXPECT_EQ(ask(0x7E8, read), nrc(0x23, 0x7F));
}

} // namespace
