#include "../../../core/src/sim/sim_kline.h"

#include <gtest/gtest.h>

#include <algorithm>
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
    EXPECT_EQ(m.ask(kAlive), kAliveOn);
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

TEST(SimKlineTest,
     TheApplicationRebootsIntoTheBootloaderOnTheProgrammingSession)
{
    Module m(ecuio_sim_kline_config{});
    EXPECT_TRUE(m.k.running);
    EXPECT_EQ(m.ask({0x1A, ECUIO_SIM_KLINE_ID_HARDWARE}).size(),
              2u + ECUIO_SIM_IDENT_BYTES);
    EXPECT_EQ(m.ask(kSeed), refused(0x27, ECUIO_SIM_NRC_NOT_SUPPORTED));
    EXPECT_EQ(m.ask(kDefault), refused(0x10, ECUIO_SIM_NRC_NOT_SUPPORTED));
    EXPECT_EQ(m.ask(kAlive), kAliveOn);
    EXPECT_EQ(m.ask({0x3E, 0x01}), kAliveOn);
    EXPECT_TRUE(m.ask({0x3E, 0x02}).empty());
    EXPECT_EQ(m.ask({0x3E, 0x01, 0x00}), refused(0x3E, ECUIO_SIM_NRC_LENGTH));

    EXPECT_EQ(m.ask({0x10, 0x85, 0x05}), kProgrammingOn);
    EXPECT_FALSE(m.k.running);
    EXPECT_EQ(m.k.rate, uint8_t{5});
    EXPECT_EQ(m.ask({0x1A, 0x00}), refused(0x1A, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.ask({0x10, 0x86}), refused(0x10, ECUIO_SIM_NRC_SUBFUNCTION));
    EXPECT_EQ(m.ask({0x10, 0x81, 0x05}), refused(0x10, ECUIO_SIM_NRC_LENGTH));
    EXPECT_TRUE(m.k.programming);
    ASSERT_EQ(m.ask(kDefault), kDefaultOn);
    EXPECT_EQ(m.k.rate, uint8_t{0});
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

TEST(SimKlineTest, AModuleNotArmedIsOffAndSilentWithEveryFieldAtRest)
{
    ecuio_sim_kline k;
    EXPECT_FALSE(k.on || k.programming || k.downloading || k.erasing ||
                 k.boot_struck);
    EXPECT_TRUE(k.running && k.valid);
    EXPECT_EQ(k.rate + k.open_from + k.cursor + k.left + k.first_sector +
                  k.last_sector + k.erase_at + k.polls_left + k.heard_us,
              0);
    EXPECT_EQ(k.erases + k.downloads + k.blocks + k.checks + k.resets, 0u);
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
