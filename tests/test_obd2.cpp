// File/layer: tests/test_obd2.cpp | GTest, UNIT tier, headless, all
//             platforms (pure data + decoder + request engine: no
//             transport)
// Testing: UNIT (test_obd2): this file's suites

#include "test_obd2_support.h"

/* ---------- set integrity ---------- */

/* The ten keep 7001-7010, first and in their order; every other def's
 * ID is ECUIO_OBD2_PID_SIG_ID of its PID and its place among the PID's
 * fields (ADR-0039 section 4), clear of the mock's band and uds-generic's. */
TEST(Obd2SetTest, IdsFollowTheRule)
{
    const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
    const uint16_t ten[] = {
        ECUIO_OBD2_SIG_ENGINE_LOAD_ID, ECUIO_OBD2_SIG_COOLANT_TEMP_ID,
        ECUIO_OBD2_SIG_RPM_ID,         ECUIO_OBD2_SIG_SPEED_ID,
        ECUIO_OBD2_SIG_IAT_ID,         ECUIO_OBD2_SIG_THROTTLE_ID,
        ECUIO_OBD2_SIG_FUEL_LEVEL_ID,  ECUIO_OBD2_SIG_BATTERY_V_ID,
        ECUIO_OBD2_SIG_MAF_ID,         ECUIO_OBD2_SIG_OIL_TEMP_ID};
    ASSERT_GE(obd2->count, 10u);
    for (uint32_t i = 0; i < 10; ++i) {
        EXPECT_EQ(obd2->defs[i].id, ten[i]) << i;
    }
    unsigned last_pid = 0, field = 0;
    for (uint32_t i = 10; i < obd2->count; ++i) {
        const ecuio_signal_def_t& d = obd2->defs[i];
        SCOPED_TRACE(d.name);
        if ((d.flags & ECUIO_DEF_FLAG_COMPUTED) != 0) {
            EXPECT_EQ(i + 1, obd2->count) << "a computed def comes last";
            continue;
        }
        const unsigned pid = d.mux_key & 0xFFu;
        ASSERT_GE(pid, last_pid) << "the rest in PID order";
        field = (pid == last_pid) ? field + 1 : 0;
        last_pid = pid;
        EXPECT_EQ(d.id, ECUIO_OBD2_PID_SIG_ID(pid, field));
        EXPECT_GE(d.id, 11000u);
        EXPECT_LT(d.id, ECUIO_UDS_GENERIC_SIG_ID_BASE);
    }
}

/* ADR-0050: every def placed, a PID's fields together but for 4F's
 * intake pressure, a def of each group where it belongs; the mock's
 * defs where obd2's of the same name are */
TEST(Obd2SetTest, GroupsEachSignalByThePartOfTheCarItReads)
{
    const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
    for (uint32_t i = 0; i < obd2->count; ++i) {
        const ecuio_signal_def_t& d = obd2->defs[i];
        EXPECT_NE(d.group, ECUIO_SIGNAL_GROUP_OTHER) << d.name;
        EXPECT_STRNE(ecuio_signal_group_name(d.group), "") << d.name;
        const ecuio_signal_def_t* first = find_def(
            obd2,
            static_cast<uint16_t>(ECUIO_OBD2_PID_SIG_ID(d.mux_key & 0xFFu, 0)));
        if (first != nullptr && d.id != ECUIO_OBD2_PID_SIG_ID(0x4F, 3)) {
            EXPECT_EQ(d.group, first->group)
                << d.name << " and " << first->name;
        }
    }
    const struct {
        uint16_t id;
        uint8_t group;
    } placed[] = {
        {ECUIO_OBD2_SIG_RPM_ID, ECUIO_SIGNAL_GROUP_ENGINE},
        {ECUIO_OBD2_SIG_OIL_TEMP_ID, ECUIO_SIGNAL_GROUP_ENGINE},
        {ECUIO_OBD2_PID_SIG_ID(0x64, 2), ECUIO_SIGNAL_GROUP_ENGINE},
        {ECUIO_OBD2_SIG_IAT_ID, ECUIO_SIGNAL_GROUP_AIR},
        {ECUIO_OBD2_PID_SIG_ID(0x49, 0), ECUIO_SIGNAL_GROUP_AIR},
        {ECUIO_OBD2_PID_SIG_ID(0x4F, 3), ECUIO_SIGNAL_GROUP_AIR},
        {ECUIO_OBD2_PID_SIG_ID(0x06, 0), ECUIO_SIGNAL_GROUP_FUEL},
        {ECUIO_OBD2_SIG_FUEL_LEVEL_ID, ECUIO_SIGNAL_GROUP_FUEL},
        {ECUIO_OBD2_PID_SIG_ID(0x14, 1), ECUIO_SIGNAL_GROUP_OXYGEN},
        {ECUIO_OBD2_PID_SIG_ID(0x4F, 0), ECUIO_SIGNAL_GROUP_OXYGEN},
        {ECUIO_OBD2_PID_SIG_ID(0x2C, 0), ECUIO_SIGNAL_GROUP_EMISSIONS},
        {ECUIO_OBD2_PID_SIG_ID(0x3C, 0), ECUIO_SIGNAL_GROUP_EMISSIONS},
        {ECUIO_OBD2_SIG_SPEED_ID, ECUIO_SIGNAL_GROUP_VEHICLE},
        {ECUIO_OBD2_PID_SIG_ID(0xA6, 0), ECUIO_SIGNAL_GROUP_VEHICLE},
        {ECUIO_OBD2_SIG_BATTERY_V_ID, ECUIO_SIGNAL_GROUP_ELECTRICAL},
        {ECUIO_OBD2_PID_SIG_ID(0x21, 0), ECUIO_SIGNAL_GROUP_DIAGNOSTICS},
        {ECUIO_OBD2_PID_SIG_ID(0x4E, 0), ECUIO_SIGNAL_GROUP_DIAGNOSTICS},
    };
    for (const auto& p : placed) {
        const ecuio_signal_def_t* d = find_def(obd2, p.id);
        ASSERT_NE(d, nullptr) << p.id;
        EXPECT_EQ(d->group, p.group) << d->name;
    }

    const ecuio_signal_set_t* mock = ecuio_mock_signal_set();
    for (uint32_t i = 0; i < mock->count; ++i) {
        const ecuio_signal_def_t& m = mock->defs[i];
        /* obd2 has neither: Lambda reads a wideband, boost is computed */
        uint8_t expected = std::strcmp(m.name, "Boost") == 0
                               ? ECUIO_SIGNAL_GROUP_AIR
                               : ECUIO_SIGNAL_GROUP_OXYGEN;
        for (uint32_t k = 0; k < obd2->count; ++k) {
            if (std::strcmp(obd2->defs[k].name, m.name) == 0) {
                expected = obd2->defs[k].group;
            }
        }
        EXPECT_EQ(m.group, expected) << m.name;
    }
}

/* A set's names are one each (a recording keys values by name, and a signal
 * file's signal named as a def replaces it): the built-in sets already are */
TEST(Obd2SetTest, EachBuiltInSetNamesEachSignalOnce)
{
    for (const ecuio_signal_set_t* set :
         {ecuio_obd2_signal_set(), ecuio_mock_signal_set()}) {
        for (uint32_t i = 0; i < set->count; ++i) {
            for (uint32_t j = i + 1; j < set->count; ++j) {
                EXPECT_STRNE(set->defs[i].name, set->defs[j].name);
            }
        }
    }
}

TEST(Obd2SetTest, RejectsDuplicateAndIllegalChannelDecls) {
    ecuio_signal_def_t defs[1] = {};
    defs[0].id = 1;
    defs[0].kind = ECUIO_VALUE_UINT;
    defs[0].start_byte = 2;
    defs[0].bit_length = 8;
    defs[0].mux_offset = 0;
    defs[0].mux_length = 2;
    defs[0].mux_key = 0x4104u;
    defs[0].message_id = 0x7E8u;
    auto set_with = [&defs](const ecuio_channel_decl_t* channels, uint32_t n) {
        ecuio_signal_set_t s = {};
        s.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        s.count = 1u;
        s.defs = defs;
        s.channel_count = n;
        s.channels = channels;
        return s;
    };

    const ecuio_channel_decl_t dup[] = {{0x7E8u, 0x7E0u, 0, 0, {}},
                                        {0x7E8u, 0x7E2u, 0, 0, {}}};
    const ecuio_signal_set_t s_dup = set_with(dup, 2u);
    EXPECT_EQ(ecuio_validate_signal_set(&s_dup, nullptr), ECUIO_VALIDATE_ERR_DUPLICATE_RX);

    const ecuio_channel_decl_t zero_rx[] = {{0u, 0x7E0u, 0, 0, {}}};
    const ecuio_signal_set_t s_zero = set_with(zero_rx, 1u);
    EXPECT_EQ(ecuio_validate_signal_set(&s_zero, nullptr), ECUIO_VALIDATE_ERR_CHANNEL_ID);

    const ecuio_channel_decl_t legal[] = {{0x7E8u, 0x7E0u, 0, 0, {}}};
    const ecuio_signal_set_t s_ok = set_with(legal, 1u);
    EXPECT_EQ(ecuio_validate_signal_set(&s_ok, nullptr), ECUIO_VALIDATE_OK);
}

/* ---------- decode round-trips (canned wire bytes) ---------- */

/* ---------- mux gate ---------- */

/* ---------- the Service 01 table (fixtures/obd2/service01.csv) ---------- */

namespace {

struct PidRow {
    int line = 0;
    unsigned pid = 0;
    unsigned bytes = 0;
    std::string kind;
    unsigned start = 0;
    unsigned bits = 0;
    bool is_signed = false;
    double scale = 0;
    double offset = 0;
    std::string unit;
    double min = 0;
    double max = 0;
    std::string name;
};

constexpr const char* kTableHeader =
    "pid,bytes,kind,start,bits,signed,scale,offset,unit,min,max,name,note";

/* A number, or a fraction like 100/255 */
double number(const std::string& s)
{
    const size_t slash = s.find('/');
    if (slash == std::string::npos) {
        return std::strtod(s.c_str(), nullptr);
    }
    return std::strtod(s.substr(0, slash).c_str(), nullptr) /
           std::strtod(s.substr(slash + 1).c_str(), nullptr);
}

/* The table's rows; empty with why set when it won't read */
std::vector<PidRow> load_table(std::string* why)
{
    std::vector<PidRow> rows;
    std::ifstream in(ECUIO_OBD2_TABLE, std::ios::binary);
    if (!in) {
        *why = "can't open " ECUIO_OBD2_TABLE;
        return {};
    }
    std::string text;
    int n = 0;
    bool header = false;
    while (std::getline(in, text)) {
        ++n;
        if (!text.empty() && text.back() == '\r') {
            text.pop_back();
        }
        if (text.empty() || text[0] == '#') {
            continue;
        }
        if (!header) {
            if (text != kTableHeader) {
                *why = "line " + std::to_string(n) + " isn't the header";
                return {};
            }
            header = true;
            continue;
        }
        std::vector<std::string> f;
        size_t from = 0;
        for (size_t comma; (comma = text.find(',', from)) != std::string::npos;
             from = comma + 1) {
            f.push_back(text.substr(from, comma - from));
        }
        f.push_back(text.substr(from));
        if (f.size() != 13) {
            *why = "line " + std::to_string(n) + " has " +
                   std::to_string(f.size()) + " fields, not 13";
            return {};
        }
        PidRow r;
        r.line = n;
        r.pid = static_cast<unsigned>(std::strtoul(f[0].c_str(), nullptr, 16));
        r.bytes =
            static_cast<unsigned>(std::strtoul(f[1].c_str(), nullptr, 10));
        r.kind = f[2];
        if (r.kind == "linear") {
            r.start =
                static_cast<unsigned>(std::strtoul(f[3].c_str(), nullptr, 10));
            r.bits =
                static_cast<unsigned>(std::strtoul(f[4].c_str(), nullptr, 10));
            r.is_signed = f[5] == "1";
            r.scale = number(f[6]);
            r.offset = number(f[7]);
            r.unit = f[8];
            r.min = number(f[9]);
            r.max = number(f[10]);
        }
        r.name = f[11];
        rows.push_back(r);
    }
    if (rows.empty()) {
        *why = "no rows";
    }
    return rows;
}

class Obd2TableTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        fake_ecu::reset_diagnostics();
        std::string why;
        rows_ = load_table(&why);
        ASSERT_FALSE(rows_.empty()) << why;
    }

    /* The linear row for a PID's field at a data byte, or nullptr */
    const PidRow* linear(unsigned pid, unsigned start) const
    {
        for (const PidRow& r : rows_) {
            if (r.pid == pid && r.kind == "linear" && r.start == start) {
                return &r;
            }
        }
        return nullptr;
    }

    /* The PID's byte count, or 0 when the table lacks it */
    unsigned bytes_of(unsigned pid) const
    {
        for (const PidRow& r : rows_) {
            if (r.pid == pid) {
                return r.bytes;
            }
        }
        return 0;
    }

    std::vector<PidRow> rows_;
};

} // namespace

/* Each obd2 def against its PID's row: where the field sits, its width,
 * sign, byte order, scaling and unit */
TEST_F(Obd2TableTest, EveryObd2DefMatchesItsRow)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    ASSERT_NE(set, nullptr);
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t& d = set->defs[i];
        SCOPED_TRACE(d.name);
        if ((d.flags & ECUIO_DEF_FLAG_COMPUTED) != 0) {
            continue; /* no PID, so no row */
        }
        ASSERT_EQ(d.mux_offset, 0u);
        ASSERT_EQ(d.mux_length, 2u);
        ASSERT_EQ(d.mux_key >> 8, 0x41u) << "a Service 01 reply";
        const unsigned pid = d.mux_key & 0xFFu;
        ASSERT_GE(d.start_byte, 2u);
        const PidRow* r = linear(pid, d.start_byte - 2u);
        ASSERT_NE(r, nullptr) << "no linear row for PID " << pid;
        EXPECT_EQ(d.bit_offset, 0u);
        EXPECT_EQ(d.bit_length, r->bits);
        EXPECT_EQ(d.kind,
                  static_cast<uint8_t>(r->is_signed ? ECUIO_VALUE_INT
                                                    : ECUIO_VALUE_UINT));
        if (r->bits > 8) {
            EXPECT_EQ(d.byte_order, static_cast<uint8_t>(ECUIO_BYTE_ORDER_BE))
                << "J1979's multi-byte values";
        }
        EXPECT_NEAR(d.scale, r->scale, 1e-12 * std::fabs(r->scale));
        EXPECT_DOUBLE_EQ(d.offset, r->offset);
        EXPECT_STREQ(d.unit, r->unit.c_str());
    }
}

/* The set covers the table: exactly one def for every linear row (its
 * PID and start byte), and none for a row of another kind (ADR-0039
 * section 1, section 2). */
TEST_F(Obd2TableTest, EveryLinearRowHasExactlyOneDef)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    for (const PidRow& r : rows_) {
        SCOPED_TRACE("line " + std::to_string(r.line) + ", " + r.name);
        unsigned defs = 0;
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            if ((d.mux_key & 0xFFu) == r.pid && d.start_byte == 2 + r.start) {
                ++defs;
            }
        }
        EXPECT_EQ(defs, r.kind == "linear" ? 1u : 0u);
    }
}

/* Every fast PID (obd2_rates.h) is one the set asks */
TEST_F(Obd2TableTest, EveryFastPidIsInTheSet)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    for (uint8_t pid : ECUIO_OBD2_FAST_PIDS) {
        bool found = false;
        for (uint32_t i = 0; i < set->count; ++i) {
            found = found || (set->defs[i].mux_key & 0xFFu) == pid;
        }
        EXPECT_TRUE(found) << "PID " << int(pid);
        EXPECT_NE(linear(pid, 0), nullptr) << "PID " << int(pid);
    }
}

/* A recording keys each value by its name (signals.csv), and so do
 * Live and the recordings' diff, so every built-in set's names are
 * unique, and each fits the def's buffer with room for its end */
TEST(Obd2SetTest, BuiltInSetNamesAreUniqueAndFit)
{
    for (const ecuio_signal_set_t* set :
         {ecuio_obd2_signal_set(), ecuio_mock_signal_set()}) {
        std::vector<std::string> names;
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            const size_t n = strnlen(d.name, sizeof(d.name));
            ASSERT_LT(n, sizeof(d.name)) << "def " << d.id;
            EXPECT_GT(n, 0u) << "def " << d.id;
            names.emplace_back(d.name, n);
        }
        for (size_t i = 0; i < names.size(); ++i) {
            for (size_t j = i + 1; j < names.size(); ++j) {
                EXPECT_NE(names[i], names[j]) << "defs " << i << " and " << j;
            }
        }
    }
}

/* Every PID the fakes' ECU supports answers with the table's byte
 * count, and every PID the obd2 set asks is one it supports (else the
 * probe drops it in every test) */
TEST_F(Obd2TableTest, TheFakeEcuAnswersEachSupportedPidWithItsLength)
{
    for (unsigned pid = 0; pid <= 0xFF; ++pid) {
        if (!fake_ecu::supports_pid(pid)) {
            continue;
        }
        SCOPED_TRACE("PID " + std::to_string(pid));
        const unsigned bytes = bytes_of(pid);
        ASSERT_NE(bytes, 0u) << "the table lacks it";
        const unsigned char req[2] = {0x01, static_cast<unsigned char>(pid)};
        unsigned char out[fake_ecu::kReplyMax] = {};
        size_t n = 0;
        ASSERT_TRUE(fake_ecu::answer(req, sizeof(req), -1, out, &n));
        EXPECT_EQ(out[0], 0x41);
        EXPECT_EQ(out[1], pid);
        EXPECT_EQ(n, 2u + bytes);
    }
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    for (uint32_t i = 0; i < set->count; ++i) {
        if ((set->defs[i].flags & ECUIO_DEF_FLAG_COMPUTED) != 0) {
            continue;
        }
        EXPECT_TRUE(fake_ecu::supports_pid(set->defs[i].mux_key & 0xFFu))
            << set->defs[i].name;
    }
}

/* Core's byte count per PID, which splits a packed reply, is the
 * table's for every PID it lists and 0 for every other */
TEST_F(Obd2TableTest, CoresByteCountPerPidIsTheTables)
{
    for (unsigned pid = 0; pid <= 0xFF; ++pid) {
        EXPECT_EQ(ECUIO_OBD2_PID_BYTES[pid], bytes_of(pid)) << "PID " << pid;
    }
}

// Every value the fakes answer for a Service 01 PID decodes inside its
// def's range (ecuio_def_range): what a gauge's default scale starts from
TEST(Obd2SetTest, EveryValueTheFakesAnswerIsInsideItsDefsRange)
{
    fake_ecu::reset_diagnostics();
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    auto frame = std::make_unique<ecuio_frame_t>();
    uint32_t checked = 0;
    for (unsigned pid = 0; pid <= 0xFF; ++pid) {
        const unsigned char req[2] = {0x01, static_cast<unsigned char>(pid)};
        unsigned char out[fake_ecu::kReplyMax];
        size_t n = 0;
        if (!fake_ecu::answer(req, 2, -1, out, &n) || out[0] != 0x41) {
            continue;
        }
        *frame = {};
        frame->arbitration_id = 0x7E8u;
        frame->data_length = static_cast<uint16_t>(n);
        std::memcpy(frame->data, out, n);
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            if (!ecuio_def_applies_to_frame(&d, frame.get())) {
                continue;
            }
            double lo = 0.0;
            double hi = 0.0;
            if (ecuio_def_range(&d, &lo, &hi) != ECUIO_DECODE_OK) {
                continue;
            }
            double v = 0.0;
            ASSERT_EQ(
                ecuio_decode_signal(&d, frame->data, frame->data_length, &v),
                ECUIO_DECODE_OK)
                << d.name;
            EXPECT_GE(v, lo) << d.name;
            EXPECT_LE(v, hi) << d.name;
            ++checked;
        }
    }
    EXPECT_GT(checked, 100u) << "most of the set's numbers were answered";
    fake_ecu::reset_diagnostics();
}
