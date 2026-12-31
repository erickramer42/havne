#include "../../../core/src/sim/sim_kline.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kCode = ECUIO_SIM_MEMORY_CODE_ADDRESS;

Bytes cat(Bytes a, const Bytes& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Bytes refused(uint8_t sid, uint8_t nrc)
{
    return {0x7F, sid, nrc};
}

struct Module {
    ecuio_sim_kline k;

    explicit Module(const ecuio_sim_kline_config& config = {})
    {
        EXPECT_TRUE(ecuio_sim_kline_arm(k, config));
    }

    Bytes ask(const Bytes& q)
    {
        uint8_t out[ECUIO_SIM_KLINE_REPLY_MAX];
        std::fill(std::begin(out), std::end(out), uint8_t{0xAA});
        const uint32_t n = ecuio_sim_kline_answer(
            k, 0, q.data(), static_cast<uint32_t>(q.size()), out);
        return Bytes(out, out + n);
    }

    Bytes bytes(uint32_t address, uint32_t size) const
    {
        const auto at = k.code.begin() + (address - kCode);
        return Bytes(at, at + size);
    }

    Bytes data(const Bytes& q, size_t head)
    {
        const Bytes a = ask(q);
        return a.size() < head ? Bytes{} : Bytes(a.begin() + head, a.end());
    }
};

ecuio_sim_kline_config booted()
{
    ecuio_sim_kline_config c;
    c.boot = true;
    return c;
}

const Bytes kDevelopment = {0x10, ECUIO_SIM_KLINE_DEVELOPMENT};
const Bytes kDevelopmentOn = {0x50, ECUIO_SIM_KLINE_DEVELOPMENT};

TEST(SimKlineServicesTest, CommonIdentifiersHoldTheLocalRecordsBytes)
{
    ecuio_mock::DriveCycle car;
    for (int i = 0; i < 600; ++i) {
        car.step();
    }
    ecuio_sim_kline_config c;
    c.car = &car;
    Module m(c);
    EXPECT_EQ(m.ask({0x22, 0x10, 0x01}),
              cat({0x62, 0x10, 0x01},
                  m.data({0x21, ECUIO_SIM_KLINE_LID_ENGINE}, 2)));
    EXPECT_EQ(m.ask({0x22, 0x10, 0x02}),
              cat({0x62, 0x10, 0x02}, m.data({0x21, ECUIO_SIM_KLINE_LID_AIR}, 2)));
    EXPECT_EQ(m.ask({0x22, 0x10, 0x03}), refused(0x22, ECUIO_SIM_NRC_RANGE));
    EXPECT_EQ(m.ask({0x22, 0x01, 0x10}), refused(0x22, ECUIO_SIM_NRC_RANGE))
        << "a local identifier's number is no common one";
    EXPECT_EQ(m.ask({0x22, 0x10}), refused(0x22, ECUIO_SIM_NRC_LENGTH));
    EXPECT_EQ(m.ask({0x22, 0x10, 0x01, 0x00}),
              refused(0x22, ECUIO_SIM_NRC_LENGTH));
    Module boot(booted());
    EXPECT_EQ(boot.ask({0x22, 0x10, 0x01}),
              refused(0x22, ECUIO_SIM_NRC_NOT_SUPPORTED));
}

Bytes by_local(uint8_t position, uint8_t size, uint8_t lid, uint8_t at)
{
    return {0x2C, ECUIO_SIM_KLINE_DYNAMIC_ID, 0x01, position, size, lid, at};
}

Bytes by_common(uint8_t position, uint8_t size, uint16_t cid, uint8_t at)
{
    return {0x2C,
            ECUIO_SIM_KLINE_DYNAMIC_ID,
            0x02,
            position,
            size,
            static_cast<uint8_t>(cid >> 8),
            static_cast<uint8_t>(cid),
            at};
}

TEST(SimKlineServicesTest, ADynamicIdentifierReadsItsEntriesInOrder)
{
    ecuio_mock::DriveCycle car;
    car.rpm = 0x1234;
    car.iat_c = 20.0f;
    car.speed_kmh = 77.0f;
    ecuio_sim_kline_config c;
    c.car = &car;
    Module m(c);
    const Bytes read = {0x21, ECUIO_SIM_KLINE_DYNAMIC_ID};
    const Bytes defined = {0x6C, ECUIO_SIM_KLINE_DYNAMIC_ID};
    EXPECT_EQ(m.ask(read), refused(0x21, ECUIO_SIM_NRC_RANGE))
        << "nothing defined";
    ASSERT_EQ(m.ask(by_local(1, 2, ECUIO_SIM_KLINE_LID_ENGINE, 1)), defined);
    ASSERT_EQ(m.ask(by_common(3, 1, ECUIO_SIM_KLINE_CID_AIR, 3)), defined);
    ASSERT_EQ(m.ask(by_local(4, 1, ECUIO_SIM_KLINE_LID_ENGINE, 4)), defined);
    EXPECT_EQ(m.ask(read), (Bytes{0x61, ECUIO_SIM_KLINE_DYNAMIC_ID, 0x12, 0x34,
                                  60, 77}));
    car.rpm = 0x0102;
    EXPECT_EQ(m.ask(read).at(3), 0x02) << "each read asks the record anew";

    struct Row {
        const char* name;
        Bytes request;
        uint8_t nrc;
    };
    const Row rows[] = {
        {"by memory address",
         {0x2C, ECUIO_SIM_KLINE_DYNAMIC_ID, 0x03, 5, 1, 0x08, 0x00, 0x00},
         ECUIO_SIM_NRC_SUBFUNCTION},
        {"no mode", {0x2C, ECUIO_SIM_KLINE_DYNAMIC_ID}, ECUIO_SIM_NRC_LENGTH},
        {"a short entry", {0x2C, ECUIO_SIM_KLINE_DYNAMIC_ID, 0x01, 5, 1, 1},
         ECUIO_SIM_NRC_LENGTH},
        {"a clear with a position", {0x2C, ECUIO_SIM_KLINE_DYNAMIC_ID, 0x04, 1},
         ECUIO_SIM_NRC_LENGTH},
        {"another identifier", {0x2C, 0xF1, 0x01, 5, 1, 1, 1},
         ECUIO_SIM_NRC_RANGE},
        {"a gap", by_local(6, 1, ECUIO_SIM_KLINE_LID_ENGINE, 1),
         ECUIO_SIM_NRC_RANGE},
        {"over an entry", by_local(4, 1, ECUIO_SIM_KLINE_LID_ENGINE, 1),
         ECUIO_SIM_NRC_RANGE},
        {"past the record", by_local(5, 2, ECUIO_SIM_KLINE_LID_ENGINE, 4),
         ECUIO_SIM_NRC_RANGE},
        {"from position 0", by_local(5, 1, ECUIO_SIM_KLINE_LID_ENGINE, 0),
         ECUIO_SIM_NRC_RANGE},
        {"no bytes", by_local(5, 0, ECUIO_SIM_KLINE_LID_ENGINE, 1),
         ECUIO_SIM_NRC_RANGE},
        {"a local identifier the module lacks", by_local(5, 1, 0x7F, 1),
         ECUIO_SIM_NRC_RANGE},
        {"a common one it lacks", by_common(5, 1, 0x1003, 1),
         ECUIO_SIM_NRC_RANGE},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        EXPECT_EQ(m.ask(row.request), refused(0x2C, row.nrc));
    }
    EXPECT_EQ(m.ask(read).size(), 6u) << "a refusal leaves the definition";

    ASSERT_EQ(m.ask({0x2C, ECUIO_SIM_KLINE_DYNAMIC_ID, 0x04}), defined);
    EXPECT_EQ(m.ask(read), refused(0x21, ECUIO_SIM_NRC_RANGE));
    for (uint8_t i = 0; i < ECUIO_SIM_KLINE_ENTRIES_MAX; ++i) {
        ASSERT_EQ(m.ask(by_local(static_cast<uint8_t>(i * 4 + 1), 4,
                                 ECUIO_SIM_KLINE_LID_AIR, 1)),
                  defined)
            << int{i};
    }
    EXPECT_EQ(m.ask(read).size(),
              2u + ECUIO_SIM_KLINE_ENTRIES_MAX * ECUIO_SIM_KLINE_RECORD_BYTES);
    EXPECT_EQ(m.ask(by_local(33, 1, ECUIO_SIM_KLINE_LID_AIR, 1)),
              refused(0x2C, ECUIO_SIM_NRC_RANGE))
        << "past its entries";
    ASSERT_EQ(m.ask(kDevelopment), kDevelopmentOn);
    EXPECT_EQ(m.ask(read), refused(0x21, ECUIO_SIM_NRC_RANGE))
        << "a session change clears it";
    Module boot(booted());
    EXPECT_EQ(boot.ask(by_local(1, 1, ECUIO_SIM_KLINE_LID_AIR, 1)),
              refused(0x2C, ECUIO_SIM_NRC_NOT_SUPPORTED));
}

Bytes wide(uint32_t v, uint32_t n)
{
    Bytes b;
    while (n-- > 0) {
        b.push_back(static_cast<uint8_t>(v >> (8 * n)));
    }
    return b;
}

TEST(SimKlineServicesTest, AReadTakesTheModulesShapeInTheDefaultSessionWhereStated)
{
    using seg = ecuio_sim_kline_segment;
    const struct {
        const char* name;
        ecuio_sim_kline_shape shape;
        Bytes request;
    } rows[] = {
        {"three and one", {3, 1, seg::none}, {0x23, 0x08, 0x01, 0x00, 0x04}},
        {"two and one, the segment before", {2, 1, seg::before},
         {0x23, 0x08, 0x01, 0x00, 0x04}},
        {"two and one, the segment after", {2, 1, seg::after},
         {0x23, 0x01, 0x00, 0x08, 0x04}},
        {"three and two", {3, 2, seg::none},
         {0x23, 0x08, 0x01, 0x00, 0x00, 0x04}},
        {"four and one", {4, 1, seg::none},
         {0x23, 0x00, 0x08, 0x01, 0x00, 0x04}},
        {"four and one, a segment of 0 before", {4, 1, seg::before},
         {0x23, 0x00, 0x00, 0x08, 0x01, 0x00, 0x04}},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.name);
        ecuio_sim_kline_config c;
        c.default_reads = true;
        c.read = row.shape;
        Module m(c);
        EXPECT_EQ(m.ask(row.request), cat({0x63}, m.bytes(kCode + 0x100, 4)));
        EXPECT_EQ(m.ask(cat(row.request, {0x00})),
                  refused(0x23, ECUIO_SIM_NRC_LENGTH));
        EXPECT_EQ(m.ask(Bytes(row.request.begin(), row.request.end() - 1)),
                  refused(0x23, ECUIO_SIM_NRC_LENGTH));
    }

    ecuio_sim_kline_config c;
    c.default_reads = true;
    c.read = {2, 2, seg::before};
    Module m(c);
    const auto ask = [&m](uint32_t segment, uint32_t address, uint32_t size) {
        return m.ask(cat(cat({0x23, static_cast<uint8_t>(segment)},
                             wide(address, 2)),
                         wide(size, 2)));
    };
    EXPECT_EQ(ask(0x08, 0x0000, 0xFF), cat({0x63}, m.bytes(kCode, 0xFF)));
    EXPECT_EQ(ask(0x08, 0x0000, 0x100), refused(0x23, ECUIO_SIM_NRC_LENGTH))
        << "past an answer's room";
    EXPECT_EQ(ask(0x07, 0xFFFF, 4), refused(0x23, ECUIO_SIM_NRC_RANGE))
        << "another segment";
    EXPECT_EQ(ask(0x08, 0x0000, 0), refused(0x23, ECUIO_SIM_NRC_RANGE));

    ecuio_sim_kline_config four;
    four.default_reads = true;
    four.read = {4, 1, seg::after};
    Module f(four);
    EXPECT_EQ(f.ask({0x23, 0x00, 0x08, 0x00, 0x00, 0x01, 0x04}),
              refused(0x23, ECUIO_SIM_NRC_RANGE))
        << "a segment over four address bytes";
    EXPECT_EQ(f.ask({0x23, 0xFF, 0xFF, 0xFF, 0xFE, 0x00, 0x04}),
              refused(0x23, ECUIO_SIM_NRC_RANGE))
        << "a read past the address space";

    ecuio_sim_kline_config boot = booted();
    boot.default_reads = true;
    Module b(boot);
    EXPECT_EQ(b.ask({0x23, 0x08, 0x00, 0x00, 0x04}),
              refused(0x23, ECUIO_SIM_KLINE_NRC_MODE))
        << "the bootloader reads only unlocked";

    for (const ecuio_sim_kline_shape bad :
         {ecuio_sim_kline_shape{1, 1, seg::none},
          ecuio_sim_kline_shape{5, 1, seg::none},
          ecuio_sim_kline_shape{3, 0, seg::none},
          ecuio_sim_kline_shape{3, 3, seg::none}}) {
        ecuio_sim_kline_config wrong;
        wrong.read = bad;
        ecuio_sim_kline k;
        EXPECT_FALSE(ecuio_sim_kline_arm(k, wrong))
            << int{bad.address_bytes} << "/" << int{bad.size_bytes};
    }
}

TEST(SimKlineServicesTest, CodesAreReadInEachFormAndClearedWhole)
{
    ecuio_sim_kline_config c;
    c.codes[0] = {0x0101, 0x2F, {1, 2, 3, 4}};
    c.codes[1] = {0x0420, 0x08, {5, 6, 7, 8}};
    c.code_count = 2;
    Module m(c);
    EXPECT_EQ(m.ask({0x18, 0x02, 0xFF, 0x00}),
              (Bytes{0x58, 1, 0x01, 0x01, 0x2F}));
    EXPECT_EQ(m.ask({0x18, 0xFF, 0xFF, 0x00}),
              (Bytes{0x58, 2, 0x01, 0x01, 0x2F, 0x04, 0x20, 0x08}));
    EXPECT_EQ(m.ask({0x13, 0xFF, 0x00}), (Bytes{0x53, 2, 0x01, 0x01, 0x04, 0x20}));
    EXPECT_EQ(m.ask({0x17, 0x04, 0x20}), (Bytes{0x57, 1, 0x04, 0x20, 0x08}));
    EXPECT_EQ(m.ask({0x17, 0x04, 0x21}), (Bytes{0x57, 0}));
    EXPECT_EQ(m.ask({0x17, 0x00, 0x00}), (Bytes{0x57, 0}))
        << "only the stored codes are looked at";
    EXPECT_EQ(m.ask({0x12, 0x01, 0x00}),
              (Bytes{0x52, 0x01, 0x04, 0x20, 5, 6, 7, 8}));

    struct Row {
        const char* name;
        Bytes request;
        uint8_t nrc;
    };
    const Row rows[] = {
        {"18, a group", {0x18, 0xFF, 0x00, 0x00}, ECUIO_SIM_NRC_RANGE},
        {"18, short", {0x18, 0xFF, 0xFF}, ECUIO_SIM_NRC_LENGTH},
        {"13, a group", {0x13, 0xFF, 0x01}, ECUIO_SIM_NRC_RANGE},
        {"13, short", {0x13, 0xFF}, ECUIO_SIM_NRC_LENGTH},
        {"17, short", {0x17, 0x04}, ECUIO_SIM_NRC_LENGTH},
        {"12, a frame past the codes", {0x12, 0x02, 0x00}, ECUIO_SIM_NRC_RANGE},
        {"12, an access", {0x12, 0x00, 0x01}, ECUIO_SIM_NRC_SUBFUNCTION},
        {"12, short", {0x12, 0x00}, ECUIO_SIM_NRC_LENGTH},
        {"14, a group", {0x14, 0x00, 0x00}, ECUIO_SIM_NRC_RANGE},
        {"14, long", {0x14, 0xFF, 0x00, 0x00}, ECUIO_SIM_NRC_LENGTH},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        EXPECT_EQ(m.ask(row.request), refused(row.request[0], row.nrc));
    }
    EXPECT_EQ(m.k.code_count, uint8_t{2});
    EXPECT_EQ(m.k.clears, 0u);

    EXPECT_EQ(m.ask({0x14, 0xFF, 0x00}), (Bytes{0x54, 0xFF, 0x00}));
    EXPECT_EQ(m.k.clears, 1u);
    EXPECT_EQ(m.ask({0x18, 0xFF, 0xFF, 0x00}), (Bytes{0x58, 0}));
    EXPECT_EQ(m.ask({0x13, 0xFF, 0x00}), (Bytes{0x53, 0}));
    EXPECT_EQ(m.ask({0x12, 0x00, 0x00}), refused(0x12, ECUIO_SIM_NRC_RANGE));

    Module boot(booted());
    EXPECT_EQ(boot.ask({0x18, 0xFF, 0xFF, 0x00}),
              refused(0x18, ECUIO_SIM_NRC_NOT_SUPPORTED));
    ecuio_sim_kline_config many;
    many.code_count = ECUIO_SIM_KLINE_CODES_MAX + 1;
    ecuio_sim_kline k;
    EXPECT_FALSE(ecuio_sim_kline_arm(k, many));
}

const Bytes kDefaultTiming = {
    0xC3, 0x02, ECUIO_SIM_KLINE_TIMING_DEFAULT[0],
    ECUIO_SIM_KLINE_TIMING_DEFAULT[1], ECUIO_SIM_KLINE_TIMING_DEFAULT[2],
    ECUIO_SIM_KLINE_TIMING_DEFAULT[3], ECUIO_SIM_KLINE_TIMING_DEFAULT[4]};

TEST(SimKlineServicesTest, TimingIsSetAsFiveBytesAndRefusedOutOfItsBounds)
{
    for (const bool boot : {false, true}) {
        SCOPED_TRACE(boot ? "the bootloader" : "the application");
        Module m(boot ? booted() : ecuio_sim_kline_config{});
        EXPECT_EQ(m.ask({0x83, 0x02}), kDefaultTiming);
        const Bytes set = {0x00, 0x01, 0x00, 0x08, 0x00};
        ASSERT_EQ(m.ask(cat({0x83, 0x03}, set)), (Bytes{0xC3, 0x03}));
        EXPECT_EQ(m.ask({0x83, 0x02}), cat({0xC3, 0x02}, set));
        EXPECT_EQ(m.ask({0x83, 0x01}), (Bytes{0xC3, 0x01}));
        EXPECT_EQ(m.ask({0x83, 0x02}), kDefaultTiming);

        struct Row {
            const char* name;
            Bytes request;
            uint8_t nrc;
        };
        const Row rows[] = {
            {"a P2max of 0", {0x83, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00},
             ECUIO_SIM_NRC_RANGE},
            {"a P2max past F0", {0x83, 0x03, 0x00, 0xF1, 0x00, 0x08, 0x00},
             ECUIO_SIM_NRC_RANGE},
            {"a P2min at its P2max", {0x83, 0x03, 0x32, 0x01, 0x00, 0x08, 0x00},
             ECUIO_SIM_NRC_RANGE},
            {"a P3max of 0", {0x83, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00},
             ECUIO_SIM_NRC_RANGE},
            {"four bytes", {0x83, 0x03, 0x00, 0x01, 0x00, 0x08},
             ECUIO_SIM_NRC_LENGTH},
            {"six bytes", {0x83, 0x03, 0x00, 0x01, 0x00, 0x08, 0x00, 0x00},
             ECUIO_SIM_NRC_LENGTH},
            {"a read with bytes", {0x83, 0x02, 0x00}, ECUIO_SIM_NRC_LENGTH},
            {"the limits", {0x83, 0x00}, ECUIO_SIM_NRC_SUBFUNCTION},
            {"no sub-function", {0x83}, ECUIO_SIM_NRC_LENGTH},
        };
        for (const Row& row : rows) {
            SCOPED_TRACE(row.name);
            EXPECT_EQ(m.ask(row.request), refused(0x83, row.nrc));
        }
        EXPECT_EQ(m.ask({0x83, 0x02}), kDefaultTiming);
        EXPECT_EQ(m.ask({0x83, 0x03, 0x31, 0x01, 0xFF, 0x01, 0xFF}),
                  (Bytes{0xC3, 0x03}))
            << "a P2min just under its P2max, the largest P3min";
        ASSERT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
        EXPECT_EQ(m.ask({0x83, 0x02}), kDefaultTiming)
            << "a session change restores the default";
    }
}

TEST(SimKlineServicesTest, EverySessionTakesARateByte)
{
    Module m;
    EXPECT_EQ(m.ask({0x10, 0x81, 0x02}), (Bytes{0x50, 0x81}));
    EXPECT_EQ(m.k.rate, uint8_t{2});
    EXPECT_EQ(m.ask({0x10, ECUIO_SIM_KLINE_DEVELOPMENT, 0x03}), kDevelopmentOn);
    EXPECT_TRUE(m.k.developing);
    EXPECT_EQ(m.k.rate, uint8_t{3});
    EXPECT_EQ(m.ask({0x10, 0x81, 0x09}), refused(0x10, ECUIO_SIM_NRC_RANGE));
    EXPECT_TRUE(m.k.developing) << "a refusal keeps the session";
    EXPECT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    EXPECT_EQ(m.k.rate, uint8_t{0});
    EXPECT_EQ(m.ask({0x10, 0x81, 0x06}), (Bytes{0x50, 0x81}));
    EXPECT_EQ(ecuio_sim_kline_baud(m.k.rate), ECUIO_SIM_KLINE_INIT_BAUD)
        << "the init rate has a byte of its own";
    EXPECT_EQ(m.ask({0x10, 0x81, 0x02, 0x00}),
              refused(0x10, ECUIO_SIM_NRC_LENGTH));
}
}
