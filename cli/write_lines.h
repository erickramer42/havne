#ifndef HAVNE_CLI_WRITE_LINES_H
#define HAVNE_CLI_WRITE_LINES_H

#include "dump_lines.h"
#include "jsonl.h"
#include "operation_words.h"

#include "ecuio/operation.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace cli {

constexpr size_t kWriteLineBytes = 2048;

inline void reply_id(Line& l, uint32_t rx)
{
    char id[16];
    std::snprintf(id, sizeof id, "0x%03X", rx);
    l.string(id, std::strlen(id));
}

inline void recovery_line(Line& l, uint32_t rx,
                          const ecuio_module_recovery_t& r)
{
    l.raw("{\"type\":\"recovery\"");
    l.key("ecu");
    reply_id(l, rx);
    l.key("state");
    const char* w = recovery_state_word(r.state);
    l.string(w, std::strlen(w));
    l.key("flags");
    l.ch('[');
    bool first = true;
    for (const RecoveryFlag& f : kRecoveryFlags) {
        if ((r.flags & f.bit) != 0) {
            l.raw(first ? "" : ",");
            l.string(f.word, std::strlen(f.word));
            first = false;
        }
    }
    l.ch(']');
    l.key("attempts");
    l.u64(r.attempts);
    l.key("sectors");
    l.u64(r.sectors);
    l.key("sectors_written");
    l.u64(r.sectors_written);
    l.key("words");
    dump_text_or_null(l, r.words);
    l.ch('}');
}

inline void confirm_warning_line(Line& l, const std::string& key,
                                 const std::string& words)
{
    l.raw("{\"type\":\"warning\"");
    l.key("line");
    l.string(key.data(), key.size());
    l.key("words");
    l.string(words.data(), words.size());
    l.ch('}');
}

inline void write_end_line(Line& l, WriteKind kind,
                           const ecuio_operation_state_t& s, uint32_t recovery)
{
    l.raw("{\"type\":\"write\"");
    l.key("kind");
    const char* k = write_kind_word(kind);
    l.string(k, std::strlen(k));
    l.key("end");
    const char* w = dump_end_word(s.end);
    l.string(w, std::strlen(w));
    l.key("words");
    dump_text_or_null(l, s.words);
    l.key("step");
    l.u64(s.step);
    l.key("nrc");
    if (s.nrc != 0) {
        l.hex_bytes(&s.nrc, 1);
    } else {
        l.raw("null");
    }
    l.key("sectors");
    l.u64(s.sectors);
    l.key("sectors_done");
    l.u64(s.sectors_done);
    l.key("recovery");
    const char* r = recovery_state_word(recovery);
    l.string(r, std::strlen(r));
    dump_volts_keys(l, s);
    l.ch('}');
}

inline bool is_sha256(const char* text)
{
    size_t n = 0;
    for (; text[n] != '\0'; ++n) {
        const char c = text[n];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                         (c >= 'A' && c <= 'F');
        if (!hex || n >= 64) {
            return false;
        }
    }
    return n == 64;
}

inline std::string lower_hex(const char* text)
{
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'F') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

} // namespace cli

#endif // HAVNE_CLI_WRITE_LINES_H
