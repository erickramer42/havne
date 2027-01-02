
#include "test_signals_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

std::vector<uint8_t> payload_of(size_t n, uint32_t seed)
{
    std::vector<uint8_t> p(n);
    uint32_t x = seed * 2654435761u + 1u;
    for (uint8_t& b : p) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        b = static_cast<uint8_t>(x >> 11);
    }
    return p;
}

uint64_t raw_le(const std::vector<uint8_t>& p, uint32_t start, uint32_t off,
                uint32_t bits)
{
    uint64_t raw = 0;
    for (uint32_t k = 0; k < bits; ++k) {
        const uint32_t at = start * 8u + off + k;
        raw |= static_cast<uint64_t>((p[at / 8u] >> (at % 8u)) & 1u) << k;
    }
    return raw;
}

uint64_t raw_run(const std::vector<uint8_t>& p, uint32_t start, uint32_t msb,
                 uint32_t bits)
{
    uint64_t raw = 0;
    for (uint32_t k = 0; k < bits; ++k) {
        const uint32_t at = start * 8u + (7u - msb) + k;
        raw = (raw << 1) | ((p[at / 8u] >> (7u - at % 8u)) & 1u);
    }
    return raw;
}

ecuio_signal_def_t def_of(uint8_t kind, uint8_t order, uint16_t start,
                          uint8_t bit_offset, uint8_t bits)
{
    ecuio_signal_def_t d = {};
    d.id = 1;
    d.kind = kind;
    d.byte_order = order;
    d.start_byte = start;
    d.bit_offset = bit_offset;
    d.bit_length = bits;
    d.scale = 1.0;
    return d;
}

int decode(const ecuio_signal_def_t& d, const std::vector<uint8_t>& p,
           double* v)
{
    return ecuio_decode_signal(&d, p.data(), static_cast<uint16_t>(p.size()),
                               v);
}

double signed_of(uint64_t raw, uint32_t bits)
{
    if (bits < 64 && (raw & (1ull << (bits - 1))) != 0) {
        raw |= ~0ull << bits;
    }
    int64_t s = 0;
    std::memcpy(&s, &raw, sizeof s);
    return static_cast<double>(s);
}

bool is_run_shape(uint32_t msb, uint32_t bits)
{
    return (7u - msb) + bits > 8u && !(msb == 7u && bits % 8u == 0u);
}

}

TEST(SignalsWideTest, EveryWidthAtEveryOffsetReadsItsBitsLittleEndian)
{
    for (uint32_t bits = 1; bits <= 64; ++bits) {
        for (uint32_t off = 0; off <= 7; ++off) {
            SCOPED_TRACE(testing::Message() << bits << " bits at " << off);
            const std::vector<uint8_t> p = payload_of(12, bits * 8 + off);
            const uint64_t raw = raw_le(p, 2, off, bits);
            ecuio_signal_def_t d =
                def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 2,
                       static_cast<uint8_t>(off), static_cast<uint8_t>(bits));
            ASSERT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
            double v = -1.0;
            ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
            EXPECT_EQ(v, static_cast<double>(raw));
            d.kind = ECUIO_VALUE_INT;
            ASSERT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
            ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
            EXPECT_EQ(v, signed_of(raw, bits));
        }
    }
}

TEST(SignalsWideTest, AWideValueIsTheNearestDoubleThenScaled)
{
    const std::vector<uint8_t> ones(8, 0xFF);
    ecuio_signal_def_t d = def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 0, 0, 64);
    double v = 0.0;
    ASSERT_EQ(decode(d, ones, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, 18446744073709551616.0) << "2^64 - 1 is the nearest double 2^64";
    d.kind = ECUIO_VALUE_INT;
    ASSERT_EQ(decode(d, ones, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, -1.0) << "all ones, signed 64";
    std::vector<uint8_t> low(8, 0);
    low[7] = 0x80;
    ASSERT_EQ(decode(d, low, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, -9223372036854775808.0);
    low[7] = 0x7F;
    std::fill(low.begin(), low.begin() + 7, 0xFF);
    ASSERT_EQ(decode(d, low, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, 9223372036854775808.0) << "2^63 - 1 rounds to 2^63";

    std::vector<uint8_t> p = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x1F, 0x00};
    d = def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 0, 0, 56);
    ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, 9007199254740991.0);
    p = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00};
    ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, 9007199254740992.0);
    p[0] = 0x01;
    ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, 9007199254740992.0) << "2^53 + 1 is the nearest even double";

    d = def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 0, 0, 48);
    d.scale = 0.001;
    d.offset = 5.0;
    p = {0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00};
    ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
    EXPECT_NEAR(v, 1099511627.777 + 5.0, 1e-6) << "2^40 + 1, scaled and offset";
}

TEST(SignalsWideTest, BigEndianReadsFiveToEightWholeBytes)
{
    for (uint32_t n = 1; n <= 8; ++n) {
        SCOPED_TRACE(n);
        const std::vector<uint8_t> p = payload_of(12, n);
        uint64_t want = 0;
        for (uint32_t i = 0; i < n; ++i) {
            want = (want << 8) | p[3 + i];
        }
        ecuio_signal_def_t d = def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3,
                                      0, static_cast<uint8_t>(8 * n));
        ASSERT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
        double v = 0.0;
        ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
        EXPECT_EQ(v, static_cast<double>(want));
        d.kind = ECUIO_VALUE_INT;
        ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
        EXPECT_EQ(v, signed_of(want, 8 * n));
    }
}

TEST(SignalsWideTest, ABitRunReadsFromItsTopBitDown)
{
    uint32_t shapes = 0;
    for (uint32_t msb = 0; msb <= 7; ++msb) {
        for (uint32_t bits = 1; bits <= 64; ++bits) {
            SCOPED_TRACE(testing::Message() << bits << " bits from msb " << msb);
            const std::vector<uint8_t> p = payload_of(14, msb * 64 + bits);
            ecuio_signal_def_t d =
                def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 2,
                       static_cast<uint8_t>(msb), static_cast<uint8_t>(bits));
            double v = -1.0;
            if (!is_run_shape(msb, bits)) {
                EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BIT_RUN);
                EXPECT_EQ(decode(d, p, &v), ECUIO_DECODE_ERR_BAD_PARAMS);
                EXPECT_EQ(v, -1.0) << "written only on success";
                continue;
            }
            ++shapes;
            ASSERT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
            const uint64_t raw = raw_run(p, 2, msb, bits);
            ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
            EXPECT_EQ(v, static_cast<double>(raw));
            d.kind = ECUIO_VALUE_INT;
            ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
            EXPECT_EQ(v, signed_of(raw, bits));
        }
    }
    EXPECT_GT(shapes, 400u);
}

TEST(SignalsWideTest, ARunsTorqueExampleIsFourBitsOfOneByteAndAllOfTheNext)
{
    const std::vector<uint8_t> p = {0x00, 0xF5, 0xA3, 0x00};
    ecuio_signal_def_t d =
        def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 1, 3, 12);
    ASSERT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
    double v = 0.0;
    ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, 1443.0) << "0x5A3";
    d.bit_offset = 0;
    EXPECT_EQ(decode(d, std::vector<uint8_t>(p.begin(), p.begin() + 3), &v),
              ECUIO_DECODE_ERR_PAST_PAYLOAD)
        << "msb 0 and 12 bits span 3 bytes, not 2";
    ASSERT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
    EXPECT_EQ(v, 3352.0) << "bit 0 of byte 1, byte 2, the top 3 bits of byte 3";
}

TEST(SignalsWideTest, TheBoundsAreWhereTheFieldEnds)
{
    const std::vector<uint8_t> p = payload_of(16, 7);
    for (uint32_t msb = 0; msb <= 7; ++msb) {
        for (uint32_t bits : {9u, 12u, 17u, 33u, 64u}) {
            if (!is_run_shape(msb, bits)) {
                continue;
            }
            SCOPED_TRACE(testing::Message() << bits << " from msb " << msb);
            const uint32_t span = (7u - msb) + bits;
            const uint32_t bytes = (span + 7u) / 8u;
            ecuio_signal_def_t d =
                def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 4,
                       static_cast<uint8_t>(msb), static_cast<uint8_t>(bits));
            double v = 0.0;
            EXPECT_EQ(ecuio_decode_signal(&d, p.data(),
                                          static_cast<uint16_t>(4 + bytes), &v),
                      ECUIO_DECODE_OK);
            EXPECT_EQ(ecuio_decode_signal(&d, p.data(),
                                          static_cast<uint16_t>(3 + bytes), &v),
                      ECUIO_DECODE_ERR_PAST_PAYLOAD);
        }
    }
    ecuio_signal_def_t le = def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 4, 7, 64);
    double v = 0.0;
    EXPECT_EQ(ecuio_decode_signal(&le, p.data(), 4 + 9, &v), ECUIO_DECODE_OK)
        << "64 bits from bit 7 span 9 bytes";
    EXPECT_EQ(ecuio_decode_signal(&le, p.data(), 4 + 8, &v),
              ECUIO_DECODE_ERR_PAST_PAYLOAD);
}

TEST(SignalsWideTest, WhatOnlyANumberOfSomeWidthTakesIsRefused)
{
    const std::vector<uint8_t> p = payload_of(16, 3);
    double v = 0.0;
    {
        SCOPED_TRACE("an enum stops at 32 bits");
        ecuio_signal_def_t d = def_of(ECUIO_VALUE_ENUM, ECUIO_BYTE_ORDER_LE, 0, 0, 32);
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
        EXPECT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
        d.bit_length = 33;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BIT_LENGTH);
        EXPECT_EQ(decode(d, p, &v), ECUIO_DECODE_ERR_BAD_PARAMS);
        double lo = 0.0;
        double hi = 0.0;
        EXPECT_EQ(ecuio_def_range(&d, &lo, &hi), ECUIO_DECODE_ERR_BAD_PARAMS);
        d.byte_order = ECUIO_BYTE_ORDER_BE_BITS;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BIT_LENGTH);
        d.bit_length = 32;
        d.bit_offset = 5;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK)
            << "a 32-bit enum is a run too";
        EXPECT_EQ(decode(d, p, &v), ECUIO_DECODE_OK);
        EXPECT_EQ(v, static_cast<double>(raw_run(p, 0, 5, 32)));
    }
    {
        SCOPED_TRACE("65 bits are no number");
        for (uint8_t kind : {ECUIO_VALUE_UINT, ECUIO_VALUE_INT}) {
            ecuio_signal_def_t d = def_of(kind, ECUIO_BYTE_ORDER_LE, 0, 0, 65);
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BIT_LENGTH);
            EXPECT_EQ(decode(d, p, &v), ECUIO_DECODE_ERR_BAD_PARAMS);
        }
    }
    {
        SCOPED_TRACE("a FLOAT is binary32 in either whole-byte order, no run");
        ecuio_signal_def_t d = def_of(ECUIO_VALUE_FLOAT, ECUIO_BYTE_ORDER_LE, 0, 0, 64);
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BIT_LENGTH);
        d.bit_length = 32;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
        d.byte_order = ECUIO_BYTE_ORDER_BE_BITS;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BYTE_ORDER);
        EXPECT_EQ(decode(d, p, &v), ECUIO_DECODE_ERR_UNSUPPORTED);
        d.bit_offset = 3;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BYTE_ORDER);
        EXPECT_EQ(decode(d, p, &v), ECUIO_DECODE_ERR_UNSUPPORTED);
    }
    {
        SCOPED_TRACE("text and hex take no run");
        char out[64];
        for (uint8_t kind : {ECUIO_VALUE_TEXT, ECUIO_VALUE_HEX}) {
            ecuio_signal_def_t d = def_of(kind, ECUIO_BYTE_ORDER_LE, 0, 0, 0);
            d.byte_length = 4;
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
            EXPECT_EQ(ecuio_decode_text(&d, p.data(), 16, out, sizeof out),
                      ECUIO_DECODE_OK);
            d.byte_order = ECUIO_BYTE_ORDER_BE_BITS;
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BYTE_ORDER);
            EXPECT_EQ(ecuio_decode_text(&d, p.data(), 16, out, sizeof out),
                      ECUIO_DECODE_ERR_UNSUPPORTED);
        }
    }
    {
        SCOPED_TRACE("a computed def reads no run");
        ecuio_signal_def_t d = {};
        d.kind = ECUIO_VALUE_UINT;
        d.flags = ECUIO_DEF_FLAG_COMPUTED;
        d.scale = 1.0;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
        d.byte_order = ECUIO_BYTE_ORDER_BE_BITS;
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_COMPUTED);
    }
}

TEST(SignalsWideTest, ARunInOneByteOrOfWholeBytesIsWrittenAsTheOtherOrders)
{
    struct Row {
        uint8_t msb;
        uint8_t bits;
        const char* why;
    };
    const Row rows[] = {
        {7, 8, "a whole byte"},   {7, 16, "two whole bytes"},
        {7, 64, "eight whole bytes"}, {3, 4, "inside a byte"},
        {0, 1, "one bit"},        {7, 1, "the top bit"},
        {5, 6, "a byte's top bits to its bottom"},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.why);
        const ecuio_signal_def_t d =
            def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 0, r.msb, r.bits);
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BIT_RUN);
        double lo = 0.0;
        double hi = 0.0;
        EXPECT_EQ(ecuio_def_range(&d, &lo, &hi), ECUIO_DECODE_ERR_BAD_PARAMS);
    }
    for (const Row& r : {Row{7, 9, ""}, Row{6, 8, ""}, Row{0, 2, ""},
                         Row{4, 6, ""}}) {
        const ecuio_signal_def_t d =
            def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 0, r.msb, r.bits);
        EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK)
            << int(r.msb) << "/" << int(r.bits);
    }
    ecuio_signal_def_t d =
        def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 0, 8, 12);
    EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_BIT_OFFSET)
        << "a top bit is a bit of the byte";
}

TEST(SignalsWideTest, TheRangeOfAWideFieldIsTheNearestDoubles)
{
    double lo = 0.0;
    double hi = 0.0;
    ecuio_signal_def_t d = def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 0, 0, 64);
    ASSERT_EQ(ecuio_def_range(&d, &lo, &hi), ECUIO_DECODE_OK);
    EXPECT_EQ(lo, 0.0);
    EXPECT_EQ(hi, 18446744073709551616.0);
    d.kind = ECUIO_VALUE_INT;
    ASSERT_EQ(ecuio_def_range(&d, &lo, &hi), ECUIO_DECODE_OK);
    EXPECT_EQ(lo, -9223372036854775808.0);
    EXPECT_EQ(hi, 9223372036854775808.0);
    d = def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 0, 3, 48);
    d.scale = 0.001;
    ASSERT_EQ(ecuio_def_range(&d, &lo, &hi), ECUIO_DECODE_OK);
    EXPECT_EQ(hi, 281474976710655.0 * 0.001);
    d = def_of(ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_BE_BITS, 0, 4, 12);
    d.scale = -0.5;
    ASSERT_EQ(ecuio_def_range(&d, &lo, &hi), ECUIO_DECODE_OK);
    EXPECT_EQ(lo, 2047.0 * -0.5);
    EXPECT_EQ(hi, -2048.0 * -0.5);
    d.kind = ECUIO_VALUE_FLOAT;
    d.bit_length = 32;
    d.bit_offset = 0;
    d.byte_order = ECUIO_BYTE_ORDER_LE;
    EXPECT_EQ(ecuio_def_range(&d, &lo, &hi), ECUIO_DECODE_ERR_UNSUPPORTED);
}

TEST(SignalsWideTest, ARunsAddressKeyIsItsOwn)
{
    ecuio_signal_def_t run =
        def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 3, 3, 12);
    run.message_id = 0x7E8;
    ecuio_signal_def_t le = run;
    le.byte_order = ECUIO_BYTE_ORDER_LE;
    ecuio_signal_key_t a = {};
    ecuio_signal_key_t b = {};
    ASSERT_EQ(ecuio_signal_address_key(&run, &a), ECUIO_OK);
    ASSERT_EQ(ecuio_signal_address_key(&le, &b), ECUIO_OK);
    EXPECT_STREQ(a.text, "7E8::3.3:b12");
    EXPECT_STREQ(b.text, "7E8::3.3:12");

    ecuio_signal_def_t longest =
        def_of(ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 65535, 7, 64);
    longest.message_id = 0xFFFFFFFF;
    longest.mux_length = 3;
    longest.mux_key = 0xFFFFFF;
    longest.mux_offset = 255;
    EXPECT_EQ(ecuio_signal_address_key(&longest, &a), ECUIO_OK);
    EXPECT_STREQ(a.text, "FFFFFFFF:FFFFFF@255:65535.7:b64");
    EXPECT_EQ(strlen(a.text), size_t{ECUIO_SIGNAL_KEY_MAX});
}
