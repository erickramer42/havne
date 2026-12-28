#include "../memory_map_support.h"
#include "../../../core/src/operation/operation_identity.h"
#include "../../../core/src/operation/operation_journal.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>

using ecuio_operation::ident;
using ecuio_operation::ident_expect;
using ecuio_operation::plan;

namespace {

constexpr size_t kWordsBytes = 160;
constexpr size_t kViewChars = 136;

struct reads {
    uint8_t size[ECUIO_PLUGIN_MAX_IDENTS] = {};
    uint8_t value[ECUIO_PLUGIN_MAX_IDENTS][ECUIO_DUMP_IDENT_MAX] = {};
};

ident listing(uint32_t did, uint32_t role, bool boot)
{
    ident d;
    d.did = did;
    d.role = role;
    d.boot = boot;
    d.values = {{0xA5, 0x01}};
    return d;
}

plan longest_plan(bool flash)
{
    plan p;
    p.has_flash = flash;
    p.idents = {listing(0xFFFFFFFFu, ECUIO_DUMP_ROLE_HARDWARE, true),
                listing(0xFFFFFFFEu, ECUIO_DUMP_ROLE_SOFTWARE, false),
                listing(0xFFFFFFFDu, ECUIO_DUMP_ROLE_BASE, false)};
    return p;
}

void fits(const char* what, const char* why, size_t view = kViewChars)
{
    EXPECT_GT(std::strlen(why), 0u) << what << " rendered nothing";
    EXPECT_LT(std::strlen(why), kWordsBytes) << what << ": " << why;
    EXPECT_LE(std::strlen(why), view) << what << ": " << why;
}

}

TEST(IdentityRenderTest, EveryListRefusalAtItsLongestFitsTheWordsAndTheView)
{
    char why[kWordsBytes];
    for (const bool flash : {true, false}) {
        for (const bool boot_only : {true, false}) {
            plan p = longest_plan(flash);
            reads held;
            reads read;
            read.size[0] = read.size[1] = read.size[2] = 2;
            why[0] = '\0';
            EXPECT_FALSE(ecuio_operation::hardware_listed(
                p, false, held.size, held.value, nullptr, 0, why, sizeof why));
            fits("hardware_listed unread", why);

            why[0] = '\0';
            EXPECT_FALSE(ecuio_operation::hardware_listed(
                p, boot_only, read.size, read.value, nullptr, 0, why,
                sizeof why));
            fits("hardware_listed unlisted", why);

            plan none = longest_plan(flash);
            for (ident& d : none.idents) {
                d.values.clear();
            }
            why[0] = '\0';
            EXPECT_FALSE(ecuio_operation::hardware_listed(
                none, boot_only, held.size, held.value, nullptr, 0, why,
                sizeof why));
            fits("hardware_listed no id asked", why);

            plan sparse = longest_plan(flash);
            why[0] = '\0';
            EXPECT_FALSE(ecuio_operation::hardware_listed(
                sparse, true, held.size, held.value, nullptr, 0, why,
                sizeof why));
            fits("hardware_listed none answered", why);

            plan mapped = longest_plan(flash);
            memory_test::bind_map(mapped);
            mapped.memory.did = 0xFFFFFFFEu;
            for (ident& d : mapped.idents) {
                d.boot = false;
            }
            why[0] = '\0';
            EXPECT_FALSE(ecuio_operation::hardware_listed(
                mapped, true, held.size, held.value, nullptr, 0, why,
                sizeof why));
            fits("hardware_listed map unplaced", why);

            why[0] = '\0';
            EXPECT_FALSE(ecuio_operation::hardware_bound(
                mapped, held.size, held.value, nullptr, 0, why, sizeof why));
            fits("hardware_bound", why, kWordsBytes - 1);
        }
    }
}

TEST(IdentityRenderTest,
     EveryPinAndReadRefusalAtItsLongestFitsTheWordsAndTheView)
{
    char why[kWordsBytes];
    plan p = longest_plan(true);
    ident_expect x;
    x.on = true;
    x.compared = true;
    x.holder = "its journal";
    reads other;
    for (size_t i = 0; i < p.idents.size(); ++i) {
        x.size[i] = 2;
        other.size[i] = 2;
        other.value[i][0] = 0x7F;
    }
    why[0] = '\0';
    EXPECT_FALSE(ecuio_operation::pins_held(p, x, other.size, other.value, why,
                                            sizeof why, false));
    fits("pins_held mismatch", why);

    reads unread;
    why[0] = '\0';
    for (const bool vin_unread_began : {false, true}) {
        why[0] = '\0';
        EXPECT_FALSE(ecuio_operation::pins_held(p, x, unread.size, unread.value,
                                                why, sizeof why,
                                                vin_unread_began));
        fits("pins_held none answered", why);
    }

    why[0] = '\0';
    EXPECT_EQ(ecuio_operation::judge_read(p, x, other.size, other.value, why,
                                          sizeof why),
              ecuio_operation::identity::mismatch);
    fits("judge_read mismatch", why);

    why[0] = '\0';
    EXPECT_EQ(ecuio_operation::judge_read(p, x, unread.size, unread.value, why,
                                          sizeof why),
              ecuio_operation::identity::unchecked);
    fits("judge_read unread", why);
}
