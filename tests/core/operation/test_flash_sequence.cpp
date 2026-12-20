#include "../memory_map_support.h"
#include "../../../core/src/operation/operation_flash.h"
#include "../../../core/src/operation/operation_identity.h"
#include "../../../core/src/operation/operation_journal.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using ecuio_operation::flash_action;
using ecuio_operation::flash_end;
using ecuio_operation::flash_gate;
using ecuio_operation::flash_run;
using ecuio_operation::kFlashWireMost;
using ecuio_operation::plan;
using ecuio_operation::sector;
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kBase = 0x00080000;
constexpr uint32_t kSector = 0x800;
constexpr uint32_t kBoot = 0x0007F000;
constexpr uint32_t kBootBytes = 0x1000;

static plan sequence_plan()
{
    plan p;
    p.kind = ECUIO_OPERATION_KIND_FLASH;
    p.has_flash = true;
    p.leave = ECUIO_OPERATION_LEAVE_RESET;
    ecuio_operation::step s;
    s.kind = ECUIO_STEP_DOWNLOAD;
    s.session = ECUIO_STEP_SESSION_PROGRAMMING;
    s.address = kBase;
    s.bytes = 2 * kSector;
    s.address_bytes = 4;
    s.size_bytes = 4;
    s.name = "code";
    s.blob.assign(s.bytes, 0x5A);
    p.steps.push_back(s);
    p.writes.erase = 0xFF00;
    p.writes.check = 0xFF01;
    p.writes.pass = {0x00};
    p.writes.sectors = {{kBase, kSector}, {kBase + kSector, kSector}};
    p.writes.boot = {{kBoot, kBootBytes}};
    memory_test::bind_map(p, kSector);
    return p;
}

static Bytes spanned(Bytes head, uint8_t alfid, uint64_t address,
                     uint64_t bytes)
{
    head.push_back(alfid);
    const unsigned a = alfid & 0x0Fu;
    const unsigned n = alfid >> 4;
    for (unsigned i = a; i > 0; --i) {
        head.push_back(static_cast<uint8_t>(address >> (8 * (i - 1))));
    }
    for (unsigned i = n; i > 0; --i) {
        head.push_back(static_cast<uint8_t>(bytes >> (8 * (i - 1))));
    }
    return head;
}

static Bytes erase_of(uint64_t address, uint64_t bytes, uint8_t alfid = 0x44)
{
    return spanned({0x31, 0x01, 0xFF, 0x00}, alfid, address, bytes);
}

static Bytes open_of(uint64_t address, uint64_t bytes, uint8_t alfid = 0x44)
{
    return spanned({0x34, 0x00}, alfid, address, bytes);
}

static Bytes block_of(uint8_t counter, size_t n)
{
    Bytes q(2 + n, 0x5A);
    q[0] = 0x36;
    q[1] = counter;
    return q;
}

static Bytes answer_to(const Bytes& q)
{
    switch (q[0]) {
    case 0x31:
        return q[3] == 0x00 ? Bytes{0x71, 0x01, 0xFF, 0x00}
                            : Bytes{0x71, 0x01, 0xFF, 0x01, 0x00};
    case 0x34:
        return {0x74, 0x20, 0x04, 0x02};
    case 0x36:
        return {0x76, q[1]};
    default:
        return {0x77};
    }
}

static bool pass(flash_gate& g, const Bytes& q)
{
    return ecuio_operation::flash_gate_pass(g, q.data(),
                                            static_cast<uint32_t>(q.size()));
}

static void answered(flash_gate& g, const Bytes& d)
{
    ecuio_operation::flash_gate_answered(g, d.data(), d.size());
}

static flash_gate gate_of(const plan& p)
{
    flash_gate g;
    const sector both[] = {p.writes.sectors[0], p.writes.sectors[1]};
    EXPECT_TRUE(ecuio_operation::flash_gate_begin(g, p, both, 2));
    return g;
}

enum class flash_fault {
    refused,
    wrong,
    pending,
    resend,
    silent,
    dropped,
    canceled,
};

struct FlashWalk {
    plan p = sequence_plan();
    flash_run r;
    std::vector<Bytes> sent;
    uint8_t acked = 0;
    bool check_passed = false;

    void run(size_t at, flash_fault f)
    {
        uint8_t out[kFlashWireMost];
        for (size_t k = 0; k < 64; ++k) {
            uint32_t len = 0;
            const flash_action a = ecuio_operation::flash_next(r, out, &len);
            if (a == flash_action::done) {
                return;
            }
            if (a != flash_action::send) {
                ecuio_operation::flash_journaled(r);
                continue;
            }
            if (!ecuio_operation::flash_send_ok(r, out, len)) {
                return;
            }
            const bool moves = ecuio_operation::flash_moves_floor(r);
            const Bytes q(out, out + len);
            sent.push_back(q);
            judge(q);
            const Bytes good = answer_to(q);
            const bool struck = sent.size() - 1 == at;
            r.erase_sent = r.erase_sent ||
                           (moves && !(struck && f == flash_fault::dropped));
            if (struck) {
                strike(q, good, f);
            } else {
                reply(good);
            }
        }
        ADD_FAILURE() << "the run never ended";
    }

    void strike(const Bytes& q, const Bytes& good, flash_fault f)
    {
        switch (f) {
        case flash_fault::refused:
            reply({0x7F, q[0], 0x22});
            return;
        case flash_fault::wrong:
            reply({0x50});
            return;
        case flash_fault::pending:
            reply({0x7F, q[0], 0x78});
            reply(good);
            return;
        case flash_fault::resend:
            reply({0x7F, q[0], 0x73});
            return;
        case flash_fault::silent:
            ecuio_operation::flash_silence(r);
            return;
        case flash_fault::dropped:
            sent.pop_back();
            r.asked = false;
            ecuio_operation::flash_stop(r, flash_end::link_lost);
            return;
        case flash_fault::canceled:
            ecuio_operation::flash_cancel(r);
            reply(good);
            return;
        }
    }

    void reply(const Bytes& d)
    {
        if (d.size() == 2 && d[0] == 0x76) {
            acked = d[1];
        }
        if (!d.empty() && d[0] == 0x74) {
            acked = 0;
        }
        check_passed = check_passed || d.size() == 5;
        (void)ecuio_operation::flash_reply(r, d.data(), d.size());
    }

    void judge(const Bytes& q) const
    {
        if (q[0] == 0x34 || (q[0] == 0x31 && q.size() > 4)) {
            const size_t at = q[0] == 0x34 ? 2 : 4;
            uint64_t address = 0;
            uint64_t bytes = 0;
            for (size_t i = 0; i < 4; ++i) {
                address = address << 8 | q[at + 1 + i];
                bytes = bytes << 8 | q[at + 5 + i];
            }
            EXPECT_FALSE(address < kBoot + kBootBytes &&
                         kBoot < address + bytes)
                << "NoBootWrite";
        }
        if (q[0] == 0x36) {
            EXPECT_TRUE(q[1] == static_cast<uint8_t>(acked + 1) ||
                        q[1] == acked)
                << "NoBlockPastUnacked: " << int(q[1]) << " after "
                << int(acked);
        }
    }
};

constexpr flash_fault kFaults[] = {flash_fault::refused, flash_fault::wrong,
                                   flash_fault::pending, flash_fault::resend,
                                   flash_fault::silent,  flash_fault::dropped,
                                   flash_fault::canceled};

TEST(FlashGateTest, TheGateHoldsEachRequestToThePlanAndTheAnswers)
{
    const plan p = sequence_plan();
    flash_gate g = gate_of(p);
    EXPECT_FALSE(pass(g, open_of(kBase, kSector))) << "a 34 before its erase";
    EXPECT_FALSE(pass(g, erase_of(kBoot, kBootBytes))) << "the boot range";
    EXPECT_FALSE(pass(g, erase_of(kBase, kSector + 1))) << "no sector's size";
    EXPECT_FALSE(pass(g, erase_of(kBase, kSector, 0x43)))
        << "the sector's address at a width the plan doesn't speak";
    EXPECT_FALSE(pass(g, erase_of(0x0107F000, kSector)))
        << "no sector, though its low bytes are the boot range's";
    EXPECT_FALSE(pass(g, {0x31, 0x01, 0x12, 0x34})) << "another routine";
    EXPECT_FALSE(pass(g, {0x11, 0x01})) << "nothing but the flash's requests";

    ASSERT_TRUE(pass(g, erase_of(kBase, kSector)));
    EXPECT_FALSE(pass(g, erase_of(kBase + kSector, kSector)))
        << "another request while the erase waits for its answer";
    EXPECT_TRUE(pass(g, erase_of(kBase, kSector))) << "the same, again";
    answered(g, {0x7F, 0x31, 0x78});
    EXPECT_FALSE(pass(g, open_of(kBase, kSector))) << "a pending answer";
    answered(g, {0x71, 0x01, 0xFF, 0x00});
    EXPECT_FALSE(pass(g, open_of(kBase + kSector, kSector)))
        << "a 34 for a sector whose erase wasn't answered";
    ASSERT_TRUE(pass(g, open_of(kBase, kSector)));
    answered(g, {0x74, 0x20, 0x04, 0x02});

    EXPECT_FALSE(pass(g, block_of(2, 1024))) << "a counter ahead";
    EXPECT_FALSE(pass(g, block_of(1, 1025))) << "past the 74's length";
    EXPECT_FALSE(pass(g, {0x37})) << "an exit before the bytes";
    EXPECT_FALSE(pass(g, {0x31, 0x01, 0xFF, 0x01})) << "a check mid-transfer";
    ASSERT_TRUE(pass(g, block_of(1, 1024)));
    EXPECT_FALSE(pass(g, block_of(2, 1024)))
        << "NoBlockPastUnacked: the next block before the 76";
    EXPECT_FALSE(pass(g, block_of(1, 1000))) << "a resend of another length";
    answered(g, {0x76, 0x01});
    ASSERT_TRUE(pass(g, block_of(2, 1024)));
    answered(g, {0x76, 0x02});
    EXPECT_FALSE(pass(g, block_of(3, 1))) << "past the sector's end";
    ASSERT_TRUE(pass(g, {0x37}));
    answered(g, {0x77});
    EXPECT_FALSE(pass(g, open_of(kBase, kSector)))
        << "a written sector opens again only after another erase";
    EXPECT_TRUE(pass(g, {0x31, 0x01, 0xFF, 0x01}));
}

TEST(FlashGateTest, ARunWhoseSectorsArentThePlansSendsNothing)
{
    plan reaching = sequence_plan();
    reaching.steps[0].address = kBoot;
    reaching.steps[0].bytes = kBootBytes + 2 * kSector;
    reaching.writes.sectors.insert(reaching.writes.sectors.begin(),
                                   {kBoot, kBootBytes});
    const plan p = sequence_plan();
    struct Case {
        const plan* p;
        std::vector<sector> list;
        const char* what;
    };
    const Case cases[] = {
        {&reaching, {{kBoot, kBootBytes}}, "a declared sector in boot"},
        {&p, {{kBase, kSector + 1}}, "no sector's size"},
        {&p, {{kBase + 0x10, kSector}}, "no sector's address"},
    };
    for (const Case& c : cases) {
        flash_run r;
        ecuio_operation::flash_begin_from(r, *c.p, 4095, c.list);
        uint8_t out[kFlashWireMost];
        uint32_t len = 0;
        EXPECT_EQ(ecuio_operation::flash_next(r, out, &len), flash_action::done)
            << c.what;
        EXPECT_EQ(r.result, flash_end::outside_plan) << c.what;
    }
}

TEST(FlashSequenceTest, EveryFaultAtEveryStepSparesTheBootAndLeavesARecovery)
{
    FlashWalk clean;
    ecuio_operation::flash_begin(clean.r, clean.p, 4095);
    clean.run(SIZE_MAX, flash_fault::refused);
    ASSERT_EQ(clean.r.result, flash_end::written);
    const size_t steps = clean.sent.size();
    ASSERT_EQ(steps, 11u) << "erase, 34, two 36, 37 for each sector; check";

    for (size_t at = 0; at < steps; ++at) {
        for (const flash_fault f : kFaults) {
            SCOPED_TRACE("fault " + std::to_string(int(f)) + " at request " +
                         std::to_string(at));
            FlashWalk w;
            ecuio_operation::flash_begin(w.r, w.p, 4095);
            w.run(at, f);
            const flash_end end = w.r.result;
            EXPECT_NE(end, flash_end::outside_plan);
            bool erased = false;
            for (const Bytes& q : w.sent) {
                erased = erased || (q[0] == 0x31 && q[3] == 0x00);
            }
            if (end == flash_end::written) {
                EXPECT_TRUE(w.check_passed);
                continue;
            }
            EXPECT_EQ(ecuio_operation::flash_erase_out(w.r), erased)
                << "InterruptedRecoverable: a run that sent an erase is "
                   "held for its recovery";
            if (!erased) {
                continue;
            }
            FlashWalk again;
            ecuio_operation::flash_begin_from(again.r, again.p, 4095,
                                              again.p.writes.sectors);
            again.run(SIZE_MAX, flash_fault::refused);
            EXPECT_EQ(again.r.result, flash_end::written)
                << "the recovery over OBD writes it whole";
        }
    }
}
TEST(FlashSequenceTest, TheListedHardwareIsMatchedBeforeTheFirstErase)
{
    plan p = sequence_plan();
    ecuio_operation::ident hw;
    hw.did = 0xD220;
    hw.values = {{0xA5, 0x01}, {0xA5, 0x02}};
    p.idents.push_back(hw);
    uint8_t size[ECUIO_PLUGIN_MAX_IDENTS] = {};
    uint8_t value[ECUIO_PLUGIN_MAX_IDENTS][ECUIO_DUMP_IDENT_MAX] = {};
    char why[160] = {};
    const auto listed = [&](bool boot_only,
                            const ecuio_operation::journal_ident* j,
                            uint32_t n) {
        why[0] = '\0';
        return ecuio_operation::hardware_listed(p, boot_only, size, value, j, n,
                                                why, sizeof why);
    };
    EXPECT_FALSE(listed(false, nullptr, 0)) << "unread";
    EXPECT_STREQ(why, "the module didn't answer its hardware id D220: the "
                      "plan's boot ranges hold only for the hardware it "
                      "lists");
    size[0] = 2;
    value[0][0] = 0xA5;
    value[0][1] = 0x02;
    EXPECT_TRUE(listed(false, nullptr, 0)) << why;
    value[0][1] = 0x03;
    EXPECT_FALSE(listed(false, nullptr, 0));
    EXPECT_STREQ(why, "the module's hardware id D220 is none the plan "
                      "lists: its boot ranges are for other hardware");
    size[0] = 1;
    EXPECT_FALSE(listed(false, nullptr, 0)) << "a prefix is no match";

    p.idents[0].boot = true;
    EXPECT_FALSE(listed(true, nullptr, 0))
        << "a recovery: the bootloader's answer, held to the list too";

    size[0] = 0;
    ecuio_operation::journal_ident j;
    j.did = 0xD220;
    j.role = ECUIO_DUMP_ROLE_HARDWARE;
    j.size = 2;
    j.value[0] = 0xA5;
    j.value[1] = 0x01;
    EXPECT_TRUE(listed(true, &j, 1))
        << "the bootloader answers none: the first run's, journaled";
    j.value[1] = 0x09;
    EXPECT_FALSE(listed(true, &j, 1));
    EXPECT_STREQ(why, "the bootloader answers none of the plan's hardware "
                      "ids, nor does the journal: the plan's boot ranges "
                      "can't be matched");
    EXPECT_FALSE(listed(true, nullptr, 0));

    p.idents[0].role = ECUIO_DUMP_ROLE_SOFTWARE;
    j.role = ECUIO_DUMP_ROLE_SOFTWARE;
    j.value[1] = 0x02;
    EXPECT_FALSE(listed(true, &j, 1))
        << "a journaled software id is listed, never a pin";
    EXPECT_STREQ(why, "the bootloader answers none of the plan's software "
                      "ids, nor does the journal: the plan's boot ranges "
                      "can't be matched");

    ecuio_operation::ident base;
    base.did = 0xD222;
    base.role = ECUIO_DUMP_ROLE_BASE;
    base.boot = true;
    base.values = {{0x01}};
    p.idents.push_back(base);
    p.idents[0].role = ECUIO_DUMP_ROLE_HARDWARE;
    EXPECT_FALSE(listed(true, nullptr, 0));
    EXPECT_STREQ(why, "the bootloader answers none of the plan's hardware "
                      "or base ids, nor does the journal: the plan's boot "
                      "ranges can't be matched");
    p.idents[0].boot = false;
    EXPECT_FALSE(listed(true, nullptr, 0));
    EXPECT_STREQ(why, "the bootloader answers none of the plan's base ids"
                      ", nor does the journal: the plan's boot ranges can't "
                      "be matched")
        << "an id the bootloader isn't asked is never named";
    ecuio_operation::ident software;
    software.did = 0xD221;
    software.role = ECUIO_DUMP_ROLE_SOFTWARE;
    software.boot = true;
    software.values = {{0x01}};
    p.idents.push_back(software);
    p.idents[0].boot = true;
    EXPECT_FALSE(listed(true, nullptr, 0));
    EXPECT_STREQ(why, "neither bootloader nor journal answers the plan's "
                      "hardware, software or base ids or map id D221: its "
                      "boot ranges can't be matched")
        << "the plan binds by the map's id, so the refusal names it";
    char shown[160] = {};
    std::snprintf(shown, sizeof shown, "%.136s: nothing was written", why);
    EXPECT_EQ(std::string(shown), std::string(why) + ": nothing was written")
        << "the longest three-role refusal fits whole";
    p.idents.pop_back();
    p.idents[0].boot = false;
    p.idents[1].boot = false;
    p.has_flash = false;
    EXPECT_FALSE(listed(true, nullptr, 0));
    EXPECT_STREQ(why, "the bootloader is asked no id and the journal holds no "
                      "hardware, base or map id the plan lists: its memory "
                      "map can't be matched");
}

TEST(FlashSequenceTest, AFlashOfAnotherPlanOverAJournalHoldsEveryBoundId)
{
    plan p = sequence_plan();
    ecuio_operation::ident hw;
    hw.did = 0xD220;
    hw.values = {{0xA5, 0x01}};
    p.idents.push_back(hw);
    ecuio_operation::ident sw;
    sw.did = 0xD2FE;
    sw.role = ECUIO_DUMP_ROLE_SOFTWARE;
    sw.values = {{0x01}};
    p.idents.push_back(sw);
    uint8_t size[ECUIO_PLUGIN_MAX_IDENTS] = {};
    uint8_t value[ECUIO_PLUGIN_MAX_IDENTS][ECUIO_DUMP_IDENT_MAX] = {};
    char why[200] = {};
    ecuio_operation::journal_ident j;
    j.did = 0xD220;
    j.role = ECUIO_DUMP_ROLE_HARDWARE;
    j.size = 2;
    j.value[0] = 0xA5;
    j.value[1] = 0x01;
    const auto bound = [&](const ecuio_operation::journal_ident* js,
                           uint32_t n) {
        why[0] = '\0';
        return ecuio_operation::hardware_bound(p, size, value, js, n, why,
                                               sizeof why);
    };
    EXPECT_TRUE(bound(&j, 1)) << "journaled and listed; " << why;
    EXPECT_FALSE(bound(nullptr, 0)) << "read neither now nor before";
    EXPECT_STREQ(why, "the module's hardware id D220, read now or before the "
                      "unfinished flash, is none the plan lists: flash with "
                      "the plan that began it, or recover the module");
    j.value[1] = 0x09;
    EXPECT_FALSE(bound(&j, 1)) << "journaled, not listed";
    size[0] = 2;
    value[0][0] = 0xA5;
    value[0][1] = 0x01;
    EXPECT_TRUE(bound(nullptr, 0)) << "read now and listed; " << why;
    value[0][1] = 0x09;
    j.value[1] = 0x01;
    EXPECT_FALSE(bound(&j, 1)) << "a live answer off the list stands";
}
