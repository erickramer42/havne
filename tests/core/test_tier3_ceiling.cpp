
#include "tier3_ceiling.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace {
TEST(Tier3CeilingTest, NothingDownloadsWritesResetsOrClears)
{
    for (const unsigned sid : {0x34u, 0x3Du, 0x2Eu, 0x2Fu, 0x31u, 0x11u, 0x14u,
                               0x04u, 0x28u, 0x85u, 0x38u, 0x87u}) {
        for (unsigned sub = 0; sub <= 0xFF; ++sub) {
            ASSERT_FALSE(ecuio_tier3_read_allowed(static_cast<uint8_t>(sid),
                                                  static_cast<uint8_t>(sub)))
                << std::hex << sid << " " << sub;
        }
    }
}
} // namespace

TEST(Tier3CeilingTest, AClosingStepIsARoutineStartedOrAClearAndNothingElse)
{
    unsigned allowed = 0;
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        for (unsigned sub = 0; sub <= 0xFF; ++sub) {
            const bool want =
                sid == 0x04 || sid == 0x14 || (sid == 0x31 && sub == 0x01);
            const bool got = ecuio_tier3_closing_allowed(
                static_cast<uint8_t>(sid), static_cast<uint8_t>(sub));
            allowed += got ? 1u : 0u;
            ASSERT_EQ(got, want) << std::hex << sid << " " << sub;
        }
    }
    EXPECT_EQ(allowed, 2u * 256u + 1u);
}
