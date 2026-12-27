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
    l.key("kind");
    l.string(check_kind_word(f.kind), SIZE_MAX);
    l.key("id");
    if ((f.flags & ECUIO_CHECK_FINDING_WHOLE_BUS) != 0) {
        l.raw("null");
    } else {
        l.hex_id(f.arbitration_id);
    }
    l.key("extended");
    l.raw((f.flags & ECUIO_CHECK_FINDING_EXTENDED) != 0 ? "true" : "false");
    l.key("at_us");
    l.u64(f.at_us);
    l.key("length_us");
    l.u64(f.length_us);
    l.key("count");
    l.u64(f.count);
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
    l.key("gap_us");
    l.u64(o.gap_us != 0 ? o.gap_us : ECUIO_CHECK_DEFAULT_GAP_US);
    l.key("rate_drop");
    l.number((o.rate_drop_x100 != 0 ? o.rate_drop_x100
                                    : ECUIO_CHECK_DEFAULT_RATE_DROP_X100) /
             100.0);
    l.key("settle_us");
    l.u64(o.settle_us != 0 ? o.settle_us : ECUIO_CHECK_DEFAULT_SETTLE_US);
    l.ch('}');
}

}

#endif
