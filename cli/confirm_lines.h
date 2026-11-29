#ifndef HAVNE_CLI_CONFIRM_LINES_H
#define HAVNE_CLI_CONFIRM_LINES_H

#include "ecuio/core.h"
#include "ecuio/plugin.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cli {

enum class Confirm { flash, restore_copy, restore_file };

struct ConfirmLine {
    std::string key;
    std::string words;
    bool action = false;
};

inline std::string confirm_filled(std::string text, uint32_t attempts,
                                  uint32_t failed)
{
    const struct {
        const char* mark;
        uint32_t value;
    } marks[] = {{"[K]", attempts}, {"[N]", failed}};
    for (const auto& m : marks) {
        const size_t at = text.find(m.mark);
        if (at != std::string::npos) {
            text.replace(at, std::strlen(m.mark), std::to_string(m.value));
        }
    }
    return text;
}

inline std::vector<ConfirmLine> confirm_lines(Confirm c, uint32_t attempts,
                                              uint32_t failed)
{
    std::vector<ConfirmLine> out;
    const uint32_t set =
        ECUIO_CONSENT_SET_CONVERSATION | ECUIO_CONSENT_SET_READ;
    for (uint32_t i = 0;; ++i) {
        ecuio_consent_line_t l{};
        l.struct_size = sizeof l;
        if (ecuio_consent_line(set, i, &l) != ECUIO_OK) {
            break;
        }
        if ((l.flags & ECUIO_CONSENT_LINE_ACTION) != 0) {
            out.push_back({l.key, l.text, true});
        }
    }
    out.push_back({"lockout-count",
                   confirm_filled("This run will make [K] unlock attempts, "
                                  "one for each session it reads or writes "
                                  "in. This module has [N] failed attempts "
                                  "on record.",
                                  attempts, failed),
                   true});
    if (c != Confirm::restore_copy) {
        out.push_back(
            {"road-use", "Road use, insurance and inspection.", false});
    }
    return out;
}

} // namespace cli

#endif // HAVNE_CLI_CONFIRM_LINES_H
