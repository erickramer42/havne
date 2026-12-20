// File/layer: cli/log/log_lines.h | havne-cli, the analysis log from the
//             command line (ADR-0056)
// Testing: UNIT: CliLogTest (test_cli); HARNESS: CliLogRunTest
//          (tests/cli_log.py), CliUsageTest.Log*
//
// `log <uri> <folder> [--signal <name>]... [--pick ranked]
// [--min-sweep <ms>] [--label <name>] [--seconds S]
// [--signals <file> | --plugin <pkg>] [--conditions <file> [--armed]]`:
// its arguments, the picked names
// resolved against the session's set (in the order given, which is the
// focus's and the folder's `focus` line's; under --pick ranked the
// default pick's, in the set's order, cli/default_pick.h), the `focus`
// line, a `log`
// line each period of session time with the recording's size so far, and
// the `end` line. No frame or values line: the folder is the output, as
// a recording the app's Start log makes.

#ifndef HAVNE_CLI_LOG_LINES_H
#define HAVNE_CLI_LOG_LINES_H

#include "jsonl.h"
#include "key_field.h"

#include "ecuio/core.h"
#include "ecuio/recording.h"
#include "ecuio/signals.h"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace cli {

/* The `log` line's period in session time */
constexpr uint64_t kLogEveryUs = 10 * 1000000ULL;

struct LogArgs {
    const char* uri = nullptr;
    const char* folder = nullptr;   /* the recordings' root */
    const char* label = nullptr;    /* --label */
    uint64_t seconds = 0;           /* --seconds; 0 until Ctrl+C */
    const char* signals = nullptr;  /* --signals' file */
    const char* plugin = nullptr;   /* --plugin's package */
    const char* consent_store = nullptr; /* --consent-store's, taken out of
                                            argv before the parse */
    std::vector<const char*> names; /* --signal, in order */
    uint32_t min_sweep_ms = 0;      /* --min-sweep; 0 none */
    const char* conditions = nullptr; /* --conditions' file */
    bool pick_ranked = false;       /* --pick ranked */
    bool armed = false;             /* --armed */
    bool allow_sleep = false;       /* --allow-sleep */
};

// --pick's one word: "ranked", the default pick the CLI can know (the
// set's ranked signals; stream and log alike)
inline bool parse_pick(const char* word)
{
    return word != nullptr && std::strcmp(word, "ranked") == 0;
}

inline const char* pick_why()
{
    return "--pick takes 'ranked': the profile's ranked signals";
}

// The longest --seconds any command takes: a year and a day, which no run
// reaches and which keeps seconds * 1e6 far inside 64 bits
constexpr uint64_t kMaxRunSeconds = 366ull * 86400ull;

// "--seconds takes ..." for the commands that run until a deadline
inline const char* run_seconds_why()
{
    return "--seconds takes a whole number from 1 to 31622400";
}

// A whole number above 0, decimal digits alone (stream's --count rule)
inline bool parse_whole(const char* text, uint64_t& out)
{
    if (text == nullptr || *text == '\0' || *text == '-' || *text == '+') {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long long v = std::strtoull(text, &end, 10);
    if (errno != 0 || *end != '\0' || v == 0) {
        return false;
    }
    out = v;
    return true;
}

// log's checks across its options, once they are read
inline bool check_log_args(const LogArgs& a, std::string* why)
{
    if (a.uri == nullptr || a.folder == nullptr) {
        *why = "log needs a URI and a folder for the recording";
        return false;
    }
    if (*a.folder == '\0') {
        *why = "log takes a folder";
        return false;
    }
    if (a.min_sweep_ms != 0 && a.names.empty() && !a.pick_ranked) {
        *why = "--min-sweep goes with --signal or --pick ranked: it paces "
               "the picked signals";
        return false;
    }
    if (a.signals != nullptr && a.plugin != nullptr) {
        *why = "--signals and --plugin each give the profile: one at a time";
        return false;
    }
    if (a.armed && a.conditions == nullptr) {
        *why = "--armed goes with --conditions: a condition with record "
               "opens each window";
        return false;
    }
    return true;
}

// log's options that take no value; false for any other word
inline bool flag_option(const std::string& s, LogArgs& a)
{
    if (s == "--armed") {
        a.armed = true;
        return true;
    }
    if (s == "--allow-sleep") {
        a.allow_sleep = true;
        return true;
    }
    return false;
}

// The arguments after `log`; false with *why, a usage error
inline bool parse_log(int argc, char** argv, LogArgs& a, std::string* why)
{
    for (int i = 2; i < argc; ++i) {
        const std::string s = argv[i];
        const bool has_value = i + 1 < argc;
        if (s == "--signal" && has_value) {
            const char* name = argv[++i];
            if (*name == '\0') {
                *why = "--signal takes a signal's name";
                return false;
            }
            a.names.push_back(name);
        } else if (s == "--label" && has_value) {
            a.label = argv[++i];
        } else if (s == "--seconds" && has_value) {
            if (!parse_whole(argv[++i], a.seconds) ||
                a.seconds > kMaxRunSeconds) {
                *why = run_seconds_why();
                return false;
            }
        } else if (s == "--min-sweep" && has_value) {
            uint64_t ms = 0;
            if (!parse_whole(argv[++i], ms) ||
                ms > ECUIO_FOCUS_MIN_SWEEP_MAX_MS) {
                *why = "--min-sweep takes a whole number of ms from 1 to " +
                       std::to_string(ECUIO_FOCUS_MIN_SWEEP_MAX_MS);
                return false;
            }
            a.min_sweep_ms = static_cast<uint32_t>(ms);
        } else if (s == "--signals" && has_value) {
            a.signals = argv[++i];
        } else if (s == "--plugin" && has_value) {
            a.plugin = argv[++i];
        } else if (s == "--conditions") {
            if (!has_value || a.conditions != nullptr || *argv[i + 1] == '\0') {
                *why = "--conditions takes one condition file";
                return false;
            }
            a.conditions = argv[++i];
        } else if (flag_option(s, a)) {
        } else if (s == "--pick") {
            if (!has_value || !parse_pick(argv[++i])) {
                *why = pick_why();
                return false;
            }
            a.pick_ranked = true;
        } else if (s.rfind("--", 0) == 0) {
            *why = "unexpected '" + s + "'";
            return false;
        } else if (a.uri == nullptr) {
            a.uri = argv[i];
        } else if (a.folder == nullptr) {
            a.folder = argv[i];
        } else {
            *why = "log takes a URI and a folder";
            return false;
        }
    }
    return check_log_args(a, why);
}

// The picks' ids in the names' order, each name a signal's key or a name
// one signal of the set has (ecuio_signal_set_find; file the session's
// signal file or NULL); false with *why, core's words, for text no signal
// has and for a name several have, and for one signal named twice (usage:
// the names are the caller's typing, checked before any line is written)
inline bool resolve_focus(const ecuio_signal_set_t* set,
                          const std::vector<const char*>& names,
                          std::vector<uint16_t>& ids, std::string* why,
                          const ecuio_signal_file_t* file = nullptr)
{
    ids.clear();
    const std::vector<ecuio_signal_key_t> keys = set_keys(set, file);
    for (const char* name : names) {
        uint32_t index = 0;
        if (keys.empty()) {
            *why = std::string("no signal with the key or name '") + name + "'";
            return false;
        }
        if (ecuio_signal_set_find(set, keys.data(),
                                  static_cast<uint32_t>(keys.size()), name,
                                  &index) != ECUIO_OK) {
            *why = ecuio_last_error_detail();
            return false;
        }
        const uint16_t found = set->defs[index].id;
        for (uint16_t id : ids) {
            if (id == found) {
                *why = std::string("--signal names '") + name + "' twice";
                return false;
            }
        }
        ids.push_back(found);
    }
    return true;
}

// Room for the focus line: a def's name is at most 31 bytes, 6 a byte
// quoted, plus its id, its key and the punctuation, and the minimum's
// field
inline size_t focus_line_bytes(size_t picks)
{
    return 96 + picks * (256 + kKeyFieldBytes);
}

// {"type":"focus","signals":[{id, name, key}...]}: the picks, in order,
// each with the key a recording keeps it under (file the session's
// signal file or NULL); empty for none (the whole set is read);
// "pick":"ranked" under --pick ranked; min_sweep_ms when one is set
inline void focus_line(Line& l, const ecuio_signal_set_t* set,
                       const std::vector<uint16_t>& ids,
                       uint32_t min_sweep_ms = 0, bool pick_ranked = false,
                       const ecuio_signal_file_t* file = nullptr)
{
    const std::vector<ecuio_signal_key_t> keys = set_keys(set, file);
    l.raw("{\"type\":\"focus\"");
    l.key("signals");
    l.ch('[');
    bool first = true;
    for (uint16_t id : ids) {
        for (uint32_t i = 0;
             set != nullptr && set->defs != nullptr && i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            if (d.id != id) {
                continue;
            }
            if (!first) {
                l.ch(',');
            }
            first = false;
            l.ch('{');
            l.key("id");
            l.u64(d.id);
            l.key("name");
            l.string(d.name, sizeof d.name);
            key_field(l, i < keys.size() ? keys[i].text : nullptr,
                      sizeof keys[i].text);
            l.ch('}');
            break;
        }
    }
    l.ch(']');
    if (pick_ranked) {
        l.key("pick");
        l.raw("\"ranked\"");
    }
    if (min_sweep_ms != 0) {
        l.key("min_sweep_ms");
        l.u64(min_sweep_ms);
    }
    l.ch('}');
}

// What a log line and the end line say of the recording so far
struct LogReadout {
    uint64_t seconds = 0; /* session time since start, whole */
    uint64_t bytes = 0;   /* the folder's files */
    uint64_t values = 0;  /* rows written to signals.csv */
    bool armed = false;   /* --armed: windows is said */
    uint32_t windows = 0; /* windows opened so far */
};

// The bytes of a recording's files in folder: size_of(path) gives a
// file's size, 0 for one that isn't there
template <typename SizeOf>
uint64_t recording_bytes(const std::string& folder, SizeOf size_of)
{
    static const char* const kFiles[] = {ECUIO_REC_FRAMES,    ECUIO_REC_SIGNALS,
                                         ECUIO_REC_EVENTS,    ECUIO_REC_MARKERS,
                                         ECUIO_REC_LATENCY,   ECUIO_REC_PROFILE,
                                         ECUIO_REC_CONDITIONS};
    uint64_t total = 0;
    for (const char* name : kFiles) {
        total += size_of(folder + "/" + name);
    }
    return total;
}

// {"type":"log", seconds, bytes, values}, and windows when armed (bytes
// the newest window's)
inline void log_line(Line& l, const LogReadout& r)
{
    l.raw("{\"type\":\"log\"");
    l.key("seconds");
    l.u64(r.seconds);
    l.key("bytes");
    l.u64(r.bytes);
    l.key("values");
    l.u64(r.values);
    if (r.armed) {
        l.key("windows");
        l.u64(r.windows);
    }
    l.ch('}');
}

// An armed log's recording lines (ADR-0063), judged at each read
// of the recorder's state: a window line when windows rose since the last
// read (the newest window's folder), and an armed line once no window is
// open, at the start too. Windows that open and close between two reads
// show as a jump in the count.
struct ArmedSeen {
    uint32_t windows = 0;
    bool armed_said = false;
};

struct ArmedDue {
    bool window = false; /* {"type":"recording","state":"window",...} */
    bool armed = false;  /* {"type":"recording","state":"armed",...} */
};

inline ArmedDue armed_due(ArmedSeen& seen, uint32_t state, uint32_t windows)
{
    ArmedDue due;
    if (windows > seen.windows) {
        due.window = true;
        seen.windows = windows;
        seen.armed_said = false;
    }
    if (state == ECUIO_RECORDING_ARMED && !seen.armed_said) {
        due.armed = true;
        seen.armed_said = true;
    }
    return due;
}

inline size_t armed_window_line_bytes(const char* folder)
{
    return 96 + Line::string_bytes(folder);
}

// {"type":"recording","state":"window","window":N,"folder":...}
inline void armed_window_line(Line& l, uint32_t window, const char* folder)
{
    l.raw("{\"type\":\"recording\"");
    l.key("state");
    l.string("window", SIZE_MAX);
    l.key("window");
    l.u64(window);
    l.key("folder");
    l.string(folder, std::strlen(folder));
    l.ch('}');
}

// {"type":"recording","state":"armed","windows":N}
inline void armed_line(Line& l, uint32_t windows)
{
    l.raw("{\"type\":\"recording\"");
    l.key("state");
    l.string("armed", SIZE_MAX);
    l.key("windows");
    l.u64(windows);
    l.ch('}');
}

inline size_t log_end_line_bytes(const char* folder)
{
    return 192 + Line::string_bytes(folder);
}

// {"type":"end", reason, folder, seconds, bytes, values}: reason is
// interrupted, seconds, recording-failed, replay-end or output-failed; the
// recording's folder and its last readout (an armed log's newest window,
// and windows). A null folder leaves the key out: the line the recording
// keeps of itself names no path, nor does an armed log that never fired
inline void log_end_line(Line& l, const char* reason, const char* folder,
                         const LogReadout& r)
{
    l.raw("{\"type\":\"end\"");
    l.key("reason");
    l.string(reason, std::strlen(reason));
    if (folder != nullptr) {
        l.key("folder");
        l.string(folder, std::strlen(folder));
    }
    l.key("seconds");
    l.u64(r.seconds);
    l.key("bytes");
    l.u64(r.bytes);
    l.key("values");
    l.u64(r.values);
    if (r.armed) {
        l.key("windows");
        l.u64(r.windows);
    }
    l.ch('}');
}

// The loop's end, in the order that matters: an interrupt, the recorder
// failing (the log is the command's point), a replay's last frame, the
// seconds asked; nullptr while none holds. A lost or dead link doesn't
// end it: the health lines say so and the recorder holds the gap, so an
// unattended log survives a dropout.
inline const char* log_end_reason(bool interrupted, bool recording_failed,
                                  bool replay_ended, bool seconds_over)
{
    if (interrupted) {
        return "interrupted";
    }
    if (recording_failed) {
        return "recording-failed";
    }
    if (replay_ended) {
        return "replay-end";
    }
    if (seconds_over) {
        return "seconds";
    }
    return nullptr;
}

// When a log line is due: once each period of session time from the
// start. A stall longer than a period (a laptop asleep) owes one line,
// not one per period missed: the next due moves past now.
class LogTicker
{
public:
    LogTicker(uint64_t started_us, uint64_t every_us)
        : m_started(started_us), m_every(every_us > 0 ? every_us : 1),
          m_next(m_every)
    {}

    bool due(uint64_t now_us)
    {
        const uint64_t elapsed = now_us >= m_started ? now_us - m_started : 0;
        if (elapsed < m_next) {
            return false;
        }
        m_next = (elapsed / m_every + 1) * m_every;
        return true;
    }

private:
    uint64_t m_started;
    uint64_t m_every;
    uint64_t m_next;
};

} // namespace cli

#endif
