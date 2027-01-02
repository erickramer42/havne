#ifndef HAVNE_CLI_WRITE_LINES_H
#define HAVNE_CLI_WRITE_LINES_H

#include "dump_lines.h"
#include "jsonl.h"
#include "operation_words.h"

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
    l.key("verified");
    l.raw((s.checks & ECUIO_OPERATION_CHECK_READ_BACK) != 0 ? "true"
                                                             : "false");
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
        if (hex_value(text[n]) < 0 || n >= 64) {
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

constexpr char kPlaceholderHead[] = "<uri> --plugin <pkg>";

struct RunGiven {
    const char* uri = nullptr;
    const char* plugin = nullptr;
    const char* operation = nullptr;
    const char* folder = nullptr;
    const char* consent_store = nullptr;
    const char* security_store = nullptr;
    const char* vehicle = nullptr;
    bool parked = false;
    bool yes = false;
};

inline std::string shell_word(const char* w)
{
    bool plain = w[0] != '\0';
    for (const char* p = w; *p != '\0'; ++p) {
        const char c = *p;
        plain = plain && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') ||
                          std::strchr("_./:@%+,=-", c) != nullptr);
    }
    if (plain) {
        return w;
    }
    const char q = std::strchr(w, '"') != nullptr ? '\'' : '"';
    return q + std::string(w) + q;
}

inline std::string run_head(const RunGiven& g)
{
    if (g.uri == nullptr || g.plugin == nullptr) {
        return kPlaceholderHead;
    }
    std::string h = shell_word(g.uri) + " --plugin " + shell_word(g.plugin);
    const struct {
        const char* option;
        const char* value;
    } given[] = {{"--operation", g.operation},
                 {"--folder", g.folder},
                 {"--consent-store", g.consent_store},
                 {"--security-store", g.security_store},
                 {"--vehicle", g.vehicle}};
    for (const auto& o : given) {
        if (o.value != nullptr) {
            h += std::string(" ") + o.option + " " + shell_word(o.value);
        }
    }
    return h + (g.parked ? " --parked" : "") + (g.yes ? " --yes" : "");
}

inline bool held_notice_for(uint32_t channel, uint32_t quiet)
{
    return channel != quiet;
}

inline std::string recover_base(const ecuio_module_recovery_t& r,
                                const std::string& head)
{
    const std::string image(r.image, strnlen(r.image, sizeof r.image));
    if (r.state == ECUIO_RECOVERY_UNREADABLE) {
        return "repair the module's journal in the backups folder, or move "
               "it out of the folder";
    }
    if ((r.flags & ECUIO_RECOVERY_RESTORE) == 0) {
        return "havne-cli recover " + head;
    }
    if ((r.flags & ECUIO_RECOVERY_RESTORE_RAW) != 0) {
        return "havne-cli flash " + head +
               " --file <the file whose SHA-256 begins " + image.substr(0, 12) +
               "> --image <its SHA-256>";
    }
    return "havne-cli restore " + head + " " +
           (image.empty() ? std::string("<the copy>") : image) +
           " --image <its SHA-256>";
}

inline std::string recover_command(const ecuio_module_recovery_t& r,
                                   const std::string& head = kPlaceholderHead)
{
    const bool asks = r.state != ECUIO_RECOVERY_UNREADABLE &&
                      (r.flags & ECUIO_RECOVERY_SAME_CAR) != 0;
    return recover_base(r, head) + (asks ? " --same-car" : "");
}

inline std::string flash_over_command(const ecuio_module_recovery_t& r,
                                      const std::string& head = kPlaceholderHead)
{
    if ((r.flags & ECUIO_RECOVERY_RESTORE_RAW) != 0 ||
        r.state == ECUIO_RECOVERY_UNREADABLE) {
        return recover_command(r, head);
    }
    const bool copy = (r.flags & ECUIO_RECOVERY_RESTORE) != 0;
    return "havne-cli flash " + head +
           (copy ? " --file <your file> --image <its SHA-256>" : "") +
           ((r.flags & ECUIO_RECOVERY_SAME_CAR) != 0 ? " --same-car" : "");
}

inline bool held_run(WriteKind k)
{
    return k == WriteKind::recover || k == WriteKind::restore ||
           k == WriteKind::restore_raw;
}

inline bool flash_over_refused(WriteKind k, const std::string& why)
{
    return held_run(k) && why.rfind("the flash was begun ", 0) == 0;
}

inline bool flash_over_named(WriteKind k, uint32_t end, uint16_t sectors)
{
    const bool flashing = k == WriteKind::flash || k == WriteKind::flash_file;
    return (held_run(k) && end == ECUIO_OPERATION_END_OUTSIDE_PLAN &&
            sectors == 0) ||
           (flashing && end == ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
}

} // namespace cli

#endif // HAVNE_CLI_WRITE_LINES_H
