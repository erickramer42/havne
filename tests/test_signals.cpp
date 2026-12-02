// File/layer: tests/test_signals.cpp | GTest, core signal tests, C++17, Qt-free
// Testing: UNIT: SignalDecodeTest, SignalsTest (test_signals)

#include "test_signals_support.h"

TEST_F(SignalDecodeTest, NullPointerReturnsError) {
    ecuio_signal_def_t signal = {};
    uint8_t frame[8] = {0x00};
    double value = 0.0;
    
    EXPECT_EQ(ecuio_decode_signal(nullptr, frame, 8, &value), 1);
    EXPECT_EQ(ecuio_decode_signal(&signal, nullptr, 8, &value), 1);
    EXPECT_EQ(ecuio_decode_signal(&signal, frame, 8, nullptr), 1);
}

TEST_F(SignalDecodeTest, ValidateSignal_NameUnitDecimals)
{
    ecuio_signal_def_t signal = {};
    signal.kind = ECUIO_VALUE_UINT;
    signal.bit_length = 8;
    /* Fill ALL 32 bytes with non-null chars: no room for terminator */
    /* Intentional: tests validator's handling of unterminated strings */
    for (size_t i = 0; i < sizeof(signal.name); ++i) {
        signal.name[i] = 'A';
    }

    EXPECT_EQ(ecuio_validate_signal(&signal), ECUIO_VALIDATE_ERR_NAME);

    /* The unit the same way, and at most 3 decimal places */
    signal.name[sizeof(signal.name) - 1] = '\0';
    memset(signal.unit, 'u', sizeof(signal.unit));
    EXPECT_EQ(ecuio_validate_signal(&signal), ECUIO_VALIDATE_ERR_UNIT);
    signal.unit[sizeof(signal.unit) - 1] = '\0';
    signal.decimal_places = 4;
    EXPECT_EQ(ecuio_validate_signal(&signal), ECUIO_VALIDATE_ERR_DECIMALS);
}

TEST_F(SignalDecodeTest, ThreeByteMuxKeyGatesAndDecodes)
{
    /* A 62 <DID> response: the service echo and a 2-byte identifier,
     * one key, first byte most significant. Every key byte counts. */
    ecuio_signal_def_t signal = {};
    signal.kind = ECUIO_VALUE_UINT;
    signal.byte_order = ECUIO_BYTE_ORDER_BE;
    signal.start_byte = 3;
    signal.bit_length = 16;
    signal.scale = 1.0;
    signal.message_id = 0x7E8u;
    signal.mux_offset = 0;
    signal.mux_length = 3;
    signal.mux_key = 0x621234u;
    ASSERT_EQ(ecuio_validate_signal(&signal), ECUIO_VALIDATE_OK);

    ecuio_frame_t f = {};
    f.arbitration_id = 0x7E8u;
    f.data_length = 5;
    const uint8_t wire[5] = {0x62, 0x12, 0x34, 0x01, 0x02};
    std::memcpy(f.data, wire, sizeof wire);
    double value = 0.0;
    EXPECT_EQ(ecuio_def_applies_to_frame(&signal, &f), 1);
    ASSERT_EQ(ecuio_decode_signal(&signal, f.data, f.data_length, &value), 0);
    EXPECT_EQ(value, 258.0);

    for (int i = 0; i < 3; ++i) {
        ecuio_frame_t g = f;
        g.data[i] ^= 0x01;
        EXPECT_EQ(ecuio_def_applies_to_frame(&signal, &g), 0) << "key byte " << i;
        EXPECT_EQ(ecuio_decode_signal(&signal, g.data, g.data_length, &value), 5)
            << "key byte " << i;
    }

    /* A fourth key byte is past the limit: the gate never applies the
     * def and decode refuses it as a bad parameter. */
    signal.mux_length = 4;
    signal.mux_key = 0x62123401u;
    EXPECT_EQ(ecuio_def_applies_to_frame(&signal, &f), 0);
    EXPECT_EQ(ecuio_decode_signal(&signal, f.data, f.data_length, &value), 3);

    /* A key running past the payload is past the payload, as a value
     * would be, even when the value fits. */
    signal.mux_length = 3;
    signal.mux_key = 0x621234u;
    signal.mux_offset = 3;
    EXPECT_EQ(ecuio_decode_signal(&signal, f.data, f.data_length, &value),
              ECUIO_DECODE_ERR_PAST_PAYLOAD);

    /* The gate reads a data_length past data[] as the whole of it. */
    signal.mux_offset = 0;
    f.data_length = static_cast<uint16_t>(ECUIO_FRAME_DATA_MAX + 1u);
    EXPECT_EQ(ecuio_def_applies_to_frame(&signal, &f), 1);
}

TEST(SignalsTest, SignalDefLayoutIsPinned)
{
    /* ABI pin, matching the static asserts in signals.h. No padding:
     *   id=0, reserved0=2, message_id=4, mux_offset=8, mux_length=9,
     *   mux_reserved=10, mux_key=12, kind=16, byte_order=17,
     *   start_byte=18, bit_offset=20, bit_length=21,
     *   byte_length=22, scale=24, offset=32, name=40, unit=72,
     *   decimal_places=88, plot_rank=89, group=90, display_reserved=91,
     *   flags=92, reserved=96  =>  sizeof == 120.
     * If this fires, a field moved: bump ECUIO_SIGNAL_SET_LAYOUT. */
    EXPECT_EQ(sizeof(ecuio_signal_def_t), 120u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, reserved0), 2u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, message_id), 4u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, mux_offset), 8u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, mux_key), 12u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, kind), 16u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, byte_order), 17u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, start_byte), 18u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, bit_offset), 20u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, byte_length), 22u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, scale), 24u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, offset), 32u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, name), 40u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, unit), 72u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, decimal_places), 88u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, plot_rank), 89u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, group), 90u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, display_reserved), 91u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, flags), 92u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, quantity_reserved), 96u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, table_first), 100u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, table_count), 102u);
    EXPECT_EQ(offsetof(ecuio_signal_def_t, reserved), 104u);

    /* Core reads layout_version before it knows anything else about a
     * set. 5, so a set that carries an earlier layout's number there is
     * refused: layout 4's channels are 8 bytes each, layout 5's 16. */
    EXPECT_EQ(offsetof(ecuio_signal_set_t, layout_version), 0u);
    EXPECT_EQ(ECUIO_SIGNAL_SET_LAYOUT, 5u);
    EXPECT_EQ(sizeof(ecuio_channel_decl_t), 16u);
    EXPECT_EQ(offsetof(ecuio_channel_decl_t, tx_id), 4u);
    EXPECT_EQ(offsetof(ecuio_channel_decl_t, flags), 8u);
    EXPECT_EQ(offsetof(ecuio_channel_decl_t, session), 12u);
    EXPECT_EQ(offsetof(ecuio_channel_decl_t, reserved), 13u);
    EXPECT_EQ(offsetof(ecuio_signal_set_t, enum_count), 2 * sizeof(void*) + 16);
    EXPECT_EQ(offsetof(ecuio_signal_set_t, computed), 3 * sizeof(void*) + 24);
    EXPECT_EQ(sizeof(ecuio_signal_set_t), 4 * sizeof(void*) + 40);
}

TEST(SignalsTest, DisplayConvertMapsEachMetricUnitToImperial)
{
    {
        SCOPED_TRACE("display convert maps each metric unit to imperial");
        struct Case {
            const char* from;
            uint8_t dp;
            double in;
            const char* to;
            double out;
            uint8_t out_dp;
        };
        const Case kCases[] = {
            {"km/h", 0, 100.0, "mph", 62.1371192237334, 0},
            {"\xC2\xB0"
             "C",
             0, 100.0,
             "\xC2\xB0"
             "F",
             212.0, 0},
            {"\xC2\xB0"
             "C",
             0, -40.0,
             "\xC2\xB0"
             "F",
             -40.0, 0},
            {"kPa", 0, 101.325, "psi", 14.6959487755134, 1},
            {"kPa", 0, 100.0, "psi", 14.5037737730209, 1},
            {"bar", 0, 1.0, "psi", 14.5037737730209, 0},
            {"bar", 2, 2.4, "psi", 34.80905705525016, 2},
            {"g/s", 1, 100.0, "lb/min", 13.2277357312033, 2},
            {"g/s", 3, 1.0, "lb/min", 0.132277357312033, 3},
            {"km", 1, 402.336 / 1000.0, "mi", 0.25, 1},
            {"Pa", 0, 249.08891, "inH2O", 1.0, 2},
            {"Pa", 2, -8192.0, "inH2O", -32.8878551839180, 3},
            {"L/h", 2, 3.785411784, "gal/h", 1.0, 3},
            {"N\xC2\xB7m", 0, 1.3558179483314004,
             "lb\xC2\xB7"
             "ft",
             1.0, 0},
        };
        for (const Case& c : kCases) {
            ecuio_display_value_t out;
            std::memset(&out, 0xAB, sizeof out);
            ASSERT_EQ(ecuio_display_convert(c.from, c.dp, c.in,
                                            ECUIO_UNITS_IMPERIAL, &out),
                      ECUIO_DISPLAY_OK)
                << c.from;
            EXPECT_NEAR(out.value, c.out, 1e-9) << c.from;
            EXPECT_STREQ(out.unit, c.to) << c.from;
            EXPECT_EQ(out.decimal_places, c.out_dp) << c.from;
            EXPECT_EQ(out.converted, 1) << c.from;
            for (uint8_t r : out.reserved) {
                EXPECT_EQ(r, 0) << c.from;
            }
        }
    }
    {
        SCOPED_TRACE("display convert passes other units and metric through");
        const char* const kOthers[] = {"RPM", "%",    "V",   "\xCE\xBB",
                                       "",    "km/l", "degC"};
        for (const char* unit : kOthers) {
            ecuio_display_value_t out;
            ASSERT_EQ(ecuio_display_convert(unit, 2, 12.5, ECUIO_UNITS_IMPERIAL,
                                            &out),
                      ECUIO_DISPLAY_OK)
                << unit;
            EXPECT_EQ(out.value, 12.5) << unit;
            EXPECT_STREQ(out.unit, unit);
            EXPECT_EQ(out.decimal_places, 2) << unit;
            EXPECT_EQ(out.converted, 0) << unit;
        }
        ecuio_display_value_t out;
        ASSERT_EQ(
            ecuio_display_convert("km/h", 0, 100.0, ECUIO_UNITS_METRIC, &out),
            ECUIO_DISPLAY_OK);
        EXPECT_EQ(out.value, 100.0);
        EXPECT_STREQ(out.unit, "km/h");
        EXPECT_EQ(out.converted, 0);

        ASSERT_EQ(ecuio_display_convert("a-unit-far-too-long", 0, 1.0,
                                        ECUIO_UNITS_METRIC, &out),
                  ECUIO_DISPLAY_OK);
        EXPECT_EQ(std::strlen(out.unit), sizeof out.unit - 1);
    }
    {
        SCOPED_TRACE("display convert refuses null and unknown systems");
        ecuio_display_value_t out;
        std::memset(&out, 0x5A, sizeof out);
        const ecuio_display_value_t before = out;
        EXPECT_EQ(
            ecuio_display_convert(nullptr, 0, 1.0, ECUIO_UNITS_IMPERIAL, &out),
            ECUIO_DISPLAY_ERR_NULL);
        EXPECT_EQ(ecuio_display_convert("km/h", 0, 1.0, ECUIO_UNITS_IMPERIAL,
                                        nullptr),
                  ECUIO_DISPLAY_ERR_NULL);
        EXPECT_EQ(ecuio_display_convert("km/h", 0, 1.0, 2u, &out),
                  ECUIO_DISPLAY_ERR_UNITS);
        EXPECT_EQ(std::memcmp(&out, &before, sizeof out), 0)
            << "out written on failure";
    }
}

TEST(SignalsTest, MockAndObd2ShareDisplayNamesAndUnits)
{
    {
        SCOPED_TRACE("mock and obd2 share display names and units");
        const char* const kShared[] = {"RPM",
                                       "Vehicle Speed",
                                       "Coolant Temp",
                                       "Engine Oil Temp",
                                       "Intake Air Temp",
                                       "MAF",
                                       "Throttle Position",
                                       "Engine Load",
                                       "Intake Manifold Pressure",
                                       "Barometric Pressure",
                                       "Battery Voltage"};
        auto find = [](const ecuio_signal_set_t* set,
                       const char* name) -> const ecuio_signal_def_t* {
            for (uint32_t i = 0; i < set->count; ++i) {
                if (std::strcmp(set->defs[i].name, name) == 0)
                    return &set->defs[i];
            }
            return nullptr;
        };
        const ecuio_signal_set_t* mock = ecuio_mock_signal_set();
        const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();

        for (const char* name : kShared) {
            const ecuio_signal_def_t* m = find(mock, name);
            const ecuio_signal_def_t* o = find(obd2, name);
            ASSERT_NE(m, nullptr) << "mock set lacks '" << name << "'";
            ASSERT_NE(o, nullptr) << "obd2 set lacks '" << name << "'";
            EXPECT_STREQ(m->unit, o->unit) << name;
            EXPECT_EQ(m->decimal_places, o->decimal_places) << name;
        }
        for (const ecuio_signal_set_t* set : {mock, obd2}) {
            for (uint32_t i = 0; i < set->count; ++i) {
                EXPECT_STRNE(set->defs[i].unit, "degC") << set->defs[i].name;
            }
        }
        EXPECT_STREQ(find(mock, "Coolant Temp")->unit, "\xC2\xB0"
                                                       "C");
    }
    {
        SCOPED_TRACE("each group has a name");
        const struct {
            uint32_t code;
            const char* name;
        } groups[] = {
            {ECUIO_SIGNAL_GROUP_OTHER, "Other"},
            {ECUIO_SIGNAL_GROUP_ENGINE, "Engine"},
            {ECUIO_SIGNAL_GROUP_AIR, "Air"},
            {ECUIO_SIGNAL_GROUP_FUEL, "Fuel"},
            {ECUIO_SIGNAL_GROUP_OXYGEN, "Oxygen sensors"},
            {ECUIO_SIGNAL_GROUP_EMISSIONS, "Emissions"},
            {ECUIO_SIGNAL_GROUP_VEHICLE, "Vehicle"},
            {ECUIO_SIGNAL_GROUP_ELECTRICAL, "Electrical"},
            {ECUIO_SIGNAL_GROUP_DIAGNOSTICS, "Diagnostics"},
        };
        uint32_t next = 0;
        for (const auto& g : groups) {
            EXPECT_EQ(g.code, next++) << g.name << ": the codes run unbroken";
            EXPECT_STREQ(ecuio_signal_group_name(g.code), g.name);
        }
        EXPECT_STREQ(ecuio_signal_group_name(next), "");
        EXPECT_STREQ(ecuio_signal_group_name(255), "");
        EXPECT_STREQ(ecuio_signal_group_name(UINT32_MAX), "");
    }
}

TEST(SignalsTest, ValidatorAcceptsExactlyWhatTheDecoderDecodes)
{
    {
        SCOPED_TRACE("validator refuses a name or unit a formula would start");
        ecuio_signal_def_t signal = {};
        signal.kind = ECUIO_VALUE_UINT;
        signal.bit_length = 8;
        const char* name_ok = "Boost (-1 to +2)";
        memcpy(signal.name, name_ok, strlen(name_ok) + 1);
        memcpy(signal.unit, "km/h", 5);
        EXPECT_EQ(ecuio_validate_signal(&signal), ECUIO_VALIDATE_OK);

        const char leads[] = {'=', '+', '-', '@', '\t', '\r'};
        for (char c : leads) {
            SCOPED_TRACE(static_cast<int>(c));
            ecuio_signal_def_t d = signal;
            d.name[0] = c;
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_FORMULA);
            d = signal;
            d.unit[0] = c;
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_FORMULA);
        }

        signal.name[0] = '\0';
        signal.unit[0] = '\0';
        EXPECT_EQ(ecuio_validate_signal(&signal), ECUIO_VALIDATE_OK);
        signal.decimal_places = 3;
        EXPECT_EQ(ecuio_validate_signal(&signal), ECUIO_VALIDATE_OK);

        EXPECT_EQ(ecuio_validate_signal(nullptr), ECUIO_VALIDATE_ERR_NULL);
    }
    {
        SCOPED_TRACE("validator bounds mux keys to three bytes");
        const struct {
            uint8_t length;
            uint32_t widest;
        } kLengths[] = {{1, 0xFFu}, {2, 0xFFFFu}, {3, 0xFFFFFFu}};
        for (const auto& l : kLengths) {
            ecuio_signal_def_t d = four_byte_def(ECUIO_VALUE_UINT);
            d.mux_length = l.length;
            d.mux_key = l.widest;
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK)
                << int(l.length);
            d.mux_key = l.widest + 1u;
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_MUX_KEY)
                << int(l.length);
            d.mux_key = 0;
            d.mux_offset = 255;
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK)
                << int(l.length);
        }
        for (int length : {4, 5, 255}) {
            ecuio_signal_def_t d = four_byte_def(ECUIO_VALUE_UINT);
            d.mux_length = static_cast<uint8_t>(length);
            EXPECT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_ERR_MUX_LENGTH)
                << length;
        }

        const uint8_t payload[4] = {0x62, 0x12, 0x34, 0x56};
        for (uint8_t length = 0; length <= 4; ++length) {
            ecuio_signal_def_t d = four_byte_def(ECUIO_VALUE_UINT);
            d.mux_length = length;
            for (uint8_t i = 0; i < length; ++i) {
                d.mux_key = (d.mux_key << 8) | payload[i];
            }
            double v = 0.0;
            const bool valid = ecuio_validate_signal(&d) == ECUIO_VALIDATE_OK;
            const bool decodes =
                ecuio_decode_signal(&d, payload, sizeof payload, &v) ==
                ECUIO_DECODE_OK;
            EXPECT_EQ(valid, decodes) << int(length);
            EXPECT_EQ(valid, length <= 3) << int(length);
        }
    }
    {
        SCOPED_TRACE("validator refuses every nonzero reserved byte");
        struct Room {
            size_t offset;
            size_t size;
            const char* name;
        };
#define ROOM(field)                                                            \
    {                                                                          \
        offsetof(ecuio_signal_def_t, field),                                   \
            sizeof(ecuio_signal_def_t::field), #field                          \
    }
        const Room rooms[] = {
            ROOM(reserved0),   ROOM(mux_reserved),      ROOM(display_reserved),
            ROOM(flags),       ROOM(quantity_reserved), ROOM(table_first),
            ROOM(table_count), ROOM(reserved),
        };
#undef ROOM
        const ecuio_signal_def_t good = four_byte_def(ECUIO_VALUE_UINT);
        ASSERT_EQ(ecuio_validate_signal(&good), ECUIO_VALIDATE_OK);
        size_t checked = 0;
        for (const Room& room : rooms) {
            for (size_t i = 0; i < room.size; ++i) {
                ecuio_signal_def_t d = good;
                reinterpret_cast<unsigned char*>(&d)[room.offset + i] = 0x02;
                EXPECT_EQ(ecuio_validate_signal(&d),
                          ECUIO_VALIDATE_ERR_RESERVED)
                    << room.name << " byte " << i << " (offset "
                    << room.offset + i << ")";
                ++checked;
            }
        }
        EXPECT_EQ(checked, 33u);

        ecuio_signal_def_t ranked = good;
        for (unsigned rank : {1u, 10u, 255u}) {
            ranked.plot_rank = static_cast<uint8_t>(rank);
            EXPECT_EQ(ecuio_validate_signal(&ranked), ECUIO_VALIDATE_OK)
                << rank;
            ranked.group = static_cast<uint8_t>(rank);
            EXPECT_EQ(ecuio_validate_signal(&ranked), ECUIO_VALIDATE_OK)
                << rank;
        }
    }
    {
        SCOPED_TRACE("validator accepts exactly what the decoder decodes");
        const uint8_t payload[8] = {0x01, 0x02, 0x03, 0x04,
                                    0x05, 0x06, 0x07, 0x08};
        const int kinds[] = {0, 1, 2, 3, 4, 5, 6, 255};
        const int orders[] = {0, 1, 2};
        const uint8_t lengths[] = {0, 1, 7, 8, 12, 16, 24, 32, 33};
        for (int k : kinds) {
            for (int order : orders) {
                for (uint8_t len : lengths) {
                    for (int off : {0, 1, 7, 8}) {
                        ecuio_signal_def_t d = four_byte_def(k, order);
                        d.bit_length = len;
                        d.bit_offset = static_cast<uint8_t>(off);
                        const bool valid =
                            ecuio_validate_signal(&d) == ECUIO_VALIDATE_OK;
                        double v = 0.0;
                        char t[64];
                        const bool decodes =
                            ecuio_decode_signal(&d, payload, sizeof payload,
                                                &v) == ECUIO_DECODE_OK ||
                            ecuio_decode_text(&d, payload, sizeof payload, t,
                                              sizeof t) == ECUIO_DECODE_OK;
                        EXPECT_EQ(valid, decodes)
                            << "kind " << k << " order " << order << " len "
                            << int(len) << " off " << off;
                    }
                }
            }
        }
    }
}

/* Each value exactly. 2^24 + 1 is the first integer a float can't hold (a
 * float result reads 16,777,216). A payload and a start_byte past byte 255
 * are 16 bits: narrowed to 8, 300 is 44, which holds 0xEE here. pi as
 * binary32 is 0x40490FDB in either order. A big-endian int sign-extends */
TEST_F(SignalDecodeTest, EachNumberDecodesExactly)
{
    struct Row {
        const char* why;
        uint8_t kind;
        uint8_t order;
        uint16_t start_byte;
        uint8_t bit_length;
        double scale;
        size_t size;
        std::vector<std::pair<size_t, uint8_t>> bytes;
        uint16_t length;
        int status;
        double value;
    };
    const uint32_t pi_bits = 0x40490FDBu;
    float pi = 0.0f;
    std::memcpy(&pi, &pi_bits, sizeof pi);
    const std::vector<std::pair<size_t, uint8_t>> past_255 = {
        {44, 0xEE}, {45, 0xEE}, {300, 0x12}, {301, 0x34}};
    const Row rows[] = {
        {"uint32",
         ECUIO_VALUE_UINT,
         ECUIO_BYTE_ORDER_LE,
         0,
         32,
         1.0,
         4,
         {{0, 0x01}, {3, 0x01}},
         4,
         0,
         16777217.0},
        {"payload past 255",
         ECUIO_VALUE_UINT,
         ECUIO_BYTE_ORDER_LE,
         250,
         8,
         1.0,
         300,
         {{250, 0x2A}},
         300,
         0,
         42.0},
        {"start past 255 LE", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 300, 16,
         1.0, 320, past_255, 320, 0, 13330.0},
        {"start past 255 BE", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 300, 16,
         1.0, 320, past_255, 320, 0, 4660.0},
        {"start past 255, short", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 300,
         16, 1.0, 320, past_255, 301, 2, 0.0},
        {"float LE",
         ECUIO_VALUE_FLOAT,
         ECUIO_BYTE_ORDER_LE,
         0,
         32,
         1.0,
         4,
         {{0, 0xDB}, {1, 0x0F}, {2, 0x49}, {3, 0x40}},
         4,
         0,
         static_cast<double>(pi)},
        {"float BE",
         ECUIO_VALUE_FLOAT,
         ECUIO_BYTE_ORDER_BE,
         0,
         32,
         1.0,
         4,
         {{0, 0x40}, {1, 0x49}, {2, 0x0F}, {3, 0xDB}},
         4,
         0,
         static_cast<double>(pi)},
        {"int BE",
         ECUIO_VALUE_INT,
         ECUIO_BYTE_ORDER_BE,
         1,
         16,
         0.5,
         3,
         {{1, 0xFF}, {2, 0x38}},
         3,
         0,
         -100.0},
    };
    for (const Row& r : rows) {
        ecuio_signal_def_t signal = {};
        signal.kind = r.kind;
        signal.byte_order = r.order;
        signal.start_byte = r.start_byte;
        signal.bit_length = r.bit_length;
        signal.scale = r.scale;
        std::vector<uint8_t> payload(r.size, 0);
        for (const auto& b : r.bytes) {
            payload[b.first] = b.second;
        }
        double value = 0.0;
        ASSERT_EQ(
            ecuio_decode_signal(&signal, payload.data(), r.length, &value),
            r.status)
            << r.why;
        if (r.status == 0) {
            EXPECT_EQ(value, r.value) << r.why;
        }
    }
    EXPECT_NEAR(static_cast<double>(pi), 3.14159274, 1e-8);
}

TEST(SignalsTest, DisplayValueLayoutIsPinned)
{
    EXPECT_EQ(sizeof(ecuio_display_value_t), 32u);
    EXPECT_EQ(offsetof(ecuio_display_value_t, unit), 8u);
    EXPECT_EQ(offsetof(ecuio_display_value_t, decimal_places), 24u);
    EXPECT_EQ(offsetof(ecuio_display_value_t, reserved), 26u);
}
