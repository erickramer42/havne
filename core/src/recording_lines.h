// File/layer: core/src/recording_lines.h | C++17, Qt-free; a recording's
//             lines as core writes them (ADR-0049)
// Testing: UNIT: RecorderTest, CsvImportTest (test_core)
//
// The writer's side of recording_rows.h: a CSV field quoted as the
// recorder quotes it, and events.log's signal line, shared by the
// recorder and the CSV import so both write one form, which the reader's
// parse_header_signal takes.

#ifndef ECUIO_RECORDING_LINES_H
#define ECUIO_RECORDING_LINES_H

#include "civil_days.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ecuio_recording_lines {

/* A CSV field, quoted only when it has to be, as the app's recorder
 * quotes it; a line break, which no line or row may hold, a space */
inline std::string csv_quoted(const char* text, size_t len)
{
    std::string f(text, len);
    for (char& c : f) {
        if (c == '\r' || c == '\n') {
            c = ' ';
        }
    }
    if (f.find_first_of(",\"") == std::string::npos) {
        return f;
    }
    std::string q = "\"";
    for (char c : f) {
        if (c == '"') {
            q += '"';
        }
        q += c;
    }
    q += '"';
    return q;
}

inline std::string csv_quoted(const std::string& s)
{
    return csv_quoted(s.data(), s.size());
}

/* "signal  <name>,<number|text|enum>,<unit>,<decimals>,<rank>,<group>\n",
 * name and unit already quoted */
inline std::string signal_line(const std::string& quoted_name,
                               const char* kind_word,
                               const std::string& quoted_unit,
                               unsigned decimals, unsigned rank, unsigned group)
{
    return "signal  " + quoted_name + "," + kind_word + "," + quoted_unit +
           "," + std::to_string(decimals) + "," + std::to_string(rank) + "," +
           std::to_string(group) + "\n";
}

/* Format 4's "signal  <key>,<name>,<number|text|enum>,...": signal_line
 * with the signal's key before its name. A key needs no quotes. */
inline std::string
keyed_signal_line(const char* key, const std::string& quoted_name,
                  const char* kind_word, const std::string& quoted_unit,
                  unsigned decimals, unsigned rank, unsigned group)
{
    return "signal  " + std::string(key) + "," +
           signal_line(quoted_name, kind_word, quoted_unit, decimals, rank,
                       group)
               .substr(8);
}

inline void append_u64(std::string& out, uint64_t v)
{
    char buf[24];
    const int n = std::snprintf(buf, sizeof buf, "%llu",
                                static_cast<unsigned long long>(v));
    out.append(buf, static_cast<size_t>(n));
}

inline void append_hex(std::string& out, uint32_t v)
{
    char buf[16];
    const int n = std::snprintf(buf, sizeof buf, "0x%X", v);
    out.append(buf, static_cast<size_t>(n));
}

/* A frames.csv row; bytes past the first kept are zeroes (kept 0: whole) */
inline void frame_row(std::string& out, uint64_t host_us, uint64_t stamp_us,
                      uint32_t id, uint32_t flags, const uint8_t* p, size_t n,
                      size_t kept)
{
    static const char kHex[] = "0123456789ABCDEF";
    append_u64(out, host_us);
    out += ',';
    append_u64(out, stamp_us);
    out += ',';
    append_hex(out, id);
    out += ',';
    append_hex(out, flags);
    out += ',';
    for (size_t i = 0; i < n; ++i) {
        if (i > 0) {
            out += ' ';
        }
        const uint8_t b = kept != 0 && i >= kept ? 0 : p[i];
        out += kHex[b >> 4];
        out += kHex[b & 0x0F];
    }
    out += '\n';
}

/* "yyyy-MM-dd{between}HH:mm:ss.zzz" for a UTC time in microseconds */
inline std::string utc_stamp(uint64_t us, char between)
{
    const uint64_t s = us / 1000000;
    int y = 0;
    unsigned mo = 0;
    unsigned d = 0;
    ecuio_civil::civil_from_days(static_cast<int64_t>(s / 86400), &y, &mo, &d);
    const uint64_t in_day = s % 86400;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%04d-%02u-%02u%c%02u:%02u:%02u.%03u", y, mo,
                  d, between, static_cast<unsigned>(in_day / 3600),
                  static_cast<unsigned>(in_day / 60 % 60),
                  static_cast<unsigned>(in_day % 60),
                  static_cast<unsigned>(us / 1000 % 1000));
    return buf;
}

inline std::string utc_line(uint64_t us)
{
    return "utc  " + utc_stamp(us, 'T') + "Z\n";
}

} // namespace ecuio_recording_lines

#endif /* ECUIO_RECORDING_LINES_H */
