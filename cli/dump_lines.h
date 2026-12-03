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
#include <vector>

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

inline const char* caused_word(uint32_t outcome)
{
    switch (outcome) {
    case ECUIO_OPERATION_CODE_CLEARED:
        return "cleared";
    case ECUIO_OPERATION_CODE_LEFT:
        return "left";
    case ECUIO_OPERATION_CODE_NO_CONSENT:
        return "no_consent";
    case ECUIO_OPERATION_CODE_SILENT_AFTER:
        return "not_read_after";
    case ECUIO_OPERATION_CODE_NOT_JUDGED:
        return "not_judged";
    case ECUIO_OPERATION_CODE_STORED:
        return "stored";
    default:
        return "unknown";
    }
}

inline void caused_line(Line& l, const ecuio_operation_code_t& c)
{
    char rx[12];
    std::snprintf(rx, sizeof rx, "%X", static_cast<unsigned>(c.rx));
    l.raw("{\"type\":\"caused\"");
    l.key("rx");
    l.string(rx, std::strlen(rx));
    l.key("outcome");
    const char* w = caused_word(c.outcome);
    l.string(w, std::strlen(w));
    if (c.outcome != ECUIO_OPERATION_CODE_SILENT_AFTER &&
        c.outcome != ECUIO_OPERATION_CODE_NOT_JUDGED) {
        char dtc[8] = {};
        (void)ecuio_dtc_format(static_cast<uint16_t>(c.dtc >> 8), dtc,
                               sizeof dtc);
        char code[16];
        std::snprintf(code, sizeof code, "%s-%02X", dtc,
                      static_cast<unsigned>(c.dtc & 0xFFu));
        l.key("code");
        l.string(code, std::strlen(code));
        std::snprintf(code, sizeof code, "%02X",
                      static_cast<unsigned>(c.status & 0xFFu));
        l.key("status");
        l.string(code, 2);
    }
    l.key("module_cleared");
    l.raw((c.flags & ECUIO_OPERATION_CODE_MODULE_CLEARED) != 0 ? "true"
                                                               : "false");
    if ((c.flags & ECUIO_OPERATION_CODE_CLEAR_UNKNOWN) != 0) {
        l.key("clear_unknown");
        l.raw("true");
    }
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
    l.u64(s.bytes_total);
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

struct CopyCheck {
    bool opened = false;
    bool ok = false;
    std::string words;
    std::string name;
    ecuio_dump_info_t info{};
    std::vector<ecuio_dump_range_t> ranges;
};

inline std::string lower_hex(const uint8_t* p, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < n; ++i) {
        out += digits[p[i] >> 4];
        out += digits[p[i] & 0x0F];
    }
    return out;
}

inline std::string copy_contents(const CopyCheck& c)
{
    std::string key = lower_hex(c.info.image_sha256, 32);
    char part[48];
    std::snprintf(part, sizeof part, "@%x:%x", c.info.rx_id, c.info.tx_id);
    key += part;
    for (const ecuio_dump_range_t& r : c.ranges) {
        std::snprintf(part, sizeof part, ",%llx:%llx",
                      static_cast<unsigned long long>(r.address),
                      static_cast<unsigned long long>(r.bytes));
        key += part;
    }
    return key;
}

inline size_t text_bytes(const char* s, size_t field)
{
    const void* end = std::memchr(s, '\0', field);
    return Line::string_bytes(
        s,
        end ? static_cast<size_t>(static_cast<const char*>(end) - s) : field);
}

inline size_t copy_line_bytes(const CopyCheck& c, const std::string& path)
{
    size_t n = 512 + Line::string_bytes(path.c_str()) +
               Line::string_bytes(c.words.c_str()) +
               Line::string_bytes(c.name.c_str()) +
               text_bytes(c.info.plugin_id, sizeof c.info.plugin_id) +
               text_bytes(c.info.operation, sizeof c.info.operation);
    for (const ecuio_dump_range_t& r : c.ranges) {
        n += 64 + text_bytes(r.name, sizeof r.name);
    }
    return n;
}

inline void copy_ranges(Line& l, const CopyCheck& c)
{
    l.ch('[');
    for (size_t i = 0; i < c.ranges.size(); ++i) {
        const ecuio_dump_range_t& r = c.ranges[i];
        char address[24];
        std::snprintf(address, sizeof address, "%08llX",
                      static_cast<unsigned long long>(r.address));
        l.raw(i ? ",{" : "{");
        l.key("name");
        l.string(r.name, sizeof r.name);
        l.key("address");
        l.string(address, std::strlen(address));
        l.key("bytes");
        l.u64(r.bytes);
        l.ch('}');
    }
    l.ch(']');
}

/* Room: copy_line_bytes */
inline void copy_line(Line& l, const CopyCheck& c, const std::string& path)
{
    l.raw("{\"type\":\"copy\"");
    l.key("path");
    l.string(path.data(), path.size());
    l.key("ok");
    l.raw(c.ok ? "true" : "false");
    l.key("words");
    dump_text_or_null(l, c.words.c_str());
    l.key("name");
    dump_text_or_null(l, c.name.c_str());
    l.key("sha256");
    const std::string hash = dump_name_hash(c.name.c_str());
    dump_text_or_null(l, hash.c_str());
    if (!c.opened) {
        l.ch('}');
        return;
    }
    l.key("rx");
    l.hex_id(c.info.rx_id);
    l.key("tx");
    l.hex_id(c.info.tx_id);
    l.key("utc");
    l.u64(c.info.utc);
    l.key("bytes");
    l.u64(c.info.image_bytes);
    l.key("image_sha256");
    const std::string image = lower_hex(c.info.image_sha256, 32);
    l.string(image.data(), image.size());
    l.key("ranges");
    copy_ranges(l, c);
    l.key("plugin");
    dump_text_or_null(l, c.info.plugin_id);
    l.key("operation");
    dump_text_or_null(l, c.info.operation);
    l.ch('}');
}

struct CopyCompare {
    size_t files = 0;
    size_t verified = 0;
    size_t distinct = 0;
    size_t contents = 0;
    bool identical() const
    {
        return files > 1 && verified == files && contents == 1;
    }
};

inline void keep_new(std::vector<std::string>& seen, const std::string& key)
{
    for (const std::string& s : seen) {
        if (s == key) {
            return;
        }
    }
    seen.push_back(key);
}

inline CopyCompare compare_copies(const std::vector<CopyCheck>& copies)
{
    CopyCompare cmp;
    cmp.files = copies.size();
    std::vector<std::string> files;
    std::vector<std::string> contents;
    for (const CopyCheck& c : copies) {
        if (!c.ok) {
            continue;
        }
        ++cmp.verified;
        keep_new(files, dump_name_hash(c.name.c_str()));
        keep_new(contents, copy_contents(c));
    }
    cmp.distinct = files.size();
    cmp.contents = contents.size();
    return cmp;
}

inline void compare_line(Line& l, const CopyCompare& cmp)
{
    l.raw("{\"type\":\"compare\"");
    l.key("files");
    l.u64(cmp.files);
    l.key("verified");
    l.u64(cmp.verified);
    l.key("distinct");
    l.u64(cmp.distinct);
    l.key("contents");
    l.u64(cmp.contents);
    l.key("identical");
    l.raw(cmp.identical() ? "true" : "false");
    l.ch('}');
}

} // namespace cli

#endif // HAVNE_CLI_DUMP_LINES_H
