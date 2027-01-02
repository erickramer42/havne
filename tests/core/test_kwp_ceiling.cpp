#include "kwp2_ceiling.h"
#include "kwp3_ceiling.h"
#include "tier2_ceiling.h"
#include "tier3_ceiling.h"

#include <gtest/gtest.h>

#include <ecuio/core.h>

#include <cstdint>

namespace {

constexpr uint8_t kStated = 0x86;

bool kwp2(unsigned sid, unsigned sub, unsigned session = kStated)
{
    return ecuio_kwp2_allowed(static_cast<uint8_t>(sid),
                              static_cast<uint8_t>(sub),
                              static_cast<uint8_t>(session));
}

bool kwp3(unsigned sid, unsigned sub)
{
    return ecuio_kwp3_read_allowed(static_cast<uint8_t>(sid),
                                   static_cast<uint8_t>(sub));
}

const unsigned kNever[] = {0x33, 0x34, 0x2E, 0x2F, 0x30, 0x32, 0x38, 0x3B,
                           0x3D, 0x31, 0x14, 0x04, 0x19, 0x2A, 0x85, 0x28,
                           0xA0, 0xB0, 0xBA, 0xBE};

}

TEST(KwpCeilingTest, TheConversationListIsItsOwnAndNoWider)
{
    unsigned allowed = 0;
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        for (unsigned sub = 0; sub <= 0xFF; ++sub) {
            bool want = false;
            switch (sid) {
            case 0x1A:
            case 0x21:
            case 0x22:
            case 0x18:
            case 0x17:
            case 0x12:
            case 0x13:
            case 0x2C:
                want = true;
                break;
            case 0x27:
                want = sub >= 0x01 && sub <= 0x7E;
                break;
            case 0x3E:
                want = sub == 0x00 || sub == 0x01;
                break;
            case 0x10:
                want = sub == 0x81 || sub == kStated;
                break;
            default:
                break;
            }
            const bool got = kwp2(sid, sub);
            allowed += got ? 1u : 0u;
            ASSERT_EQ(got, want) << std::hex << sid << " " << sub;
        }
    }
    EXPECT_EQ(allowed, 8u * 256u + 126u + 2u + 2u);
}

TEST(KwpCeilingTest, ASessionIsTheDefaultOrTheOneByteTheManifestStates)
{
    for (unsigned sub = 0; sub <= 0xFF; ++sub) {
        EXPECT_EQ(kwp2(0x10, sub, 0x00), sub == 0x81) << std::hex << sub;
    }
    EXPECT_FALSE(kwp2(0x10, 0x85, 0x86)) << "85 is a plan's";
    EXPECT_FALSE(kwp2(0x10, 0x85, 0x85)) << "85 is never the stated byte";
    EXPECT_TRUE(kwp2(0x10, 0x89, 0x89)) << "past 87 is stated, not refused";
    EXPECT_FALSE(kwp2(0x10, 0x03)) << "UDS's extended session isn't K-line's";
}

TEST(KwpCeilingTest, ThePlanAddsTheReadsSessionsAndLeavesAlone)
{
    unsigned allowed = 0;
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        for (unsigned sub = 0; sub <= 0xFF; ++sub) {
            const bool want =
                sid == 0x23 || sid == 0x35 || sid == 0x36 || sid == 0x37 ||
                (sid == 0x10 && sub == 0x85) ||
                (sid == 0x83 && (sub == 0x01 || sub == 0x03)) ||
                (sid == 0x11 && sub == 0x01);
            const bool got = kwp3(sid, sub);
            allowed += got ? 1u : 0u;
            ASSERT_EQ(got, want) << std::hex << sid << " " << sub;
            if (got) {
                ASSERT_FALSE(kwp2(sid, sub)) << "the lists share nothing";
            }
        }
    }
    EXPECT_EQ(allowed, 4u * 256u + 4u);
}

TEST(KwpCeilingTest, TheTimingSetIsFiveBytesAndNoOther)
{
    for (unsigned len = 0; len < 16; ++len) {
        EXPECT_EQ(ecuio_kwp3_timing_fits(0x03, len), len == 7) << len;
        EXPECT_EQ(ecuio_kwp3_timing_fits(0x01, len), len == 2) << len;
        EXPECT_FALSE(ecuio_kwp3_timing_fits(0x02, len)) << len;
    }
}

TEST(KwpCeilingTest, ADefinitionEntryIsByLocalOrCommonIdOrAClear)
{
    for (unsigned mode = 0; mode <= 0xFF; ++mode) {
        EXPECT_EQ(ecuio_kwp_2c_mode_allowed(static_cast<uint8_t>(mode)),
                  mode == 0x01 || mode == 0x02 || mode == 0x04)
            << std::hex << mode;
    }
    EXPECT_FALSE(ecuio_kwp_2c_mode_allowed(0x03)) << "by memory address";
}

TEST(KwpCeilingTest, NothingWritesErasesOrStartsARoutine)
{
    for (const unsigned sid : kNever) {
        for (unsigned sub = 0; sub <= 0xFF; ++sub) {
            for (const unsigned session : {0x00u, 0x86u, sub}) {
                ASSERT_FALSE(kwp2(sid, sub, session))
                    << std::hex << sid << " " << sub;
            }
            ASSERT_FALSE(kwp3(sid, sub)) << std::hex << sid << " " << sub;
        }
    }
    for (unsigned sub = 0; sub <= 0xFF; ++sub) {
        ASSERT_FALSE(kwp3(0x11, sub) && sub != 0x01) << std::hex << sub;
    }
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        const bool want = sid == 0x33 || sid == 0x34 || sid == 0x2E ||
                          sid == 0x2F || sid == 0x30 || sid == 0x32 ||
                          sid == 0x38 || sid == 0x3B || sid == 0x3D ||
                          sid == 0x31 || (sid >= 0xA0 && sid <= 0xBF);
        ASSERT_EQ(ecuio_kwp_never(static_cast<uint8_t>(sid)), want)
            << std::hex << sid;
    }
}

TEST(KwpCeilingTest, EveryLevelTierTwoPassesIsOnTheKLineList)
{
    for (unsigned sub = 0; sub <= 0xFF; ++sub) {
        if (ecuio_tier2_allowed(0x27, static_cast<uint8_t>(sub))) {
            EXPECT_TRUE(kwp2(0x27, sub, 0x00)) << std::hex << sub;
        }
    }
}

TEST(KwpCeilingTest, CoreAloneSendsTheLinkTheClearAndNoPluginList)
{
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        const bool want = sid == 0x81 || sid == 0x82 || sid == 0x14;
        ASSERT_EQ(ecuio_kwp_core_alone(static_cast<uint8_t>(sid)), want)
            << std::hex << sid;
        if (want) {
            for (unsigned sub = 0; sub <= 0xFF; ++sub) {
                ASSERT_FALSE(kwp2(sid, sub) || kwp3(sid, sub));
            }
        }
    }
    EXPECT_FALSE(ecuio_kwp_core_alone(0x31)) << "the sign-in pair is PR 4b's";
}

TEST(KwpCeilingTest, TheUdsPairIsNotWidened)
{
    EXPECT_FALSE(ecuio_tier2_allowed(0x21, 0x01));
    EXPECT_FALSE(ecuio_tier2_allowed(0x1A, 0x9B));
    EXPECT_FALSE(ecuio_tier2_allowed(0x18, 0x00));
    EXPECT_FALSE(ecuio_tier2_allowed(0x10, 0x81));
    EXPECT_FALSE(ecuio_tier3_read_allowed(0x10, 0x85));
    EXPECT_FALSE(ecuio_tier3_read_allowed(0x83, 0x03));
    EXPECT_TRUE(ecuio_tier2_allowed(0x10, 0x03));
    EXPECT_TRUE(ecuio_tier2_allowed(0x19, 0x02));
    EXPECT_FALSE(kwp2(0x19, 0x02));
    EXPECT_FALSE(kwp2(0x2A, 0x01));
}

TEST(KwpCeilingTest, AKLineKeyLiesPastEveryCanId)
{
    EXPECT_EQ(ECUIO_KLINE_KEY(0x10), 0x40000010u);
    EXPECT_EQ(ECUIO_KLINE_TX_KEY(0x10), 0x40000110u);
    EXPECT_EQ(ECUIO_KLINE_KEY(0xFF), 0x400000FFu);
    EXPECT_EQ(ECUIO_FRAME_FLAG_KLINE, 0x00000800u);
    for (unsigned a = 0; a <= 0xFF; ++a) {
        const uint32_t rx = ECUIO_KLINE_KEY(a);
        const uint32_t tx = ECUIO_KLINE_TX_KEY(a);
        ASSERT_GT(rx, 0x1FFFFFFFu);
        ASSERT_EQ(rx & 0x3FFFFE00u, 0u) << "bits 9 to 29 are zero";
        ASSERT_EQ(tx & 0x3FFFFE00u, 0u);
        ASSERT_EQ(rx & 0x80000000u, 0u);
        ASSERT_EQ(tx, rx | 0x100u);
    }
    EXPECT_EQ(ECUIO_FRAME_FLAG_KLINE & (ECUIO_FRAME_FLAG_ACCESS_CUT |
                                        ECUIO_FRAME_FLAG_FD_ESI),
              0u);
}
