// File/layer: tests/test_j2534_load.cpp | GTest, HARNESS tier
// Testing: HARNESS: FakeFixture (test_j2534_load)

#include <gtest/gtest.h>

#include "ecuio/j2534.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/j2534_ptypes.h"

#ifdef _WIN32
#include <windows.h>
#include "fake_control.h"
#include "non_ascii_copy.h"
#endif

#include <cstring>

namespace {

#ifdef _WIN32

/* The fake's control page (fake_control.h) says which calls reached it
 * in the child: the process that ran PassThruOpen, and the closes of
 * the device it handed out. */
struct FakeFixture : public ::testing::Test {
    ecuio_j2534_device_t device{};
    fake_control::Page* page = nullptr;

    void SetUp() override
    {
        strncpy(device.dll_path, FAKE_J2534_DLL_PATH,
                sizeof(device.dll_path) - 1);
        strcpy(device.vendor_name, "ecuio-fake");
        page = fake_control::create_for_this_process();
        ASSERT_NE(page, nullptr);
        fake_control::reset(page);
    }

    void TearDown() override
    {
        if (page != nullptr) fake_control::reset(page);
    }
};

TEST_F(FakeFixture, NullArgumentsRejected)
{
    {
        ecuio_j2534_handle_t* h = nullptr;
        ecuio_j2534_device_t dev{};

        EXPECT_EQ(ecuio_j2534_open(nullptr, &h), ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_open(&dev, nullptr), ECUIO_ERR_NULL_ARGUMENT);

        dev.dll_path[0] = '\0';
        EXPECT_EQ(ecuio_j2534_open(&dev, &h), ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(h, nullptr);
    }
    {
        EXPECT_EQ(ecuio_j2534_close(nullptr), ECUIO_OK);
    }
}

/* Legacy-spelling FALLBACK: the legacy fixture exports
 * 'PassThruIoCtl' ONLY: a spelling some real vendors still ship
 * (the spec's is 'PassThruIoctl', which the VX uses). Resolution must
 * fall back to it and land on a working function. */
TEST_F(FakeFixture, LegacySpellingPassThruIoCtlFallsBackAndWorks) {
    ecuio_j2534_device_t dev{};
    strncpy(dev.dll_path, FAKE_J2534_LEGACY_DLL_PATH, sizeof(dev.dll_path) - 1);
    strcpy(dev.vendor_name, "ecuio-fake-legacy");

    /* The legacy fixture is x64 in this tree: the x64 surrogate's
     * resolve helper falls back to the legacy spelling. */
    ecuio_j2534_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_open(&dev, &h), ECUIO_OK);
    ASSERT_NE(h, nullptr);

    uint8_t out[4] = {};
    uint32_t out_len = 0;
    EXPECT_EQ(ecuio_j2534_ioctl(h, 0, ECUIO_PT_IOCTL_READ_VBATT,
                                nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_OK);
    EXPECT_EQ(out_len, 4u);
    unsigned long vbatt = 0;
    memcpy(&vbatt, out, 4);
    EXPECT_EQ(vbatt, 13800ul);

    EXPECT_EQ(ecuio_j2534_close(h), ECUIO_OK);
}

#endif /* _WIN32 */

} // namespace
