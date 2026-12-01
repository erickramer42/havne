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
#include "test_paths.h"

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

#endif /* _WIN32 */

} // namespace
