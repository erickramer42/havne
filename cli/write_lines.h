#ifndef HAVNE_CLI_WRITE_LINES_H
#define HAVNE_CLI_WRITE_LINES_H

#include "dump_lines.h"
#include "jsonl.h"
#include "operation_words.h"
#include "uri_scheme.h"

#include "ecuio/core.h"
#include "ecuio/operation.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace cli {

constexpr size_t kWriteLineBytes = 2048;

inline void reply_id(Line& l, uint32_t rx)
{
    char id[16];
    std::snprintf(id, sizeof id, "0x%03X", rx);
    l.string(id, std::strlen(id));
}

inline void recovery_state(Line& l, const ecuio_module_recovery_t& r)
{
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
}

inline void recovery_line(Line& l, uint32_t rx,
                          const ecuio_module_recovery_t& r)
{
    l.raw("{\"type\":\"recovery\"");
    l.key("ecu");
    reply_id(l, rx);
    recovery_state(l, r);
    l.key("attempts");
    l.u64(r.attempts);
    l.key("sectors");
    l.u64(r.sectors);
    l.key("sectors_written");
    l.u64(r.sectors_written);
    l.key("words");
    dump_text_or_null(l, r.words);
    l.key("image");
    const size_t n = strnlen(r.image, sizeof r.image);
    if (n == 0) {
        l.raw("null");
    } else {
        l.string(r.image, n);
    }
    l.ch('}');
}

inline void candidate_line(Line& l, uint32_t rx,
                           const ecuio_recovery_candidate_t& k)
{
    l.raw("{\"type\":\"candidate\"");
    l.key("ecu");
    reply_id(l, rx);
    l.key("journal");
    l.string(k.journal, strnlen(k.journal, sizeof k.journal));
    l.key("utc");
    if (k.utc > 0) {
        l.u64(static_cast<uint64_t>(k.utc));
    } else {
        l.raw("null");
    }
    recovery_state(l, k.recovery);
    l.key("pins");
    l.u64(k.pins);
    l.key("sectors");
    l.u64(k.recovery.sectors);
    l.key("sectors_written");
    l.u64(k.recovery.sectors_written);
    l.key("image");
    const size_t n = strnlen(k.recovery.image, sizeof k.recovery.image);
    if (n == 0) {
        l.raw("null");
    } else {
        l.string(k.recovery.image, n);
    }
    l.ch('}');
}

inline void confirm_line(Line& l, const std::string& key,
                         const std::string& words)
{
    l.raw("{\"type\":\"confirm\"");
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

inline std::string sha256_hex(const uint8_t* p, size_t n)
{
    uint8_t d[32] = {};
    ecuio_sha256_digest(p, n, d);
    return hex_text(d, sizeof d);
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

struct ImageCheck {
    int stray = -1;
    size_t distinct = 0;
};

inline ImageCheck check_plan_images(const std::vector<std::string>& want,
                                    const std::vector<std::string>& given)
{
    ImageCheck c;
    std::vector<std::string> d;
    for (const std::string& w : want) {
        if (std::find(d.begin(), d.end(), w) == d.end()) {
            d.push_back(w);
        }
    }
    c.distinct = d.size();
    for (size_t i = 0; i < given.size(); ++i) {
        if (std::find(d.begin(), d.end(), given[i]) == d.end()) {
            c.stray = static_cast<int>(i);
            break;
        }
    }
    return c;
}

inline bool car_link_uri(const char* uri, bool vcan_as_can)
{
    const ecuio_uri_scheme_t s = uri_scheme(uri);
    if (s.backend != 0 && (s.flags & ECUIO_URI_SCHEME_LIVE) == 0) {
        return false;
    }
    return s.backend != ECUIO_BACKEND_SOCKETCAN ||
           std::strncmp(uri + s.prefix_len, "vcan", 4) != 0 || vcan_as_can;
}

inline std::string own_file_words(const std::string& sha)
{
    return "your restore file " + sha.substr(0, 12) +
           "... can't be matched to the module: if this flash stops, this "
           "Havne writes it back only on a bus no car is on, so recover the "
           "module by sending its images again";
}

inline std::string recover_command(const ecuio_module_recovery_t& r)
{
    const std::string image(r.image, strnlen(r.image, sizeof r.image));
    if (r.state == ECUIO_RECOVERY_UNREADABLE) {
        return "repair the module's journal in the backups folder, or move "
               "it out of the folder";
    }
    if ((r.flags & ECUIO_RECOVERY_RESTORE) == 0) {
        return "havne-cli recover <uri> --plugin <pkg>";
    }
    if ((r.flags & ECUIO_RECOVERY_RESTORE_RAW) != 0) {
        return "havne-cli restore <uri> --plugin <pkg> --raw <the file "
               "whose SHA-256 begins " +
               image.substr(0, 12) + "> --image <its SHA-256>";
    }
    return "havne-cli restore <uri> --plugin <pkg> " +
           (image.empty() ? std::string("<the copy>") : image) +
           " --image <its SHA-256>";
}

} // namespace cli

#endif // HAVNE_CLI_WRITE_LINES_H
