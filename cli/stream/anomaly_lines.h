#ifndef HAVNE_CLI_ANOMALY_LINES_H
#define HAVNE_CLI_ANOMALY_LINES_H

#include "info_lines.h"
#include "jsonl.h"

#include "ecuio/conditions.h"
#include "ecuio/core.h"
#include "ecuio/recording.h"

#include <cstdint>
#include <string>

namespace cli {

constexpr size_t kAnomalyLineBytes = 256;

inline void anomaly_line(Line& l, const ecuio_check_finding_t& f)
{
    l.raw("{\"type\":\"anomaly\"");
    finding_fields(l, f);
    l.key("open");
    l.raw((f.flags & ECUIO_CHECK_FINDING_OPEN) != 0 ? "true" : "false");
    l.ch('}');
}

inline void anomalies_line(Line& l, const char* source,
                           const ecuio_check_options_t& o)
{
    l.raw("{\"type\":\"anomalies\"");
    l.key("source");
    l.string(source, SIZE_MAX);
    threshold_fields(l, o);
    l.ch('}');
}

inline uint32_t conditions_ids_full(const ecuio_condition_state_t* states,
                                    uint32_t count)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < count; ++i) {
        n += (states[i].flags & ECUIO_CONDITION_IDS_FULL) != 0 ? 1u : 0u;
    }
    return n;
}

inline void ids_full_keys(Line& l, bool anomalies, bool check_full,
                          bool judging, uint32_t conditions_full)
{
    if (anomalies) {
        l.key("check_ids_full");
        l.raw(check_full ? "true" : "false");
    }
    if (judging) {
        l.key("conditions_ids_full");
        l.u64(conditions_full);
    }
}

inline std::string ids_full_words(bool check_full, uint32_t conditions_full)
{
    if (!check_full && conditions_full == 0) {
        return "";
    }
    std::string s = "havne-cli: the check's table of " +
                    std::to_string(ECUIO_CHECK_SESSION_IDS) +
                    " IDs is full: frames of new IDs are counted, not judged";
    if (conditions_full != 0) {
        s += "; " + std::to_string(conditions_full) +
             (conditions_full == 1 ? " condition reads" : " conditions read") +
             " that table";
    }
    return s;
}

}

#endif
