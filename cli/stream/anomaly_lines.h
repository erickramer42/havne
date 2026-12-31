#ifndef HAVNE_CLI_ANOMALY_LINES_H
#define HAVNE_CLI_ANOMALY_LINES_H

#include "info_lines.h"
#include "jsonl.h"

#include "ecuio/conditions.h"
#include "ecuio/core.h"
#include "ecuio/recording.h"

#include <cstdint>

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

}

#endif
