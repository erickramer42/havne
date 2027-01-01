// File/layer: core/src/signal/signal_sets.cpp | C++17, Qt-free, every platform
// Testing: UNIT: Obd2SetTest, Obd2DecodeTest, Obd2MuxTest (test_obd2);
//          CoreTest (test_core); SignalsTest, SignalTablesTest (test_signals)

#include <ecuio/signals.h>
#include <ecuio/signal_sets.h>
#include "bounded_text.h"
#include "computed.h"
#include "error_detail.h"
#include "signal_file_build.h"
#include "transports/mock_real.h"
#include "uri_query.h"
#include <string.h>

#include <memory>
#include <new>

static ecuio_signal_def_t mk(uint16_t id, const char* name,
                             ecuio_value_kind_t kind,
                             uint16_t sb, uint8_t bo, uint8_t bl,
                             double scale, double offset,
                             const char* unit, uint8_t dp, uint8_t group)
{
    ecuio_signal_def_t d = {};   /* reserved bytes and flags zero */
    d.group = group;             /* ECUIO_SIGNAL_GROUP_*, as obd2's (ADR-0050) */
    d.id = id;
    d.kind = static_cast<uint8_t>(kind);
    d.start_byte = sb;
    d.bit_offset = bo;
    d.bit_length = bl;
    d.scale = scale;
    d.offset = offset;
    d.decimal_places = dp;
    d.message_id =  ECUIO_MOCK_TELEMETRY_ARB_ID;    /* all mock signals ride 0x0C0 */
    /* The mock set is deliberately mux-less and little-endian, matching
     * the plain LE payloads mock_transport.cpp encodes. d = {} already
     * zeroes these; stating them keeps a future default from silently
     * turning on mux or big-endian decode here. */
    d.byte_order = ECUIO_BYTE_ORDER_LE;
    d.mux_offset = 0;
    d.mux_length = 0;           /* mux disabled */
    d.mux_key = 0;
    ecuio_copy_text(d.name, sizeof(d.name), name);
    ecuio_copy_text(d.unit, sizeof(d.unit), unit);
    return d;
}

/* A computed def (ADR-0051): no frame of its own, its value
 * worked out from other defs' by its program, kMockComputed[program].
 * The validator wants the decode block plain: message 0, UINT, LE,
 * every bit field 0, scale 1. */
static ecuio_signal_def_t computed_def(uint16_t id, const char* name,
                                       const char* unit, uint8_t dp,
                                       uint8_t group, uint16_t program)
{
    ecuio_signal_def_t d = {};
    d.id = id;
    d.flags = ECUIO_DEF_FLAG_COMPUTED;
    d.kind = static_cast<uint8_t>(ECUIO_VALUE_UINT);
    d.byte_order = ECUIO_BYTE_ORDER_LE;
    d.scale = 1.0;
    d.decimal_places = dp;
    d.group = group;
    d.table_first = program;
    ecuio_copy_text(d.name, sizeof(d.name), name);
    ecuio_copy_text(d.unit, sizeof(d.unit), unit);
    return d;
}

/* Names, units and decimal places are display strings: the UI shows
 * them as they are (UTF-8). The names match the obd2 set's, so a gauge
 * finds the same signal under either profile. */
#define DEG_C "\xC2\xB0" "C"   /* UTF-8 degree sign, whatever the source encoding */
#define LAMBDA "\xCE\xBB"      /* UTF-8 Greek small lambda */
#define DEG "\xC2\xB0"

// clang-format off
static const ecuio_signal_def_t kMockDefs[] = {
    mk(ECUIO_MOCK_SIG_RPM_ID,       "RPM",               ECUIO_VALUE_UINT, 0, 0, 16, 0.25,  0.0,  "RPM",    0, ECUIO_SIGNAL_GROUP_ENGINE),
    /* Coolant and IAT are 8-bit UINT with a -40 offset (J1979: A - 40,
     * so -40..215 degC). As INT, anything from 88 degC up would read
     * as about -160 degC. */
    mk(ECUIO_MOCK_SIG_COOLANT_ID,   "Coolant Temp",      ECUIO_VALUE_UINT, 2, 0, 8,   1.0, -40.0, DEG_C,    0, ECUIO_SIGNAL_GROUP_ENGINE),
    mk(ECUIO_MOCK_SIG_SPEED_ID,     "Vehicle Speed",     ECUIO_VALUE_UINT, 3, 0, 8,   1.0,   0.0, "km/h",   0, ECUIO_SIGNAL_GROUP_VEHICLE),
    mk(ECUIO_MOCK_SIG_THROTTLE_ID, "Throttle Position", ECUIO_VALUE_UINT,  4, 0, 8,   100.0/255.0, 0.0, "%", 1, ECUIO_SIGNAL_GROUP_AIR),
    mk(ECUIO_MOCK_SIG_IAT_ID,       "Intake Air Temp",   ECUIO_VALUE_UINT, 5, 0, 8,   1.0, -40.0, DEG_C,    0, ECUIO_SIGNAL_GROUP_AIR),
    mk(ECUIO_MOCK_SIG_LOAD_ID,      "Engine Load",       ECUIO_VALUE_UINT, 6, 0, 8,   100.0/255.0, 0.0, "%", 1, ECUIO_SIGNAL_GROUP_ENGINE),
    /* Layout mirrors encode_payload's tail: MAF at bytes 7-8 (LE,
     * like RPM), oil temp at byte 9. Centi-grams/s scale is the
     * same J1979 0x10 formula the obd2 set uses; oil is A - 40. The
     * 0.01 g/s resolution is shown to two decimals, the step of the PID
     * (ADR-0056). */
    mk(ECUIO_MOCK_SIG_MAF_ID,       "MAF",               ECUIO_VALUE_UINT, 7, 0, 16, 0.01,  0.0, "g/s",  2, ECUIO_SIGNAL_GROUP_AIR),
    mk(ECUIO_MOCK_SIG_OIL_ID,       "Engine Oil Temp",   ECUIO_VALUE_UINT, 9, 0, 8,   1.0, -40.0, DEG_C, 0, ECUIO_SIGNAL_GROUP_ENGINE),
    /* Wideband lambda at bytes 10-11, LE, scaled like J1979's
     * equivalence ratio (2/65536, so 0 to just under 2). Only the mock
     * carries it; the obd2 set doesn't poll an O2 sensor. */
    mk(ECUIO_MOCK_SIG_LAMBDA_ID,    "Lambda",            ECUIO_VALUE_UINT, 10, 0, 16, 1.0/32768.0, 0.0, LAMBDA, 2, ECUIO_SIGNAL_GROUP_OXYGEN),
    /* MAP and baro at bytes 12 and 13, a byte of kPa each, as J1979's
     * 0x0B and 0x33 */
    mk(ECUIO_MOCK_SIG_MAP_ID,       "Intake Manifold Pressure", ECUIO_VALUE_UINT, 12, 0, 8, 1.0, 0.0, "kPa", 0, ECUIO_SIGNAL_GROUP_AIR),
    mk(ECUIO_MOCK_SIG_BARO_ID,      "Barometric Pressure", ECUIO_VALUE_UINT, 13, 0, 8, 1.0, 0.0, "kPa", 0, ECUIO_SIGNAL_GROUP_AIR),
    /* Battery voltage at bytes 14-15, LE, in millivolts as J1979's 0x42
     * carries it (that one is big-endian); two decimals, like the obd2 set's */
    mk(ECUIO_MOCK_SIG_BATTERY_V_ID, "Battery Voltage",   ECUIO_VALUE_UINT, 14, 0, 16, 0.001, 0.0, "V", 2, ECUIO_SIGNAL_GROUP_ELECTRICAL),
    mk(ECUIO_MOCK_SIG_AMBIENT_ID,   "Ambient Air Temp",  ECUIO_VALUE_UINT, 16, 0, 8,  1.0, -40.0, DEG_C, 0, ECUIO_SIGNAL_GROUP_AIR),
    mk(ECUIO_MOCK_SIG_KNOCK_RETARD_ID, "Knock Retard",   ECUIO_VALUE_UINT, 17, 0, 8,  0.5,   0.0, DEG,   1, ECUIO_SIGNAL_GROUP_ENGINE),
    computed_def(ECUIO_MOCK_SIG_BOOST_ID, "Boost", "kPa", 0, ECUIO_SIGNAL_GROUP_AIR, 0),
};
// clang-format on

#undef DEG_C
#undef LAMBDA
#undef DEG

/* The programs of kMockDefs' computed defs, by their table_first.
 * Boost is MAP minus baro, as ADR-0051's example file computes it from
 * obd2's: below zero a vacuum, which is all an NA engine pulls. Both
 * ride every frame, so the default age bound holds. */
static const ecuio_computed_t kMockComputed[] = {
    [] {
        ecuio_computed_t c = {};
        c.input_ids[0] = ECUIO_MOCK_SIG_MAP_ID;
        c.input_ids[1] = ECUIO_MOCK_SIG_BARO_ID;
        c.input_count = 2;
        c.step_count = 3;
        c.steps[0] = ECUIO_COMPUTED_PUSH_INPUT | 0u;
        c.steps[1] = ECUIO_COMPUTED_PUSH_INPUT | 1u;
        c.steps[2] = ECUIO_COMPUTED_SUBTRACT;
        return c;
    }(),
};

static const ecuio_signal_set_t kMockSet = [] {
    ecuio_signal_set_t s = {};
    s.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    s.count = static_cast<uint32_t>(sizeof(kMockDefs) / sizeof(kMockDefs[0]));
    s.defs = kMockDefs;
    s.computed_count =
        static_cast<uint32_t>(sizeof(kMockComputed) / sizeof(kMockComputed[0]));
    s.computed = kMockComputed;
    return s;
}();

const ecuio_signal_set_t* ecuio_mock_signal_set(void)
{
    return &kMockSet;
}

namespace {

struct RealSet {
    ecuio_signal_def_t defs[40] = {};
    ecuio_signal_set_t set = {};
    RealSet();
};

bool obd2_named(const char* name, ecuio_signal_def_t* out)
{
    const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
    for (uint32_t i = 0; i < obd2->count; ++i) {
        if (strcmp(obd2->defs[i].name, name) == 0) {
            *out = obd2->defs[i];
            return true;
        }
    }
    return false;
}

RealSet::RealSet()
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < kMockSet.count; ++i) {
        defs[n++] = kMockDefs[i];
    }
    ecuio_signal_def_t d = mk(ECUIO_MOCK_REAL_DUTY_ID, "Wastegate Duty Cycle",
                              ECUIO_VALUE_UINT, 0, 0, 8, 0.4, 0.0, "%", 1,
                              ECUIO_SIGNAL_GROUP_AIR);
    d.message_id = ECUIO_MOCK_REAL_ARB_ID;
    defs[n++] = d;
    d = mk(ECUIO_MOCK_REAL_CHARGE_ID, "Charge Air Cooler Outlet Temp",
           ECUIO_VALUE_UINT, 1, 0, 8, 1.0, -40.0, "\xC2\xB0" "C", 0,
           ECUIO_SIGNAL_GROUP_AIR);
    d.message_id = ECUIO_MOCK_REAL_ARB_ID;
    defs[n++] = d;
    for (const char* name :
         {"Fuel Pressure", "Timing Advance", "Fuel Rail Pressure (Gauge)",
          "Commanded EGR", "Commanded Evap Purge", "Short Term Fuel Trim B1",
          "Long Term Fuel Trim B1"}) {
        if (obd2_named(name, &defs[n])) {
            ++n;
        }
    }
    if (obd2_named("Run Time Since Start", &defs[n])) {
        ++n;
    }
    d = mk(ECUIO_MOCK_REAL_REFUSED_ID, "Cam Phase Intake B1", ECUIO_VALUE_UINT,
           3, 0, 16, 0.1, 0.0, "\xC2\xB0", 1, ECUIO_SIGNAL_GROUP_ENGINE);
    d.message_id = ECUIO_OBD2_ECU_ARB_ID;
    d.byte_order = ECUIO_BYTE_ORDER_BE;
    d.mux_length = 3;
    d.mux_key = ECUIO_MOCK_REAL_REFUSED_KEY;
    defs[n++] = d;

    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = n;
    set.defs = defs;
    set.computed_count = kMockSet.computed_count;
    set.computed = kMockSet.computed;
}

}

const ecuio_signal_set_t* ecuio_mock_real_signal_set(void)
{
    static const RealSet real;
    return &real.set;
}

ecuio_status_t ecuio_mock_real_asked(const ecuio_uri_query& query,
                                     const char* profile, bool* real)
{
    *real = false;
    for (size_t i = 0; i < query.count; ++i) {
        const ecuio_uri::param& p = query.params[i];
        if (!p.is("real")) {
            continue;
        }
        const bool on = p.val_len == 1 && p.val[0] == '1';
        if (!on && !(p.val_len == 1 && p.val[0] == '0')) {
            ecuio_detail_set("?real= takes 0 or 1, not '%.*s'",
                             static_cast<int>(p.val_len), p.val);
            return ECUIO_ERR_BAD_URI;
        }
        *real = on;
    }
    if (*real && strcmp(profile, "mock") != 0) {
        ecuio_detail_set("?real=1 is the mock profile's set: it takes no "
                         "?profile=%s",
                         profile);
        return ECUIO_ERR_BAD_URI;
    }
    return ECUIO_OK;
}

static bool label_like_formula(const char* text)
{
    const char c = text[0];
    return c == '=' || c == '+' || c == '-' || c == '@' || c == '\t' ||
           c == '\r';
}

/* An enum entry's label: 1 to ECUIO_ENUM_LABEL_MAX bytes, zero after
 * its NUL, and nothing a spreadsheet runs as a formula, since a
 * recording writes it (ADR-0049) */
static bool label_ok(const ecuio_enum_entry_t& e)
{
    const void* end = memchr(e.label, '\0', sizeof e.label);
    if (end == nullptr) {
        return false;
    }
    const size_t n =
        static_cast<size_t>(static_cast<const char*>(end) - e.label);
    if (n == 0 || n > ECUIO_ENUM_LABEL_MAX) {
        return false;
    }
    for (size_t i = n; i < sizeof e.label; ++i) {
        if (e.label[i] != '\0') {
            return false;
        }
    }
    return !label_like_formula(e.label);
}

/* The def id names, or NULL */
static const ecuio_signal_def_t* def_named(const ecuio_signal_set_t* set,
                                           uint16_t id)
{
    for (uint32_t i = 0; i < set->count; ++i) {
        if (set->defs[i].id == id) {
            return &set->defs[i];
        }
    }
    return nullptr;
}

/* Whether a program can read the def id names with this age bound: a
 * number, or a computed def, which takes no bound of its own */
static bool input_ok(const ecuio_signal_set_t* set, uint16_t id,
                     uint32_t max_age_us)
{
    const ecuio_signal_def_t* d = def_named(set, id);
    if (d == nullptr) {
        return false;
    }
    if (d->flags & ECUIO_DEF_FLAG_COMPUTED) {
        return max_age_us == 0;
    }
    return d->kind == ECUIO_VALUE_UINT || d->kind == ECUIO_VALUE_INT ||
           d->kind == ECUIO_VALUE_FLOAT || d->kind == ECUIO_VALUE_ENUM;
}

/* No circle and no chain past ECUIO_COMPUTED_MAX_DEPTH (ADR-0062): each
 * program's depth settles once its computed inputs' have, so after
 * MAX_DEPTH passes an unsettled one is on a circle, reads one, or is too
 * deep. A byte per program from the heap, only for a set with a chain. */
static int check_chains(const ecuio_signal_set_t* set, uint32_t* index)
{
    bool chained = false;
    for (uint32_t p = 0; p < set->computed_count && !chained; ++p) {
        const ecuio_computed_t& c = set->computed[p];
        for (uint32_t k = 0; k < c.input_count && !chained; ++k) {
            const ecuio_signal_def_t* d = def_named(set, c.input_ids[k]);
            chained = (d->flags & ECUIO_DEF_FLAG_COMPUTED) != 0;
        }
    }
    if (!chained) {
        return ECUIO_VALIDATE_OK;
    }
    std::unique_ptr<uint8_t[]> depth(new (std::nothrow)
                                         uint8_t[set->computed_count]);
    if (!depth) {
        return ECUIO_VALIDATE_ERR_OUT_OF_MEMORY;
    }
    memset(depth.get(), 0, set->computed_count);
    for (uint32_t pass = 0; pass < ECUIO_COMPUTED_MAX_DEPTH; ++pass) {
        bool settled_one = false;
        for (uint32_t p = 0; p < set->computed_count; ++p) {
            if (depth[p] != 0) {
                continue;
            }
            const ecuio_computed_t& c = set->computed[p];
            uint32_t d = 1;
            bool ready = true;
            for (uint32_t k = 0; k < c.input_count && ready; ++k) {
                const ecuio_signal_def_t* in = def_named(set, c.input_ids[k]);
                if ((in->flags & ECUIO_DEF_FLAG_COMPUTED) == 0) {
                    continue;
                }
                const uint8_t under = depth[in->table_first];
                ready = under != 0;
                d = ready && under + 1u > d ? under + 1u : d;
            }
            if (ready && d <= ECUIO_COMPUTED_MAX_DEPTH) {
                depth[p] = static_cast<uint8_t>(d);
                settled_one = true;
            }
        }
        if (!settled_one) {
            break;
        }
    }
    for (uint32_t p = 0; p < set->computed_count; ++p) {
        if (depth[p] == 0) {
            *index = p;
            return ECUIO_VALIDATE_ERR_COMPUTED_CHAIN;
        }
    }
    return ECUIO_VALIDATE_OK;
}

/* The tables (ADR-0051): NULL only when empty, each def's range within
 * its table, each enum def's raw values strictly ascending, each label
 * and each program, then each program's inputs and the chains they
 * make */
static int check_tables(const ecuio_signal_set_t* set, uint32_t* index)
{
    if ((set->enum_count > 0 && !set->enums) ||
        (set->computed_count > 0 && !set->computed) ||
        set->enum_count > ECUIO_SET_MAX_TABLE ||
        set->computed_count > ECUIO_SET_MAX_TABLE) {
        return ECUIO_VALIDATE_ERR_TABLES_NULL;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t& d = set->defs[i];
        if (d.flags & ECUIO_DEF_FLAG_COMPUTED) {
            if (d.table_first >= set->computed_count) {
                *index = i;
                return ECUIO_VALIDATE_ERR_TABLE_RANGE;
            }
        } else if (d.kind == ECUIO_VALUE_ENUM) {
            if (uint32_t{d.table_first} + d.table_count > set->enum_count) {
                *index = i;
                return ECUIO_VALIDATE_ERR_TABLE_RANGE;
            }
            for (uint32_t k = 1; k < d.table_count; ++k) {
                const uint32_t e = uint32_t{d.table_first} + k;
                if (set->enums[e].raw <= set->enums[e - 1].raw) {
                    *index = e;
                    return ECUIO_VALIDATE_ERR_ENUM_ENTRY;
                }
            }
        }
    }
    for (uint32_t e = 0; e < set->enum_count; ++e) {
        if (!label_ok(set->enums[e])) {
            *index = e;
            return ECUIO_VALIDATE_ERR_ENUM_ENTRY;
        }
    }
    for (uint32_t p = 0; p < set->computed_count; ++p) {
        if (!ecuio_computed_check(set->computed[p])) {
            *index = p;
            return ECUIO_VALIDATE_ERR_PROGRAM;
        }
    }
    for (uint32_t p = 0; p < set->computed_count; ++p) {
        const ecuio_computed_t& c = set->computed[p];
        for (uint32_t k = 0; k < c.input_count; ++k) {
            if (!input_ok(set, c.input_ids[k], c.max_age_us[k])) {
                *index = p;
                return ECUIO_VALIDATE_ERR_COMPUTED_INPUT;
            }
        }
    }
    return check_chains(set, index);
}

static int channel_fields(const ecuio_channel_decl_t& d)
{
    if ((d.flags & ~ECUIO_CHANNEL_NO_READS) != 0 || d.reserved[0] != 0 ||
        d.reserved[1] != 0 || d.reserved[2] != 0) {
        return ECUIO_VALIDATE_ERR_CHANNEL_RESERVED;
    }
    if (d.session != ECUIO_CHANNEL_SESSION_NONE &&
        d.session != ECUIO_CHANNEL_SESSION_DEFAULT &&
        d.session != ECUIO_CHANNEL_SESSION_EXTENDED) {
        return ECUIO_VALIDATE_ERR_CHANNEL_SESSION;
    }
    return ECUIO_VALIDATE_OK;
}

static bool kline_pair(uint32_t rx, uint32_t tx)
{
    const uint32_t address = rx & 0xFFu;
    return (rx & ~0xFFu) == ECUIO_KLINE_KEY_TAG && address != 0x00 &&
           address != 0xF1 && tx == ECUIO_KLINE_TX_KEY(address);
}

/* The set checks, in order. A code that names one def, channel, entry
 * or program sets *index to it; the others leave it as the caller set
 * it. */

static int check_set(const ecuio_signal_set_t* set, uint32_t* index,
                     bool kline)
{
    if (!set) return ECUIO_VALIDATE_ERR_NULL;
    /* Before any other member: a set built for another layout has its
     * fields elsewhere. */
    if (set->layout_version != ECUIO_SIGNAL_SET_LAYOUT) return ECUIO_VALIDATE_ERR_LAYOUT;
    if (set->reserved0 != 0) return ECUIO_VALIDATE_ERR_SET_RESERVED;
    for (uint32_t i = 0; i < sizeof(set->reserved) / sizeof(set->reserved[0]); ++i) {
        if (set->reserved[i] != 0) return ECUIO_VALIDATE_ERR_SET_RESERVED;
    }
    /* An empty set (no defs) is legal: it decodes nothing, and may
     * still declare channels. */
    if (set->count > 0 && !set->defs) return ECUIO_VALIDATE_ERR_NULL;
    for (uint32_t i = 0; i < set->count; ++i) {
        int rc = ecuio_validate_signal(&set->defs[i]);
        if (rc != ECUIO_VALIDATE_OK) {
            *index = i;
            return rc;
        }
    }
    /* The bridge keys its staging buffer and model rows by def id, so
     * two defs with one id would overwrite each other's values. */
    for (uint32_t i = 0; i < set->count; ++i) {
        for (uint32_t j = 0; j < i; ++j) {
            if (set->defs[j].id == set->defs[i].id) {
                *index = i;   /* the second of the pair */
                return ECUIO_VALIDATE_ERR_DUPLICATE_ID;
            }
        }
    }
    /* A name may repeat: a recording keeps a value under its key
     * (ADR-0065) */
    /* ADR-0013: channel declarations, bounded, legal CAN
     * ids, unique rx. Negative codes so they can't collide with
     * ecuio_validate_signal's per-def returns. */
    if (set->channel_count > 0) {
        if (!set->channels) return ECUIO_VALIDATE_ERR_CHANNELS_NULL;
        if (set->channel_count > ECUIO_MAX_CHANNELS) return ECUIO_VALIDATE_ERR_CHANNEL_COUNT;
        for (uint32_t i = 0; i < set->channel_count; ++i) {
            const uint32_t rx = set->channels[i].rx_id;
            const uint32_t tx = set->channels[i].tx_id;
            const bool keyed = kline && kline_pair(rx, tx);
            if (!keyed && (rx == 0 || rx > 0x1FFFFFFFu ||
                           tx == 0 || tx > 0x1FFFFFFFu)) {
                *index = i;
                return ECUIO_VALIDATE_ERR_CHANNEL_ID;
            }
            const int fields = channel_fields(set->channels[i]);
            if (fields != ECUIO_VALIDATE_OK) {
                *index = i;
                return fields;
            }
            for (uint32_t j = 0; j < i; ++j) {
                if (set->channels[j].rx_id == rx) {
                    *index = i;   /* the second of the pair */
                    return ECUIO_VALIDATE_ERR_DUPLICATE_RX;
                }
            }
        }
    }
    return check_tables(set, index);
}

int ecuio_validate_signal_set(const ecuio_signal_set_t* set,
                              ecuio_validation_t* out)
{
    return ecuio_sf::validate_set(set, out, false);
}

int ecuio_sf::validate_set(const ecuio_signal_set_t* set,
                           ecuio_validation_t* out, bool kline)
{
    uint32_t index = UINT32_MAX;
    const int code = check_set(set, &index, kline);
    if (out) {
        ecuio_validation_t result = {};   /* reserved zero */
        result.code = code;
        result.index = index;
        *out = result;
    }
    return code;
}
