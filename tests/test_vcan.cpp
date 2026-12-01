// File/layer: tests/test_vcan.cpp | test-only, C++17, Qt-free, Linux only
// Testing: HARNESS: VcanTest (test_vcan)
//
// The SocketCAN transport's tests listen to this same bus, so these pin
// what it puts there: the frames, their PCI bytes and their padding.

#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace {

class VcanTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        std::string why;
        if (!vcan_bus::available(&why)) {
            const char* required = std::getenv("ECUIO_VCAN_REQUIRED");
            if (required != nullptr && std::string(required) == "1") {
                FAIL() << "ECUIO_VCAN_REQUIRED=1, but " << why;
            }
            GTEST_SKIP() << why;
        }
    }

    /* Sends req as a tester on tx and returns the reply on rx (empty on
     * a 2 s timeout) */
    static std::vector<uint8_t> ask(uint32_t tx, std::vector<uint8_t> req)
    {
        vcan_bus::Fd tester = vcan_bus::open_isotp(tx, vcan_bus::kReply);
        EXPECT_TRUE(tester.ok());
        EXPECT_EQ(::write(tester.get(), req.data(), req.size()),
                  static_cast<ssize_t>(req.size()));
        std::vector<uint8_t> reply(4096);
        const long n = vcan_bus::read_for(tester.get(), reply.data(), reply.size(), 2000);
        reply.resize(n > 0 ? static_cast<size_t>(n) : 0);
        return reply;
    }
};

/* Everything a raw socket reads until timeout_ms passes with nothing */
std::vector<can_frame> drain(int fd, int timeout_ms)
{
    std::vector<can_frame> frames;
    can_frame f{};
    while (vcan_bus::read_for(fd, &f, sizeof(f), timeout_ms) == static_cast<long>(sizeof(f))) {
        frames.push_back(f);
    }
    return frames;
}

/* The diagnostics through the kernel's ISO-TP: Service 03's three
 * stored DTCs (8 bytes with the service and the count) take a First
 * Frame and a Consecutive Frame, and come back whole; a clear empties
 * the list */
TEST_F(VcanTest, TheDtcListTakesTwoFramesAndAClearEmptiesIt)
{
    fake_ecu::reset_diagnostics();
    vcan_bus::Fd listener = vcan_bus::open_raw();
    ASSERT_TRUE(listener.ok());
    vcan_bus::Ecu ecu;
    ASSERT_TRUE(ecu.ok());
    EXPECT_EQ(
        ask(vcan_bus::kRequest, {0x03}),
        (std::vector<uint8_t>{0x43, 0x03, 0x03, 0x01, 0x04, 0x20, 0xC1, 0x00}));
    std::vector<can_frame> replies;
    for (const can_frame& f : drain(listener.get(), 200)) {
        if (f.can_id == vcan_bus::kReply) {
            replies.push_back(f);
        }
    }
    ASSERT_EQ(replies.size(), 2u);
    EXPECT_EQ(replies[0].data[0], 0x10) << "a First Frame";
    EXPECT_EQ(replies[0].data[1], 8) << "of 8 bytes";
    EXPECT_EQ(replies[1].data[0], 0x21) << "its Consecutive Frame";

    EXPECT_EQ(ask(vcan_bus::kRequest, {0x04}), (std::vector<uint8_t>{0x44}));
    EXPECT_EQ(ask(vcan_bus::kRequest, {0x03}),
              (std::vector<uint8_t>{0x43, 0x00}));
    EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 1u);
    fake_ecu::reset_diagnostics();
}

} // namespace
