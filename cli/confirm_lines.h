#ifndef HAVNE_CLI_CONFIRM_LINES_H
#define HAVNE_CLI_CONFIRM_LINES_H

#include "operation_words.h"

#include "ecuio/core.h"
#include "ecuio/plugin.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cli {

enum class Confirm { flash, restore_copy, restore_file, recovery, dump };

struct ConfirmLine {
    std::string key;
    std::string words;
    bool action = false;
    bool behind = false;
    std::string heading;
};

inline uint32_t confirm_value(Confirm c)
{
    switch (c) {
    case Confirm::restore_copy:
        return ECUIO_CONFIRM_RESTORE_COPY;
    case Confirm::restore_file:
        return ECUIO_CONFIRM_RESTORE_FILE;
    case Confirm::recovery:
        return ECUIO_CONFIRM_RECOVERY;
    case Confirm::dump:
        return ECUIO_CONFIRM_DUMP;
    default:
        return ECUIO_CONFIRM_FLASH;
    }
}

inline Confirm confirm_of(WriteKind k, bool recovering)
{
    if (recovering || k == WriteKind::recover) {
        return Confirm::recovery;
    }
    switch (k) {
    case WriteKind::restore:
        return Confirm::restore_copy;
    case WriteKind::restore_raw:
        return Confirm::restore_file;
    default:
        return Confirm::flash;
    }
}

inline uint32_t plan_closing(const ecuio_plugin_t* p, uint32_t index)
{
    uint32_t c = 0;
    return ecuio_plugin_operation_confirm(p, index, &c) == ECUIO_OK ? c : 0u;
}

inline std::string confirm_filled(const char* text, uint32_t attempts,
                                  uint32_t failed)
{
    size_t n = 0;
    if (ecuio_consent_fill(text, "", "", attempts, failed, nullptr, 0, &n) !=
        ECUIO_OK) {
        return text;
    }
    std::string out(n + 1, '\0');
    if (ecuio_consent_fill(text, "", "", attempts, failed, &out[0], out.size(),
                           &n) != ECUIO_OK) {
        return text;
    }
    out.resize(n);
    return out;
}

inline std::vector<ConfirmLine> confirm_lines(Confirm c, uint32_t attempts,
                                              uint32_t failed,
                                              uint32_t closing = 0)
{
    std::vector<ConfirmLine> out;
    for (uint32_t i = 0;; ++i) {
        ecuio_consent_line_t l{};
        l.struct_size = sizeof l;
        if (ecuio_confirm_line(confirm_value(c) | closing, i, &l) != ECUIO_OK) {
            break;
        }
        const bool action = (l.flags & ECUIO_CONSENT_LINE_ACTION) != 0;
        const bool full = action || l.heading[0] == '\0' ||
                          l.id == ECUIO_CONSENT_LINE_WHAT_RISKS;
        out.push_back({l.key,
                       confirm_filled(full ? l.text : l.heading, attempts,
                                      failed),
                       action, (l.flags & ECUIO_CONSENT_LINE_BEHIND) != 0,
                       l.heading});
    }
    return out;
}

} // namespace cli

#endif // HAVNE_CLI_CONFIRM_LINES_H
