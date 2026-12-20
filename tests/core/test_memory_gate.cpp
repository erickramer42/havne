#include "memory_map_support.h"
#include "../../core/src/memory_gate.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

using ecuio_operation::helper_gate;
using ecuio_operation::plan;
using ecuio_operation::wire_answered;
using ecuio_operation::wire_ok;
using Bytes = std::vector<uint8_t>;

namespace {

constexpr uint32_t kRam = 0x00F00000;
constexpr uint32_t kHelper = 1280;
constexpr size_t kWindow = 1024;

uint8_t helper_byte(size_t at)
{
    return static_cast<uint8_t>(at * 7 + (at >> 8) + 3);
}

plan helper_plan()
{
    plan p;
    p.kind = ECUIO_OPERATION_KIND_KERNEL_READ;
    p.has_kernel = true;
    p.helper.ram_address = kRam;
    p.helper.ram_bytes = 0x4000;
    p.helper.address = kRam + 0x800;
    p.helper.starts = {0x0201};
    p.helper.routine = 0x0201;
    for (size_t i = 0; i < kHelper; ++i) {
        p.helper.blob.push_back(helper_byte(i));
    }
    memory_test::bind_map(p);
    return p;
}

Bytes open_of(uint32_t address, uint32_t bytes, uint8_t alfid = 0x44,
              uint8_t dfi = 0)
{
    Bytes q = {0x34, dfi, alfid};
    for (int i = 3; i >= 0; --i) {
        q.push_back(static_cast<uint8_t>(address >> (8 * i)));
    }
    for (int i = 3; i >= 0; --i) {
        q.push_back(static_cast<uint8_t>(bytes >> (8 * i)));
    }
    return q;
}

bool ok(helper_gate& g, const plan& p, const Bytes& q)
{
    return wire_ok(g, p, q.data(), static_cast<uint32_t>(q.size()));
}

void answer(helper_gate& g, const plan& p, const Bytes& a)
{
    wire_answered(g, p, a.data(), a.size());
}

Bytes block(uint8_t counter, size_t n, size_t from)
{
    Bytes q = {0x36, counter};
    for (size_t i = 0; i < n; ++i) {
        q.push_back(helper_byte(from + i));
    }
    return q;
}

Bytes block(uint8_t counter, size_t n)
{
    return block(counter, n, (counter - 1u) * kWindow);
}

const Bytes kStart = {0x31, 0x01, 0x02, 0x01};

void open_helper(helper_gate& g, const plan& p)
{
    ASSERT_TRUE(ok(g, p, open_of(kRam + 0x800, kHelper)));
    answer(g, p, {0x74, 0x20, 0x04, 0x02});
}

helper_gate loaded(const plan& p)
{
    helper_gate g;
    open_helper(g, p);
    EXPECT_TRUE(ok(g, p, block(1, kWindow)));
    answer(g, p, {0x76, 0x01});
    EXPECT_TRUE(ok(g, p, block(2, kHelper - kWindow)));
    answer(g, p, {0x76, 0x02});
    EXPECT_TRUE(ok(g, p, {0x37}));
    answer(g, p, {0x77});
    return g;
}
}

TEST(MemoryGateTest, NoRunSendsA3DOrAnEraseRoutine)
{
    const plan p = helper_plan();
    helper_gate g;
    EXPECT_FALSE(ok(g, p, {0x3D, 0x44, 0x00, 0xF0, 0x00, 0x00, 0x01, 0x00}));
    EXPECT_FALSE(ok(g, p, {0x31, 0x01, 0xFF, 0x00, 0x00, 0x08, 0x00, 0x00}))
        << "the map's erase outside the flash's gate";
    for (const uint8_t sub : {0x02, 0x03}) {
        EXPECT_FALSE(ok(g, p, {0x31, sub, 0xFF, 0x00})) << int{sub};
    }
    EXPECT_TRUE(ok(g, p, {0x23, 0x44, 0, 8, 0, 0, 0, 0, 0x10, 0}))
        << "a read writes nothing";
    plan dump;
    EXPECT_FALSE(ok(g, dump, open_of(kRam + 0x800, kHelper)))
        << "a plan with no helper downloads nothing";
}

TEST(MemoryGateTest, TheHelpersDownloadIsExactlyItsBytesInsideTheMapsRam)
{
    const plan p = helper_plan();
    struct Case {
        const char* label;
        Bytes q;
    };
    const Case refused[] = {
        {"its address moved", open_of(kRam + 0x801, kHelper)},
        {"its size grown", open_of(kRam + 0x800, kHelper + 1)},
        {"its size cut", open_of(kRam + 0x800, kHelper - 1)},
        {"another ALFID", open_of(kRam + 0x800, kHelper, 0x34)},
        {"another dfi", open_of(kRam + 0x800, kHelper, 0x44, 0x11)},
        {"a byte past the record",
         [] {
             Bytes q = open_of(kRam + 0x800, kHelper);
             q.push_back(0);
             return q;
         }()},
    };
    for (const Case& c : refused) {
        helper_gate g;
        EXPECT_FALSE(ok(g, p, c.q)) << c.label;
    }
    helper_gate g;
    EXPECT_TRUE(ok(g, p, open_of(kRam + 0x800, kHelper)))
        << "1280 bytes held within a 16 KiB ram range";
    plan outside = helper_plan();
    outside.memory.ranges.pop_back();
    helper_gate h;
    EXPECT_FALSE(ok(h, outside, open_of(kRam + 0x800, kHelper)))
        << "no ram range of the map holds it";
}

TEST(MemoryGateTest, EachBlockIsTheNextInsideTheWindowAndTheHelper)
{
    const plan p = helper_plan();
    helper_gate g;
    EXPECT_FALSE(ok(g, p, block(1, 16))) << "a block with no open download";
    EXPECT_TRUE(ok(g, p, {0x36, 0x01})) << "an upload's request carries none";
    ASSERT_TRUE(ok(g, p, open_of(kRam + 0x800, kHelper)));
    EXPECT_TRUE(ok(g, p, open_of(kRam + 0x800, kHelper))) << "the same again";
    answer(g, p, {0x74, 0x20, 0x04, 0x02});
    EXPECT_FALSE(ok(g, p, open_of(kRam + 0x800, kHelper)))
        << "one download at a time";
    EXPECT_FALSE(ok(g, p, block(2, 16))) << "not the next counter";
    EXPECT_FALSE(ok(g, p, block(1, 1025))) << "past the 74's window";
    EXPECT_FALSE(ok(g, p, {0x37})) << "an exit before the last byte";
    ASSERT_TRUE(ok(g, p, block(1, 1024)));
    EXPECT_TRUE(ok(g, p, block(1, 1024))) << "the same block again";
    answer(g, p, {0x76, 0x01});
    EXPECT_FALSE(ok(g, p, block(2, 257))) << "past the helper's bytes";
    ASSERT_TRUE(ok(g, p, block(2, 256)));
    answer(g, p, {0x76, 0x02});
    EXPECT_TRUE(ok(g, p, {0x37}));
    answer(g, p, {0x77});
    EXPECT_FALSE(ok(g, p, block(3, 1))) << "closed again";
}

TEST(MemoryGateTest, PastTheFloorNoHelperIsDownloadedOrStartedAgain)
{
    plan p = helper_plan();
    p.has_flash = true;
    p.writes.erase = 0xFF00;
    p.writes.check = 0xFF01;
    const Bytes start = kStart;
    helper_gate g = loaded(p);
    EXPECT_TRUE(ok(g, p, start)) << "before the floor";
    const auto past = [&](const Bytes& q) {
        helper_gate fresh = loaded(p);
        return wire_ok(fresh, p, q.data(), static_cast<uint32_t>(q.size()),
                       false, true);
    };
    EXPECT_FALSE(past(open_of(kRam + 0x800, kHelper)));
    EXPECT_FALSE(past({0x36, 0x01, 0xA5}));
    EXPECT_FALSE(past({0x37}));
    EXPECT_FALSE(past(start));
    EXPECT_TRUE(past({0x31, 0x01, 0x03, 0x04})) << "a routine no start lists";
    EXPECT_TRUE(past({0x22, 0xF1, 0x90}));
}

TEST(MemoryGateTest, AStartGoesOutOnlyAfterAWholeAnsweredDownloadOfTheBlob)
{
    const plan p = helper_plan();
    struct Case {
        const char* label;
        bool starts;
        void (*to)(helper_gate&, const plan&);
    };
    const Case cases[] = {
        {"no download", false, [](helper_gate&, const plan&) {}},
        {"a whole download answered 77", true,
         [](helper_gate& g, const plan& q) { g = loaded(q); }},
        {"a part download closed by its 37", false,
         [](helper_gate& g, const plan& q) {
             open_helper(g, q);
             ASSERT_TRUE(ok(g, q, block(1, kWindow)));
             answer(g, q, {0x76, 0x01});
             const uint8_t exit = 0x37;
             ASSERT_TRUE(wire_ok(g, q, &exit, 1, true));
             answer(g, q, {0x77});
         }},
        {"the last 37 unanswered", false,
         [](helper_gate& g, const plan& q) {
             open_helper(g, q);
             ASSERT_TRUE(ok(g, q, block(1, kWindow)));
             answer(g, q, {0x76, 0x01});
             ASSERT_TRUE(ok(g, q, block(2, kHelper - kWindow)));
             answer(g, q, {0x76, 0x02});
             ASSERT_TRUE(ok(g, q, {0x37}));
         }},
        {"a session entered after it", false,
         [](helper_gate& g, const plan& q) {
             g = loaded(q);
             ASSERT_TRUE(ok(g, q, {0x10, 0x02}));
         }},
        {"a reset after it", false,
         [](helper_gate& g, const plan& q) {
             g = loaded(q);
             ASSERT_TRUE(ok(g, q, {0x11, 0x01}));
         }},
        {"a new download opened after it", false,
         [](helper_gate& g, const plan& q) {
             g = loaded(q);
             ASSERT_TRUE(ok(g, q, open_of(kRam + 0x800, kHelper)));
         }},
    };
    for (const Case& c : cases) {
        helper_gate g;
        c.to(g, p);
        EXPECT_EQ(ok(g, p, kStart), c.starts) << c.label;
    }
}

TEST(MemoryGateTest, EachHelperBlockCarriesTheBlobsBytesAtItsOffset)
{
    const plan p = helper_plan();
    helper_gate g;
    open_helper(g, p);
    Bytes changed = block(1, kWindow);
    changed[2 + 513] ^= 0x01;
    EXPECT_FALSE(ok(g, p, changed)) << "one byte not the blob's";
    EXPECT_FALSE(ok(g, p, block(1, 16, 1))) << "the blob's bytes one on";
    ASSERT_TRUE(ok(g, p, block(1, kWindow)));
    answer(g, p, {0x76, 0x01});
    EXPECT_FALSE(ok(g, p, block(2, 16, 0))) << "the first block's bytes again";
    EXPECT_TRUE(ok(g, p, block(2, 16)));
}
