#include "../../../core/src/sim/sim_kline.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kCode = ECUIO_SIM_MEMORY_CODE_ADDRESS;
constexpr uint32_t kAll = ECUIO_SIM_MEMORY_CODE_BYTES;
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

Bytes block_of(uint32_t size, uint8_t value)
{
    return cat({0x36}, Bytes(size, value));
}

Bytes check_of(uint32_t first, uint32_t last, uint32_t sum)
{
    return cat(
        cat(cat({0x31, ECUIO_SIM_KLINE_CHECK}, three(first)), three(last)),
        cat({static_cast<uint8_t>(sum >> 24)}, three(sum)));
}

Bytes refused(uint8_t sid, uint8_t nrc)
{
    return {0x7F, sid, nrc};
}

const Bytes kProgramming = {0x10, 0x85};
const Bytes kProgrammingOn = {0x50, 0x85};
const Bytes kDefault = {0x10, 0x81};
const Bytes kDefaultOn = {0x50, 0x81};
const Bytes kSeed = {0x27, 0x01};
const Bytes kErased = {0x71, ECUIO_SIM_KLINE_ERASE};
const Bytes kOpened = {0x74, ECUIO_SIM_KLINE_BLOCK};
const Bytes kTaken = {0x76};
const Bytes kExit = {0x37};
const Bytes kExited = {0x77};
const Bytes kReset = {0x11, 0x01};
const Bytes kResetDone = {0x51, 0x01};
const Bytes kAlive = {0x3E};
const Bytes kAliveOn = {0x7E};
const Bytes kRead = {0x23, 0x08, 0x00, 0x00, 0x04};
const Bytes kPoll = {0x33, ECUIO_SIM_KLINE_ERASE};
const Bytes kStatus = {0x1A, ECUIO_SIM_KLINE_ID_STATUS};
const Bytes kStatusDown = {0x5A, ECUIO_SIM_KLINE_ID_STATUS, 0};
const Bytes kPassed = {0x71, ECUIO_SIM_KLINE_CHECK, ECUIO_SIM_KLINE_PASSED};
const Bytes kFailed = {0x71, ECUIO_SIM_KLINE_CHECK, ECUIO_SIM_KLINE_FAILED};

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

    Bytes key()
    {
        const Bytes seed = ask(kSeed);
        EXPECT_EQ(seed.size(), 6u);
        Bytes key = {0x27, 0x02, 0, 0, 0, 0};
        ecuio_sim_security_key(seed.data() + 2, 4, key.data() + 2);
        return key;
    }

    void unlock()
    {
        ASSERT_EQ(ask(kProgramming), kProgrammingOn);
        ASSERT_EQ(ask(key()), (Bytes{0x67, 0x02}));
    }

    void erase_and_open(uint32_t size)
    {
        unlock();
        ASSERT_EQ(ask(erase_sector(0)), kErased);
        ASSERT_EQ(ask(open_of(kCode, size)), kOpened);
    }

    Bytes bytes(uint32_t address, uint32_t size) const
    {
        const auto at = k.code.begin() + (address - kCode);
        return Bytes(at, at + size);
    }

    Bytes check(uint32_t off_by = 0)
    {
        uint32_t sum = off_by;
        for (const uint8_t b : k.code) {
            sum += b;
        }
        return ask(check_of(kCode, kCode + kAll - 1, sum));
    }

    Bytes write(uint32_t index, const Bytes& data)
    {
        const uint32_t at = kCode + index * kSector;
        EXPECT_EQ(ask(erase_sector(index)), kErased);
        EXPECT_EQ(ask(open_of(at, static_cast<uint32_t>(data.size()))),
                  kOpened);
        for (size_t i = 0; i < data.size(); i += 32) {
            const auto from = data.begin() + static_cast<long>(i);
            EXPECT_EQ(ask(cat({0x36}, Bytes(from, from + 32))), kTaken);
        }
        return ask(kExit);
    }
};

Bytes pattern()
{
    Bytes b(kSector);
    for (uint32_t i = 0; i < kSector; ++i) {
        b[i] = static_cast<uint8_t>(i * 7 + 3);
    }
    return b;
}

TEST(SimKlineTest,
     AFlashRunsItsSequenceAndTheApplicationReturnsOnlyAfterTheCheck)
{
    Module m;
    for (uint32_t i = 0; i < kAll; ++i) {
        ASSERT_EQ(m.k.code[i], ecuio_sim_memory_fill(kCode + i)) << i;
    }
    m.unlock();
    const Bytes image = pattern();
    Bytes want = m.k.code;
    std::copy(image.begin(), image.end(), want.begin() + kSector);
    ASSERT_EQ(m.write(1, image), kExited);
    EXPECT_EQ(m.k.code, want);
    EXPECT_EQ(m.ask({0x23, 0x08, 0x10, 0x00, 0x04}),
              cat({0x63}, Bytes(image.begin(), image.begin() + 4)));
    const Bytes longest = m.ask({0x23, 0x08, 0x00, 0x00, 0xFF});
    EXPECT_EQ(longest.size(), size_t{ECUIO_SIM_KLINE_REPLY_MAX});
    EXPECT_EQ(longest.at(0), 0x63);

    EXPECT_EQ(m.ask(kStatus), kStatusDown);
    EXPECT_EQ(m.ask(kReset), kResetDone);
    EXPECT_EQ(m.ask(kStatus), kStatusDown)
        << "a reset with no passing check stays in the bootloader";
    m.unlock();
    EXPECT_EQ(m.check(), kPassed);
    EXPECT_EQ(m.ask(kReset), kResetDone);
    EXPECT_TRUE(m.k.running);
    EXPECT_EQ(m.ask(kStatus), (Bytes{0x5A, ECUIO_SIM_KLINE_ID_STATUS, 1}));
    EXPECT_EQ(m.ask({0x34, 0, 0, 0, 0, 0, 0, 1}),
              refused(0x34, ECUIO_SIM_NRC_NOT_SUPPORTED));
}

TEST(SimKlineTest, EachStepRefusesWhatItsPredecessorsHaveNotDone)
{
    enum State { idle, programming, unlocked };
    struct Row {
        const char* name;
        State state;
        Bytes request;
        uint8_t nrc;
        bool boot_struck = false;
    };
    constexpr uint8_t mode = ECUIO_SIM_KLINE_NRC_MODE;
    constexpr uint8_t denied = ECUIO_SIM_NRC_DENIED;
    constexpr uint8_t sequence = ECUIO_SIM_NRC_SEQUENCE;
    constexpr uint8_t range = ECUIO_SIM_NRC_RANGE;
    constexpr uint32_t boot = ECUIO_SIM_FLASH_BOOT_ADDRESS;
    constexpr uint32_t end = kCode + kAll;
    const Bytes key = {0x27, 0x02, 1, 2, 3, 4};
    const Row rows[] = {
        {"a seed outside the session", idle, kSeed, mode},
        {"an erase outside the session", idle, erase_sector(0), mode},
        {"a bare erase outside it", idle, {0x31, ECUIO_SIM_KLINE_ERASE}, mode},
        {"a block outside the session", idle, {0x36, 1}, mode},
        {"an exit outside the session", idle, kExit, mode},
        {"a key before its seed", programming, key, sequence},
        {"no such level", programming, {0x27, 3}, ECUIO_SIM_NRC_SUBFUNCTION},
        {"an erase before the unlock", programming, erase_sector(0), denied},
        {"a download before it", programming, open_of(kCode, 16), denied},
        {"a block before it", programming, {0x36, 1}, denied},
        {"an exit before it", programming, kExit, denied},
        {"a read before it", programming, kRead, denied},
        {"nothing erased", unlocked, open_of(kCode, 16), ECUIO_SIM_NRC_UPLOAD},
        {"a block with no download", unlocked, {0x36, 1, 2, 3}, sequence},
        {"an exit with no download", unlocked, kExit, sequence},
        {"a result with no erase", unlocked, kPoll, sequence},
        {"no such service", unlocked, {0x2E, 1}, ECUIO_SIM_NRC_NOT_SUPPORTED},
        {"two sectors", unlocked, erase_of(kCode, kCode + 2 * kSector - 1),
         range},
        {"half a sector", unlocked, erase_of(kCode, kCode + kSector / 2 - 1),
         range},
        {"a sector off its boundary", unlocked,
         erase_of(kCode + 16, kCode + 16 + kSector - 1), range},
        {"past the region", unlocked, erase_of(end, end + kSector - 1), range},
        {"the bootloader's", unlocked, erase_of(boot, boot + kSector - 1),
         range, true},
        {"a read of the bootloader's", unlocked, {0x23, 0x07, 0xF0, 0x00, 0x10},
         range},
        {"a check over the bootloader's", unlocked,
         check_of(boot, kCode + kAll - 1, 0), range},
        {"an upload of the bootloader's", unlocked,
         cat(cat({0x35}, three(boot)), cat({0x00}, three(16))), range},
        {"last before first", unlocked, erase_of(kCode + kSector, kCode),
         range},
        {"an erase with a tail", unlocked, cat(erase_sector(0), {0x00}),
         ECUIO_SIM_NRC_LENGTH},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Module m;
        if (row.state == unlocked) {
            m.unlock();
        } else if (row.state == programming) {
            ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
        }
        const Bytes before = m.k.code;
        EXPECT_EQ(m.ask(row.request), refused(row.request[0], row.nrc));
        EXPECT_EQ(m.k.code, before);
        EXPECT_EQ(m.k.erases, 0u);
        EXPECT_EQ(m.k.boot_struck, row.boot_struck);
    }
}

TEST(SimKlineTest, AnEraseTakesOnlyItsSectorAndWithdrawsTheApplication)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.write(3, pattern()), kExited);
    ASSERT_EQ(m.check(), kPassed);
    ASSERT_TRUE(m.k.valid);

    Bytes want = m.k.code;
    ASSERT_EQ(m.ask(erase_sector(5)), kErased);
    EXPECT_FALSE(m.k.valid);
    std::fill(want.begin() + 5 * kSector, want.begin() + 6 * kSector, 0xFF);
    EXPECT_EQ(m.k.code, want);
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

    ASSERT_EQ(m.ask(open_of(kCode, 68)), kOpened);
    EXPECT_EQ(m.ask(open_of(kCode, 68)),
              refused(0x34, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(erase_sector(1)), refused(0x31, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(kRead), refused(0x23, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(kExit), refused(0x37, ECUIO_SIM_NRC_SEQUENCE))
        << "an exit before the last byte";
    EXPECT_EQ(m.ask({0x36}), refused(0x36, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.bytes(kCode, 68), Bytes(68, 0xFF));
    ASSERT_EQ(m.ask({0x36, 1, 2, 3, 4}), kTaken);
    ASSERT_EQ(m.ask({0x36, 1, 2, 3, 4}), kTaken);
    EXPECT_EQ(m.bytes(kCode, 8), (Bytes{1, 2, 3, 4, 1, 2, 3, 4}))
        << "a block sent twice lands at the next address";
    EXPECT_EQ(m.k.blocks, 2u);
    ASSERT_EQ(m.ask(block_of(56, 0x11)), kTaken);
    EXPECT_EQ(m.ask(block_of(5, 0x22)), refused(0x36, ECUIO_SIM_NRC_LENGTH))
        << "past what was asked for";
    EXPECT_EQ(m.k.left, 4u);
    EXPECT_EQ(m.bytes(kCode + 64, 4), Bytes(4, 0xFF));

    for (const bool counts_sid : {false, true}) {
        SCOPED_TRACE(counts_sid);
        ecuio_sim_kline_config c = Module::booted();
        c.block_counts_sid = counts_sid;
        Module limited(c);
        limited.erase_and_open(kSector);
        const uint32_t most = ECUIO_SIM_KLINE_BLOCK - (counts_sid ? 1 : 0);
        EXPECT_EQ(limited.ask(block_of(most + 1, 1)),
                  refused(0x36, ECUIO_SIM_NRC_LENGTH));
        EXPECT_EQ(limited.ask(block_of(most, 1)), kTaken);
    }
}

TEST(SimKlineTest, ACheckPassesOnlyAWholeImageWithTheSumNamed)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.ask(erase_sector(2)), kErased);
    EXPECT_EQ(m.check(), kFailed) << "an erased sector is not an image";
    EXPECT_EQ(m.ask(kExit), refused(0x37, ECUIO_SIM_NRC_SEQUENCE));
    ASSERT_EQ(m.ask(open_of(kCode + 2 * kSector, 16)), kOpened);
    ASSERT_EQ(m.ask(block_of(16, 0x55)), kTaken);
    EXPECT_EQ(m.check(), refused(0x31, ECUIO_SIM_NRC_CONDITIONS))
        << "while a download is open";
    ASSERT_EQ(m.ask(kExit), kExited);
    EXPECT_EQ(m.check(), kFailed)
        << "a sector only partly written stays erased";
    ASSERT_EQ(m.write(2, pattern()), kExited);
    EXPECT_EQ(m.check(1), kFailed);
    EXPECT_EQ(m.check(), kPassed);
    EXPECT_EQ(m.ask(check_of(kCode, kCode + kAll, 0)),
              refused(0x31, ECUIO_SIM_NRC_RANGE));
    uint32_t part = 0;
    for (const uint8_t b : m.bytes(kCode, kSector)) {
        part += b;
    }
    EXPECT_EQ(m.ask(check_of(kCode, kCode + kSector - 1, part)),
              refused(0x31, ECUIO_SIM_NRC_RANGE))
        << "the sum of a part says nothing of the image";
    EXPECT_EQ(m.k.checks, 4u);

    ecuio_sim_kline_config c = Module::booted();
    c.boot_erased = 2;
    Module part_written(c);
    part_written.unlock();
    EXPECT_EQ(part_written.check(), kFailed);
    EXPECT_EQ(part_written.ask(kReset), kResetDone);
    EXPECT_FALSE(part_written.k.running);
    part_written.unlock();
    EXPECT_EQ(part_written.ask(open_of(kCode + 2 * kSector, 16)), kOpened);
}

TEST(SimKlineTest, APolledEraseIsBusyUntilItsResultIsAsked)
{
    ecuio_sim_kline_config c = Module::booted();
    c.erase_polls = 2;
    Module m(c);
    m.unlock();
    const Bytes before = m.k.code;
    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    EXPECT_EQ(m.ask(open_of(kCode, 16)),
              refused(0x34, ECUIO_SIM_KLINE_NRC_BUSY));
    EXPECT_EQ(m.ask(erase_sector(1)), refused(0x31, ECUIO_SIM_KLINE_NRC_BUSY));
    EXPECT_EQ(m.ask(kAlive), kAliveOn);
    EXPECT_EQ(m.k.code, before);
    ecuio_sim_kline_power_cycle(m.k);
    m.unlock();
    EXPECT_EQ(m.ask(open_of(kCode, 16)), refused(0x34, ECUIO_SIM_NRC_UPLOAD))
        << "a power cut mid-erase leaves the sector unerased";
    EXPECT_EQ(m.k.code, before);

    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    const Bytes running = refused(0x33, ECUIO_SIM_KLINE_NRC_RUNNING);
    EXPECT_EQ(m.ask(kPoll), running);
    EXPECT_EQ(m.ask(kPoll), running);
    EXPECT_EQ(m.ask(kPoll),
              (Bytes{0x73, ECUIO_SIM_KLINE_ERASE, ECUIO_SIM_KLINE_PASSED}));
    EXPECT_EQ(m.ask(kPoll), refused(0x33, ECUIO_SIM_NRC_SEQUENCE));
    EXPECT_EQ(m.ask(open_of(kCode, 16)), kOpened);
}

TEST(SimKlineTest, LeavingTheSessionDropsTheUnlockAndTheDownloadButNotTheErase)
{
    Module m;
    m.erase_and_open(16);
    ASSERT_EQ(m.k.left, 16u);
    ASSERT_EQ(m.ask(kDefault), kDefaultOn);
    EXPECT_FALSE(m.k.downloading);
    EXPECT_EQ(m.k.left, 0u);
    EXPECT_EQ(m.ask(block_of(16, 1)), refused(0x36, ECUIO_SIM_KLINE_NRC_MODE));
    EXPECT_EQ(m.ask(open_of(kCode, 16)),
              refused(0x34, ECUIO_SIM_KLINE_NRC_MODE));
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    EXPECT_EQ(m.ask(open_of(kCode, 16)), refused(0x34, ECUIO_SIM_NRC_DENIED));
    EXPECT_EQ(m.bytes(kCode, kSector), Bytes(kSector, 0xFF));
    EXPECT_EQ(m.ask(kStatus), kStatusDown);

    Module again;
    again.erase_and_open(16);
    ASSERT_EQ(again.ask({0x10, 0x85, 0x05}), kProgrammingOn);
    EXPECT_EQ(again.ask(block_of(16, 1)), refused(0x36, ECUIO_SIM_NRC_DENIED))
        << "a programming request inside the session starts it over";
    EXPECT_EQ(again.ask(erase_sector(1)), refused(0x31, ECUIO_SIM_NRC_DENIED));
    EXPECT_EQ(again.ask(kRead), refused(0x23, ECUIO_SIM_NRC_DENIED));
}

TEST(SimKlineTest, ASectorHalfWrittenNeedsAnotherEraseBeforeItTakesBytes)
{
    Module m;
    m.erase_and_open(kSector);
    ASSERT_EQ(m.ask(block_of(16, 0x33)), kTaken);
    ASSERT_EQ(m.ask(kDefault), kDefaultOn);
    m.unlock();
    EXPECT_EQ(m.ask(open_of(kCode, kSector)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD));
    EXPECT_EQ(m.ask(open_of(kCode + 16, 16)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD));
    ASSERT_EQ(m.write(0, pattern()), kExited);
    EXPECT_EQ(m.bytes(kCode, kSector), pattern());

    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(erase_sector(1)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode + kSector - 8, 16)), kOpened);
    ASSERT_EQ(m.ask(block_of(16, 0x33)), kTaken);
    ASSERT_EQ(m.ask(kDefault), kDefaultOn);
    m.unlock();
    EXPECT_EQ(m.ask(open_of(kCode, 8)), refused(0x34, ECUIO_SIM_NRC_UPLOAD))
        << "a block across a boundary programs both sectors";
    EXPECT_EQ(m.ask(open_of(kCode + kSector + 8, 8)),
              refused(0x34, ECUIO_SIM_NRC_UPLOAD));
}

TEST(SimKlineTest, APowerCutMidFlashLeavesTheBootloaderUpAndTheFlashStatusDown)
{
    Module m;
    m.unlock();
    ASSERT_EQ(m.write(0, pattern()), kExited);
    ASSERT_EQ(m.ask(erase_sector(1)), kErased);
    ecuio_sim_kline_power_cycle(m.k);
    EXPECT_FALSE(m.k.running);
    EXPECT_EQ(m.ask(kStatus), kStatusDown);
    EXPECT_EQ(m.ask(erase_sector(2)), refused(0x31, ECUIO_SIM_KLINE_NRC_MODE));
    m.unlock();
    EXPECT_EQ(m.bytes(kCode + kSector, kSector), Bytes(kSector, 0xFF));
    EXPECT_EQ(m.ask(open_of(kCode, 16)), refused(0x34, ECUIO_SIM_NRC_UPLOAD))
        << "the sector written before the cut is not erased again by the cut";
    ASSERT_EQ(m.write(1, pattern()), kExited);
}

TEST(SimKlineTest, AWrongKeyLeavesItLockedAndThreeLockTheSeedsOut)
{
    Module m;
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    const Bytes key = m.key();
    EXPECT_EQ(m.ask(kStatus), kStatusDown);
    EXPECT_EQ(m.ask(key), refused(0x27, ECUIO_SIM_NRC_SEQUENCE))
        << "a key must follow its seed directly";
    const Bytes wrong = {0x27, 0x02, 0, 0, 0, 0};
    for (const uint8_t nrc :
         {ECUIO_SIM_NRC_INVALID_KEY, ECUIO_SIM_NRC_INVALID_KEY,
          ECUIO_SIM_NRC_ATTEMPTS}) {
        ASSERT_EQ(m.ask(kSeed).size(), 6u);
        EXPECT_EQ(m.ask(wrong), refused(0x27, nrc));
        EXPECT_EQ(m.ask(erase_sector(0)), refused(0x31, ECUIO_SIM_NRC_DENIED));
    }
    EXPECT_EQ(m.ask(kSeed), refused(0x27, ECUIO_SIM_NRC_DELAY));
    EXPECT_EQ(m.k.erases, 0u);
}

TEST(SimKlineTest, AKeepAliveBetweenSeedAndKeyLeavesTheSeedOut)
{
    Module m;
    ASSERT_EQ(m.ask(kProgramming), kProgrammingOn);
    const Bytes key = m.key();
    m.now_us += ECUIO_SIM_S3_US / 2;
    EXPECT_EQ(m.ask(kAlive), kAliveOn);
    m.now_us += ECUIO_SIM_S3_US / 2;
    EXPECT_TRUE(m.ask({0x3E, 0x02}).empty());
    EXPECT_EQ(m.ask(key), (Bytes{0x67, 0x02}));
}

TEST(SimKlineTest, AnEraseTakesTheMapsTailAndRefusesAnyOther)
{
    ecuio_sim_kline_config c = Module::booted();
    c.tail[0] = 0x5A;
    c.tail[1] = 0xA5;
    c.tail_len = 2;
    Module m(c);
    m.unlock();
    EXPECT_EQ(m.ask(erase_sector(0)), refused(0x31, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.ask(cat(erase_sector(0), {0x5A})),
              refused(0x31, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.ask(cat(erase_sector(0), {0x5A, 0x00})),
              refused(0x31, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.k.erases, 0u);
    EXPECT_EQ(m.ask(cat(erase_sector(0), {0x5A, 0xA5})), kErased);
    EXPECT_EQ(m.k.erases, 1u);
}

TEST(SimKlineTest,
     TheApplicationRebootsIntoTheBootloaderOnTheProgrammingSession)
{
    Module m(ecuio_sim_kline_config{});
    EXPECT_TRUE(m.k.running);
    EXPECT_EQ(m.ask({0x1A, ECUIO_SIM_KLINE_ID_HARDWARE}).size(),
              2u + ECUIO_SIM_IDENT_BYTES);
    EXPECT_EQ(m.ask(kSeed), refused(0x27, ECUIO_SIM_KLINE_NRC_MODE));
    EXPECT_EQ(m.ask(kDefault), kDefaultOn);
    EXPECT_EQ(m.ask({0x10, 0x87}), refused(0x10, ECUIO_SIM_NRC_SUBFUNCTION))
        << "only the session the module states";
    EXPECT_EQ(m.ask({0x10, 0x89}), refused(0x10, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.ask({0x10, 0x85, 0x09}), refused(0x10, ECUIO_SIM_NRC_RANGE))
        << "a rate byte the module has no rate for";
    EXPECT_TRUE(m.k.running);
    EXPECT_EQ(m.ask(kAlive), kAliveOn);
    EXPECT_EQ(m.ask({0x3E, 0x01}), kAliveOn);
    EXPECT_TRUE(m.ask({0x3E, 0x02}).empty());
    EXPECT_EQ(m.ask({0x3E, 0x01, 0x00}), refused(0x3E, ECUIO_SIM_NRC_LENGTH));

    EXPECT_EQ(m.ask({0x10, 0x85, 0x05}), kProgrammingOn);
    EXPECT_FALSE(m.k.running);
    EXPECT_EQ(m.k.rate, uint8_t{5});
    EXPECT_EQ(m.ask({0x1A, 0x00}), refused(0x1A, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.ask({0x10, 0x86}), refused(0x10, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.ask({0x10, 0x81, 0x09}), refused(0x10, ECUIO_SIM_NRC_RANGE));
    EXPECT_TRUE(m.k.programming);
    ASSERT_EQ(m.ask(kDefault), kDefaultOn);
    EXPECT_EQ(m.k.rate, uint8_t{0});
    ASSERT_EQ(m.ask({0x10, 0x81, 0x02}), kDefaultOn)
        << "the way down with a rate byte";
    EXPECT_EQ(m.k.rate, uint8_t{2});
    EXPECT_FALSE(m.k.running || m.k.programming || m.k.developing);
}

TEST(SimKlineTest, P3maxOfSilenceDropsTheSessionTheKeyAndTheDownload)
{
    Module m;
    m.erase_and_open(16);
    m.now_us = ECUIO_SIM_S3_US - 1;
    EXPECT_EQ(m.ask(kAlive), kAliveOn);
    m.now_us += ECUIO_SIM_S3_US - 1;
    EXPECT_EQ(m.ask({0x36, 1}), kTaken);
    m.now_us += ECUIO_SIM_S3_US;
    EXPECT_EQ(m.ask({0x36, 1}), refused(0x36, ECUIO_SIM_KLINE_NRC_MODE));
    EXPECT_FALSE(m.k.programming || m.k.downloading);
    EXPECT_EQ(m.k.security.unlocked, 0);
}

Bytes upload_of(uint32_t address, uint32_t size, uint8_t format = 0x00)
{
    return cat(cat({0x35}, three(address)), cat({format}, three(size)));
}

const Bytes kDevelopment = {0x10, ECUIO_SIM_KLINE_DEVELOPMENT};
const Bytes kDevelopmentOn = {0x50, ECUIO_SIM_KLINE_DEVELOPMENT};
const Bytes kUploadOpened = {0x75, ECUIO_SIM_KLINE_BLOCK};
const Bytes kNext = {0x36};
const Bytes kStatusHeld = {0x5A, ECUIO_SIM_KLINE_ID_STATUS,
                           1 | ECUIO_SIM_KLINE_STATUS_UPLOAD};
const Bytes kStatusUp = {0x5A, ECUIO_SIM_KLINE_ID_STATUS, 1};

struct Application : Module {
    explicit Application(const ecuio_sim_kline_config& config = {})
        : Module(config)
    {
    }

    void unlock_development()
    {
        ASSERT_EQ(ask(kDevelopment), kDevelopmentOn);
        ASSERT_EQ(ask(key()), (Bytes{0x67, 0x02}));
    }
};

TEST(SimKlineTest, TheApplicationReadsAndUploadsOnlyInItsSessionAndUnlocked)
{
    Application m;
    const Bytes up = upload_of(kCode, 100);
    for (const Bytes& q : {kRead, up, kNext, kExit}) {
        EXPECT_EQ(m.ask(q), refused(q[0], ECUIO_SIM_KLINE_NRC_MODE));
    }
    ASSERT_EQ(m.ask(kDevelopment), kDevelopmentOn);
    EXPECT_TRUE(m.k.running);
    for (const Bytes& q : {kRead, up, kNext, kExit}) {
        EXPECT_EQ(m.ask(q), refused(q[0], ECUIO_SIM_NRC_DENIED));
    }
    ASSERT_EQ(m.ask(m.key()), (Bytes{0x67, 0x02}));
    EXPECT_EQ(m.ask(kRead), cat({0x63}, m.bytes(kCode, 4)));

    struct Row {
        const char* name;
        Bytes request;
        uint8_t nrc;
    };
    const Row rows[] = {
        {"a format", upload_of(kCode, 16, 0x01), ECUIO_SIM_NRC_RANGE},
        {"nothing", upload_of(kCode, 0), ECUIO_SIM_NRC_RANGE},
        {"past the code", upload_of(kCode + kAll - 8, 16), ECUIO_SIM_NRC_RANGE},
        {"below it", upload_of(kCode - 1, 16), ECUIO_SIM_NRC_RANGE},
        {"short", {0x35, 0x08, 0, 0, 0, 0, 0x10}, ECUIO_SIM_NRC_LENGTH},
        {"a next with none open", kNext, ECUIO_SIM_NRC_SEQUENCE},
        {"an exit with none open", kExit, ECUIO_SIM_NRC_SEQUENCE},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        EXPECT_EQ(m.ask(row.request), refused(row.request[0], row.nrc));
    }
    EXPECT_EQ(m.k.uploads, 0u);
    EXPECT_FALSE(m.k.boot_struck);

    ASSERT_EQ(m.ask(up), kUploadOpened);
    EXPECT_EQ(m.ask(up), refused(0x35, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(kRead), refused(0x23, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask({0x36, 0x00}), refused(0x36, ECUIO_SIM_NRC_LENGTH))
        << "an upload's next carries no data";
    EXPECT_EQ(m.ask(kNext), cat({0x76}, m.bytes(kCode, 64)));
    EXPECT_EQ(m.ask(kNext), cat({0x76}, m.bytes(kCode + 64, 36)));
    EXPECT_EQ(m.ask(kNext), refused(0x36, ECUIO_SIM_NRC_SEQUENCE))
        << "nothing left";
    EXPECT_EQ(m.ask(kStatus), kStatusHeld);
    EXPECT_EQ(m.ask(kExit), kExited);
    EXPECT_EQ(m.ask(kStatus), kStatusUp);
    EXPECT_EQ(m.k.uploads, 1u);
}

TEST(SimKlineTest, AnInterruptedUploadLeavesTheStatusBitUntilAWholeOne)
{
    const struct {
        const char* name;
        Bytes end;
        Bytes answer;
    } ends[] = {
        {"an early exit", kExit, kExited},
        {"the default session", kDefault, kDefaultOn},
        {"a reset", kReset, kResetDone},
    };
    for (const auto& end : ends) {
        SCOPED_TRACE(end.name);
        Application m;
        m.unlock_development();
        ASSERT_EQ(m.ask(upload_of(kCode, 200)), kUploadOpened);
        ASSERT_EQ(m.ask(kNext).size(), 65u);
        EXPECT_EQ(m.ask(end.end), end.answer);
        EXPECT_FALSE(m.k.uploading);
        EXPECT_EQ(m.ask(kStatus), kStatusHeld);
        m.unlock_development();
        ASSERT_EQ(m.ask(upload_of(kCode, 16)), kUploadOpened);
        ASSERT_EQ(m.ask(kNext).size(), 17u);
        EXPECT_EQ(m.ask(kStatus), kStatusHeld);
        ASSERT_EQ(m.ask(kExit), kExited);
        EXPECT_EQ(m.ask(kStatus), kStatusUp);
    }

    Application lapsed;
    lapsed.unlock_development();
    ASSERT_EQ(lapsed.ask(upload_of(kCode, 200)), kUploadOpened);
    lapsed.now_us += ECUIO_SIM_S3_US;
    EXPECT_EQ(lapsed.ask(kNext), refused(0x36, ECUIO_SIM_KLINE_NRC_MODE));
    EXPECT_EQ(lapsed.ask(kStatus), kStatusHeld);
    EXPECT_EQ(lapsed.k.security.unlocked, 0);
}

TEST(SimKlineTest, TheBootloaderUploadsBesideItsDownloadAndCountsTheSidByConfig)
{
    ecuio_sim_kline_config c = Module::booted();
    c.block_counts_sid = true;
    Module m(c);
    m.unlock();
    EXPECT_EQ(m.ask(kDevelopment), refused(0x10, ECUIO_SIM_NRC_SUBFUNCTION));
    ASSERT_EQ(m.ask(upload_of(kCode, 100)), kUploadOpened);
    EXPECT_EQ(m.ask(erase_sector(0)), refused(0x31, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(open_of(kCode, 16)),
              refused(0x34, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(kPoll), refused(0x33, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(kNext), cat({0x76}, m.bytes(kCode, 63)));
    EXPECT_EQ(m.ask(kNext), cat({0x76}, m.bytes(kCode + 63, 37)));
    EXPECT_EQ(m.ask(kExit), kExited);
    EXPECT_EQ(m.k.erases, 0u);

    ASSERT_EQ(m.ask(erase_sector(0)), kErased);
    ASSERT_EQ(m.ask(open_of(kCode, 16)), kOpened);
    EXPECT_EQ(m.ask(upload_of(kCode + kSector, 16)),
              refused(0x35, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_EQ(m.ask(block_of(16, 0x42)), kTaken);
    EXPECT_EQ(m.ask(kExit), kExited);
}

TEST(SimKlineTest, AnArmRefusesABlockWithNoDataByteAndATailPastItsMost)
{
    const struct {
        const char* name;
        uint8_t block;
        bool counts_sid;
        bool taken;
    } blocks[] = {
        {"block 0", 0, false, false},
        {"block 1", 1, false, true},
        {"block 0 counting the SID", 0, true, false},
        {"block 1 counting the SID", 1, true, false},
        {"block 2 counting the SID", 2, true, true},
    };
    for (const auto& row : blocks) {
        SCOPED_TRACE(row.name);
        ecuio_sim_kline_config c;
        c.block = row.block;
        c.block_counts_sid = row.counts_sid;
        ecuio_sim_kline k;
        EXPECT_EQ(ecuio_sim_kline_arm(k, c), row.taken);
        EXPECT_EQ(k.on, row.taken);
        if (!row.taken) {
            continue;
        }
        Application m(c);
        m.unlock_development();
        ASSERT_EQ(m.ask(upload_of(kCode, 2)), (Bytes{0x75, row.block}));
        EXPECT_EQ(m.ask(kNext), cat({0x76}, m.bytes(kCode, 1)));
        EXPECT_EQ(m.ask(kNext), cat({0x76}, m.bytes(kCode + 1, 1)));
        EXPECT_EQ(m.ask(kExit), kExited);
        EXPECT_EQ(m.ask(kStatus), kStatusUp);
    }

    ecuio_sim_kline_config c = Module::booted();
    c.tail_len = ECUIO_SIM_KLINE_TAIL_MAX + 1;
    ecuio_sim_kline k;
    EXPECT_FALSE(ecuio_sim_kline_arm(k, c)) << "a tail past its most";
    EXPECT_FALSE(k.on);
    const Bytes tail = {0x5A, 0xA5, 0x3C, 0xC3};
    std::copy(tail.begin(), tail.end(), c.tail);
    c.tail_len = ECUIO_SIM_KLINE_TAIL_MAX;
    Module m(c);
    m.unlock();
    EXPECT_EQ(m.ask(cat(erase_sector(0), {0x5A, 0xA5, 0x3C, 0x00})),
              refused(0x31, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.ask(cat(erase_sector(0), tail)), kErased);
}

TEST(SimKlineTest, LocalIdentifiersAnswerFromTheDriveModel)
{
    ecuio_mock::DriveCycle car;
    for (int i = 0; i < 600; ++i) {
        car.step();
    }
    ecuio_sim_kline_config c;
    c.car = &car;
    Application m(c);
    const auto rpm = static_cast<uint32_t>(std::lround(car.rpm));
    const auto byte = [](float v) {
        return static_cast<uint8_t>(std::lround(v));
    };
    EXPECT_EQ(m.ask({0x21, ECUIO_SIM_KLINE_LID_ENGINE}),
              (Bytes{0x61, ECUIO_SIM_KLINE_LID_ENGINE,
                     static_cast<uint8_t>(rpm >> 8), static_cast<uint8_t>(rpm),
                     byte(car.coolant_c + 40.0f), byte(car.speed_kmh)}));
    EXPECT_EQ(m.ask({0x21, ECUIO_SIM_KLINE_LID_AIR}),
              (Bytes{0x61, ECUIO_SIM_KLINE_LID_AIR,
                     byte(car.throttle_pct * 2.55f), byte(car.load_pct * 2.55f),
                     byte(car.iat_c + 40.0f), byte(car.battery_v * 10.0f)}));
    car.rpm = 2000.0f;
    car.speed_kmh = 300.0f;
    const Bytes engine = m.ask({0x21, ECUIO_SIM_KLINE_LID_ENGINE});
    ASSERT_EQ(engine.size(), 6u);
    EXPECT_EQ((engine[2] << 8) | engine[3], 2000);
    EXPECT_EQ(engine[5], 255) << "past a byte reads its most";

    EXPECT_EQ(m.ask({0x21, 0x7F}), refused(0x21, ECUIO_SIM_NRC_RANGE));
    EXPECT_EQ(m.ask({0x21}), refused(0x21, ECUIO_SIM_NRC_LENGTH));
    ASSERT_EQ(m.ask(kDevelopment), kDevelopmentOn);
    EXPECT_EQ(m.ask({0x21, ECUIO_SIM_KLINE_LID_ENGINE}).size(), 6u);

    Application parked;
    EXPECT_EQ(parked.ask({0x21, ECUIO_SIM_KLINE_LID_ENGINE}),
              (Bytes{0x61, ECUIO_SIM_KLINE_LID_ENGINE, 0, 0,
                     byte(ecuio_mock::DriveCycle{}.coolant_c + 40.0f), 0}))
        << "with no drive model the key is on and the engine stopped";
    Module boot;
    EXPECT_EQ(boot.ask({0x21, ECUIO_SIM_KLINE_LID_ENGINE}),
              refused(0x21, ECUIO_SIM_NRC_NOT_SUPPORTED));
}

TEST(SimKlineTest, TheProgrammingSessionIsRefusedWhileTheModelsEngineRuns)
{
    ecuio_mock::DriveCycle car;
    car.running = true;
    ecuio_sim_kline_config c;
    c.car = &car;
    Application m(c);
    m.unlock_development();
    EXPECT_EQ(m.ask(kProgramming), refused(0x10, ECUIO_SIM_NRC_CONDITIONS));
    EXPECT_TRUE(m.k.running && m.k.developing);
    EXPECT_EQ(m.k.security.unlocked, 1) << "a refusal keeps the session";
    car.running = false;
    EXPECT_EQ(m.ask(kProgramming), kProgrammingOn);
    EXPECT_FALSE(m.k.running || m.k.developing);
    EXPECT_EQ(m.k.security.unlocked, 0);
}

TEST(SimKlineTest, AModuleNotArmedIsOffAndSilentWithEveryFieldAtRest)
{
    ecuio_sim_kline k;
    EXPECT_FALSE(k.on || k.programming || k.developing || k.downloading ||
                 k.erasing || k.boot_struck || k.uploading || k.upload_held);
    EXPECT_TRUE(k.running && k.valid);
    EXPECT_EQ(k.rate + k.open_from + k.cursor + k.left + k.first_sector +
                  k.last_sector + k.erase_at + k.polls_left + k.heard_us +
                  k.up_cursor + k.up_left,
              0);
    EXPECT_EQ(k.erases + k.downloads + k.blocks + k.checks + k.resets +
                  k.uploads,
              0u);
    EXPECT_EQ(k.config.development, ECUIO_SIM_KLINE_DEVELOPMENT);
    EXPECT_EQ(k.config.tail_len, 0u);
    EXPECT_EQ(k.config.car, nullptr);
    for (uint32_t i = 0; i < ECUIO_SIM_FLASH_SECTORS; ++i) {
        EXPECT_EQ(k.sectors[i], ecuio_sim_sector::kept);
        EXPECT_FALSE(k.touched[i]);
    }
    EXPECT_FALSE(k.config.boot || k.config.block_counts_sid);
    EXPECT_EQ(k.config.block, ECUIO_SIM_KLINE_BLOCK);
    EXPECT_EQ(k.config.erase_polls, 0u);
    EXPECT_EQ(k.config.boot_erased, uint32_t{ECUIO_SIM_FLASH_SECTORS});
    uint8_t out[ECUIO_SIM_KLINE_REPLY_MAX] = {};
    EXPECT_EQ(ecuio_sim_kline_answer(k, 0, kStatus.data(), 2, out), 0u);
}
}
