// File/layer: core/src/recording/recording_rows.h | internal, C++17, Qt-free,
//             header-only; ALL platforms
// Testing: UNIT: RecordingRowsTest, RecordingTest, ConditionRecordingTest,
//          JsonTest (test_core); CsvExportTest and CsvGuessTest
//          (kSparseTimes); FolderExportTest (the cond lines);
//          FUZZ: fuzz_recording, fuzz_json, fuzz_export
//
// The rows of a recording as the reader parses them (ADR-0049):
// signals.csv's and markers.csv's CSV rows, events.log's header lines and
// its activity lines. Pure and allocation-light, so the reader's one pass
// and its fuzz target share one parser. A recording comes from anywhere:
// every field is bounds-checked, and a refusal says why in words that
// never hold the row's text.

#ifndef ECUIO_RECORDING_ROWS_H
#define ECUIO_RECORDING_ROWS_H

#include "civil_days.h"
#include "ecuio/recording.h"

#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

#include <locale.h> /* the C locale's strtod: _strtod_l, strtod_l */
#if defined(__APPLE__)
#include <xlocale.h>
#endif

namespace ecuio_recording_rows {

/* The longest row read, its line ending left out: a text value as long as
 * ECUIO_DECODE_TEXT_MAX with every byte a doubled quote, with room */
constexpr size_t kRowMax = 32768;
constexpr size_t kNameMax = 31; /* ecuio_signal_def_t's name, terminated */
constexpr size_t kUnitMax = 15;
/* The wide CSV's sweep (ADR-0056 "a sparse column and the
 * sweep"): a column whose usual interval is over this many times the other
 * columns' paces no row; the CSV guess's note says so by its fill */
constexpr uint64_t kSparseTimes = 16;

constexpr const char* kSignalsHeader = "host_us,signal,value,unit";
constexpr const char* kMarkersHeader = "host_us,label";
constexpr const char* kFormat2 = "ecuio session recording, format 2 (ADR-0049)";
/* Format 2's shape, its signal lines' kind also "enum" and each enum
 * signal's labels on label lines (ADR-0049) */
constexpr const char* kFormat3 = "ecuio session recording, format 3 (ADR-0049)";
/* Format 4 keeps a signal's values, labels and picks under its key, and
 * a signal line gives the key before the name (ADR-0065) */
constexpr const char* kFormat4 = "ecuio session recording, format 4 (ADR-0049)";
constexpr size_t kLabelMax = 27; /* ECUIO_ENUM_LABEL_MAX */
constexpr const char* kFormat1End = "session recording (ADR-0017)";
/* Format 3's "signal file  signals.json,<SHA-256>" (ADR-0051
 * 4): the signal file the recording was decoded with, copied beside it */
constexpr const char* kSignalFileKey = "signal file  ";
constexpr const char* kSignalFileName = ECUIO_REC_PROFILE;
constexpr size_t kSha256Hex = 64;
/* "plugin  <id>,<version>,<variant>" after it (ADR-0052): the
 * plugin variant that decoded the recording, whose merged set the
 * signal file is; one line for each part of a merged set that is a
 * plugin's variant, in merge order (ADR-0065) */
constexpr const char* kPluginKey = "plugin  ";
/* "conversation  <id>,<version>,<SHA-256>,<rx> <rx> ..." after them
 * (ADR-0066): the plugin part whose code talked to the
 * session's modules, its module's hash, and the response IDs of the
 * channels it was bound to, in channel order */
constexpr const char* kConversationKey = "conversation  ";
/* "consent  <fingerprint>,<UTC second>" after it (ADR-0066 of
 * 2026-11-23): the plugin's fingerprint, 64 hex digits, and the second
 * its consent was given; only for a part that talks with a consent
 * applied, never behind the test door or on a bus no car is on */
constexpr const char* kConsentKey = "consent  ";
/* "module  <rx>,<state>" (ADR-0065): a module not open when the
 * recording began, closed or no-room; the timed `module` lines say each
 * change after it */
constexpr const char* kModuleKey = "module  ";
/* "session  <rx>,03": a module whose extended session may be asked */
constexpr const char* kSessionKey = "session  ";
/* "conditions  conditions.json,<SHA-256>" after it (ADR-0063):
 * the set of conditions the session judged, copied beside it */
constexpr const char* kConditionsKey = "conditions  ";
constexpr const char* kConditionsName = ECUIO_REC_CONDITIONS;

/* A UTF-8 byte-order mark's length at the start of a header row, or 0 */
inline size_t bom_length(const char* p, size_t n)
{
    return n >= 3 && static_cast<unsigned char>(p[0]) == 0xEF &&
                   static_cast<unsigned char>(p[1]) == 0xBB &&
                   static_cast<unsigned char>(p[2]) == 0xBF
               ? 3
               : 0;
}

inline bool equals(const char* p, size_t n, const char* text)
{
    const size_t m = std::strlen(text);
    return n == m && std::memcmp(p, text, n) == 0;
}

inline bool starts_with(const char* p, size_t n, const char* text)
{
    const size_t m = std::strlen(text);
    return n >= m && std::memcmp(p, text, m) == 0;
}

/* A decimal count, the whole of [p, p + n); false past UINT64_MAX */
inline bool parse_count(const char* p, size_t n, uint64_t* out)
{
    if (n == 0) {
        return false;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] < '0' || p[i] > '9') {
            return false;
        }
        const auto d = static_cast<uint64_t>(p[i] - '0');
        if (v > (UINT64_MAX - d) / 10) {
            return false;
        }
        v = v * 10 + d;
    }
    *out = v;
    return true;
}

/* strtod in the C locale, whatever the process's LC_NUMERIC (Qt sets it
 * from the environment, a comma in German): the locale is made once and
 * shared, since localeconv and setlocale aren't thread-safe */
inline double c_strtod(const char* text)
{
#ifdef _WIN32
    static _locale_t c = _create_locale(LC_NUMERIC, "C");
    return c != nullptr ? _strtod_l(text, nullptr, c)
                        : std::strtod(text, nullptr);
#else
    static locale_t c = newlocale(LC_NUMERIC_MASK, "C", locale_t{});
    return c != locale_t{} ? strtod_l(text, nullptr, c)
                           : std::strtod(text, nullptr);
#endif
}

/* The double nearest the decimal text [p, p + n), already judged a number
 * by parse_number: c_strtod (correctly rounded) on the value rewritten as
 * "0." and the significant digits, "e", one exponent, so no library sees
 * leading zeros against an exponent past its range (MSVC gives infinity
 * for 0.0...01e1000000). Digits past 800 are one nonzero digit at most:
 * the nearest double needs about 770, and one kept past them stops a tie
 * reading as exact. */
inline double nearest_double(const char* p, size_t n)
{
    size_t i = 0;
    bool negative = false;
    if (i < n && (p[i] == '-' || p[i] == '+')) {
        negative = p[i] == '-';
        ++i;
    }
    std::string digits;  /* from the first nonzero */
    long long place = 0; /* the point's place after digits' first */
    bool past_point = false;
    bool rest_nonzero = false;
    for (; i < n && ((p[i] >= '0' && p[i] <= '9') || p[i] == '.'); ++i) {
        if (p[i] == '.') {
            past_point = true;
            continue;
        }
        if (digits.empty() && p[i] == '0') {
            if (past_point) {
                --place; /* a leading zero after the point */
            }
            continue;
        }
        if (!past_point) {
            ++place;
        }
        if (digits.size() < 800) {
            digits += p[i];
        } else {
            rest_nonzero = rest_nonzero || p[i] != '0';
        }
    }
    long long exponent = 0;
    if (i < n && (p[i] == 'e' || p[i] == 'E')) {
        ++i;
        bool neg_exp = false;
        if (i < n && (p[i] == '-' || p[i] == '+')) {
            neg_exp = p[i] == '-';
            ++i;
        }
        for (; i < n && p[i] >= '0' && p[i] <= '9'; ++i) {
            if (exponent < 1000000000LL) {
                exponent = exponent * 10 + (p[i] - '0');
            }
        }
        exponent = neg_exp ? -exponent : exponent;
    }
    if (digits.empty()) {
        return negative ? -0.0 : 0.0;
    }
    if (rest_nonzero) {
        digits += '1';
    }
    while (digits.size() > 1 && digits.back() == '0') {
        digits.pop_back();
    }
    /* 0.<digits> times 10^(place + exponent); past 400 either way it is
     * infinite or 0 for 801 digits, so the exponent stays small */
    long long e = place + exponent;
    e = e > 400 ? 400 : e < -1200 ? -1200 : e;
    std::string text = negative ? "-0." : "0.";
    text += digits;
    text += 'e';
    text += std::to_string(e);
    return c_strtod(text.c_str());
}

/* A value as signals.csv holds it: 12 significant digits ('g', 12) with
 * a '.' whatever the locale. The recorder and the frames reader both
 * form it, so both read back the same double. A value that isn't finite is
 * nan, inf or -inf, the words parse_number takes, on every C library
 * (MSVC's %g writes -nan(ind), which none reads). */
// trap: 17 digits from 1e12 in either sign, so a 48-bit counter reads back exact; the wide CSV, the import and a condition's value form it too
inline void append_value(std::string& out, double v)
{
    if (std::isnan(v)) {
        out += "nan";
        return;
    }
    if (std::isinf(v)) {
        out += v < 0 ? "-inf" : "inf";
        return;
    }
    char buf[40];
    const int n =
        std::snprintf(buf, sizeof buf, "%.*g", std::fabs(v) >= 1e12 ? 17 : 12, v);
    if (n <= 0) {
        return;
    }
    /* The locale is set once at startup (Qt sets LC_NUMERIC), before any
     * recorder or reader runs; this only reads its decimal point */
    // NOLINTNEXTLINE(concurrency-mt-unsafe)
    const char* point = std::localeconv()->decimal_point;
    if (point == nullptr || point[0] == '\0') {
        point = ".";
    }
    const size_t pn = std::strlen(point);
    const auto len = static_cast<size_t>(n < static_cast<int>(sizeof buf)
                                             ? n
                                             : static_cast<int>(sizeof buf) - 1);
    for (size_t i = 0; i < len; ++i) {
        if (i + pn <= len && std::memcmp(buf + i, point, pn) == 0) {
            out += '.';
            i += pn - 1;
        } else {
            out += buf[i];
        }
    }
}

/* A number as "%.12g" writes it (and "inf", "-inf", "nan"), the whole of
 * [p, p + n), with a '.' whatever the locale, as the double nearest it:
 * digit by digit where that is exact (every significant digit kept, the
 * digits under 2^53 and a power of ten within 22, so one correctly
 * rounded step), else through nearest_double. Which covers every value
 * the writer formats at the first, and a 17-digit shortest text, which a
 * second rounding would land a unit off, at the second. */
inline bool parse_number(const char* p, size_t n, double* out)
{
    size_t i = 0;
    bool negative = false;
    if (i < n && (p[i] == '-' || p[i] == '+')) {
        negative = p[i] == '-';
        ++i;
    }
    if (n - i == 3 && (std::memcmp(p + i, "inf", 3) == 0 ||
                       std::memcmp(p + i, "nan", 3) == 0)) {
        const bool inf = p[i] == 'i';
        const double v = inf ? std::numeric_limits<double>::infinity()
                             : std::numeric_limits<double>::quiet_NaN();
        *out = negative ? -v : v;
        return true;
    }
    uint64_t mantissa = 0;
    int digits = 0;
    int exponent = 0;
    bool any = false;
    bool dropped = false; /* a nonzero digit past the 19 kept */
    bool capped = false;  /* the exponent's text past what's counted */
    for (; i < n && p[i] >= '0' && p[i] <= '9'; ++i) {
        any = true;
        if (digits < 19) {
            mantissa = mantissa * 10 + static_cast<uint64_t>(p[i] - '0');
            if (mantissa != 0) {
                ++digits;
            }
        } else {
            dropped = dropped || p[i] != '0';
            ++exponent;
        }
    }
    if (i < n && p[i] == '.') {
        ++i;
        for (; i < n && p[i] >= '0' && p[i] <= '9'; ++i) {
            any = true;
            if (digits < 19) {
                mantissa = mantissa * 10 + static_cast<uint64_t>(p[i] - '0');
                if (mantissa != 0) {
                    ++digits;
                }
                --exponent;
            } else {
                dropped = dropped || p[i] != '0';
            }
        }
    }
    if (!any) {
        return false;
    }
    if (i < n && (p[i] == 'e' || p[i] == 'E')) {
        ++i;
        bool neg_exp = false;
        if (i < n && (p[i] == '-' || p[i] == '+')) {
            neg_exp = p[i] == '-';
            ++i;
        }
        if (i == n) {
            return false;
        }
        int e = 0;
        for (; i < n && p[i] >= '0' && p[i] <= '9'; ++i) {
            if (e < 100000) {
                e = e * 10 + (p[i] - '0');
            } else {
                capped = true; /* an exponent past the cap: strtod's */
            }
        }
        exponent += neg_exp ? -e : e;
    }
    if (i != n) {
        return false;
    }
    /* The kept digits are under 1e19, the dropped ones under one of their
     * last place: past these the value is infinite or 0 at once, whatever
     * the digits (1e-999999 costs what ordinary numbers do) */
    if (!capped && (mantissa == 0 || exponent < -343)) {
        *out = negative ? -0.0 : 0.0;
        return true;
    }
    if (!capped && exponent > 308) {
        *out = negative ? -std::numeric_limits<double>::infinity()
                        : std::numeric_limits<double>::infinity();
        return true;
    }
    /* Exact digit by digit only with every digit kept, under 2^53 and a
     * power of ten in the table: else strtod's one rounding */
    if (capped || dropped || mantissa > (uint64_t{1} << 53) || exponent > 22 ||
        exponent < -22) {
        *out = nearest_double(p, n);
        return true;
    }
    static const double kPow10[] = {
        1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
        1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    double v = static_cast<double>(mantissa);
    v = exponent >= 0 ? v * kPow10[exponent] : v / kPow10[-exponent];
    *out = negative ? -v : v;
    return true;
}

/* The decimal places a number's text shows: its digits after the point,
 * before any exponent */
inline unsigned decimals_shown(const char* p, size_t n)
{
    const void* dot = std::memchr(p, '.', n);
    if (dot == nullptr) {
        return 0;
    }
    unsigned d = 0;
    for (size_t i = static_cast<size_t>(static_cast<const char*>(dot) - p) + 1;
         i < n && p[i] >= '0' && p[i] <= '9'; ++i) {
        ++d;
    }
    return d;
}

/*
 * One CSV field from [*p, end): quoted ("a ""b"", c") or not, into out
 * (assigned, so its capacity is reused row to row). *p moves past the
 * field and its comma; *last says no comma followed. False for a quote
 * left open or text after a closing quote.
 */
inline bool next_field(const char*& p, const char* end, std::string& out,
                       bool* last)
{
    out.clear();
    if (p < end && *p == '"') {
        ++p;
        for (;;) {
            if (p == end) {
                return false;
            }
            if (*p == '"') {
                if (p + 1 < end && p[1] == '"') {
                    out += '"';
                    p += 2;
                    continue;
                }
                ++p;
                break;
            }
            out += *p++;
        }
        if (p < end && *p != ',') {
            return false;
        }
    } else {
        const char* start = p;
        while (p < end && *p != ',') {
            ++p;
        }
        out.append(start, static_cast<size_t>(p - start));
    }
    *last = p == end;
    if (p < end) {
        ++p;
    }
    return true;
}

/* A row of signals.csv, its strings reused row to row */
struct signal_row {
    uint64_t host_us = 0;
    std::string name;
    std::string value;
    std::string unit;
};

/* A NUL inside a row: a C caller would read the name or label short of
 * what the reader holds, so no row may carry one. An empty row may come
 * with no buffer at all (an empty vector's data()), which memchr can't
 * take even for no bytes. */
inline bool holds_nul(const char* p, size_t n, const char** why)
{
    if (n != 0 && std::memchr(p, '\0', n) != nullptr) {
        *why = "the row holds a NUL byte";
        return true;
    }
    return false;
}

/* host_us,signal,value,unit; *why on failure */
inline bool parse_signal_row(const char* line, size_t n, signal_row& r,
                             const char** why)
{
    if (holds_nul(line, n, why)) {
        return false;
    }
    const char* p = line;
    const char* end = line + n;
    bool last = false;
    std::string& scratch = r.unit; /* host_us's text, before the unit's */
    if (!next_field(p, end, scratch, &last) || last ||
        !parse_count(scratch.data(), scratch.size(), &r.host_us)) {
        *why = "host_us isn't a decimal count";
        return false;
    }
    if (!next_field(p, end, r.name, &last) || last) {
        *why = "the row isn't host_us,signal,value,unit";
        return false;
    }
    if (r.name.empty() || r.name.size() > kNameMax) {
        *why = "the signal's name is empty or longer than 31 bytes";
        return false;
    }
    if (!next_field(p, end, r.value, &last) || last) {
        *why = "the row isn't host_us,signal,value,unit";
        return false;
    }
    if (!next_field(p, end, r.unit, &last) || !last) {
        *why = "the row isn't host_us,signal,value,unit";
        return false;
    }
    if (r.unit.size() > kUnitMax) {
        *why = "the unit is longer than 15 bytes";
        return false;
    }
    return true;
}

/* A row of markers.csv: host_us,label */
inline bool parse_marker_row(const char* line, size_t n, uint64_t* host_us,
                             std::string& label, const char** why)
{
    if (holds_nul(line, n, why)) {
        return false;
    }
    const char* p = line;
    const char* end = line + n;
    bool last = false;
    if (!next_field(p, end, label, &last) || last ||
        !parse_count(label.data(), label.size(), host_us)) {
        *why = "host_us isn't a decimal count";
        return false;
    }
    if (!next_field(p, end, label, &last) || !last) {
        *why = "the row isn't host_us,label";
        return false;
    }
    return true;
}

/* events.log's "signal  <name>,<number|text|enum>,<unit>,<decimals>,
 * <rank>" and then ",<group>" (ADR-0050), which a recording from before
 * groups leaves out; "enum" is format 3's, a number shown as a word */
struct header_signal {
    std::string name;
    std::string unit;
    bool text = false;
    bool enumeration = false;
    uint8_t decimal_places = 0;
    uint8_t plot_rank = 0;
    uint8_t group = 0;
};

inline bool parse_header_signal(const char* text, size_t n, header_signal& s,
                                const char** why)
{
    if (holds_nul(text, n, why)) {
        return false;
    }
    const char* p = text;
    const char* end = text + n;
    bool last = false;
    std::string field;
    *why = "the signal line isn't name,kind,unit,decimals,rank[,group]";
    if (!next_field(p, end, s.name, &last) || last) {
        return false;
    }
    if (s.name.empty() || s.name.size() > kNameMax) {
        *why = "the signal's name is empty or longer than 31 bytes";
        return false;
    }
    if (!next_field(p, end, field, &last) || last) {
        return false;
    }
    s.text = field == "text";
    s.enumeration = field == "enum";
    if (!s.text && !s.enumeration && field != "number") {
        *why = "the signal's kind isn't number, text or enum";
        return false;
    }
    if (!next_field(p, end, s.unit, &last) || last) {
        return false;
    }
    if (s.unit.size() > kUnitMax) {
        *why = "the unit is longer than 15 bytes";
        return false;
    }
    uint64_t v = 0;
    if (!next_field(p, end, field, &last) || last ||
        !parse_count(field.data(), field.size(), &v) || v > 3) {
        *why = "the signal's decimal places aren't 0 to 3";
        return false;
    }
    s.decimal_places = static_cast<uint8_t>(v);
    if (!next_field(p, end, field, &last) ||
        !parse_count(field.data(), field.size(), &v) || v > 255) {
        *why = "the signal's plot rank isn't 0 to 255";
        return false;
    }
    s.plot_rank = static_cast<uint8_t>(v);
    if (last) {
        return true;
    }
    if (!next_field(p, end, field, &last) || !last ||
        !parse_count(field.data(), field.size(), &v) || v > 255) {
        *why = "the signal's group isn't 0 to 255";
        return false;
    }
    s.group = static_cast<uint8_t>(v);
    return true;
}

/* events.log's "label  <signal>,<raw>,<label>" (format 3): one of an enum
 * signal's labels, the signal and the label CSV-quoted as a signal line's
 * name is, the raw value a decimal uint32_t */
struct header_label {
    std::string signal;
    uint32_t raw = 0;
    std::string label;
};

inline bool parse_header_label(const char* text, size_t n, header_label& l,
                               const char** why)
{
    if (holds_nul(text, n, why)) {
        return false;
    }
    const char* p = text;
    const char* end = text + n;
    bool last = false;
    std::string field;
    *why = "the label line isn't signal,raw,label";
    if (!next_field(p, end, l.signal, &last) || last) {
        return false;
    }
    if (l.signal.empty() || l.signal.size() > kNameMax) {
        *why = "the label's signal name is empty or longer than 31 bytes";
        return false;
    }
    if (!next_field(p, end, field, &last) || last) {
        return false;
    }
    uint64_t v = 0;
    if (!parse_count(field.data(), field.size(), &v) || v > UINT32_MAX) {
        *why = "the label's raw value isn't 0 to 4294967295";
        return false;
    }
    l.raw = static_cast<uint32_t>(v);
    if (!next_field(p, end, l.label, &last) || !last) {
        return false;
    }
    if (l.label.empty() || l.label.size() > kLabelMax) {
        *why = "the label is empty or longer than 27 bytes";
        return false;
    }
    return true;
}

/* A copy's header line value, "<file>," and 64 lowercase hex digits (the
 * signal file's, the conditions'): the digits into hex */
inline bool parse_named_file(const char* p, size_t n, const char* file,
                             std::string* hex)
{
    const size_t name = std::strlen(file);
    if (n != name + 1 + kSha256Hex || std::memcmp(p, file, name) != 0 ||
        p[name] != ',') {
        return false;
    }
    const char* digits = p + name + 1;
    for (size_t i = 0; i < kSha256Hex; ++i) {
        const char c = digits[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    hex->assign(digits, kSha256Hex);
    return true;
}

inline bool parse_signal_file(const char* p, size_t n, std::string* hex)
{
    return parse_named_file(p, n, kSignalFileName, hex);
}

/* A cond line's flag words as bits, ECUIO_CONDITION_STALE, _FIRED and
 * _HELD's values (conditions.h; the reader asserts them) */
constexpr uint32_t kCondStale = 0x1;
constexpr uint32_t kCondFired = 0x2;
constexpr uint32_t kCondHeld = 0x8;
constexpr size_t kConditionKeyMax = 31; /* ECUIO_CONDITION_KEY_MAX */

/* A cond line's text (ADR-0063):
 * "<key>,<on|off>,<flags>,<value>,<term>,<host_us>,<t_us>". A key is 1 to
 * 31 of a-z, 0-9 and _, and no field is quoted. A flag word the reader
 * doesn't know and any field after the seventh are passed by, so a later
 * writer can add either. */
struct cond_line {
    char key[kConditionKeyMax + 1] = {};
    bool on = false;
    uint32_t flags = 0;
    double value = 0.0;
    uint32_t term = 0;
    uint64_t host_us = 0;
    uint64_t t_us = 0;
};

inline bool parse_cond_line(const char* p, size_t n, cond_line* c)
{
    const char* f[7] = {};
    size_t len[7] = {};
    size_t field = 0;
    size_t start = 0;
    for (size_t i = 0; i <= n && field < 7; ++i) {
        if (i == n || p[i] == ',') {
            f[field] = p + start;
            len[field] = i - start;
            ++field;
            start = i + 1;
        }
    }
    if (field < 7 || len[0] == 0 || len[0] > kConditionKeyMax) {
        return false;
    }
    for (size_t i = 0; i < len[0]; ++i) {
        const char k = f[0][i];
        if (!((k >= 'a' && k <= 'z') || (k >= '0' && k <= '9') || k == '_')) {
            return false;
        }
    }
    const bool on = equals(f[1], len[1], "on");
    if (!on && !equals(f[1], len[1], "off")) {
        return false;
    }
    uint32_t flags = 0;
    for (size_t i = 0, w = 0; i <= len[2]; ++i) {
        if (i == len[2] || f[2][i] == ' ') {
            const char* word = f[2] + w;
            const size_t wl = i - w;
            flags |= equals(word, wl, "stale")   ? kCondStale
                     : equals(word, wl, "fired") ? kCondFired
                     : equals(word, wl, "held")  ? kCondHeld
                                                 : 0u;
            w = i + 1;
        }
    }
    double value = 0.0;
    uint64_t term = 0;
    uint64_t host_us = 0;
    uint64_t t_us = 0;
    if (!parse_number(f[3], len[3], &value) ||
        !parse_count(f[4], len[4], &term) || term > UINT32_MAX ||
        !parse_count(f[5], len[5], &host_us) ||
        !parse_count(f[6], len[6], &t_us)) {
        return false;
    }
    std::memset(c->key, 0, sizeof c->key);
    std::memcpy(c->key, f[0], len[0]);
    c->on = on;
    c->flags = flags;
    c->value = value;
    c->term = static_cast<uint32_t>(term);
    c->host_us = host_us;
    c->t_us = t_us;
    return true;
}

/* A cond line's text as the recorder writes it, the flag words in the
 * order fired, stale, held: parse_cond_line's inverse for the words it
 * knows */
inline void append_cond_text(std::string& out, const cond_line& c)
{
    out += c.key;
    out += c.on ? ",on," : ",off,";
    const char* sep = "";
    if ((c.flags & kCondFired) != 0) {
        out += "fired";
        sep = " ";
    }
    if ((c.flags & kCondStale) != 0) {
        out += sep;
        out += "stale";
        sep = " ";
    }
    if ((c.flags & kCondHeld) != 0) {
        out += sep;
        out += "held";
    }
    out += ',';
    append_value(out, c.value);
    char buf[72];
    const int n = std::snprintf(buf, sizeof buf, ",%lu,%llu,%llu",
                                static_cast<unsigned long>(c.term),
                                static_cast<unsigned long long>(c.host_us),
                                static_cast<unsigned long long>(c.t_us));
    out.append(buf, static_cast<size_t>(n));
}

/* "yyyy-MM-ddTHH:mm:ss.zzzZ" as microseconds since 1970 UTC */
inline bool parse_utc(const char* p, size_t n, uint64_t* out)
{
    if (n != 24 || p[4] != '-' || p[7] != '-' || p[10] != 'T' || p[13] != ':' ||
        p[16] != ':' || p[19] != '.' || p[23] != 'Z') {
        return false;
    }
    uint64_t y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, ms = 0;
    if (!parse_count(p, 4, &y) || !parse_count(p + 5, 2, &mo) ||
        !parse_count(p + 8, 2, &d) || !parse_count(p + 11, 2, &h) ||
        !parse_count(p + 14, 2, &mi) || !parse_count(p + 17, 2, &s) ||
        !parse_count(p + 20, 3, &ms)) {
        return false;
    }
    if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 ||
        s > 60) {
        return false;
    }
    const int64_t days = ecuio_civil::days_from_civil(static_cast<int64_t>(y),
                                                      static_cast<unsigned>(mo),
                                                      static_cast<unsigned>(d));
    if (days < 0) {
        return false;
    }
    const uint64_t secs =
        static_cast<uint64_t>(days) * 86400 + h * 3600 + mi * 60 + s;
    *out = secs * 1000000 + ms * 1000;
    return true;
}

constexpr uint64_t kStretchMaxUs = 1000000000000000ull;

inline void stretch(uint64_t& duration_us, uint64_t t_us)
{
    if (t_us <= kStretchMaxUs && t_us > duration_us) {
        duration_us = t_us;
    }
}

/* An activity line, "HH:mm:ss.zzz  +S.sss  <rest>": its seconds since the
 * start in ms (few enough that the microseconds fit), and the rest
 * (format 2: "<kind>  <text>") */
struct event_line {
    uint64_t ms = 0;
    const char* rest = nullptr;
    size_t rest_len = 0;
};

inline bool parse_event_line(const char* p, size_t n, event_line* e)
{
    /* "HH:mm:ss.zzz", its places digits, then two spaces and '+' */
    if (n < 15 || p[2] != ':' || p[5] != ':' || p[8] != '.' || p[12] != ' ' ||
        p[13] != ' ' || p[14] != '+') {
        return false;
    }
    static constexpr size_t kDigits[] = {0, 1, 3, 4, 6, 7, 9, 10, 11};
    for (const size_t d : kDigits) {
        if (p[d] < '0' || p[d] > '9') {
            return false;
        }
    }
    size_t i = 15;
    const size_t whole = i;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        ++i;
    }
    uint64_t s = 0;
    uint64_t ms = 0;
    if (i == whole || i + 4 > n || p[i] != '.' ||
        !parse_count(p + whole, i - whole, &s) ||
        !parse_count(p + i + 1, 3, &ms) || s > UINT64_MAX / 1000000 - 1) {
        return false;
    }
    i += 4;
    if (i + 2 > n || p[i] != ' ' || p[i + 1] != ' ') {
        return false;
    }
    e->ms = s * 1000 + ms;
    e->rest = p + i + 2;
    e->rest_len = n - i - 2;
    return true;
}

/* A format 2 line's kind and text: "<kind>  <text>" */
inline bool split_kind(const char* p, size_t n, const char** text,
                       size_t* text_len, size_t* kind_len)
{
    for (size_t i = 0; i + 1 < n; ++i) {
        if (p[i] == ' ' && p[i + 1] == ' ') {
            *kind_len = i;
            *text = p + i + 2;
            *text_len = n - i - 2;
            return i > 0;
        }
        if (p[i] < 'a' || p[i] > 'z') {
            return false;
        }
    }
    return false;
}

/* The summary's counts: "<why>: N frames, M values, R records dropped,
 * K notes dropped", read from its end, since the why may hold ": " */
inline bool parse_end(const char* p, size_t n, uint64_t* records,
                      uint64_t* notes)
{
    /* The text after the last ": " */
    size_t at = n;
    for (size_t i = n; i >= 2; --i) {
        if (p[i - 2] == ':' && p[i - 1] == ' ') {
            at = i;
            break;
        }
    }
    if (at == n) {
        return false;
    }
    const char* q = p + at;
    const char* end = p + n;
    uint64_t v[4] = {};
    const char* const words[4] = {" frames, ", " values, ",
                                  " records dropped, ", " notes dropped"};
    for (int k = 0; k < 4; ++k) {
        const char* start = q;
        while (q < end && *q >= '0' && *q <= '9') {
            ++q;
        }
        const size_t len = std::strlen(words[k]);
        if (!parse_count(start, static_cast<size_t>(q - start), &v[k]) ||
            static_cast<size_t>(end - q) < len ||
            std::memcmp(q, words[k], len) != 0) {
            return false;
        }
        q += len;
    }
    if (q != end) {
        return false;
    }
    *records = v[2];
    *notes = v[3];
    return true;
}

/* A drop line's count: "the recording dropped N frame[s]: ..." */
inline bool parse_drop(const char* p, size_t n, uint64_t* frames)
{
    const char* const lead = "the recording dropped ";
    const size_t len = std::strlen(lead);
    if (n <= len || std::memcmp(p, lead, len) != 0) {
        return false;
    }
    size_t i = len;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        ++i;
    }
    return parse_count(p + len, i - len, frames) && i < n && p[i] == ' ';
}

/* The text of the drop line that counts condition events lost past the
 * recorder's carry, which parse_lost reads back */
inline void append_lost_text(std::string& out, uint64_t events)
{
    out += "the recording lost ";
    out += std::to_string(events);
    out += events == 1 ? " condition event" : " condition events";
    out += ": the disk fell behind";
}

/* That line's count: "the recording lost N condition event[s]: ..." */
inline bool parse_lost(const char* p, size_t n, uint64_t* events)
{
    const char* const lead = "the recording lost ";
    const char* const what = " condition event";
    const size_t len = std::strlen(lead);
    const size_t what_len = std::strlen(what);
    if (n <= len || std::memcmp(p, lead, len) != 0) {
        return false;
    }
    size_t i = len;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        ++i;
    }
    return n - i >= what_len && std::memcmp(p + i, what, what_len) == 0 &&
           parse_count(p + len, i - len, events);
}

} // namespace ecuio_recording_rows

#endif /* ECUIO_RECORDING_ROWS_H */
