// File/layer: core/src/signal/signals.cpp | C++17, Qt-free
// Testing: UNIT: SignalsTest, SignalTablesTest (test_signals)

#include "hex.h"
#include "field_end.h"

#include <ecuio/signals.h>
#include <ecuio/internal.h>
#include <ecuio/signal_sets.h>
#include <algorithm>
#include <string.h>
#include <math.h>
#include <cmath>

/* Little-endian (Intel) bit numbering: the field's LSB sits at bit
 * `bit_offset` of byte `start_byte` and runs upward, so a 32-bit field at
 * bit 7 spans five bytes. */
static uint64_t extract_bitfield_le(const uint8_t* data,
                                     uint16_t start_byte,
                                     uint8_t bit_offset,
                                     uint8_t bit_length)
{
    uint64_t result = 0;
    uint32_t pos = static_cast<uint32_t>(start_byte) * 8u + bit_offset;
    for (uint32_t got = 0; got < bit_length;) {
        const uint32_t take = std::min(8u - (pos & 7u), bit_length - got);
        const uint64_t chunk = (data[pos >> 3] >> (pos & 7u)) & ((1u << take) - 1u);
        result |= chunk << got;
        got += take;
        pos += take;
    }
    return result;
}

static uint64_t extract_bytes_be(const uint8_t* data,
                                  uint16_t start_byte, uint8_t bit_length)
{
    uint64_t result = 0;
    const uint8_t n = bit_length / 8;
    for (uint8_t i = 0; i < n; ++i) {
        result = (result << 8) | data[static_cast<uint32_t>(start_byte) + i];
    }
    return result;
}

// trap: msb is the number of the field's top bit in start_byte, and the run goes down into the next bytes
static uint64_t extract_bit_run(const uint8_t* data, uint16_t start_byte,
                                 uint8_t msb, uint8_t bit_length)
{
    uint64_t result = 0;
    uint32_t pos = static_cast<uint32_t>(start_byte) * 8u + (7u - msb);
    for (uint32_t got = 0; got < bit_length;) {
        const uint32_t room = 8u - (pos & 7u);
        const uint32_t take = std::min(room, bit_length - got);
        const uint64_t chunk = (data[pos >> 3] >> (room - take)) & ((1u << take) - 1u);
        result = (result << take) | chunk;
        got += take;
        pos += take;
    }
    return result;
}

/* The longest mux key: a service echo and a 2-byte identifier, as in
 * 62 <DID>. The validator, the decoder and the gate all stop here. */
static const uint8_t kMuxMaxBytes = 3;

/* Reads the def's mux key into *out_key, first byte most significant
 * whatever the byte_order (the key is a byte sequence). False when the key
 * ends past payload_len; the caller has checked mux_length. Shared by
 * decode and the frame gate so they agree on which payloads carry the key. */
static bool read_mux_key(const ecuio_signal_def_t* signal,
                         const uint8_t* payload, uint32_t payload_len,
                         uint32_t* out_key)
{
    const uint32_t key_end =
        static_cast<uint32_t>(signal->mux_offset) + signal->mux_length;
    if (key_end > payload_len) {
        return false;
    }
    uint32_t key = 0;
    for (uint8_t i = 0; i < signal->mux_length; ++i) {
        key = (key << 8) | payload[signal->mux_offset + i];
    }
    *out_key = key;
    return true;
}

/* The kinds ecuio_decode_signal decodes: numbers, and an enum's raw
 * number. */
static bool is_decodable_kind(uint8_t kind)
{
    return kind == ECUIO_VALUE_UINT || kind == ECUIO_VALUE_INT ||
           kind == ECUIO_VALUE_FLOAT || kind == ECUIO_VALUE_ENUM;
}

static bool is_computed(const ecuio_signal_def_t* signal)
{
    return (signal->flags & ECUIO_DEF_FLAG_COMPUTED) != 0;
}

/* The kinds ecuio_decode_text decodes: byte fields shown as text. */
static bool is_text_kind(uint8_t kind)
{
    return kind == ECUIO_VALUE_TEXT || kind == ECUIO_VALUE_HEX;
}

static bool is_known_byte_order(uint8_t byte_order)
{
    return byte_order == ECUIO_BYTE_ORDER_LE ||
           byte_order == ECUIO_BYTE_ORDER_BE ||
           byte_order == ECUIO_BYTE_ORDER_BE_BITS;
}

/* A spreadsheet runs a cell starting with one of these as a formula,
 * quoted or not */
static bool starts_like_formula(const char* text)
{
    const char c = text[0];
    return c == '=' || c == '+' || c == '-' || c == '@' || c == '\t' ||
           c == '\r';
}

/* A big-endian field is whole bytes; the extractor can't read less. */
static bool is_whole_bytes(const ecuio_signal_def_t* signal)
{
    return signal->bit_offset == 0 && (signal->bit_length % 8) == 0;
}

// trap: a run in one byte or of whole bytes from a byte's top is little-endian's or big-endian's to say, so one address has one key
static bool is_bit_run(const ecuio_signal_def_t* signal)
{
    return ecuio_field_lead_bits(signal->byte_order, signal->bit_offset) +
                   signal->bit_length > 8 &&
           !(signal->bit_offset == 7 && (signal->bit_length % 8) == 0);
}

static uint8_t max_bits(uint8_t kind)
{
    return kind == ECUIO_VALUE_UINT || kind == ECUIO_VALUE_INT ? 64 : 32;
}

static int bits_refusal(const ecuio_signal_def_t* def)
{
    if (def->bit_length == 0 || def->bit_length > max_bits(def->kind) ||
        def->bit_offset > 7) {
        return ECUIO_DECODE_ERR_BAD_PARAMS;
    }
    if ((def->byte_order == ECUIO_BYTE_ORDER_BE && !is_whole_bytes(def)) ||
        (def->byte_order == ECUIO_BYTE_ORDER_BE_BITS && !is_bit_run(def))) {
        return ECUIO_DECODE_ERR_BAD_PARAMS;
    }
    return ECUIO_DECODE_OK;
}

static uint64_t extract_raw(const ecuio_signal_def_t* def, const uint8_t* data)
{
    switch (def->byte_order) {
    case ECUIO_BYTE_ORDER_BE:
        return extract_bytes_be(data, def->start_byte, def->bit_length);
    case ECUIO_BYTE_ORDER_BE_BITS:
        return extract_bit_run(data, def->start_byte, def->bit_offset,
                               def->bit_length);
    default:
        return extract_bitfield_le(data, def->start_byte, def->bit_offset,
                                   def->bit_length);
    }
}

// trap: a raw past 2^53 is the nearest double, and a FLOAT's raw is its binary32 pattern in host order whichever byte order the payload used
static int scaled_value(const ecuio_signal_def_t* def, uint64_t raw,
                        double* out_value)
{
    double number;
    switch (def->kind) {
    case ECUIO_VALUE_UINT:
    case ECUIO_VALUE_ENUM:
        number = static_cast<double>(raw);
        break;
    case ECUIO_VALUE_INT: {
        if (def->bit_length < 64 && (raw & (1ull << (def->bit_length - 1)))) {
            raw |= (~0ull << def->bit_length);
        }
        int64_t signed_raw;
        memcpy(&signed_raw, &raw, sizeof signed_raw);
        number = static_cast<double>(signed_raw);
        break;
    }
    case ECUIO_VALUE_FLOAT: {
        const uint32_t pattern = static_cast<uint32_t>(raw);
        float raw_float;
        memcpy(&raw_float, &pattern, sizeof raw_float);
        number = static_cast<double>(raw_float);
        break;
    }
    default:
        return ECUIO_DECODE_ERR_UNSUPPORTED;
    }
    *out_value = number * def->scale + def->offset;
    return ECUIO_DECODE_OK;
}

static bool all_zero(const void* bytes, size_t n)
{
    const unsigned char* p = static_cast<const unsigned char*>(bytes);
    for (size_t i = 0; i < n; ++i) {
        if (p[i] != 0) {
            return false;
        }
    }
    return true;
}

int ecuio_decode_signal(const ecuio_signal_def_t* signal,
                        const uint8_t* frame_payload,
                        uint16_t payload_len,
                        double* out_value)
{
    if (!signal || !frame_payload || !out_value) {
        return ECUIO_DECODE_ERR_NULL;
    }

    /* Kind and byte order FIRST, before the bit parameters. A computed
     * def's value comes from other values, never a frame. */
    if (!is_decodable_kind(signal->kind) ||
        !is_known_byte_order(signal->byte_order) || is_computed(signal)) {
        return ECUIO_DECODE_ERR_UNSUPPORTED;
    }

    const int bad = bits_refusal(signal);
    if (bad != ECUIO_DECODE_OK) {
        return bad;
    }
    if (signal->kind == ECUIO_VALUE_FLOAT &&
        (signal->bit_offset != 0 || signal->bit_length != 32 ||
         signal->byte_order == ECUIO_BYTE_ORDER_BE_BITS)) {
        return ECUIO_DECODE_ERR_UNSUPPORTED;   /* binary32 only */
    }

    if (ecuio_numeric_field_end(*signal) > payload_len) {
        return ECUIO_DECODE_ERR_PAST_PAYLOAD;
    }

    /* MUX check (if enabled) */
    if (signal->mux_length > 0) {
        if (signal->mux_length > kMuxMaxBytes) {
            return ECUIO_DECODE_ERR_BAD_PARAMS;
        }
        uint32_t key = 0;
        if (!read_mux_key(signal, frame_payload, payload_len, &key)) {
            return ECUIO_DECODE_ERR_PAST_PAYLOAD;
        }
        if (key != signal->mux_key) {
            return ECUIO_DECODE_ERR_MUX_MISMATCH;
        }
    }

    return scaled_value(signal, extract_raw(signal, frame_payload), out_value);
}

int ecuio_decode_text(const ecuio_signal_def_t* signal,
                      const uint8_t* frame_payload,
                      uint16_t payload_len,
                      char* out,
                      uint32_t out_cap)
{
    if (!signal || !frame_payload || !out || out_cap == 0) {
        return ECUIO_DECODE_ERR_NULL;
    }

    /* Kind and byte order first, as in ecuio_decode_signal; the order
     * means nothing to bytes, but an unknown one is still a def the
     * validator refuses. */
    if (!is_text_kind(signal->kind) ||
        !is_known_byte_order(signal->byte_order) ||
        signal->byte_order == ECUIO_BYTE_ORDER_BE_BITS) {
        return ECUIO_DECODE_ERR_UNSUPPORTED;
    }
    if (signal->bit_length != 0 || signal->bit_offset != 0 ||
        signal->byte_length > ECUIO_FRAME_DATA_MAX) {
        return ECUIO_DECODE_ERR_BAD_PARAMS;
    }

    /* The field: byte_length bytes from start_byte, or the rest of the
     * payload. An empty field has nothing to show. */
    if (signal->start_byte >= payload_len) {
        return ECUIO_DECODE_ERR_PAST_PAYLOAD;
    }
    uint32_t n = signal->byte_length;
    if (n == 0) {
        n = static_cast<uint32_t>(payload_len) - signal->start_byte;
    } else if (static_cast<uint32_t>(signal->start_byte) + n > payload_len) {
        return ECUIO_DECODE_ERR_PAST_PAYLOAD;
    }

    if (signal->mux_length > 0) {
        if (signal->mux_length > kMuxMaxBytes) {
            return ECUIO_DECODE_ERR_BAD_PARAMS;
        }
        uint32_t key = 0;
        if (!read_mux_key(signal, frame_payload, payload_len, &key)) {
            return ECUIO_DECODE_ERR_PAST_PAYLOAD;
        }
        if (key != signal->mux_key) {
            return ECUIO_DECODE_ERR_MUX_MISMATCH;
        }
    }

    const uint8_t* field = frame_payload + signal->start_byte;
    uint32_t pos = 0;
    if (signal->kind == ECUIO_VALUE_HEX) {
        for (uint32_t i = 0; i < n; ++i) {
            /* A pair, its separator and the NUL must all fit, so a cut
             * text ends on a whole pair. */
            const uint32_t need = (i > 0) ? 3u : 2u;
            if (pos + need + 1u > out_cap) {
                break;
            }
            if (i > 0) {
                out[pos++] = ' ';
            }
            out[pos++] = ecuio_hex::digit(field[i] >> 4);
            out[pos++] = ecuio_hex::digit(field[i]);
        }
    } else {
        for (uint32_t i = 0; i < n && pos + 1u < out_cap; ++i) {
            const uint8_t c = field[i];
            out[pos++] =
                (c >= 0x20u && c <= 0x7Eu) ? static_cast<char>(c) : '.';
        }
    }
    out[pos] = '\0';
    return ECUIO_DECODE_OK;
}

int ecuio_def_range(const ecuio_signal_def_t* def, double* lo, double* hi)
{
    if (!def || !lo || !hi) {
        return ECUIO_DECODE_ERR_NULL;
    }
    /* The decoder's order: the kind and byte order, then the bits, then the
     * FLOAT check. Text kinds and a computed def have no field to bound,
     * and a FLOAT's field holds any binary32. */
    if (!is_decodable_kind(def->kind) ||
        !is_known_byte_order(def->byte_order) || is_computed(def)) {
        return ECUIO_DECODE_ERR_UNSUPPORTED;
    }
    const int bad = bits_refusal(def);
    if (bad != ECUIO_DECODE_OK) {
        return bad;
    }
    if (def->kind == ECUIO_VALUE_FLOAT) {
        return ECUIO_DECODE_ERR_UNSUPPORTED;
    }

    /* UINT and ENUM scale the raw number as the decoder does */
    const int n = def->bit_length;
    double raw_lo = 0.0;
    double raw_hi = ldexp(1.0, n) - 1.0;
    if (def->kind == ECUIO_VALUE_INT) {
        raw_lo = -ldexp(1.0, n - 1);
        raw_hi = ldexp(1.0, n - 1) - 1.0;
    }
    const double a = raw_lo * def->scale + def->offset;
    const double b = raw_hi * def->scale + def->offset;
    /* A scale of 0, inf or NaN, an offset NaN or an end past the double
     * range leaves no span a UI can scale to */
    if (!std::isfinite(a) || !std::isfinite(b) || a == b) {
        return ECUIO_DECODE_ERR_BAD_PARAMS;
    }
    *lo = a <= b ? a : b;
    *hi = a <= b ? b : a;
    return ECUIO_DECODE_OK;
}

const char* ecuio_enum_label(const ecuio_signal_set_t* set,
                             const ecuio_signal_def_t* signal, uint32_t raw)
{
    if (!set || !signal || signal->kind != ECUIO_VALUE_ENUM ||
        is_computed(signal) || !set->enums ||
        uint32_t{signal->table_first} + signal->table_count > set->enum_count) {
        return nullptr;
    }
    /* The validator keeps each def's raw values strictly ascending */
    uint32_t lo = signal->table_first;
    uint32_t hi = lo + signal->table_count;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        const uint32_t at = set->enums[mid].raw;
        if (at == raw) {
            return set->enums[mid].label;
        }
        if (at < raw) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return nullptr;
}

int ecuio_def_applies_to_frame(const ecuio_signal_def_t* signal,
                               const ecuio_frame_t* frame)
{
    if (!signal || !frame) {
        return 0;
    }

    /* An error report's ID is its error class (SocketCAN), not a
     * message, and its bytes are the error's detail. A computed def's
     * message_id 0 names no frame. */
    if ((frame->flags & ECUIO_FRAME_FLAG_ERROR) || is_computed(signal)) {
        return 0;
    }

    /* Arb ID gate */
    if (frame->arbitration_id != signal->message_id) {
        return 0;
    }

    /* Mux gate (if enabled). A key length decode would reject doesn't
     * apply either. */
    if (signal->mux_length > 0) {
        if (signal->mux_length > kMuxMaxBytes) {
            return 0;
        }
        uint32_t len = frame->data_length;
        if (len > sizeof(frame->data)) {
            len = sizeof(frame->data);
        }
        uint32_t key = 0;
        if (!read_mux_key(signal, frame->data, len, &key) ||
            key != signal->mux_key) {
            return 0;
        }
    }

    return 1;
}

static constexpr uint32_t kDefFlags =
    ECUIO_DEF_FLAG_COMPUTED | ECUIO_DEF_FLAG_DESCRIBED;

static int field_shape_error(const ecuio_signal_def_t* signal)
{
    if (is_text_kind(signal->kind)) {
        if (signal->bit_length != 0) {
            return ECUIO_VALIDATE_ERR_BIT_LENGTH;
        }
        if (signal->bit_offset != 0) {
            return ECUIO_VALIDATE_ERR_BIT_OFFSET;
        }
        if (signal->byte_order == ECUIO_BYTE_ORDER_BE_BITS) {
            return ECUIO_VALIDATE_ERR_BYTE_ORDER;
        }
        if (signal->byte_length > ECUIO_FRAME_DATA_MAX) {
            return ECUIO_VALIDATE_ERR_BYTE_LENGTH;
        }
        return ECUIO_VALIDATE_OK;
    }
    if (signal->bit_length == 0 || signal->bit_length > max_bits(signal->kind)) {
        return ECUIO_VALIDATE_ERR_BIT_LENGTH;
    }
    if (signal->bit_offset > 7) {
        return ECUIO_VALIDATE_ERR_BIT_OFFSET;
    }
    return signal->byte_length != 0 ? ECUIO_VALIDATE_ERR_BYTE_LENGTH
                                    : ECUIO_VALIDATE_OK;
}

static int kind_order_error(const ecuio_signal_def_t* signal)
{
    if (signal->byte_order == ECUIO_BYTE_ORDER_BE && !is_whole_bytes(signal)) {
        return ECUIO_VALIDATE_ERR_BIG_ENDIAN;
    }
    if (signal->byte_order == ECUIO_BYTE_ORDER_BE_BITS) {
        if (signal->kind == ECUIO_VALUE_FLOAT) {
            return ECUIO_VALIDATE_ERR_BYTE_ORDER;
        }
        if (!is_bit_run(signal)) {
            return ECUIO_VALIDATE_ERR_BIT_RUN;
        }
    }
    if (signal->kind == ECUIO_VALUE_FLOAT &&
        (signal->bit_length != 32 || signal->bit_offset != 0)) {
        return ECUIO_VALIDATE_ERR_FLOAT32;
    }
    if (signal->kind == ECUIO_VALUE_ENUM &&
        (signal->scale != 1.0 || signal->offset != 0.0 ||
         signal->table_count > ECUIO_ENUM_MAX_ENTRIES)) {
        return ECUIO_VALIDATE_ERR_ENUM;
    }
    return ECUIO_VALIDATE_OK;
}

int ecuio_validate_signal(const ecuio_signal_def_t* signal)
{
    if (!signal) {
        return ECUIO_VALIDATE_ERR_NULL;
    }

    /* The decoders reject every other kind and byte order, so a def of
     * one could register and then never decode. */
    if (!is_decodable_kind(signal->kind) && !is_text_kind(signal->kind)) {
        return ECUIO_VALIDATE_ERR_KIND;
    }
    if (!is_known_byte_order(signal->byte_order)) {
        return ECUIO_VALIDATE_ERR_BYTE_ORDER;
    }

    if (is_computed(signal)) {
        /* No frame carries it: everything that would read one is zero,
         * and the program in the set's table is the arithmetic. */
        if (signal->kind != ECUIO_VALUE_UINT ||
            signal->byte_order != ECUIO_BYTE_ORDER_LE ||
            signal->message_id != 0 || signal->mux_offset != 0 ||
            signal->mux_length != 0 || signal->mux_key != 0 ||
            signal->start_byte != 0 || signal->bit_offset != 0 ||
            signal->bit_length != 0 || signal->byte_length != 0 ||
            signal->scale != 1.0 || signal->offset != 0.0 ||
            signal->table_count != 0) {
            return ECUIO_VALIDATE_ERR_COMPUTED;
        }
    } else {
        /* A text kind is a byte field (no bit parameters, byte_length within
         * a frame); a numeric kind is bits, and byte_length is the text
         * kinds' alone: the shapes ecuio_decode_text and _signal take. */
        const int shape = field_shape_error(signal);
        if (shape != ECUIO_VALIDATE_OK) {
            return shape;
        }

        /* Any region a one-byte mux_offset names fits ECUIO_FRAME_DATA_MAX,
         * so only decode can find the key past the end. */
        if (signal->mux_length > kMuxMaxBytes) {
            return ECUIO_VALIDATE_ERR_MUX_LENGTH;
        }
        if (signal->mux_length > 0) {
            /* 0xFF, 0xFFFF or 0xFFFFFF: the shift is at most 24 bits */
            const uint32_t mux_max = (1u << (8u * signal->mux_length)) - 1u;
            if (signal->mux_key > mux_max) {
                return ECUIO_VALIDATE_ERR_MUX_KEY;
            }
        }

        const int order = kind_order_error(signal);
        if (order != ECUIO_VALIDATE_OK) {
            return order;
        }
    }

    /* Last byte MUST be null: guarantees C-string fits in fixed buffer */
    if (signal->name[sizeof(signal->name) - 1] != '\0') {
        return ECUIO_VALIDATE_ERR_NAME;
    }
    if (signal->unit[sizeof(signal->unit) - 1] != '\0') {
        return ECUIO_VALIDATE_ERR_UNIT;
    }
    /* A recording writes both into signals.csv, where a spreadsheet runs
     * a cell starting with one of these as a formula (ADR-0049) */
    if (starts_like_formula(signal->name) ||
        starts_like_formula(signal->unit)) {
        return ECUIO_VALIDATE_ERR_FORMULA;
    }

    if (signal->decimal_places > 3) {
        return ECUIO_VALIDATE_ERR_DECIMALS;
    }

    /* Zero, so a later field can take this room and existing sets still
     * load. ECUIO_DEF_FLAG_COMPUTED is the one flag; plot_rank and group
     * take any value; the table fields are an enum's or a computed def's
     * alone. */
    const bool tabled = signal->kind == ECUIO_VALUE_ENUM || is_computed(signal);
    if (signal->reserved0 != 0 ||
        !all_zero(signal->mux_reserved, sizeof signal->mux_reserved) ||
        !all_zero(signal->display_reserved, sizeof signal->display_reserved) ||
        (signal->flags & ~kDefFlags) != 0 || signal->quantity_reserved != 0 ||
        (!tabled && (signal->table_first != 0 || signal->table_count != 0)) ||
        !all_zero(signal->reserved, sizeof signal->reserved)) {
        return ECUIO_VALIDATE_ERR_RESERVED;
    }

    return ECUIO_VALIDATE_OK;
}

/* Imperial conversions, keyed by the decoded unit: to = from * scale +
 * offset, with extra decimal places where the new unit is coarser. */
struct display_conversion {
    const char* from;
    const char* to;
    double scale;
    double offset;
    uint8_t extra_decimals;
};

static const display_conversion kImperial[] = {
    {"km/h",              "mph",               0.621371192237334, 0.0,  0},
    {"\xC2\xB0" "C",      "\xC2\xB0" "F",      1.8,               32.0, 0},
    {"kPa",               "psi",               0.145037737730209, 0.0,  1},
    /* 100 kPa; psi is finer than bar, so no extra place */
    {"bar",               "psi",               14.5037737730209,  0.0,  0},
    {"g/s",               "lb/min",            0.132277357312033, 0.0,  1},
    {"km",                "mi",                0.621371192237334, 0.0,  0},
    /* Conventional inches of water: 25.4 mm at 1000 kg/m3, standard g */
    {"Pa",                "inH2O",             1.0 / 249.08891,   0.0,  2},
    /* US gallons */
    {"L/h",               "gal/h",             1.0 / 3.785411784, 0.0,  1},
    {"N\xC2\xB7m",        "lb\xC2\xB7" "ft",   0.737562149277265, 0.0,  0},
};

int ecuio_display_convert(const char* unit, uint8_t decimal_places,
                          double value, uint32_t units,
                          ecuio_display_value_t* out)
{
    if (!unit || !out) {
        return ECUIO_DISPLAY_ERR_NULL;
    }
    if (units != ECUIO_UNITS_METRIC && units != ECUIO_UNITS_IMPERIAL) {
        return ECUIO_DISPLAY_ERR_UNITS;
    }

    ecuio_display_value_t result;
    memset(&result, 0, sizeof result);
    result.value = value;
    result.decimal_places = decimal_places;
    /* Bounded copy: a def's unit is at most 15 bytes, but this takes
     * any string */
    size_t n = strlen(unit);
    if (n >= sizeof result.unit) {
        n = sizeof result.unit - 1;
    }
    memcpy(result.unit, unit, n);

    if (units == ECUIO_UNITS_IMPERIAL) {
        for (const display_conversion& c : kImperial) {
            if (strcmp(unit, c.from) == 0) {
                result.value = value * c.scale + c.offset;
                memset(result.unit, 0, sizeof result.unit);
                memcpy(result.unit, c.to, strlen(c.to));
                const unsigned dp =
                    static_cast<unsigned>(decimal_places) + c.extra_decimals;
                result.decimal_places = static_cast<uint8_t>(dp > 3u ? 3u : dp);
                result.converted = 1;
                break;
            }
        }
    }
    *out = result;
    return ECUIO_DISPLAY_OK;
}

const char* ecuio_signal_group_name(uint32_t group)
{
    /* ECUIO_SIGNAL_GROUP_*, by code (ADR-0050) */
    static const char* const kNames[] = {
        "Other",     "Engine",  "Air",        "Fuel",        "Oxygen sensors",
        "Emissions", "Vehicle", "Electrical", "Diagnostics",
    };
    return group < sizeof kNames / sizeof kNames[0] ? kNames[group] : "";
}
