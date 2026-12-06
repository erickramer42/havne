#ifndef ECUIO_TESTS_TEST_VCAN_FIXTURE_SUPPORT_H
#define ECUIO_TESTS_TEST_VCAN_FIXTURE_SUPPORT_H

#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>

namespace vcan_bus {
class RequireBus : public ::testing::Test
{
protected:
    void SetUp() override
    {
        std::string why;
        if (!available(&why)) {
            const char* required = std::getenv("ECUIO_VCAN_REQUIRED");
            if (required != nullptr && std::string(required) == "1") {
                FAIL() << "ECUIO_VCAN_REQUIRED=1, but " << why;
            }
            GTEST_SKIP() << why;
        }
    }
};
} // namespace vcan_bus

#endif
