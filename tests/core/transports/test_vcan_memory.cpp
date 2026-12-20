
#include "ecuio/core.h"
#include "ecuio/sim.h"
#include "sim/sim_memory.h"
#include "test_vcan_fixture_support.h"
#include "vcan_sim.h"

#include <gtest/gtest.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {
using vcan_bus::ask_on;
using vcan_bus::Fd;
using vcan_bus::Sim;
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kBase = ECUIO_SIM_MEMORY_ADDRESS;

Bytes read_of(uint32_t address, uint32_t size)
{
    return Bytes{0x23,
                 0x44,
                 static_cast<uint8_t>(address >> 24),
                 static_cast<uint8_t>(address >> 16),
                 static_cast<uint8_t>(address >> 8),
                 static_cast<uint8_t>(address),
                 static_cast<uint8_t>(size >> 24),
                 static_cast<uint8_t>(size >> 16),
                 static_cast<uint8_t>(size >> 8),
                 static_cast<uint8_t>(size)};
}

Bytes region(uint32_t address, uint32_t size)
{
    ecuio_sim_memory m;
    m.vin = "ZZZFAKE11M0000001";
    Bytes want;
    for (uint32_t i = 0; i < size; ++i) {
        want.push_back(ecuio_sim_memory_byte(m, address + i));
    }
    return want;
}

void unlock(const Fd& ecu)
{
    ASSERT_EQ(ask_on(ecu, {0x10, 0x03}).size(), 6u);
    const Bytes seed = ask_on(ecu, {0x27, 0x01});
    ASSERT_EQ(seed.size(), 6u);
    Bytes key = {0x27, 0x02};
    const char word[] = "HAVNE";
    for (size_t i = 0; i < 4; ++i) {
        key.push_back(static_cast<uint8_t>(seed[2 + 3 - i] ^ word[i]));
    }
    ASSERT_EQ(ask_on(ecu, key), (Bytes{0x67, 0x02}));
}

class SimMemoryBusTest : public vcan_bus::RequireBus
{};

Bytes after_a_long_wait(bool keep)
{
    Sim sim("mock://sim?values=canned&faults=pending:4&pending_ms=6000:23");
    EXPECT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Fd ecu = vcan_bus::open_isotp(vcan_bus::kRequest, vcan_bus::kReply);
    Fd bus = vcan_bus::open_raw();
    EXPECT_TRUE(ecu.ok() && bus.ok());
    unlock(ecu);
    Bytes got = ask_on(ecu, read_of(kBase, 4));
    EXPECT_EQ(got, (Bytes{0x7F, 0x23, 0x78}));
    for (int i = 0; i < 6 && got.size() == 3 && got[2] == 0x78; ++i) {
        if (keep) {
            struct can_frame f;
            std::memset(&f, 0, sizeof f);
            f.can_id = vcan_bus::kFunctional;
            f.can_dlc = 8;
            f.data[0] = 0x02;
            f.data[1] = 0x3E;
            f.data[2] = 0x80;
            EXPECT_EQ(::write(bus.get(), &f, sizeof f),
                      static_cast<ssize_t>(sizeof f));
        }
        uint8_t buf[4096];
        const long n = vcan_bus::read_for(ecu.get(), buf, sizeof buf, 2500);
        got = n > 0 ? Bytes(buf, buf + n) : Bytes{};
    }
    EXPECT_EQ(got.size(), 5u) << "the read's own answer, 6 s on";
    return ask_on(ecu, read_of(kBase, 4));
}

TEST_F(SimMemoryBusTest, AQuietKeepAliveHoldsTheSessionThroughALongWait)
{
    const Bytes kept = after_a_long_wait(true);
    ASSERT_EQ(kept.size(), 5u);
    EXPECT_EQ(Bytes(kept.begin() + 1, kept.end()), region(kBase, 4));
    EXPECT_EQ(after_a_long_wait(false), (Bytes{0x7F, 0x23, 0x7F}))
        << "out of the session once S3 ran out";
}
} // namespace
