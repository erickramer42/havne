#ifndef HAVNE_CLI_MONITOR_LINES_H
#define HAVNE_CLI_MONITOR_LINES_H

#include "jsonl.h"

#include "ecuio/core.h"
#include "ecuio/profile.h"

#include <cstdint>
#include <cstdio>

namespace cli {

inline constexpr size_t kMonitorLineBytes = 1024;

inline const char* monitor_outcome_word(uint8_t state, uint8_t outcome)
{
    if (state == ECUIO_MONITOR_READ_WAITING) {
        return "no_answer_in_time";
    }
    switch (outcome) {
    case ECUIO_MONITOR_OK:
        return "ok";
    case ECUIO_MONITOR_REFUSED:
        return "refused";
    case ECUIO_MONITOR_UNANSWERED:
        return "unanswered";
    case ECUIO_MONITOR_UNSENT:
        return "unsent";
    case ECUIO_MONITOR_NOT_ALLOWED:
        return "not_allowed";
    case ECUIO_MONITOR_NOT_PARSED:
        return "not_parsed";
    default:
        return "none";
    }
}

inline const char* monitor_verdict_word(uint8_t verdict)
{
    switch (verdict) {
    case ECUIO_MONITOR_VERDICT_PASS:
        return "pass";
    case ECUIO_MONITOR_VERDICT_FAIL:
        return "fail";
    default:
        return "none";
    }
}

inline void monitor_byte(Line& l, const char* key, uint8_t v)
{
    char tmp[16];
    const int n =
        std::snprintf(tmp, sizeof tmp, "\"0x%02X\"", static_cast<unsigned>(v));
    l.key(key);
    l.raw(tmp, static_cast<size_t>(n));
}

inline void monitor_scaled(Line& l, const char* key, double v)
{
    char tmp[40];
    const int n = std::snprintf(tmp, sizeof tmp, "%.9g", v);
    l.key(key);
    l.raw(tmp, static_cast<size_t>(n));
}

inline void monitor_limit(Line& l, const char* key, bool absent, uint16_t v)
{
    l.key(key);
    if (absent) {
        l.raw("null");
    } else {
        l.u64(v);
    }
}

inline void older_monitor_line(Line& l, const ecuio_monitor_test_t& t)
{
    l.key("layout");
    l.string("older", SIZE_MAX);
    monitor_byte(l, "test", t.mid);
    monitor_byte(l, "component", t.tid);
    l.key("value");
    l.u64(t.value);
    monitor_limit(l, "min", (t.flags & ECUIO_MONITOR_TEST_NO_MIN) != 0, t.min);
    monitor_limit(l, "max", (t.flags & ECUIO_MONITOR_TEST_NO_MAX) != 0, t.max);
    l.key("verdict");
    l.string(monitor_verdict_word(t.verdict), SIZE_MAX);
    l.ch('}');
}

inline void monitor_line(Line& l, uint32_t rx, uint32_t read_id,
                         const ecuio_monitor_test_t& t)
{
    l.raw("{\"type\":\"monitor\"");
    l.key("rx");
    l.hex_id(rx);
    l.key("read");
    l.u64(read_id);
    if ((t.flags & ECUIO_MONITOR_TEST_OLDER) != 0) {
        older_monitor_line(l, t);
        return;
    }
    monitor_byte(l, "mid", t.mid);
    monitor_byte(l, "tid", t.tid);
    monitor_byte(l, "uas", t.uas_id);
    l.key("value");
    l.u64(t.value);
    l.key("min");
    l.u64(t.min);
    l.key("max");
    l.u64(t.max);
    l.key("verdict");
    l.string(monitor_verdict_word(t.verdict), SIZE_MAX);
    if ((t.flags & ECUIO_MONITOR_TEST_SCALED) != 0) {
        monitor_scaled(l, "value_scaled", t.scaled_value);
        monitor_scaled(l, "min_scaled", t.scaled_min);
        monitor_scaled(l, "max_scaled", t.scaled_max);
        l.key("unit");
        l.string(t.unit, ECUIO_MONITOR_UNIT_LEN);
    }
    l.ch('}');
}

inline void monitors_line(Line& l, uint32_t rx, const ecuio_monitor_report_t& r)
{
    l.raw("{\"type\":\"monitors\"");
    l.key("rx");
    l.hex_id(rx);
    l.key("read");
    l.u64(r.read_id);
    l.key("outcome");
    l.string(monitor_outcome_word(r.state, r.outcome), SIZE_MAX);
    if (r.state == ECUIO_MONITOR_READ_DONE &&
        r.outcome == ECUIO_MONITOR_REFUSED) {
        l.key("nrc");
        l.hex_id(r.nrc);
        l.key("nrc_name");
        l.string(ecuio_nrc_name(r.nrc), SIZE_MAX);
    }
    l.key("mids_listed");
    l.u64(r.mids_listed);
    l.key("mids_read");
    l.u64(r.mids_read);
    l.key("tests");
    l.u64(r.count);
    l.key("partial");
    l.raw((r.flags & ECUIO_MONITORS_PARTIAL) != 0 ? "true" : "false");
    l.key("truncated");
    l.raw((r.flags & ECUIO_MONITORS_TRUNCATED) != 0 ? "true" : "false");
    l.ch('}');
}

}

#endif
