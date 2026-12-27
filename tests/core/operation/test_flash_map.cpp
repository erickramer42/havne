#include "../memory_map_support.h"
#include "../../../core/src/operation/operation_flash.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

using ecuio_operation::flash_action;
using ecuio_operation::flash_end;
using ecuio_operation::flash_gate;
using ecuio_operation::flash_run;
using ecuio_operation::flash_stage;
using ecuio_operation::kFlashWireMost;
using ecuio_operation::plan;
using ecuio_operation::sector;
using Bytes = std::vector<uint8_t>;

namespace {

constexpr uint32_t kBase = 0x00080000;
constexpr uint32_t kSector = 0x1000;

plan map_plan(uint64_t unit = kSector)
{
    plan p;
    p.kind = ECUIO_OPERATION_KIND_FLASH;
    p.has_flash = true;
    ecuio_operation::step s;
    s.kind = ECUIO_STEP_DOWNLOAD;
    s.session = ECUIO_STEP_SESSION_PROGRAMMING;
    s.address = kBase;
    s.bytes = 2 * kSector;
    s.address_bytes = 4;
    s.size_bytes = 4;
    s.blob.assign(s.bytes, 0x5A);
    p.steps.push_back(s);
    p.writes.erase = 0xFF00;
    p.writes.check = 0xFF01;
    p.writes.pass = {0x00};
    p.writes.sectors = {{kBase, kSector}, {kBase + kSector, kSector}};
    p.writes.boot = {{0x0007F000, 0x1000}};
    memory_test::bind_map(p, unit);
    return p;
}

Bytes erase_bare(uint32_t address, uint32_t bytes)
{
    Bytes q = {0x31, 0x01, 0xFF, 0x00};
    for (int i = 3; i >= 0; --i) {
        q.push_back(static_cast<uint8_t>(address >> (8 * i)));
    }
    for (int i = 3; i >= 0; --i) {
        q.push_back(static_cast<uint8_t>(bytes >> (8 * i)));
    }
    return q;
}

Bytes with_alfid(Bytes q)
{
    q.insert(q.begin() + 4, 0x44);
    return q;
}

bool pass(flash_gate& g, const Bytes& q)
{
    return ecuio_operation::flash_gate_pass(g, q.data(),
                                            static_cast<uint32_t>(q.size()));
}

Bytes next_request(flash_run& r)
{
    uint8_t out[kFlashWireMost];
    for (int k = 0; k < 8; ++k) {
        uint32_t len = 0;
        const flash_action a = ecuio_operation::flash_next(r, out, &len);
        if (a == flash_action::journal) {
            ecuio_operation::flash_journaled(r);
            continue;
        }
        return a == flash_action::send ? Bytes(out, out + len) : Bytes{};
    }
    return {};
}

}

TEST(FlashMapTest, AnEraseIsTheMapsRecordAndNothingElse)
{
    plan p = map_plan();
    p.memory.erase_alfid = false;
    flash_run r;
    ecuio_operation::flash_begin(r, p, kFlashWireMost);
    const Bytes first = next_request(r);
    EXPECT_EQ(first, erase_bare(kBase, kSector))
        << "the record is the address and size alone";
    flash_gate g;
    const sector both[] = {p.writes.sectors[0], p.writes.sectors[1]};
    ASSERT_TRUE(ecuio_operation::flash_gate_begin(g, p, both, 2));
    EXPECT_FALSE(pass(g, with_alfid(erase_bare(kBase, kSector))))
        << "an ALFID the map doesn't take";
    Bytes longer = erase_bare(kBase, kSector);
    longer.push_back(0);
    EXPECT_FALSE(pass(g, longer)) << "a byte past the record";
    EXPECT_FALSE(pass(g, erase_bare(kBase + 0x100, kSector)));
    EXPECT_TRUE(pass(g, erase_bare(kBase, kSector)));

    p.memory.erase_alfid = true;
    flash_gate h;
    ASSERT_TRUE(ecuio_operation::flash_gate_begin(h, p, both, 2));
    EXPECT_FALSE(pass(h, erase_bare(kBase, kSector))) << "no ALFID";
    EXPECT_TRUE(pass(h, with_alfid(erase_bare(kBase, kSector))));
}

TEST(FlashMapTest, AJournalSectorThePlanNoLongerHoldsSendsNothing)
{
    const plan p = map_plan();
    flash_run r;
    ecuio_operation::flash_begin_from(
        r, p, kFlashWireMost,
        {{kBase, kSector}, {kBase + 2 * kSector, kSector}});
    EXPECT_EQ(r.result, flash_end::outside_plan);
    EXPECT_TRUE(next_request(r).empty());
    EXPECT_STREQ(ecuio_operation::flash_unsent_words(r),
                 "a sector the run would write isn't its plan's, or its "
                 "memory map doesn't allow it: nothing was sent");
    plan imaged = p;
    ASSERT_FALSE(imaged.steps.empty());
    imaged.steps[0].file = "image.bin";
    ecuio_operation::flash_begin_from(r, imaged, kFlashWireMost, {});
    EXPECT_EQ(r.result, flash_end::outside_plan)
        << "a journal naming no sector isn't passed by the check alone";
    EXPECT_TRUE(next_request(r).empty());
    EXPECT_STREQ(ecuio_operation::flash_unsent_words(r),
                 "the journal names no sector to recover: flash the plan's "
                 "image over it to write every sector; nothing was sent");
    ASSERT_TRUE(ecuio_operation::restore_only(p));
    ecuio_operation::flash_begin_from(r, p, kFlashWireMost, {});
    EXPECT_STREQ(ecuio_operation::flash_unsent_words(r),
                 "the journal names no sector to recover: flash a file of "
                 "your own over it with this plan to write every sector; "
                 "nothing was sent")
        << "a plan with no image names a file of the person's own";
    ecuio_operation::flash_begin_from(r, p, kFlashWireMost,
                                      {{kBase + kSector, kSector}});
    EXPECT_EQ(r.result, flash_end::none) << "a sector of the plan's resumes";
    const Bytes resumed = next_request(r);
    ASSERT_FALSE(resumed.empty());
    EXPECT_EQ(resumed[0], 0x31);
    plan most = map_plan();
    most.steps[0].bytes = uint64_t{ECUIO_PLUGIN_MAX_SECTORS} * kSector;
    most.steps[0].blob.assign(most.steps[0].bytes, 0x5A);
    most.writes.sectors.clear();
    for (uint32_t i = 0; i < ECUIO_PLUGIN_MAX_SECTORS; ++i) {
        most.writes.sectors.push_back({kBase + i * kSector, kSector});
    }
    ecuio_operation::flash_begin_from(r, most, kFlashWireMost,
                                      most.writes.sectors);
    EXPECT_EQ(r.result, flash_end::none) << "a journal naming the most sectors";
    EXPECT_EQ(r.chosen, ECUIO_PLUGIN_MAX_SECTORS);
    {
        struct Case {
            const char* label;
            plan p;
        };
        plan wide = map_plan(2 * kSector);
        plan moved = map_plan();
        moved.memory.ranges[1].address = kBase + kSector;
        plan none = map_plan();
        none.has_map = false;
        const Case cases[] = {
            {"an erase unit wider than the sector", wide},
            {"a sector outside every flash range", moved},
            {"no map", none},
        };
        for (const Case& c : cases) {
            flash_run r;
            ecuio_operation::flash_begin(r, c.p, kFlashWireMost);
            EXPECT_EQ(r.result, flash_end::outside_plan) << c.label;
            EXPECT_TRUE(next_request(r).empty()) << c.label;
            EXPECT_FALSE(ecuio_operation::flash_erase_out(r)) << c.label;
            EXPECT_FALSE(r.journal_named_none) << c.label;
        }
    }
}

TEST(FlashMapTest, AMismatchPastTheEraseIsWithheldAndHoldsTheModule)
{
    const plan p = map_plan();
    flash_run r;
    ecuio_operation::flash_begin(r, p, kFlashWireMost);
    const Bytes erase = next_request(r);
    ASSERT_TRUE(ecuio_operation::flash_send_ok(
        r, erase.data(), static_cast<uint32_t>(erase.size())));
    r.erase_sent = true;
    const Bytes erased = {0x71, 0x01, 0xFF, 0x00};
    ecuio_operation::flash_reply(r, erased.data(), erased.size());
    const Bytes open = next_request(r);
    ASSERT_FALSE(open.empty());
    ASSERT_EQ(open[0], 0x34);
    Bytes other = open;
    other.back() ^= 0x01;
    EXPECT_FALSE(ecuio_operation::flash_send_ok(
        r, other.data(), static_cast<uint32_t>(other.size())));
    EXPECT_EQ(r.result, flash_end::outside_plan);
    EXPECT_EQ(r.at, flash_stage::done) << "no retry";
    EXPECT_TRUE(ecuio_operation::flash_erase_out(r))
        << "past an erase the end is RECOVERY_NEEDED, the module held";
}
