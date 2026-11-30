// File/layer: tests/test_j2534_discovery.cpp | GTest, HARNESS tier (the live registry)
// Testing: HARNESS: J2534DiscoveryTest (test_j2534_discovery)

#include <gtest/gtest.h>

#include "ecuio/j2534.h"
#include "ecuio/core.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdlib>
#include <cstring>

#include "new_counter.h"
#include "open_handles.h"

namespace {

/* The devices the machine is declared to have, from
 * ECUIO_EXPECT_J2534_DEVICES; 0 when unset or not a positive number */
uint32_t expected_devices() {
    const char* value = std::getenv("ECUIO_EXPECT_J2534_DEVICES");
    if (value == nullptr) return 0;
    const long n = std::strtol(value, nullptr, 10);
    return n > 0 ? static_cast<uint32_t>(n) : 0;
}

TEST(J2534DiscoveryTest, DiscoverySucceedsWithConsistentResultOnAnyMachine)
{
    {
        ecuio_j2534_device_t* devices = nullptr;
        uint32_t count = 0;

        EXPECT_EQ(ecuio_j2534_discover_devices(nullptr, &count),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_discover_devices(&devices, nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
    }
    {
        ecuio_j2534_device_t* devices = nullptr;
        uint32_t count = 0;

        EXPECT_EQ(ecuio_j2534_discover_devices(&devices, &count), ECUIO_OK);

        /* Array/count consistency: pair or nothing, never one-sided */
        EXPECT_TRUE((devices != nullptr) == (count > 0));

        /* Where the machine is declared to have drivers, the shape checks
         * below must run on real entries: an empty result would be a
         * discovery bug, not a quiet pass */
        EXPECT_GE(count, expected_devices())
            << "ECUIO_EXPECT_J2534_DEVICES says this machine has Pass-Thru "
               "drivers";

        if (count > 0 && devices != nullptr) {
            EXPECT_LE(count, ECUIO_J2534_MAX_VENDORS);
            for (uint32_t i = 0; i < count; ++i) {
                EXPECT_GT(strlen(devices[i].vendor_name), 0u);
                EXPECT_GT(strlen(devices[i].dll_path), 0u);
                EXPECT_EQ(devices[i].vendor_id,
                          i); /* discovery-order indexing */
            }
        }

        ecuio_j2534_free_devices(devices);
    }
}

/* Out of memory at each of discovery's allocations in turn (tests.md's
 * out-of-memory loops): the clean call's devices or OUT_OF_MEMORY with
 * none handed out, nothing thrown, no registry key left open. A machine
 * with no adapter allocates once, for the sweeps' room. */
TEST(J2534DiscoveryTest, OutOfMemoryAnywhereInDiscoveryIsAnsweredNotThrown) {
    ecuio_j2534_device_t* devices = nullptr;
    uint32_t count = 0;
    const unsigned long before = new_counter::on_this_thread();
    ASSERT_EQ(ecuio_j2534_discover_devices(&devices, &count), ECUIO_OK);
    const unsigned long news = new_counter::on_this_thread() - before;
    ecuio_j2534_free_devices(devices);
    const uint32_t whole = count;
    ASSERT_GT(news, 0u);
    const unsigned long handles = open_handles();
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        devices = nullptr;
        count = 0;
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        new_counter::fail_new(n);
        try {
            rc = ecuio_j2534_discover_devices(&devices, &count);
        } catch (...) {
            threw = true;
        }
        new_counter::fail_new(0);
        ASSERT_FALSE(threw) << "discovery threw at allocation " << n;
        if (rc == ECUIO_OK) {
            EXPECT_EQ(count, whole) << "at " << n;
            ecuio_j2534_free_devices(devices);
        } else {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(devices, nullptr) << "at " << n;
            EXPECT_EQ(count, 0u) << "at " << n;
        }
    }
    EXPECT_GT(refused, 0u);
    EXPECT_EQ(open_handles(), handles)
        << "a refused discovery left a registry key open";
}

} // namespace
