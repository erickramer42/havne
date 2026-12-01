// File/layer: tests/test_tier2_ceiling.cpp | C++17, Qt-free, every platform
// Testing: UNIT: Tier2CeilingTest (test_obd2)
//
// The conversation tier's service ceiling (core/src/tier2_ceiling.h,
// ADR-0066 section 1), judged over every service and sub-function
// against a list written here apart from the header's own.

#include "tier2_ceiling.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <utility>

namespace {

using Pair = std::pair<unsigned, unsigned>;

TEST(Tier2CeilingTest, NothingWritesTransfersResetsOrClears)
{
    for (const unsigned sid :
         {0x04u, 0x11u, 0x14u, 0x23u, 0x28u, 0x2Eu, 0x2Fu, 0x31u, 0x34u, 0x35u,
          0x36u, 0x37u, 0x38u, 0x3Du, 0x85u}) {
        for (unsigned sub = 0; sub <= 0xFF; ++sub) {
            ASSERT_FALSE(ecuio_tier2_allowed(static_cast<uint8_t>(sid),
                                             static_cast<uint8_t>(sub)))
                << std::hex << sid << " " << sub;
        }
    }
}

} // namespace
