
#include "isotp.h"
#include "module_pair.h"
#include "session.h"

#include <gtest/gtest.h>

#include <cstring>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace {
isotp_can can(uint32_t id, std::initializer_list<uint8_t> bytes)
{
    isotp_can f;
    f.id = id;
    for (uint8_t b : bytes) {
        f.data[f.len++] = b;
    }
    return f;
}

std::vector<uint8_t> counting(uint16_t n)
{
    std::vector<uint8_t> v(n);
    for (uint16_t i = 0; i < n; ++i) {
        v[i] = static_cast<uint8_t>(i * 7 + 1);
    }
    return v;
}

isotp_rx& fresh_rx(bool timed)
{
    static isotp_rx r;
    r = isotp_rx();
    r.timed = timed;
    return r;
}

isotp_tx& fresh_tx()
{
    static isotp_tx t;
    t = isotp_tx();
    return t;
}

TEST(IsoTpTest, TheReceiverCountsWhatItDropsAndWhatItCantParse)
{
    isotp_message m;
    {
        isotp_rx& r = fresh_rx(true);
        for (const auto& f :
             {can(0x7E8, {0x00, 1, 2, 3, 4, 5, 6, 7}),
              can(0x7E8, {0x08, 1, 2, 3, 4, 5, 6, 7}), can(0x7E8, {}),
              can(0x7E8, {0x40, 0, 0, 0, 0, 0, 0, 0})}) {
            EXPECT_EQ(isotp_take(r, f, 0, &m), isotp_result::malformed);
        }
        EXPECT_EQ(r.malformed, 4u);
    }
    {
        isotp_rx& r = fresh_rx(true);
        ASSERT_EQ(
            isotp_take(r, can(0x7E8, {0x10, 0x14, 1, 2, 3, 4, 5, 6}), 0, &m),
            isotp_result::first);
        EXPECT_EQ(
            isotp_take(r, can(0x7E8, {0x22, 7, 8, 9, 10, 11, 12, 13}), 0, &m),
            isotp_result::dropped);
        EXPECT_EQ(
            isotp_take(r, can(0x7E8, {0x23, 14, 15, 16, 17, 18, 19, 20}), 0, &m),
            isotp_result::malformed)
            << "no message to join";
        EXPECT_EQ(r.dropped, 1u);
        EXPECT_EQ(r.malformed, 1u);
        EXPECT_EQ(r.completed, 0u);
    }
    {
        isotp_rx& r = fresh_rx(true);
        ASSERT_EQ(
            isotp_take(r, can(0x7E8, {0x10, 0x14, 1, 2, 3, 4, 5, 6}), 0, &m),
            isotp_result::first);
        EXPECT_EQ(isotp_take(r, can(0x7E8, {0x21, 7, 8, 9}), 0, &m),
                  isotp_result::dropped)
            << "short of its share";
        EXPECT_EQ(r.dropped, 1u);
    }
    {
        isotp_rx& r = fresh_rx(true);
        ASSERT_EQ(
            isotp_take(r, can(0x7E8, {0x10, 0x14, 1, 2, 3, 4, 5, 6}), 0, &m),
            isotp_result::first);
        ASSERT_EQ(isotp_take(r, can(0x7E8, {0x21, 7, 8, 9, 10, 11, 12, 13}),
                             ECUIO_ISOTP_N_CR_US, &m),
                  isotp_result::pending);
        EXPECT_EQ(isotp_take(r, can(0x7E8, {0x22, 14, 15, 16, 17, 18, 19, 20}),
                             2 * ECUIO_ISOTP_N_CR_US + 1, &m),
                  isotp_result::dropped)
            << "later than N_Cr";
        EXPECT_EQ(r.dropped, 1u);
    }
    {
        isotp_rx& r = fresh_rx(false);
        ASSERT_EQ(
            isotp_take(r, can(0x7E8, {0x10, 0x14, 1, 2, 3, 4, 5, 6}), 0, &m),
            isotp_result::first);
        EXPECT_EQ(isotp_expire(r, 10 * ECUIO_ISOTP_N_CR_US), 0u);
        EXPECT_EQ(isotp_take(r, can(0x7E8, {0x21, 7, 8, 9, 10, 11, 12, 13}),
                             10 * ECUIO_ISOTP_N_CR_US, &m),
                  isotp_result::pending)
            << "an untimed receiver waits for the end of a reply";
        EXPECT_EQ(isotp_end_all(r), 1u);
        EXPECT_EQ(r.dropped, 1u);
    }
    {
        isotp_rx_of<2> r;
        r.timed = true;
        for (uint32_t id : {0x7E0u, 0x7DFu, 0x7E1u}) {
            ASSERT_EQ(
                isotp_take(r, can(id, {0x10, 0x09, 1, 2, 3, 4, 5, 6}), 0, &m),
                isotp_result::first);
        }
        EXPECT_EQ(r.dropped, 1u) << "two slots evict at the third";
        EXPECT_EQ(isotp_take(r, can(0x7E0, {0x21, 7, 8, 9}), 0, &m),
                  isotp_result::malformed);
        EXPECT_EQ(isotp_take(r, can(0x7DF, {0x21, 7, 8, 9}), 0, &m),
                  isotp_result::complete);
        EXPECT_EQ(isotp_expire(r, ECUIO_ISOTP_N_CR_US + 1), 1u);
    }
}

TEST(IsoTpTest, OnlyOneModulesPairIsPhysical)
{
    for (const uint32_t tx : {0x7DFu, 0x18DB33F1u, 0x18DB10F1u, 0x18DBFEF1u}) {
        EXPECT_TRUE(isotp_functional_id(tx)) << std::hex << tx;
        EXPECT_FALSE(isotp_physical_pair(0x18DAF110u, tx)) << std::hex << tx;
    }
    for (const uint32_t tx : {0x7E0u, 0x18DA10F1u, 0x18DB33F2u, 0x18DC33F1u}) {
        EXPECT_FALSE(isotp_functional_id(tx)) << std::hex << tx;
    }
    EXPECT_TRUE(isotp_physical_pair(0x7E8, 0x7E0));
    EXPECT_TRUE(isotp_physical_pair(0x641, 0x241)) << "not OBD's IDs";
    EXPECT_TRUE(isotp_physical_pair(0x18DAF110u, 0x18DA10F1u));
    EXPECT_FALSE(isotp_physical_pair(0x18DAF111u, 0x18DA10F1u))
        << "another module's reply";
    EXPECT_FALSE(isotp_physical_pair(0x7E8, 0x7E8));
    EXPECT_FALSE(isotp_physical_pair(0x7E9, 0x7E0)) << "?txid= on another rx";
    EXPECT_FALSE(isotp_physical_pair(0x7E8, 0x700));
    EXPECT_FALSE(isotp_physical_pair(0x18DAF110u, 0x18DB10F2u))
        << "18DB from another tester";
    EXPECT_TRUE(isotp_physical_pair(0x7C8, 0x7C0));
    EXPECT_TRUE(isotp_physical_pair(0x7FE, 0x7FF));
    EXPECT_TRUE(isotp_physical_pair(0x7FF, 0x7FE));
    for (const auto& p : {std::pair<uint32_t, uint32_t>{0x18DAF110u, 0x7E0u},
                          {0x7E8u, 0x18DA10F1u},
                          {0x18DAF1C0u, 0x7C0u},
                          {0x800u, 0x7FFu},
                          {0x7FFu, 0x800u}}) {
        EXPECT_FALSE(isotp_physical_pair(p.first, p.second))
            << "widths differ: " << std::hex << p.first << " " << p.second;
    }
    EXPECT_EQ(isotp_flow_control_id(0x18DAF110u, 0x18DB10F1u), 0x18DA10F1u);
}

TEST(IsoTpTest, AFunctionalRequestsFlowControlGoesToThePhysicalId)
{
    EXPECT_EQ(isotp_flow_control_id(0x7E8, 0x7DF), 0x7E0u);
    EXPECT_EQ(isotp_flow_control_id(0x7E9, 0x7DF), 0x7E1u);
    EXPECT_EQ(isotp_flow_control_id(0x7EF, 0x7DF), 0x7E7u);
    EXPECT_EQ(isotp_flow_control_id(0x18DAF110u, 0x18DB33F1u), 0x18DA10F1u);
    EXPECT_EQ(isotp_flow_control_id(0x7E8, 0x7E0), 0x7E0u);
    EXPECT_EQ(isotp_flow_control_id(0x7E9, 0x7E1), 0x7E1u);
    EXPECT_EQ(isotp_flow_control_id(0x641, 0x241), 0x241u) << "not OBD's IDs";
    EXPECT_EQ(isotp_flow_control_id(0x18DAF110u, 0x18DA10F1u), 0x18DA10F1u);
    EXPECT_EQ(isotp_flow_control_id(0x5, 0x7DF), 0x7DFu)
        << "no physical request ID below 9";

    const isotp_can f = isotp_flow_control(0x7E0);
    EXPECT_EQ(f.id, 0x7E0u);
    ASSERT_EQ(f.len, 8u);
    const uint8_t want[8] = {0x30,
                             0x00,
                             0x00,
                             ECUIO_ISOTP_PAD,
                             ECUIO_ISOTP_PAD,
                             ECUIO_ISOTP_PAD,
                             ECUIO_ISOTP_PAD,
                             ECUIO_ISOTP_PAD};
    EXPECT_EQ(std::memcmp(f.data, want, 8), 0);
}

TEST(IsoTpTest, TheSenderRefusesWhatItCantCarryAndKeepsItsPaceAndWaitCount)
{
    {
        isotp_tx& t = fresh_tx();
        const std::vector<uint8_t> msg = counting(ECUIO_ISOTP_MAX + 1);
        isotp_can f;
        EXPECT_FALSE(isotp_tx_start(t, 0x7E0, msg.data(), 0, 0, &f));
        EXPECT_FALSE(
            isotp_tx_start(t, 0x7E0, msg.data(), ECUIO_ISOTP_MAX + 1, 0, &f));
        ASSERT_TRUE(isotp_tx_start(t, 0x7E0, msg.data(), 20, 0, &f));
        EXPECT_FALSE(isotp_tx_start(t, 0x7E0, msg.data(), 2, 0, &f));
    }

    EXPECT_EQ(isotp_stmin_us(0x00), 0);
    EXPECT_EQ(isotp_stmin_us(0x7F), 127000);
    EXPECT_EQ(isotp_stmin_us(0xF1), 100);
    EXPECT_EQ(isotp_stmin_us(0xF9), 900);
    for (int b : {0x80, 0xF0, 0xFA, 0xFF}) {
        EXPECT_EQ(isotp_stmin_us(static_cast<uint8_t>(b)), 127000) << b;
    }

    isotp_tx& t = fresh_tx();
    const std::vector<uint8_t> msg = counting(6 + 7 * 4);
    isotp_can f;
    ASSERT_TRUE(isotp_tx_start(t, 0x7E8, msg.data(),
                               static_cast<uint16_t>(msg.size()), 0, &f));
    for (uint32_t i = 1; i < ECUIO_ISOTP_WAIT_MAX; ++i) {
        ASSERT_EQ(isotp_tx_flow(t, can(0x7E0, {0x31, 0, 0}), 0),
                  isotp_flow_result::wait);
    }
    ASSERT_EQ(isotp_tx_flow(t, can(0x7E0, {0x30, 0x01, 0}), 0),
              isotp_flow_result::go);
    ASSERT_EQ(isotp_tx_next(t, 0, &f), isotp_tx_step::frame);
    EXPECT_EQ(isotp_tx_flow(t, can(0x7E0, {0x31, 0, 0}), 0),
              isotp_flow_result::wait);
}

TEST(IsoTpTest, ModuleIndexAtTheEdgeOfTheListsIsRefused)
{
    const auto s = std::make_unique<ecuio_session>();
    s->module_rx = {0x7E8u};
    s->module_tx = {0x7E0u, 0x7E1u};
    EXPECT_EQ(ecuio_refuse_unpaired(s.get(), 0), ECUIO_OK);
    EXPECT_EQ(ecuio_refuse_unpaired(s.get(), 1), ECUIO_ERR_INVALID_ARGUMENT)
        << "index equal to the reply list's size";
    s->module_rx = {0x7E8u, 0x7E9u};
    s->module_tx = {0x7E0u};
    EXPECT_EQ(ecuio_refuse_unpaired(s.get(), 1), ECUIO_ERR_INVALID_ARGUMENT)
        << "index equal to the request list's size";
    EXPECT_EQ(ecuio_refuse_unpaired(s.get(), 2), ECUIO_ERR_INVALID_ARGUMENT);
}
} // namespace
