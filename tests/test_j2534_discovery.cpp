
#include <gtest/gtest.h>

#include "ecuio/j2534.h"
#include "ecuio/core.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdlib>
#include <cstring>

#include "../core/src/j2534_pick.h"
#include "new_counter.h"
#include "open_handles.h"

namespace {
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

        EXPECT_TRUE((devices != nullptr) == (count > 0));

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

static void set_name(char* dst, const char* src)
{
    const size_t n = strlen(src);
    memcpy(dst, src, n + 1);
}

TEST(J2534DiscoveryTest, ABareSelectorOpensTheFirstVendorNotAnotherVendorsNativeEntry)
{
    ecuio_j2534_device_t d[3] = {};
    set_name(d[0].vendor_name, "OldVendor");
    d[0].reserved[0] = 1;
    set_name(d[1].vendor_name, "NewVendor");
    d[1].reserved[0] = 2;
    set_name(d[2].vendor_name, "OldVendor");
    d[2].reserved[0] = 2;

    EXPECT_EQ(ecuio_j2534_pick(d, 2, "", 2), 0);
    EXPECT_EQ(ecuio_j2534_pick(d, 3, "", 2), 2);
}

TEST(J2534DiscoveryTest, TwoEntriesOfOneNameAreToldApartAndTheNativeOneIsPreferred)
{
    ecuio_j2534_device_t d[3] = {};
    set_name(d[0].vendor_name, "OBDX Pro");
    set_name(d[0].dll_path, "C:\\x86\\obdx.dll");
    d[0].reserved[0] = 1;
    set_name(d[1].vendor_name, "OBDX Pro");
    set_name(d[1].dll_path, "C:\\x64\\obdx.dll");
    d[1].reserved[0] = 2;
    set_name(d[2].vendor_name, "Other");
    d[2].reserved[0] = 1;

    EXPECT_EQ(ecuio_j2534_pick(d, 3, "obdx pro", 2), 1);
    EXPECT_EQ(ecuio_j2534_pick(d, 3, "OBDX Pro", 1), 0);
    EXPECT_EQ(ecuio_j2534_pick(d, 3, "", 2), 1);
    EXPECT_EQ(ecuio_j2534_pick(d, 3, "Other", 2), 2);
    EXPECT_EQ(ecuio_j2534_pick(d, 3, "Missing", 2), -1);
    EXPECT_EQ(ecuio_j2534_pick(d, 0, "", 2), -1);
    EXPECT_EQ(ecuio_j2534_native_arch(), sizeof(void*) == 8 ? 2u : 1u);
}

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
