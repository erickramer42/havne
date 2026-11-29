#ifndef HAVNE_CLI_DUMP_LINES_H
#define HAVNE_CLI_DUMP_LINES_H

#include "jsonl.h"
#include "operation_words.h"

#include "ecuio/dump.h"
#include "ecuio/operation.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace cli {

constexpr size_t kDumpLineBytes = 2048;

inline bool dump_said_yes(const char* line)
{
    return std::strncmp(line, "yes", 3) == 0 &&
           (line[3] == '\0' || line[3] == '\n' || line[3] == '\r');
}

inline bool dump_start_is_usage(ecuio_status_t st)
{
    return st == ECUIO_ERR_CONSENT_REQUIRED;
}

inline void dump_set_words(ecuio_operation_state_t& s, const char* words)
{
    std::snprintf(s.words, sizeof s.words, "%s", words);
}

inline std::string dump_name_hash(const char* name)
{
    const char ext[] = ".havnedump";
    const size_t n = std::strlen(name);
    const size_t e = sizeof ext - 1;
    if (n < 64 + e || std::strcmp(name + n - e, ext) != 0) {
        return "";
    }
    return std::string(name + n - e - 64, 64);
}

inline void dump_text_or_null(Line& l, const char* s)
{
    if (s == nullptr || *s == '\0') {
        l.raw("null");
    } else {
        l.string(s, std::strlen(s));
    }
}

inline void warning_line(Line& l, const char* word, const std::string& words)
{
    l.raw("{\"type\":\"warning\"");
    l.key("check");
    l.string(word, std::strlen(word));
    l.key("words");
    l.string(words.data(), words.size());
    l.ch('}');
}

inline void phase_line(Line& l, const ecuio_operation_state_t& s,
                       const char* step_name)
{
    l.raw("{\"type\":\"phase\"");
    l.key("phase");
    const char* w = dump_phase_word(s.phase);
    l.string(w, std::strlen(w));
    l.key("step");
    l.u64(s.step);
    l.key("name");
    dump_text_or_null(l, step_name);
    l.key("pass");
    l.u64(s.pass);
    l.ch('}');
}

inline uint32_t dump_percent(const ecuio_operation_state_t& s)
{
    return s.bytes_total == 0
               ? 0u
               : static_cast<uint32_t>(s.bytes_done * 100u / s.bytes_total);
}

inline void progress_line(Line& l, const ecuio_operation_state_t& s)
{
    l.raw("{\"type\":\"progress\"");
    l.key("bytes_done");
    l.u64(s.bytes_done);
    l.key("bytes_total");
    l.u64(s.bytes_total);
    l.key("percent");
    l.u64(dump_percent(s));
    l.key("waiting_ms");
    l.u64(s.waiting_ms);
    if (s.sectors != 0) {
        l.key("sectors");
        l.u64(s.sectors);
        l.key("sectors_done");
        l.u64(s.sectors_done);
    }
    l.ch('}');
}

inline void dump_volts_keys(Line& l, const ecuio_operation_state_t& s)
{
    const bool volts = (s.checks & ECUIO_OPERATION_CHECK_VOLTS) != 0;
    l.key("volts_mv");
    volts ? l.u64(s.volts_mv) : l.raw("null");
    l.key("volts_min_mv");
    volts ? l.u64(s.volts_min_mv) : l.raw("null");
    l.key("rpm");
    (s.checks & ECUIO_OPERATION_CHECK_RPM) ? l.u64(s.rpm) : l.raw("null");
    l.key("kmh");
    (s.checks & ECUIO_OPERATION_CHECK_KMH) ? l.u64(s.kmh) : l.raw("null");
}

/* Room: kDumpLineBytes plus Line::string_bytes(path) */
inline void dump_line(Line& l, const ecuio_operation_state_t& s,
                      const std::string& path, int verified)
{
    const bool saved = s.end == ECUIO_OPERATION_END_SAVED;
    l.raw("{\"type\":\"dump\"");
    l.key("end");
    const char* w = dump_end_word(s.end);
    l.string(w, std::strlen(w));
    l.key("words");
    dump_text_or_null(l, s.words);
    l.key("step");
    l.u64(s.step);
    l.key("name");
    dump_text_or_null(l, saved ? s.name : nullptr);
    l.key("path");
    dump_text_or_null(l, saved ? path.c_str() : nullptr);
    l.key("sha256");
    const std::string hash = saved ? dump_name_hash(s.name) : "";
    dump_text_or_null(l, hash.c_str());
    l.key("bytes");
    l.u64(s.bytes_total / 2u);
    l.key("verified");
    l.raw(verified < 0 ? "null" : verified ? "true" : "false");
    l.key("nrc");
    if (s.nrc != 0) {
        l.hex_bytes(&s.nrc, 1);
    } else {
        l.raw("null");
    }
    l.key("differ_offset");
    s.end == ECUIO_OPERATION_END_DIFFER ? l.u64(s.differ_offset)
                                        : l.raw("null");
    l.key("routine_status");
    if (s.routine_status_given != 0) {
        l.hex_bytes(&s.routine_status, 1);
    } else {
        l.raw("null");
    }
    dump_volts_keys(l, s);
    l.ch('}');
}

} // namespace cli

#endif // HAVNE_CLI_DUMP_LINES_H
