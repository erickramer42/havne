#include "session_flash_support.h"

#include "../core/src/operation_journal.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace session_operation;
using namespace session_flash;

static const Bytes kStart = {0x31, 0x01, 0x02, 0x01};
static const Bytes kReset = {0x11, 0x81};

static ecuio_sim_flash_faults kf(ecuio_sim_flash_faults f = {})
{
    f.bare = true;
    f.helper = true;
    return f;
}

static void armed(Bench& b, const ecuio_sim_flash_faults& f,
                  const ecuio_sim_kernel_faults& k = {})
{
    arm(b, kf(f));
    b.node.s.kernel.on = true;
    b.node.s.kernel.faults = k;
}

static size_t first_of(const Bench& b, const Bytes& head, size_t from = 0)
{
    for (size_t i = from; i < b.sent.size(); ++i) {
        if (b.sent[i].size() >= head.size() &&
            std::equal(head.begin(), head.end(), b.sent[i].begin())) {
            return i;
        }
    }
    return b.sent.size();
}

static size_t resets(const Bench& b)
{
    return static_cast<size_t>(
        std::count_if(b.functional.begin(), b.functional.end(),
                      [](const std::pair<uint32_t, Bytes>& f) {
                          return f.second == kReset;
                      }));
}

static const Bytes kErase = {0x31, 0x01, 0xFF, 0x00};

static void quiet_first(const Bench& b)
{
    const auto q = std::find_if(b.functional.begin(), b.functional.end(),
                                [](const std::pair<uint32_t, Bytes>& f) {
                                    return f.second == Bytes{0x10, 0x82};
                                });
    ASSERT_NE(q, b.functional.end());
    const size_t at = b.functional_after[static_cast<size_t>(
        q - b.functional.begin())];
    EXPECT_LE(at, first_of(b, {0x10, 0x02}))
        << "the quiet goes before the session the helper needs";
    EXPECT_LT(first_of(b, {0x10, 0x02}), first_of(b, {0x27}));
    EXPECT_LT(first_of(b, {0x27}), first_of(b, {0x34}));
}

TEST(SessionFlashKernelTest,
     TheHelperRunsBeforeTheErasesAndTheLeaveIsAFunctionalReset)
{
    Bench b;
    armed(b, {});
    b.start(kernel_flash_made());
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    const size_t started = first_of(b, kStart);
    const size_t erased = first_of(b, kErase);
    ASSERT_LT(started, erased) << "the helper is started before the erase";
    EXPECT_LT(first_of(b, {0x34, 0x00, 0x44, 0x00, 0xF0}), started);
    EXPECT_EQ(b.sent[erased], (Bytes{0x31, 0x01, 0xFF, 0x00, 0x00, 0x08, 0x00,
                                     0x00, 0x00, 0x00, 0x10, 0x00}))
        << "the address and size alone";
    EXPECT_EQ(count_routine(b, 0x0201), 1u) << "one start for every sector";
    EXPECT_EQ(b.node.s.flash.erases, 2u);
    EXPECT_EQ(first_of(b, {0x11}), b.sent.size()) << "no physical reset";
    ASSERT_EQ(resets(b), 1u);
    quiet_first(b);
}

TEST(SessionFlashKernelTest, AHelperRefusedEndsBeforeTheFloorAndLeaves)
{
    Bench b;
    b.journals = true;
    ecuio_sim_kernel_faults k;
    k.refuse = true;
    armed(b, {}, k);
    b.start(kernel_flash_made());
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_REFUSED) << v.words;
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
    EXPECT_EQ(b.node.s.flash.erases, 0u);
    EXPECT_NE(journal_of(b), ecuio_operation::journal_found::unfinished)
        << "the journal never said writing";
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE);
    EXPECT_EQ(resets(b), 1u) << "the application is whole: the leave runs";
}

TEST(SessionFlashKernelTest,
     AFaultPastTheEraseHoldsAndTheRecoveryReplaysTheHelper)
{
    ecuio_operation::journal_record j;
    {
        Bench b;
        b.journals = true;
        armed(b, silent());
        b.start(kernel_flash_made());
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
        const size_t last = b.sent.size();
        const size_t heard = b.functional.size();
        for (int i = 0; i < 20; ++i) {
            b.pass();
        }
        EXPECT_EQ(resets(b), 0u) << "a held module gets no reset";
        const size_t erased = first_of(b, kErase);
        for (size_t i = erased; i < b.sent.size(); ++i) {
            const Bytes& q = b.sent[i];
            EXPECT_FALSE(q[0] == 0x34 && q.size() > 4 && q[4] == 0xF0)
                << "no helper download past the floor";
            EXPECT_NE(q, kStart);
        }
        EXPECT_EQ(b.sent.size(), last) << "nothing after the end";
        EXPECT_EQ(b.functional.size(), heard);
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
    }
    Bench b;
    b.journals = true;
    put_journal(b, j.head, j.mark);
    ecuio_sim_flash_faults boot = kf();
    boot.boot = true;
    boot.boot_erased = 0;
    armed(b, boot);
    b.start(kernel_flash_made());
    ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    quiet_first(b);
    EXPECT_LT(first_of(b, kStart), first_of(b, kErase))
        << "the helper never survives a restart: it goes again";
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
}
