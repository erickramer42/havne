
#include "test_obd2_support.h"
#include "../../test_paths.h"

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

double number(const std::string& s)
{
    const size_t slash = s.find('/');
    if (slash == std::string::npos) {
        return std::strtod(s.c_str(), nullptr);
    }
    return std::strtod(s.substr(0, slash).c_str(), nullptr) /
           std::strtod(s.substr(slash + 1).c_str(), nullptr);
}

std::vector<PidRow> load_table(std::string* why)
{
    std::vector<PidRow> rows;
    for (const CsvRow& c : csv_rows(ECUIO_OBD2_TABLE, kTableHeader, 13, why)) {
        const std::vector<std::string>& f = c.fields;
        PidRow r;
        r.line = c.line;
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
    if (rows.empty() && why->empty()) {
        *why = "no rows";
    }
    return rows;
}

bool shown_as_text(unsigned pid)
{
    for (const unsigned p : {0x03u, 0x12u, 0x13u, 0x1Cu, 0x1Du, 0x1Eu, 0x51u,
                             0x5Fu, 0x65u, 0x7Du, 0x7Eu, 0xA9u, 0xC8u}) {
        if (p == pid) {
            return true;
        }
    }
    return false;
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

    void TearDown() override { fake_ecu::reset_diagnostics(); }

    const PidRow* linear(unsigned pid, unsigned start) const
    {
        for (const PidRow& r : rows_) {
            if (r.pid == pid && r.kind == "linear" && r.start == start) {
                return &r;
            }
        }
        return nullptr;
    }

    unsigned bytes_of(unsigned pid) const
    {
        for (const PidRow& r : rows_) {
            if (r.pid == pid) {
                return r.bytes;
            }
        }
        return 0;
    }

    static void ids_follow_the_rule()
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

    void defs_match_their_rows() const
    {
        const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
        ASSERT_NE(set, nullptr);
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            SCOPED_TRACE(d.name);
            if ((d.flags & ECUIO_DEF_FLAG_COMPUTED) != 0) {
                continue;
            }
            ASSERT_EQ(d.mux_offset, 0u);
            ASSERT_EQ(d.mux_length, 2u);
            ASSERT_EQ(d.mux_key >> 8, 0x41u) << "a Service 01 reply";
            const unsigned pid = d.mux_key & 0xFFu;
            ASSERT_GE(d.start_byte, 2u);
            if (d.kind == ECUIO_VALUE_ENUM || pid == 0x65u) {
                EXPECT_TRUE(shown_as_text(pid)) << "no row says it is text";
                EXPECT_LE(d.start_byte - 2u +
                              (d.byte_length != 0 ? d.byte_length : 1u),
                          bytes_of(pid))
                    << "inside the PID's data";
                continue;
            }
            const PidRow* r = linear(pid, d.start_byte - 2u);
            ASSERT_NE(r, nullptr) << "no linear row for PID " << pid;
            EXPECT_EQ(d.bit_offset, 0u);
            EXPECT_EQ(d.bit_length, r->bits);
            EXPECT_EQ(d.kind,
                      static_cast<uint8_t>(r->is_signed ? ECUIO_VALUE_INT
                                                        : ECUIO_VALUE_UINT));
            if (r->bits > 8) {
                EXPECT_EQ(d.byte_order,
                          static_cast<uint8_t>(ECUIO_BYTE_ORDER_BE))
                    << "J1979's multi-byte values";
            }
            EXPECT_NEAR(d.scale, r->scale, 1e-12 * std::fabs(r->scale));
            EXPECT_DOUBLE_EQ(d.offset, r->offset);
            EXPECT_STREQ(d.unit, r->unit.c_str());
        }
    }

    void each_linear_row_has_one_def() const
    {
        const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
        for (const PidRow& r : rows_) {
            SCOPED_TRACE("line " + std::to_string(r.line) + ", " + r.name);
            unsigned defs = 0;
            for (uint32_t i = 0; i < set->count; ++i) {
                const ecuio_signal_def_t& d = set->defs[i];
                if ((d.mux_key & 0xFFu) == r.pid &&
                    (shown_as_text(r.pid) || d.start_byte == 2 + r.start)) {
                    ++defs;
                }
            }
            if (shown_as_text(r.pid)) {
                EXPECT_GE(defs, 1u);
            } else {
                EXPECT_EQ(defs, r.kind == "linear" ? 1u : 0u);
            }
        }
    }

    void each_fast_pid_is_in_the_set() const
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

    void the_fake_answers_each_supported_pid_at_its_length() const
    {
        for (unsigned pid = 0; pid <= 0xFF; ++pid) {
            if (!fake_ecu::supports_pid(pid)) {
                continue;
            }
            SCOPED_TRACE("PID " + std::to_string(pid));
            const unsigned bytes = bytes_of(pid);
            ASSERT_NE(bytes, 0u) << "the table lacks it";
            const unsigned char req[2] = {0x01,
                                          static_cast<unsigned char>(pid)};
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

    void cores_byte_counts_are_the_tables() const
    {
        for (unsigned pid = 0; pid <= 0xFF; ++pid) {
            EXPECT_EQ(ECUIO_OBD2_PID_BYTES[pid], bytes_of(pid))
                << "PID " << pid;
        }
    }

    static void the_fakes_values_are_inside_their_defs_ranges()
    {
        const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
        auto frame = std::make_unique<ecuio_frame_t>();
        uint32_t checked = 0;
        for (unsigned pid = 0; pid <= 0xFF; ++pid) {
            const unsigned char req[2] = {0x01,
                                          static_cast<unsigned char>(pid)};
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
                ASSERT_EQ(ecuio_decode_signal(&d, frame->data,
                                              frame->data_length, &v),
                          ECUIO_DECODE_OK)
                    << d.name;
                EXPECT_GE(v, lo) << d.name;
                EXPECT_LE(v, hi) << d.name;
                ++checked;
            }
        }
        EXPECT_GT(checked, 100u) << "most of the set's numbers were answered";
    }

    std::vector<PidRow> rows_;
};
} // namespace

TEST_F(Obd2TableTest, EveryObd2DefMatchesItsRow)
{
    {
        SCOPED_TRACE("the ID rule");
        ids_follow_the_rule();
    }
    {
        SCOPED_TRACE("each def against its row");
        defs_match_their_rows();
    }
    {
        SCOPED_TRACE("one def for each linear row");
        each_linear_row_has_one_def();
    }
    {
        SCOPED_TRACE("the fast PIDs");
        each_fast_pid_is_in_the_set();
    }
    {
        SCOPED_TRACE("the fakes' reply lengths");
        the_fake_answers_each_supported_pid_at_its_length();
    }
    {
        SCOPED_TRACE("core's byte counts");
        cores_byte_counts_are_the_tables();
    }
    {
        SCOPED_TRACE("the fakes' values inside each def's range");
        the_fakes_values_are_inside_their_defs_ranges();
    }
}

TEST(Obd2ReplyTest, OnlyASecondaryTrimRecordSplitsAsOneByteUnlearned)
{
    uint8_t learned[256] = {};
    ecuio_obd2_record out[ECUIO_OBD2_MAX_RECORDS];
    uint32_t n = 0;
    const uint8_t taught[] = {0x41, 0x68, 0x01, 0x5A, 0x5A};
    EXPECT_EQ(ecuio_obd2_split(taught, sizeof taught, learned, out, &n),
              ecuio_obd2_reply::whole);
    ASSERT_EQ(learned[0x68], 3u);
    const uint8_t within[] = {0x41, 0x68, 0x01, 0x5A, 0x0D, 0x32};
    EXPECT_EQ(ecuio_obd2_split(within, sizeof within, learned, out, &n),
              ecuio_obd2_reply::whole)
        << "PID 68 is never shorter than this car sent it";
    EXPECT_EQ(n, 0u);
    EXPECT_EQ(learned[0x68], 4u);
    for (const uint8_t pid : {0x54, 0x59}) {
        const uint8_t fixed[] = {0x41, pid, 0x80, 0x0D, 0x32};
        EXPECT_EQ(ecuio_obd2_split(fixed, sizeof fixed, learned, out, &n),
                  ecuio_obd2_reply::unsplit)
            << int{pid};
    }
    const uint8_t s58[] = {0x41, 0x58, 0x80, 0x0D, 0x32};
    ASSERT_EQ(ecuio_obd2_split(s58, sizeof s58, learned, out, &n),
              ecuio_obd2_reply::split);
    EXPECT_EQ(out[0].bytes, 1u);

    std::memset(learned, 0, sizeof learned);
    const uint8_t past[] = {0x41, 0x55, 0x80, 0x0C, 0x1A, 0xF8};
    ASSERT_EQ(ecuio_obd2_split(past, sizeof past, learned, out, &n),
              ecuio_obd2_reply::split);
    ASSERT_EQ(n, 2u);
    EXPECT_EQ(out[0].pid, 0x55);
    EXPECT_EQ(out[0].start, 2u);
    EXPECT_EQ(out[0].bytes, 1u);
    EXPECT_EQ(out[1].pid, 0x0C);
    EXPECT_EQ(out[1].start, 4u);
    EXPECT_EQ(out[1].bytes, 2u);
    EXPECT_EQ(learned[0x55], 0u) << "a split teaches nothing";
    const uint8_t both[] = {0x41, 0x55, 0x80, 0x0C, 0x05, 0x5A};
    ASSERT_EQ(ecuio_obd2_split(both, sizeof both, learned, out, &n),
              ecuio_obd2_reply::split);
    EXPECT_EQ(out[0].bytes, 1u) << "never seen alone: one byte first";
    EXPECT_EQ(out[1].pid, 0x0C);
    const uint8_t alone[] = {0x41, 0x55, 0x80, 0x81};
    EXPECT_EQ(ecuio_obd2_split(alone, sizeof alone, learned, out, &n),
              ecuio_obd2_reply::whole);
    ASSERT_EQ(learned[0x55], 2u) << "a trim keeps the table's length too";
    ASSERT_EQ(ecuio_obd2_split(both, sizeof both, learned, out, &n),
              ecuio_obd2_reply::split);
    EXPECT_EQ(out[0].bytes, 2u) << "the learned length first";
    EXPECT_EQ(out[1].pid, 0x05);
    const uint8_t rpm[] = {0x41, 0x0C, 0x1A, 0xF8};
    EXPECT_EQ(ecuio_obd2_split(rpm, 3, learned, out, &n),
              ecuio_obd2_reply::whole);
    ASSERT_EQ(learned[0x0C], 1u);
    EXPECT_EQ(ecuio_obd2_split(rpm, sizeof rpm, learned, out, &n),
              ecuio_obd2_reply::whole);
    EXPECT_EQ(learned[0x0C], 0u) << "any other PID's table length stays 0";
    const uint8_t again[] = {0x41, 0x55, 0x80, 0x0C, 0x0D, 0x1A, 0x0D, 0x32};
    ASSERT_EQ(ecuio_obd2_split(again, sizeof again, learned, out, &n),
              ecuio_obd2_reply::split)
        << "PID 0D, seen on the way that failed, is free on the next";
    ASSERT_EQ(n, 3u);
    EXPECT_EQ(out[2].pid, 0x0D);
    EXPECT_EQ(out[2].start, 7u);
    const uint8_t twice[] = {0x41, 0x0D, 0x32, 0x0D, 0x33};
    EXPECT_EQ(ecuio_obd2_split(twice, sizeof twice, learned, out, &n),
              ecuio_obd2_reply::unsplit);
}

TEST(Obd2ReplyTest, ATrimOfOneOrTwoBytesSplitsWithNothingLearned)
{
    struct Rec {
        unsigned pid, start, bytes;
        bool operator==(const Rec& o) const
        {
            return pid == o.pid && start == o.start && bytes == o.bytes;
        }
    };
    const auto split = [](const std::vector<uint8_t>& reply, uint8_t* learned) {
        ecuio_obd2_record out[ECUIO_OBD2_MAX_RECORDS];
        uint32_t n = 0;
        std::vector<Rec> recs;
        if (ecuio_obd2_split(reply.data(), static_cast<uint16_t>(reply.size()),
                             learned, out, &n) == ecuio_obd2_reply::split) {
            for (uint32_t k = 0; k < n; ++k) {
                recs.push_back({out[k].pid, out[k].start, out[k].bytes});
            }
        }
        return recs;
    };
    using Recs = std::vector<Rec>;
    const struct {
        std::vector<uint8_t> reply;
        Recs want;
    } cases[] = {
        {{0x41, 0x06, 0x82, 0x0C, 0x1A, 0xF8}, {{0x06, 2, 1}, {0x0C, 4, 2}}},
        {{0x41, 0x07, 0x7C, 0x0D, 0x32}, {{0x07, 2, 1}, {0x0D, 4, 1}}},
        {{0x41, 0x08, 0x81, 0x0C, 0x1A, 0xF8, 0x0D, 0x32},
         {{0x08, 2, 1}, {0x0C, 4, 2}, {0x0D, 7, 1}}},
        {{0x41, 0x09, 0x7E, 0x0D, 0x32, 0x0C, 0x1A, 0xF8},
         {{0x09, 2, 1}, {0x0D, 4, 1}, {0x0C, 6, 2}}},
        {{0x41, 0x06, 0x82, 0x07, 0x7F, 0x08, 0x81, 0x09, 0x7E, 0x0C, 0x1A,
          0xF8, 0x0D, 0x32},
         {{0x06, 2, 1},
          {0x07, 4, 1},
          {0x08, 6, 1},
          {0x09, 8, 1},
          {0x0C, 10, 2},
          {0x0D, 13, 1}}},
        {{0x41, 0x06, 0x82, 0x7D, 0x0C, 0x1A, 0xF8},
         {{0x06, 2, 2}, {0x0C, 5, 2}}},
        {{0x41, 0x09, 0x7E, 0x84, 0x0D, 0x32}, {{0x09, 2, 2}, {0x0D, 5, 1}}},
        {{0x41, 0x06, 0x82, 0x55, 0x80, 0x0C, 0x1A, 0xF8},
         {{0x06, 2, 1}, {0x55, 4, 1}, {0x0C, 6, 2}}},
        {{0x41, 0x06, 0x82, 0x7D, 0x55, 0x80, 0x81, 0x0D, 0x32},
         {{0x06, 2, 2}, {0x55, 5, 2}, {0x0D, 8, 1}}},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(::testing::PrintToString(c.reply));
        uint8_t learned[256] = {};
        EXPECT_TRUE(split(c.reply, learned) == c.want);
    }

    const std::vector<uint8_t> two_ways = {0x41, 0x06, 0x82, 0x0C, 0x0D, 0x32};
    const Recs one_byte = {{0x06, 2, 1}, {0x0C, 4, 2}};
    uint8_t learned[256] = {};
    EXPECT_TRUE(split(two_ways, learned) == one_byte)
        << "06 and 844 rpm, or 06 with bank 3 and 0D: one byte first";
    EXPECT_TRUE(split({0x41, 0x06, 0x82, 0x7D}, learned).empty());
    ASSERT_EQ(learned[0x06], 2u);
    EXPECT_TRUE(split(two_ways, learned) == (Recs{{0x06, 2, 2}, {0x0D, 5, 1}}))
        << "a car seen answering both bytes keeps both in its pack";
    EXPECT_TRUE(split({0x41, 0x06, 0x82}, learned).empty());
    ASSERT_EQ(learned[0x06], 1u);
    EXPECT_TRUE(split(two_ways, learned) == one_byte);
    EXPECT_TRUE(split({0x41, 0x06, 0x82, 0x7D}, learned).empty())
        << "four bytes are the trim's own, never a pack of one record";
    EXPECT_EQ(learned[0x06], 2u);

    const std::vector<uint8_t> as_7c = {0x41, 0x06, 0x82, 0x07, 0x7C, 0x08, 0x81,
                                        0x09, 0x7E, 0x0C, 0x1A, 0xF8, 0x0D,
                                        0x32};
    EXPECT_TRUE(split(as_7c, learned) == (Recs{{0x06, 2, 2}, {0x7C, 5, 9}}))
        << "07's trim 7C read as PID 7C's nine bytes: 06's two bytes first";
    for (const uint8_t seen : {0, 1}) {
        learned[0x06] = seen;
        EXPECT_EQ(split(as_7c, learned).size(), 6u) << int{seen};
    }
}

TEST(Obd2ReplyTest, OnlyAFieldTheSupportByteOrAnFfTrimMarksIsUnused)
{
    uint8_t r[12] = {0x41, 0x67, 0x7F, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    EXPECT_TRUE(ecuio_obd2_field_unused(r, sizeof r, 10, 0, 8)) << "bit 7";
    r[2] = 0x80;
    EXPECT_FALSE(ecuio_obd2_field_unused(r, sizeof r, 10, 0, 8));
    r[2] = 0;
    EXPECT_FALSE(ecuio_obd2_field_unused(r, sizeof r, 11, 0, 8))
        << "past the support byte's eight bits";
    EXPECT_FALSE(ecuio_obd2_field_unused(r, sizeof r, 2, 0, 8)) << "byte A";
    EXPECT_FALSE(ecuio_obd2_field_unused(r, 11, 11, 0, 8)) << "past the reply";
    r[1] = 0x69;
    EXPECT_FALSE(ecuio_obd2_field_unused(r, sizeof r, 3, 0, 8));
    r[1] = 0x65;
    EXPECT_FALSE(ecuio_obd2_field_unused(r, sizeof r, 3, 0, 8));
    const uint8_t trim[] = {0x41, 0x14, 0xFF, 0xFF, 0xFF};
    EXPECT_TRUE(ecuio_obd2_field_unused(trim, sizeof trim, 3, 0, 8));
    EXPECT_FALSE(ecuio_obd2_field_unused(trim, sizeof trim, 2, 0, 8))
        << "the voltage";
    EXPECT_FALSE(ecuio_obd2_field_unused(trim, sizeof trim, 4, 0, 8));
    const uint8_t other[] = {0x13, 0x14, 0xFF, 0xFF};
    EXPECT_FALSE(ecuio_obd2_field_unused(other, sizeof other, 3, 0, 8));
    const uint8_t s13[] = {0x41, 0x13, 0xFF, 0xFF};
    EXPECT_FALSE(ecuio_obd2_field_unused(s13, sizeof s13, 3, 0, 8));
    const uint8_t s1c[] = {0x41, 0x1C, 0xFF, 0xFF};
    EXPECT_FALSE(ecuio_obd2_field_unused(s1c, sizeof s1c, 3, 0, 8));
}

TEST(Obd2ReplyTest, OnlyAFieldOfThePidsOwnWidthAtASensorsStartIsJudged)
{
    struct Field {
        uint16_t at;
        uint8_t bit_offset;
        uint16_t bits;
    };
    const auto unused = [](const uint8_t* r, uint16_t len, const Field& f) {
        return ecuio_obd2_field_unused(r, len, f.at, f.bit_offset, f.bits);
    };
    uint8_t maf[] = {0x41, 0x66, 0x00, 0x00, 0x10, 0x00, 0x20};
    for (const uint8_t support : {0x00, 0x01, 0x02, 0x03}) {
        SCOPED_TRACE(int{support});
        maf[2] = support;
        EXPECT_EQ(unused(maf, sizeof maf, {3, 0, 16}), (support & 1u) == 0);
        EXPECT_EQ(unused(maf, sizeof maf, {5, 0, 16}), (support & 2u) == 0);
        for (const uint16_t at : {3, 4, 5, 6}) {
            EXPECT_FALSE(unused(maf, sizeof maf, {at, 0, 8})) << at;
        }
        EXPECT_FALSE(unused(maf, sizeof maf, {4, 0, 16}))
            << "two bytes that are no sensor's";
        EXPECT_FALSE(unused(maf, sizeof maf, {3, 0, 32})) << "both sensors";
    }
    for (const uint8_t pid : {0x67, 0x68}) {
        SCOPED_TRACE(int{pid});
        const uint8_t temp[] = {0x41, pid, 0x00, 0x5A, 0x64};
        EXPECT_TRUE(unused(temp, sizeof temp, {3, 0, 8}));
        EXPECT_TRUE(unused(temp, sizeof temp, {4, 0, 8}));
        EXPECT_FALSE(unused(temp, sizeof temp, {3, 0, 16}));
        EXPECT_FALSE(unused(temp, sizeof temp, {3, 0, 4}));
        EXPECT_FALSE(unused(temp, sizeof temp, {3, 4, 4}));
        EXPECT_FALSE(unused(temp, sizeof temp, {3, 1, 8}));
        EXPECT_FALSE(unused(temp, sizeof temp, {3, 0, 0})) << "a text def";
    }
    const uint8_t trim[] = {0x41, 0x14, 0x80, 0xFF, 0xFF};
    EXPECT_TRUE(unused(trim, sizeof trim, {3, 0, 8}));
    EXPECT_FALSE(unused(trim, sizeof trim, {3, 0, 4}));
    EXPECT_FALSE(unused(trim, sizeof trim, {3, 0, 16}));
    EXPECT_FALSE(unused(trim, sizeof trim, {3, 4, 4}));
    EXPECT_FALSE(unused(trim, sizeof trim, {3, 0, 1}));
}

TEST(Obd2WordsTest, EachBitFieldReadsAsItsWordOnTheFake)
{
    struct Want {
        const char* name;
        const char* text;
    };
    static const Want kWants[] = {
        {"Fuel System 1 Status", "Closed loop"},
        {"Fuel System 2 Status", "Off"},
        {"Secondary Air Status", "Outside air or off"},
        {"O2 B1S1 Present (2 banks)", "Yes"},
        {"O2 B1S2 Present (2 banks)", "Yes"},
        {"O2 B1S3 Present (2 banks)", "No"},
        {"O2 B1S4 Present (2 banks)", "No"},
        {"O2 B2S1 Present (2 banks)", "Yes"},
        {"O2 B2S2 Present (2 banks)", "Yes"},
        {"O2 B2S3 Present (2 banks)", "No"},
        {"O2 B2S4 Present (2 banks)", "No"},
        {"OBD Standard", "EOBD (Europe)"},
        {"O2 B1S1 Present (4 banks)", "Yes"},
        {"O2 B1S2 Present (4 banks)", "Yes"},
        {"O2 B2S1 Present (4 banks)", "Yes"},
        {"O2 B2S2 Present (4 banks)", "Yes"},
        {"O2 B3S1 Present (4 banks)", "No"},
        {"O2 B3S2 Present (4 banks)", "No"},
        {"O2 B4S1 Present (4 banks)", "No"},
        {"O2 B4S2 Present (4 banks)", "No"},
        {"Power Take-Off", "Inactive"},
        {"Fuel Type", "Gasoline"},
        {"Emission Requirements", "HD Vehicles (EURO V) B2"},
        {"Aux PTO Status", "Not active"},
        {"Aux Auto Trans Status", "In gear"},
        {"Aux Glow Plug Lamp", "On"},
        {"NOx Inside Control Area", "Yes"},
        {"NOx Outside Control Area", "No"},
        {"NOx Inside NTE Carve-Out Area", "No"},
        {"NOx NTE Deficiency Active", "No"},
        {"PM Inside Control Area", "No"},
        {"PM Outside Control Area", "Yes"},
        {"PM Inside NTE Carve-Out Area", "No"},
        {"PM NTE Deficiency Active", "No"},
        {"ABS Disable Switch", "Yes"},
        {"PCD Warning Lamp", "On"},
        {"NCD Warning Lamp", "Off"},
        {"NCD and PCD Warning Lamp", "Blinking"},
    };
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    ASSERT_EQ(ecuio_validate_signal_set(set, nullptr), 0);
    for (const Want& w : kWants) {
        SCOPED_TRACE(w.name);
        const ecuio_signal_def_t* d = nullptr;
        for (uint32_t i = 0; i < set->count; ++i) {
            if (std::strcmp(set->defs[i].name, w.name) == 0) {
                d = &set->defs[i];
            }
        }
        ASSERT_NE(d, nullptr);
        const unsigned char req[2] = {0x01,
                                      static_cast<unsigned char>(d->mux_key)};
        unsigned char out[fake_ecu::kReplyMax] = {};
        size_t n = 0;
        ASSERT_TRUE(fake_ecu::answer(req, sizeof req, -1, out, &n));
        const auto len = static_cast<uint16_t>(n);
        ASSERT_EQ(d->kind, ECUIO_VALUE_ENUM);
        double v = -1.0;
        ASSERT_EQ(ecuio_decode_signal(d, out, len, &v), ECUIO_DECODE_OK);
        const char* label = ecuio_enum_label(set, d, static_cast<uint32_t>(v));
        ASSERT_NE(label, nullptr);
        EXPECT_STREQ(label, w.text);
    }
}

TEST(Obd2WordsTest, TheReservedAndUnlistedValuesHaveNoWord)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    const auto def_named = [set](const char* name) {
        for (uint32_t i = 0; i < set->count; ++i) {
            if (std::strcmp(set->defs[i].name, name) == 0) {
                return &set->defs[i];
            }
        }
        return static_cast<const ecuio_signal_def_t*>(nullptr);
    };
    const ecuio_signal_def_t* standard = def_named("OBD Standard");
    ASSERT_NE(standard, nullptr);
    for (const uint32_t reserved : {0u, 16u, 22u, 36u, 250u}) {
        EXPECT_EQ(ecuio_enum_label(set, standard, reserved), nullptr)
            << reserved;
    }
    EXPECT_STREQ(ecuio_enum_label(set, standard, 35), "OBDBr-3");
    const ecuio_signal_def_t* status = def_named("Fuel System 1 Status");
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(ecuio_enum_label(set, status, 3), nullptr) << "not one bit";
    EXPECT_STREQ(ecuio_enum_label(set, status, 16), "Closed, feedback fault");
}
