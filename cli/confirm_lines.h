#ifndef HAVNE_CLI_CONFIRM_LINES_H
#define HAVNE_CLI_CONFIRM_LINES_H

#include "ecuio/core.h"
#include "ecuio/plugin.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cli {

enum class Confirm { flash, restore_copy, restore_file, recovery };

struct ConfirmLine {
    std::string key;
    std::string words;
    bool action = false;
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
    default:
        return ECUIO_CONFIRM_FLASH;
    }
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
                                              uint32_t failed)
{
    std::vector<ConfirmLine> out;
    for (uint32_t i = 0;; ++i) {
        ecuio_consent_line_t l{};
        l.struct_size = sizeof l;
        if (ecuio_confirm_line(confirm_value(c), i, &l) != ECUIO_OK) {
            break;
        }
        const bool action = (l.flags & ECUIO_CONSENT_LINE_ACTION) != 0;
        const char* shown = action || l.heading[0] == '\0' ? l.text : l.heading;
        out.push_back({l.key, confirm_filled(shown, attempts, failed), action});
    }
    return out;
}

} // namespace cli

#endif // HAVNE_CLI_CONFIRM_LINES_H
