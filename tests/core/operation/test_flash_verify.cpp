#include "../memory_map_support.h"
#include "../../../core/src/operation/operation_flash.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {
using ecuio_operation::flash_action;
using ecuio_operation::flash_end;
using ecuio_operation::flash_run;
using ecuio_operation::flash_stage;
using ecuio_operation::kFlashWireMost;
using ecuio_operation::plan;
using ecuio_operation::verify_fault;
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kSector = 0x100;
constexpr uint32_t kBase = 0x00080000;

plan flash_plan()
{
    plan p;
    p.id = "flash-code";
    p.kind = ECUIO_OPERATION_KIND_FLASH;
    p.has_flash = true;
    p.rx_id = 0x7E8;
    p.level = 1;
    ecuio_operation::step s;
    s.kind = ECUIO_STEP_DOWNLOAD;
    s.session = ECUIO_STEP_SESSION_PROGRAMMING;
    s.address = kBase;
    s.bytes = 2 * kSector;
    s.blob.resize(s.bytes);
    for (size_t i = 0; i < s.blob.size(); ++i) {
        s.blob[i] = static_cast<uint8_t>(i * 7 + 1);
    }
    p.steps.push_back(s);
    p.writes.erase = 0xFF00;
    p.writes.check = 0xFF01;
    p.writes.pass = {0x00};
    p.writes.sectors = {{kBase, kSector}, {kBase + kSector, kSector}};
    memory_test::bind_map(p, kSector);
    return p;
}

plan dump_plan(uint32_t kind, uint32_t session = ECUIO_STEP_SESSION_PROGRAMMING,
               uint8_t level = 1)
{
    plan p;
    p.id = "dump-code";
    p.rx_id = 0x7E8;
    p.level = level;
    ecuio_operation::step s;
    s.kind = kind;
    s.session = session;
    s.address = kBase;
    s.bytes = 2 * kSector;
    s.chunk = kind == ECUIO_STEP_READ ? 0x80 : 0;
    s.address_bytes = 4;
    s.size_bytes = 4;
    p.steps.push_back(s);
    return p;
}

struct Wire {
    std::vector<plan> ops;
    flash_run r;
    Bytes memory;

    explicit Wire(std::vector<plan> all) : ops(std::move(all))
    {
        ecuio_operation::flash_begin(r, ops[0], kFlashWireMost, nullptr);
        ecuio_operation::flash_read_back_plan(r, ops);
        memory = ops[0].steps[0].blob;
    }

    Bytes next()
    {
        uint8_t out[kFlashWireMost];
        uint32_t len = 0;
        for (;;) {
            const flash_action a = ecuio_operation::flash_next(r, out, &len);
            if (a == flash_action::journal) {
                ecuio_operation::flash_journaled(r);
            } else if (a == flash_action::done) {
                return {};
            } else if (a == flash_action::send) {
                EXPECT_TRUE(ecuio_operation::flash_send_ok(r, out, len));
                return Bytes(out, out + len);
            }
        }
    }

    void answer(const Bytes& reply)
    {
        ecuio_operation::flash_reply(r, reply.data(), reply.size());
    }

    void write_and_check()
    {
        for (int s = 0; s < 2; ++s) {
            next();
            answer({0x71, 0x01, 0xFF, 0x00});
            next();
            answer({0x74, 0x20, 0x01, 0x02});
            for (uint32_t i = 0; i < kSector / 0x100; ++i) {
                const Bytes q = next();
                answer({0x76, q[1]});
            }
            next();
            answer({0x77});
        }
        EXPECT_EQ(next(), (Bytes{0x31, 0x01, 0xFF, 0x01}));
        answer({0x71, 0x01, 0xFF, 0x01, 0x00});
    }

    Bytes held(uint64_t address, uint32_t n) const
    {
        const auto at = memory.begin() + static_cast<long>(address - kBase);
        return Bytes(at, at + n);
    }

    void read_all()
    {
        for (Bytes q = next(); !q.empty(); q = next()) {
            ASSERT_EQ(q[0], 0x23);
            ASSERT_EQ(q.size(), 10u);
            const uint64_t address = ecuio_operation::gate_read(&q[2], 4);
            const auto n =
                static_cast<uint32_t>(ecuio_operation::gate_read(&q[6], 4));
            Bytes reply = {0x63};
            const Bytes data = held(address, n);
            reply.insert(reply.end(), data.begin(), data.end());
            answer(reply);
        }
    }
};

Bytes be4(uint64_t v)
{
    return {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16),
            static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
}

TEST(FlashVerifyTest, TheFirstDifferingByteEndsTheRunAtItsAddress)
{
    Wire w({flash_plan(), dump_plan(ECUIO_STEP_READ)});
    w.memory[kSector + 0x85] ^= 0x01;
    w.memory[kSector + 0x90] ^= 0x01;
    w.write_and_check();
    w.read_all();
    EXPECT_EQ(w.r.result, flash_end::read_back);
    EXPECT_EQ(w.r.v.fault, verify_fault::differ);
    EXPECT_EQ(w.r.v.fault_at, kBase + kSector + 0x85);
    EXPECT_FALSE(w.r.verified);
    EXPECT_TRUE(ecuio_operation::flash_erase_out(w.r));
    {
        Wire w({flash_plan(), dump_plan(ECUIO_STEP_READ)});
        ASSERT_EQ(w.r.v.count, 2u);
        w.write_and_check();
        EXPECT_EQ(w.r.at, flash_stage::read_back);
        w.read_all();
        EXPECT_EQ(w.r.result, flash_end::written);
        EXPECT_TRUE(w.r.verified);
        EXPECT_STREQ(ecuio_operation::flash_checked_words(w.r),
                     " and checked");
    }
}

TEST(FlashVerifyTest, OnlyEverySectorReadBackEqualVerifies)
{
    Wire resumed({flash_plan(), dump_plan(ECUIO_STEP_READ)});
    ecuio_operation::flash_read_back_plan(resumed.r, resumed.ops, 1);
    resumed.write_and_check();
    resumed.read_all();
    EXPECT_EQ(resumed.r.result, flash_end::written);
    EXPECT_FALSE(resumed.r.verified)
        << "a sector an earlier run wrote wasn't read again";
    EXPECT_STREQ(ecuio_operation::flash_checked_words(resumed.r),
                 ", partly read back");
    plan mixed = flash_plan();
    mixed.steps[0].bytes = kSector;
    mixed.steps[0].blob.resize(kSector);
    ecuio_operation::step packed = mixed.steps[0];
    packed.address = kBase + kSector;
    packed.dfi = 0x11;
    mixed.steps.push_back(packed);
    Wire w({mixed, dump_plan(ECUIO_STEP_READ)});
    ASSERT_EQ(w.r.v.count, 1u) << "the plain sector alone is read";
    w.write_and_check();
    w.read_all();
    EXPECT_EQ(w.r.result, flash_end::written);
    EXPECT_FALSE(w.r.verified) << "the packed sector wasn't compared";
    EXPECT_STREQ(ecuio_operation::flash_checked_words(w.r),
                 ", partly read back");
}

TEST(FlashVerifyTest, AnUnreadBlockEndsTheRunUnverified)
{
    for (int how = 0; how < 4; ++how) {
        SCOPED_TRACE(how);
        Wire w({flash_plan(), dump_plan(ECUIO_STEP_READ)});
        w.write_and_check();
        ASSERT_EQ(w.next()[0], 0x23);
        const Bytes data = w.held(kBase, 0x80);
        Bytes good = {0x63};
        good.insert(good.end(), data.begin(), data.end());
        w.answer(good);
        ASSERT_FALSE(w.next().empty());
        if (how == 0) {
            ecuio_operation::flash_silence(w.r);
        } else if (how == 1) {
            w.answer({0x7F, 0x23, 0x31});
            EXPECT_EQ(w.r.nrc, 0x31);
        } else if (how == 2) {
            w.answer({0x63, 0x00});
        } else {
            w.answer({});
        }
        EXPECT_EQ(w.r.result, flash_end::read_back);
        EXPECT_EQ(w.r.v.fault, verify_fault::unread);
        EXPECT_EQ(w.r.v.fault_at, kBase + 0x80);
        EXPECT_TRUE(w.next().empty());
    }
}

TEST(FlashVerifyTest, AnUploadReadsBackEachSectorWhole)
{
    Wire w({flash_plan(), dump_plan(ECUIO_STEP_UPLOAD)});
    w.write_and_check();
    for (uint32_t s = 0; s < 2; ++s) {
        Bytes open = {0x35, 0x00, 0x44};
        for (const uint8_t b : be4(kBase + s * kSector)) {
            open.push_back(b);
        }
        for (const uint8_t b : be4(kSector)) {
            open.push_back(b);
        }
        ASSERT_EQ(w.next(), open);
        w.answer({0x75, 0x20, 0x00, 0x42});
        for (uint8_t c = 1; c <= 4; ++c) {
            ASSERT_EQ(w.next(), (Bytes{0x36, c}));
            Bytes reply = {0x76, c};
            const Bytes data =
                w.held(kBase + s * kSector + (c - 1) * 0x40, 0x40);
            reply.insert(reply.end(), data.begin(), data.end());
            w.answer(reply);
        }
        ASSERT_EQ(w.next(), Bytes{0x37});
        w.answer({0x77});
    }
    EXPECT_TRUE(w.next().empty());
    EXPECT_EQ(w.r.result, flash_end::written);
    EXPECT_TRUE(w.r.verified);
}

TEST(FlashVerifyTest, OnlyADumpInTheFlashsSessionAndLevelReadsBack)
{
    for (const plan& other :
         {dump_plan(ECUIO_STEP_READ, ECUIO_STEP_SESSION_EXTENDED),
          dump_plan(ECUIO_STEP_READ, ECUIO_STEP_SESSION_PROGRAMMING, 3)}) {
        Wire w({flash_plan(), other});
        EXPECT_EQ(w.r.v.count, 0u);
        w.write_and_check();
        EXPECT_EQ(w.r.result, flash_end::written);
        EXPECT_FALSE(w.r.verified) << "the check alone, said so";
        EXPECT_STREQ(ecuio_operation::flash_checked_words(w.r),
                     ", not read back");
    }
    plan packed = flash_plan();
    packed.steps[0].dfi = 0x11;
    Wire w({packed, dump_plan(ECUIO_STEP_READ)});
    EXPECT_EQ(w.r.v.count, 0u) << "a packed image isn't the module's bytes";
}

TEST(FlashVerifyTest, PastTheCheckTheGatePassesReadsOfTheRunsSectorsAlone)
{
    Wire w({flash_plan(), dump_plan(ECUIO_STEP_READ)});
    w.write_and_check();
    ecuio_operation::flash_gate& g = w.r.gate;
    ASSERT_TRUE(g.checked);
    Bytes inside = {0x23, 0x44};
    for (const uint8_t b : be4(kBase + 0x10)) {
        inside.push_back(b);
    }
    for (const uint8_t b : be4(0x20)) {
        inside.push_back(b);
    }
    EXPECT_TRUE(ecuio_operation::flash_gate_pass(
        g, inside.data(), static_cast<uint32_t>(inside.size())));
    Bytes past = inside;
    past[5] = 0xF8;
    past[9] = 0x10;
    EXPECT_FALSE(ecuio_operation::flash_gate_pass(
        g, past.data(), static_cast<uint32_t>(past.size())));
    for (const uint32_t at : {0x0007F800u, 0x000C0000u, 0x00100000u}) {
        Bytes mapped = {0x23, 0x44};
        for (const uint8_t x : be4(at)) {
            mapped.push_back(x);
        }
        for (const uint8_t x : be4(0x20)) {
            mapped.push_back(x);
        }
        EXPECT_FALSE(ecuio_operation::flash_gate_pass(
            g, mapped.data(), static_cast<uint32_t>(mapped.size())))
            << "a read of boot, of a sector the run never wrote, or past "
               "the map";
    }
    Bytes erase = {0x31, 0x01, 0xFF, 0x00, 0x44};
    for (const uint8_t b : be4(kBase)) {
        erase.push_back(b);
    }
    for (const uint8_t b : be4(kSector)) {
        erase.push_back(b);
    }
    EXPECT_FALSE(ecuio_operation::flash_gate_pass(
        g, erase.data(), static_cast<uint32_t>(erase.size())));
    const Bytes data = {0x36, 0x01, 0xAA};
    EXPECT_FALSE(ecuio_operation::flash_gate_pass(g, data.data(), 3));
    const Bytes packed = {0x35, 0x11, 0x44, 0x00, 0x08, 0x00,
                          0x00, 0x00, 0x00, 0x00, 0x10};
    EXPECT_FALSE(ecuio_operation::flash_gate_pass(g, packed.data(), 11));
}

}
