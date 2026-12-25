#include "../../../core/src/sim/sim_kline.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kCode = ECUIO_SIM_MEMORY_CODE_ADDRESS;
constexpr uint32_t kSector = ECUIO_SIM_FLASH_SECTOR_BYTES;

Bytes three(uint32_t v)
{
    return {static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
            static_cast<uint8_t>(v)};
}

Bytes cat(Bytes a, const Bytes& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Bytes erase_of(uint32_t first, uint32_t last)
{
    return cat(cat({0x31, ECUIO_SIM_KLINE_ERASE}, three(first)), three(last));
}

Bytes erase_sector(uint32_t index)
{
    const uint32_t first = kCode + index * kSector;
    return erase_of(first, first + kSector - 1);
}

Bytes open_of(uint32_t address, uint32_t size)
{
    return cat(cat({0x34}, three(address)), cat({0x00}, three(size)));
}

Bytes check_of(uint32_t first, uint32_t last, uint32_t sum)
{
    return cat(
        cat(cat({0x31, ECUIO_SIM_KLINE_CHECK}, three(first)), three(last)),
        {static_cast<uint8_t>(sum >> 24), static_cast<uint8_t>(sum >> 16),
         static_cast<uint8_t>(sum >> 8), static_cast<uint8_t>(sum)});
}

Bytes refused(uint8_t sid, uint8_t nrc)
{
    return {0x7F, sid, nrc};
}

const Bytes kProgramming = {0x10, 0x85};
const Bytes kProgrammingOn = {0x50, 0x85};
const Bytes kSeed = {0x27, 0x01};
const Bytes kErased = {0x71, ECUIO_SIM_KLINE_ERASE};
const Bytes kExit = {0x37};
const Bytes kStatus = {0x1A, ECUIO_SIM_KLINE_ID_STATUS};

struct Module {
    ecuio_sim_kline k;
    int64_t now_us = 0;

    explicit Module(const ecuio_sim_kline_config& config = booted())
    {
        EXPECT_TRUE(ecuio_sim_kline_arm(k, config));
    }

    static ecuio_sim_kline_config booted()
    {
        ecuio_sim_kline_config c;
        c.boot = true;
        return c;
    }

    Bytes ask(const Bytes& q)
    {
        uint8_t out[ECUIO_SIM_KLINE_REPLY_MAX] = {};
        const uint32_t n = ecuio_sim_kline_answer(
            k, now_us, q.data(), static_cast<uint32_t>(q.size()), out);
        return Bytes(out, out + n);
    }

    void unlock()
    {
        ASSERT_EQ(ask(kProgramming), kProgrammingOn);
        const Bytes seed = ask(kSeed);
        ASSERT_EQ(seed.size(), 6u);
        Bytes key = {0x27, 0x02, 0, 0, 0, 0};
        ecuio_sim_security_key(seed.data() + 2, 4, key.data() + 2);
        ASSERT_EQ(ask(key), (Bytes{0x67, 0x02}));
    }

    Bytes bytes(uint32_t address, uint32_t size) const
    {
        const auto at = k.code.begin() + (address - kCode);
        return Bytes(at, at + size);
    }

    uint32_t sum(uint32_t address, uint32_t size) const
    {
        uint32_t s = 0;
        for (const uint8_t b : bytes(address, size)) {
            s += b;
        }
        return s;
    }

    Bytes write(uint32_t index, const Bytes& data)
    {
        const uint32_t at = kCode + index * kSector;
        EXPECT_EQ(ask(erase_sector(index)), kErased);
        EXPECT_EQ(ask(open_of(at, static_cast<uint32_t>(data.size()))),
                  (Bytes{0x74, k.config.block}));
        for (size_t i = 0; i < data.size(); i += 32) {
            Bytes q = {0x36};
            for (size_t j = i; j < std::min(i + 32, data.size()); ++j) {
                q.push_back(data[j]);
            }
            EXPECT_EQ(ask(q), (Bytes{0x76}));
        }
        return ask(kExit);
    }
};

Bytes pattern(uint32_t size)
{
    Bytes b(size);
    for (uint32_t i = 0; i < size; ++i) {
        b[i] = static_cast<uint8_t>(i * 7 + 3);
    }
    return b;
}

TEST(SimKlineTest,
     AFlashRunsItsSequenceAndTheApplicationReturnsOnlyAfterTheCheck)
{
    Module m;
    m.unlock();
    const Bytes image = pattern(kSector);
    const Bytes next = m.bytes(kCode + 2 * kSector, kSector);
    ASSERT_EQ(m.write(1, image), (Bytes{0x77}));
    EXPECT_EQ(m.bytes(kCode + kSector, kSector), image);
    EXPECT_EQ(m.bytes(kCode + 2 * kSector, kSector), next);
    EXPECT_EQ(m.ask({0x23, 0x08, 0x10, 0x00, 0x04}),
              cat({0x63}, Bytes(image.begin(), image.begin() + 4)));

    EXPECT_EQ(m.ask(kStatus), (Bytes{0x5A, ECUIO_SIM_KLINE_ID_STATUS, 0}));
    EXPECT_EQ(m.ask({0x11, 0x01}), (Bytes{0x51, 0x01}));
    EXPECT_EQ(m.ask(kStatus), (Bytes{0x5A, ECUIO_SIM_KLINE_ID_STATUS, 0}))
        << "a reset with no passing check stays in the bootloader";
    m.unlock();
    EXPECT_EQ(m.ask(check_of(kCode, kCode + ECUIO_SIM_MEMORY_CODE_BYTES - 1,
                             m.sum(kCode, ECUIO_SIM_MEMORY_CODE_BYTES))),
              (Bytes{0x71, ECUIO_SIM_KLINE_CHECK, ECUIO_SIM_KLINE_PASSED}));
    EXPECT_EQ(m.ask({0x11, 0x01}), (Bytes{0x51, 0x01}));
    EXPECT_TRUE(m.k.running);
    EXPECT_EQ(m.ask(kStatus), (Bytes{0x5A, ECUIO_SIM_KLINE_ID_STATUS, 1}));
    EXPECT_EQ(m.ask({0x34, 0, 0, 0, 0, 0, 0, 1}),
              refused(0x34, ECUIO_SIM_NRC_NOT_SUPPORTED));
}

TEST(SimKlineTest, EachStepRefusesWhatItsPredecessorsHaveNotDone)
{
    struct Row {
        const char* name;
        Bytes request;
        Bytes want;
        bool programming;
        bool unlocked;
    };
    const Row rows[] = {
        {"a seed outside the programming session", kSeed,
         refused(0x27, ECUIO_SIM_KLINE_NRC_MODE), false, false},
        {"a key before its seed",
         {0x27, 0x02, 1, 2, 3, 4},
         refused(0x27, ECUIO_SIM_NRC_SEQUENCE),
         true,
         false},
        {"a level the module has not",
         {0x27, 0x03},
         refused(0x27, ECUIO_SIM_NRC_SUBFUNCTION),
         true,
         false},
        {"an erase outside the session", erase_sector(0),
         refused(0x31, ECUIO_SIM_KLINE_NRC_MODE), false, false},
        {"an erase before the unlock", erase_sector(0),
         refused(0x31, ECUIO_SIM_NRC_DENIED), true, false},
        {"a download before the unlock", open_of(kCode, 16),
         refused(0x34, ECUIO_SIM_NRC_DENIED), true, false},
        {"a download into a sector nobody erased", open_of(kCode, 16),
         refused(0x34, ECUIO_SIM_NRC_UPLOAD), true, true},
        {"a block with no download",
         {0x36, 1, 2, 3},
         refused(0x36, ECUIO_SIM_NRC_SEQUENCE),
         true,
         true},
        {"an exit with no download", kExit,
         refused(0x37, ECUIO_SIM_NRC_SEQUENCE), true, true},
        {"a read before the unlock",
         {0x23, 0x08, 0x00, 0x00, 0x04},
         refused(0x23, ECUIO_SIM_NRC_DENIED),
         true,
         false},
        {"a result with no erase to ask after",
         {0x33, ECUIO_SIM_KLINE_ERASE},
         refused(0x33, ECUIO_SIM_NRC_SEQUENCE),
         true,
         true},
        {"a service the bootloader lacks",
         {0x2E, 0xF1, 0x90},
         refused(0x2E, ECUIO_SIM_NRC_NOT_SUPPORTED),
         true,
         true},
    };
    for (const Row& row : rows) {
        Module m;
        if (row.unlocked) {
            m.unlock();
        } else if (row.programming) {
            ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
        }
        const Bytes before = m.bytes(kCode, ECUIO_SIM_MEMORY_CODE_BYTES);
        EXPECT_EQ(m.ask(row.request), row.want) << row.name;
        EXPECT_EQ(m.bytes(kCode, ECUIO_SIM_MEMORY_CODE_BYTES), before)
            << row.name;
        EXPECT_EQ(m.k.erases, 0u) << row.name;
    }
}

TEST(SimKlineTest, AnEraseNamesExactlyOneWholeSectorInsideTheCodeRegion)
{
    const uint32_t boot = ECUIO_SIM_FLASH_BOOT_ADDRESS;
    struct Row {
        const char* name;
        Bytes request;
        bool boot_struck;
    };
    const Row rows[] = {
        {"two sectors", erase_of(kCode, kCode + 2 * kSector - 1), false},
        {"half a sector", erase_of(kCode, kCode + kSector / 2 - 1), false},
        {"a sector off its boundary",
         erase_of(kCode + 16, kCode + 16 + kSector - 1), false},
        {"the sector past the region",
         erase_of(kCode + ECUIO_SIM_MEMORY_CODE_BYTES,
                  kCode + ECUIO_SIM_MEMORY_CODE_BYTES + kSector - 1),
         false},
        {"the bootloader's sector", erase_of(boot, boot + kSector - 1), true},
        {"a last address before the first", erase_of(kCode + kSector, kCode),
         false},
    };
    for (const Row& row : rows) {
        Module m;
        m.unlock();
        const Bytes before = m.bytes(kCode, ECUIO_SIM_MEMORY_CODE_BYTES);
        EXPECT_EQ(m.ask(row.request), refused(0x31, ECUIO_SIM_NRC_RANGE))
            << row.name;
        EXPECT_EQ(m.bytes(kCode, ECUIO_SIM_MEMORY_CODE_BYTES), before)
            << row.name;
        EXPECT_EQ(m.k.boot_struck, row.boot_struck) << row.name;
    }
    Module m;
    m.unlock();
    Bytes with_tail = erase_sector(0);
    with_tail.push_back(0x00);
    EXPECT_EQ(m.ask(with_tail), refused(0x31, ECUIO_SIM_NRC_LENGTH));
}

TEST(SimKlineTest, AnEraseTakesOnlyItsSectorAndWithdrawsTheApplication)
{
    Module m;
    m.unlock();
    const Bytes image = pattern(kSector);
    ASSERT_EQ(m.write(3, image), (Bytes{0x77}));
    ASSERT_EQ(m.ask(check_of(kCode, kCode + ECUIO_SIM_MEMORY_CODE_BYTES - 1,
                             m.sum(kCode, ECUIO_SIM_MEMORY_CODE_BYTES))),
              (Bytes{0x71, ECUIO_SIM_KLINE_CHECK, ECUIO_SIM_KLINE_PASSED}));
    ASSERT_TRUE(m.k.valid);

    const Bytes before = m.bytes(kCode, ECUIO_SIM_MEMORY_CODE_BYTES);
    ASSERT_EQ(m.ask(erase_sector(5)), kErased);
    EXPECT_FALSE(m.k.valid);
    Bytes want = before;
    std::fill(want.begin() + 5 * kSector, want.begin() + 6 * kSector, 0xFF);
    EXPECT_EQ(m.bytes(kCode, ECUIO_SIM_MEMORY_CODE_BYTES), want);
}

TEST(SimKlineTest, ADownloadWritesOnlyErasedSectorsAndOnlyWhatItNamed)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    EXPECT_EQ(m.ask(open_of(kCode, 2 * kSector)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD))
        << "the second sector was never erased";
    EXPECT_EQ(m.ask(open_of(kCode - 1, 16)),
              refused(0x34, ECUIO_SIM_NRC_RANGE));
    EXPECT_EQ(m.ask(open_of(kCode, 0)), refused(0x34, ECUIO_SIM_NRC_RANGE));
    EXPECT_EQ(m.ask({0x34, 0x08, 0x00, 0x00, 0x08, 0x00, 0x00, 0x10}),
              refused(0x34, ECUIO_SIM_NRC_RANGE));

    ASSERT_EQ(m.ask(open_of(kCode, 64)), (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    EXPECT_EQ(m.ask(open_of(kCode, 64)),
              refused(0x34, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(erase_sector(1)), refused(0x31, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(kExit), refused(0x37, ECUIO_SIM_NRC_SEQUENCE))
        << "an exit before the last byte";
    EXPECT_EQ(m.ask({0x36}), refused(0x36, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(ECUIO_SIM_KLINE_BLOCK + 1, 0))),
              refused(0x36, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.bytes(kCode, 64), Bytes(64, 0xFF));
    ASSERT_EQ(m.ask(cat({0x36}, Bytes(60, 0x11))), (Bytes{0x76}));
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(5, 0x22))),
              refused(0x36, ECUIO_SIM_NRC_LENGTH))
        << "past what was asked for";
    EXPECT_EQ(m.k.left, 4u);
    EXPECT_EQ(m.bytes(kCode + 60, 4), Bytes(4, 0xFF));
}

TEST(SimKlineTest, TheBlockLimitIsDataAloneUnlessThePlanSaysOtherwise)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, kSector)),
              (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(ECUIO_SIM_KLINE_BLOCK + 1, 1))),
              refused(0x36, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(ECUIO_SIM_KLINE_BLOCK, 1))),
              (Bytes{0x76}));
}

TEST(SimKlineTest, TheBlockLimitCountsTheServiceByteWhereThePlanSaysSo)
{
    ecuio_sim_kline_config c = Module::booted();
    c.block_counts_sid = true;
    Module m(c);
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, kSector)),
              (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(ECUIO_SIM_KLINE_BLOCK, 1))),
              refused(0x36, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(ECUIO_SIM_KLINE_BLOCK - 1, 1))),
              (Bytes{0x76}));
}

TEST(SimKlineTest, ABlockSentTwiceLandsAtTheNextAddress)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, 8)), (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    const Bytes block = {0x36, 1, 2, 3, 4};
    ASSERT_EQ(m.ask(block), (Bytes{0x76}));
    ASSERT_EQ(m.ask(block), (Bytes{0x76}));
    EXPECT_EQ(m.bytes(kCode, 8), (Bytes{1, 2, 3, 4, 1, 2, 3, 4}));
    EXPECT_EQ(m.k.blocks, 2u);
    EXPECT_EQ(m.ask(block), refused(0x36, ECUIO_SIM_NRC_LENGTH));
}

TEST(SimKlineTest, ACheckPassesOnlyAWholeImageWithTheSumNamed)
{
    Module m;
    m.unlock();
    const uint32_t all = ECUIO_SIM_MEMORY_CODE_BYTES;
    const Bytes failed = {0x71, ECUIO_SIM_KLINE_CHECK, ECUIO_SIM_KLINE_FAILED};
    ASSERT_EQ(m.ask(erase_sector(2)), kErased);
    EXPECT_EQ(m.ask(check_of(kCode, kCode + all - 1, m.sum(kCode, all))),
              failed)
        << "an erased sector is not an image";
    EXPECT_EQ(m.ask(kExit), refused(0x37, ECUIO_SIM_NRC_SEQUENCE));
    ASSERT_EQ(m.ask(open_of(kCode + 2 * kSector, 16)),
              (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    ASSERT_EQ(m.ask(cat({0x36}, Bytes(16, 0x55))), (Bytes{0x76}));
    EXPECT_EQ(m.ask(check_of(kCode, kCode + all - 1, 0)),
              refused(0x31, ECUIO_SIM_NRC_CONDITIONS))
        << "while a download is open";
    ASSERT_EQ(m.ask(kExit), (Bytes{0x77}));
    EXPECT_EQ(m.ask(check_of(kCode, kCode + all - 1, m.sum(kCode, all))),
              failed)
        << "a sector only partly written stays erased";
    ASSERT_EQ(m.write(2, pattern(kSector)), (Bytes{0x77}));
    EXPECT_EQ(m.ask(check_of(kCode, kCode + all - 1, m.sum(kCode, all) + 1)),
              failed);
    EXPECT_EQ(m.ask(check_of(kCode, kCode + all - 1, m.sum(kCode, all))),
              (Bytes{0x71, ECUIO_SIM_KLINE_CHECK, ECUIO_SIM_KLINE_PASSED}));
    EXPECT_EQ(m.ask(check_of(kCode, kCode + all, 0)),
              refused(0x31, ECUIO_SIM_NRC_RANGE));
    EXPECT_EQ(
        m.ask(check_of(kCode, kCode + kSector - 1, m.sum(kCode, kSector))),
        refused(0x31, ECUIO_SIM_NRC_RANGE))
        << "the sum of a part says nothing of the image";
    EXPECT_EQ(m.k.checks, 4u);
}

TEST(SimKlineTest, APolledEraseIsBusyUntilItsResultIsAsked)
{
    ecuio_sim_kline_config c = Module::booted();
    c.erase_polls = 2;
    Module m(c);
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    EXPECT_EQ(m.ask(open_of(kCode, 16)),
              refused(0x34, ECUIO_SIM_KLINE_NRC_BUSY));
    EXPECT_EQ(m.ask(erase_sector(1)), refused(0x31, ECUIO_SIM_KLINE_NRC_BUSY));
    EXPECT_EQ(m.ask({0x3E}), (Bytes{0x7E}));
    const Bytes running = refused(0x33, ECUIO_SIM_KLINE_NRC_RUNNING);
    EXPECT_EQ(m.ask({0x33, ECUIO_SIM_KLINE_ERASE}), running);
    EXPECT_EQ(m.ask({0x33, ECUIO_SIM_KLINE_ERASE}), running);
    EXPECT_EQ(m.ask({0x33, ECUIO_SIM_KLINE_ERASE}),
              (Bytes{0x73, ECUIO_SIM_KLINE_ERASE, ECUIO_SIM_KLINE_PASSED}));
    EXPECT_EQ(m.ask({0x33, ECUIO_SIM_KLINE_ERASE}),
              refused(0x33, ECUIO_SIM_NRC_SEQUENCE));
    EXPECT_EQ(m.ask(open_of(kCode, 16)), (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
}

TEST(SimKlineTest, LeavingTheSessionDropsTheUnlockAndTheDownloadButNotTheErase)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, 16)), (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    ASSERT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(16, 1))),
              refused(0x36, ECUIO_SIM_KLINE_NRC_MODE));
    EXPECT_EQ(m.ask(open_of(kCode, 16)),
              refused(0x34, ECUIO_SIM_KLINE_NRC_MODE));
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    EXPECT_EQ(m.ask(open_of(kCode, 16)), refused(0x34, ECUIO_SIM_NRC_DENIED));
    EXPECT_EQ(m.bytes(kCode, kSector), Bytes(kSector, 0xFF));
    EXPECT_EQ(m.ask(kStatus), (Bytes{0x5A, ECUIO_SIM_KLINE_ID_STATUS, 0}));
}

TEST(SimKlineTest, ASectorHalfWrittenNeedsAnotherEraseBeforeItTakesBytes)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, kSector)),
              (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    ASSERT_EQ(m.ask(cat({0x36}, Bytes(16, 0x33))), (Bytes{0x76}));
    ASSERT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    m.unlock();
    EXPECT_EQ(m.ask(open_of(kCode, kSector)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD));
    EXPECT_EQ(m.ask(open_of(kCode + 16, 16)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD));
    ASSERT_EQ(m.write(0, pattern(kSector)), (Bytes{0x77}));
    EXPECT_EQ(m.bytes(kCode, kSector), pattern(kSector));
}

TEST(SimKlineTest, ABlockAcrossASectorBoundaryProgramsBothSectors)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(erase_sector(1)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode + kSector - 8, 16)),
              (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    ASSERT_EQ(m.ask(cat({0x36}, Bytes(16, 0x33))), (Bytes{0x76}));
    ASSERT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    m.unlock();
    EXPECT_EQ(m.ask(open_of(kCode, 8)), refused(0x34, ECUIO_SIM_NRC_UPLOAD));
    EXPECT_EQ(m.ask(open_of(kCode + kSector + 8, 8)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD));
}

TEST(SimKlineTest, AProgrammingRequestInsideTheSessionStartsItOver)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, 16)), (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    EXPECT_EQ(m.ask({0x23, 0x08, 0x00, 0x00, 0x04}),
              refused(0x23, ECUIO_SIM_NRC_CONDITIONS))
        << "no read while a download is open";
    ASSERT_EQ(m.ask({0x10, 0x85, 0x05}), kProgrammingOn);
    EXPECT_EQ(m.ask(cat({0x36}, Bytes(16, 1))),
              refused(0x36, ECUIO_SIM_NRC_DENIED));
    EXPECT_EQ(m.ask(erase_sector(1)), refused(0x31, ECUIO_SIM_NRC_DENIED));
    EXPECT_EQ(m.ask({0x23, 0x08, 0x00, 0x00, 0x04}),
              refused(0x23, ECUIO_SIM_NRC_DENIED));
}

TEST(SimKlineTest, APowerCutMidFlashLeavesTheBootloaderUpAndTheFlashStatusDown)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.write(0, pattern(kSector)), (Bytes{0x77}));
    ASSERT_EQ(m.ask(erase_sector(1)), kErased);
    ecuio_sim_kline_power_cycle(m.k);
    EXPECT_FALSE(m.k.running);
    EXPECT_EQ(m.ask(kStatus), (Bytes{0x5A, ECUIO_SIM_KLINE_ID_STATUS, 0}));
    EXPECT_EQ(m.ask(erase_sector(2)), refused(0x31, ECUIO_SIM_KLINE_NRC_MODE));
    m.unlock();
    EXPECT_EQ(m.bytes(kCode + kSector, kSector), Bytes(kSector, 0xFF));
    EXPECT_EQ(m.ask(open_of(kCode, 16)), refused(0x34, ECUIO_SIM_NRC_UPLOAD))
        << "the sector written before the cut is not erased again by the cut";
    ASSERT_EQ(m.write(1, pattern(kSector)), (Bytes{0x77}));
}

TEST(SimKlineTest, AWrongKeyLeavesItLockedAndThreeLockTheSeedsOut)
{
    Module m;
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    for (int i = 0; i < 2; ++i) {
        ASSERT_EQ(m.ask(kSeed).size(), 6u);
        EXPECT_EQ(m.ask({0x27, 0x02, 0, 0, 0, 0}),
                  refused(0x27, ECUIO_SIM_NRC_INVALID_KEY));
        EXPECT_EQ(m.ask(erase_sector(0)), refused(0x31, ECUIO_SIM_NRC_DENIED));
    }
    ASSERT_EQ(m.ask(kSeed).size(), 6u);
    EXPECT_EQ(m.ask({0x27, 0x02, 0, 0, 0, 0}),
              refused(0x27, ECUIO_SIM_NRC_ATTEMPTS));
    EXPECT_EQ(m.ask(kSeed), refused(0x27, ECUIO_SIM_NRC_DELAY));
    EXPECT_EQ(m.k.erases, 0u);
}

TEST(SimKlineTest, AKeyMustFollowItsSeedDirectly)
{
    Module m;
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    const Bytes seed = m.ask(kSeed);
    ASSERT_EQ(seed.size(), 6u);
    EXPECT_EQ(m.ask({0x3E}), (Bytes{0x7E}));
    Bytes key = {0x27, 0x02, 0, 0, 0, 0};
    ecuio_sim_security_key(seed.data() + 2, 4, key.data() + 2);
    EXPECT_EQ(m.ask(key), refused(0x27, ECUIO_SIM_NRC_SEQUENCE));
}

TEST(SimKlineTest,
     TheApplicationRebootsIntoTheBootloaderOnTheProgrammingSession)
{
    ecuio_sim_kline_config c;
    Module m(c);
    EXPECT_TRUE(m.k.running);
    EXPECT_EQ(m.ask({0x1A, ECUIO_SIM_KLINE_ID_HARDWARE}).size(),
              2u + ECUIO_SIM_IDENT_BYTES);
    EXPECT_EQ(m.ask(kSeed), refused(0x27, ECUIO_SIM_NRC_NOT_SUPPORTED));
    EXPECT_EQ(m.ask({0x10, 0x81}), refused(0x10, ECUIO_SIM_NRC_NOT_SUPPORTED));
    EXPECT_EQ(m.ask({0x10, 0x85, 0x05}), kProgrammingOn);
    EXPECT_FALSE(m.k.running);
    EXPECT_EQ(m.k.rate, uint8_t{5});
    EXPECT_EQ(m.ask({0x1A, 0x00}), refused(0x1A, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.ask({0x10, 0x86}), refused(0x10, ECUIO_SIM_NRC_SUBFUNCTION));
}

TEST(SimKlineTest, TesterPresentTakesTheKwpSubFunctionsAndRefusesOtherLengths)
{
    ecuio_sim_kline_config c;
    Module m(c);
    EXPECT_EQ(m.ask({0x3E}), (Bytes{0x7E}));
    EXPECT_EQ(m.ask({0x3E, 0x01}), (Bytes{0x7E}));
    EXPECT_TRUE(m.ask({0x3E, 0x02}).empty());
    EXPECT_EQ(m.ask({0x3E, 0x01, 0x00}), refused(0x3E, ECUIO_SIM_NRC_LENGTH));
}

TEST(SimKlineTest, TheEndSessionRequestRefusesARateByte)
{
    Module m;
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    EXPECT_EQ(m.ask({0x10, 0x81, 0x05}), refused(0x10, ECUIO_SIM_NRC_LENGTH));
    EXPECT_TRUE(m.k.programming);
}

TEST(SimKlineTest, BlocksAndTheExitNeedTheProgrammingSessionAndTheKey)
{
    Module m;
    EXPECT_EQ(m.ask({0x36, 1}), refused(0x36, ECUIO_SIM_KLINE_NRC_MODE));
    EXPECT_EQ(m.ask(kExit), refused(0x37, ECUIO_SIM_KLINE_NRC_MODE));
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    EXPECT_EQ(m.ask({0x36, 1}), refused(0x36, ECUIO_SIM_NRC_DENIED));
    EXPECT_EQ(m.ask(kExit), refused(0x37, ECUIO_SIM_NRC_DENIED));
}

TEST(SimKlineTest, P3maxOfSilenceDropsTheSessionTheKeyAndTheDownload)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(1)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode + kSector, 16)),
              (Bytes{0x74, m.k.config.block}));
    m.now_us = ECUIO_SIM_S3_US - 1;
    EXPECT_EQ(m.ask({0x3E}), (Bytes{0x7E}));
    m.now_us += ECUIO_SIM_S3_US - 1;
    EXPECT_EQ(m.ask({0x36, 1}), (Bytes{0x76}));
    m.now_us += ECUIO_SIM_S3_US;
    EXPECT_EQ(m.ask({0x36, 1}), refused(0x36, ECUIO_SIM_KLINE_NRC_MODE));
    EXPECT_FALSE(m.k.programming);
    EXPECT_FALSE(m.k.downloading);
    EXPECT_EQ(m.k.security.unlocked, 0);
}

TEST(SimKlineTest, APowerCutMidPolledEraseLeavesTheSectorUnerased)
{
    ecuio_sim_kline_config c = Module::booted();
    c.erase_polls = 2;
    Module m(c);
    m.unlock();
    const Bytes before = m.bytes(kCode + kSector, kSector);
    ASSERT_EQ(m.ask(erase_sector(1)), kErased);
    EXPECT_EQ(m.bytes(kCode + kSector, kSector), before);
    ecuio_sim_kline_power_cycle(m.k);
    m.unlock();
    EXPECT_EQ(m.ask(open_of(kCode + kSector, 16)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD));
    EXPECT_EQ(m.bytes(kCode + kSector, kSector), before);
}

TEST(SimKlineTest,
     ABootStartsWithOneSectorErasedAndTheCheckFailsUntilItIsWritten)
{
    ecuio_sim_kline_config c = Module::booted();
    c.boot_erased = 2;
    Module m(c);
    m.unlock();
    const auto whole = [&m] {
        return check_of(kCode, kCode + ECUIO_SIM_MEMORY_CODE_BYTES - 1,
                        m.sum(kCode, ECUIO_SIM_MEMORY_CODE_BYTES));
    };
    EXPECT_EQ(m.ask(whole()),
              (Bytes{0x71, ECUIO_SIM_KLINE_CHECK, ECUIO_SIM_KLINE_FAILED}));
    EXPECT_EQ(m.ask({0x11, 0x01}), (Bytes{0x51, 0x01}));
    EXPECT_FALSE(m.k.running);
    m.unlock();
    EXPECT_EQ(m.ask(open_of(kCode + 2 * kSector, 16)).at(0), 0x74);
}

TEST(SimKlineTest,
     TheLongestReplyIsAReadOfTheMostBytesAndFillsTheReplyBuffer)
{
    Module m;
    m.unlock();
    const Bytes longest = m.ask(cat(cat({0x23}, three(kCode)), {0xFF}));
    EXPECT_EQ(longest.size(), size_t{ECUIO_SIM_KLINE_REPLY_MAX});
    EXPECT_EQ(longest.at(0), 0x63);
}

TEST(SimKlineTest, AModuleNotArmedIsOffAndSilentWithEveryFieldAtRest)
{
    ecuio_sim_kline k;
    EXPECT_FALSE(k.on);
    EXPECT_FALSE(k.programming);
    EXPECT_TRUE(k.running);
    EXPECT_TRUE(k.valid);
    EXPECT_EQ(k.rate, uint8_t{0});
    EXPECT_FALSE(k.downloading);
    EXPECT_FALSE(k.erasing);
    EXPECT_FALSE(k.boot_struck);
    EXPECT_EQ(k.open_from + k.cursor + k.left + k.first_sector + k.last_sector,
              0u);
    EXPECT_EQ(k.erase_at + k.polls_left, 0u);
    EXPECT_EQ(k.heard_us, int64_t{0});
    EXPECT_EQ(k.erases + k.downloads + k.blocks + k.checks + k.resets, 0u);
    for (uint32_t i = 0; i < ECUIO_SIM_FLASH_SECTORS; ++i) {
        EXPECT_EQ(k.sectors[i], ecuio_sim_sector::kept);
        EXPECT_FALSE(k.touched[i]);
    }
    const ecuio_sim_kline_config c;
    EXPECT_FALSE(c.boot);
    EXPECT_FALSE(c.block_counts_sid);
    EXPECT_EQ(c.block, ECUIO_SIM_KLINE_BLOCK);
    EXPECT_EQ(c.erase_polls, 0u);
    EXPECT_EQ(c.boot_erased, uint32_t{ECUIO_SIM_FLASH_SECTORS});
    const uint8_t request[] = {0x1A, ECUIO_SIM_KLINE_ID_STATUS};
    uint8_t out[ECUIO_SIM_KLINE_REPLY_MAX] = {};
    EXPECT_EQ(ecuio_sim_kline_answer(k, 0, request, 2, out), 0u);
}

TEST(SimKlineTest, TheCodeRegionStartsAsTheMemoryFillAtItsOwnAddresses)
{
    Module m;
    for (uint32_t i = 0; i < ECUIO_SIM_MEMORY_CODE_BYTES; ++i) {
        ASSERT_EQ(m.k.code[i], ecuio_sim_memory_fill(kCode + i)) << i;
    }
}

TEST(SimKlineTest, EndingTheSessionForgetsTheBytesStillOwedToTheDownload)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, 16)), (Bytes{0x74, ECUIO_SIM_KLINE_BLOCK}));
    ASSERT_EQ(m.k.left, 16u);
    ASSERT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    EXPECT_FALSE(m.k.downloading);
    EXPECT_EQ(m.k.left, 0u);
}

TEST(SimKlineTest, EndingTheSessionClearsTheRateTheProgrammingRequestSet)
{
    Module m;
    ASSERT_EQ(m.ask({0x10, 0x85, 0x05}), kProgrammingOn);
    ASSERT_EQ(m.k.rate, uint8_t{5});
    ASSERT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    EXPECT_EQ(m.k.rate, uint8_t{0});
}
}
