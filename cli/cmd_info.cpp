// File/layer: cli/cmd_info.cpp | havne-cli, info (ADR-0049)
// Testing: UNIT: CliGoldenTest, CliUsageTest (ctest); CliInfoTest (test_cli)
//
// Public headers only: what any program linking core can do.

#include "info_lines.h"
#include "view/view_lines.h"
#include "jsonl.h"

#include "commands.h"
#include "common.h"

#include "condition_lines.h"
#include "profile_source.h"
#include "view/view_frames.h"

#include "ecuio/conditions.h"
#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "ecuio/recording.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace cmd {

namespace {

// The check's findings, kept until it ends: an error line then stands
// alone, as a failed open's does
struct Findings {
    std::vector<ecuio_check_finding_t> list;
    bool out_of_memory = false;
};

int keep_finding(const ecuio_check_finding_t* f, void* user)
{
    auto* found = static_cast<Findings*>(user);
    try {
        found->list.push_back(*f);
    } catch (const std::bad_alloc&) {
        found->out_of_memory = true;
        return 1;
    }
    return 0;
}

struct Evaluated {
    Output* out;
    const ecuio_condition_set_t* set;
};

int evaluated_line(void* user, const ecuio_condition_event_t* e)
{
    auto* ev = static_cast<Evaluated*>(user);
    ecuio_condition_info_t info{};
    if (ecuio_condition_set_get(ev->set, e->condition, &info) != ECUIO_OK) {
        return 1;
    }
    char buf[cli::kConditionLineBytes];
    cli::Line l(buf, sizeof buf);
    l.raw("{\"type\":\"evaluated\"");
    l.key("t_us");
    l.u64(e->timestamp_us);
    l.key("key");
    cli::word(l, info.key);
    l.key("state");
    l.raw(e->state == ECUIO_CONDITION_ON ? "\"on\"" : "\"off\"");
    l.key("fired");
    l.raw((e->flags & ECUIO_CONDITION_FIRED) != 0 ? "true" : "false");
    l.key("stale");
    l.raw((e->flags & ECUIO_CONDITION_STALE) != 0 ? "true" : "false");
    l.key("value");
    l.number(e->value);
    l.key("term");
    l.u64(e->term);
    l.ch('}');
    write_line(*ev->out, l);
    return 0;
}

void write_evaluation(Output& out, const char* folder, const char* profile,
                      const ecuio_condition_set_t* set)
{
    const cli::RecordedSignals recorded = recorded_signals(folder);
    const cli::FramesSource source = cli::frames_source(
        profile != nullptr ? profile : "", recorded,
        own_signals_match(folder, recorded));
    ecuio_signal_file_t* file = nullptr;
    const ecuio_signal_set_t* signals = nullptr;
    std::string decoded;
    std::string why = source.why;
    ecuio_status_t st = ECUIO_ERR_UNKNOWN_PROFILE;
    if (source.own_file) {
        st = load_signal_file((std::string(folder) + "/" ECUIO_REC_PROFILE)
                                  .c_str(),
                              &file, &why, true);
        if (st == ECUIO_OK) {
            signals = ecuio_signal_file_set(file);
            decoded = ECUIO_REC_PROFILE;
        }
    } else if (!source.profile.empty()) {
        const bool registered =
            ecuio_profile_lookup(source.profile.c_str(), &signals) == ECUIO_OK;
        why = cli::profile_refusal(source.profile, registered,
                                   signals != nullptr ? signals->count : 0);
        if (why.empty()) {
            decoded = source.profile;
        } else {
            signals = nullptr;
        }
    }
    ecuio_recording_evaluation_t sum{};
    if (signals != nullptr) {
        Evaluated ev{&out, set};
        st = ecuio_recording_evaluate(folder, set, signals, file,
                                      evaluated_line, &ev, &sum);
        if (st != ECUIO_OK) {
            why = ecuio_last_error_detail();
        }
    }
    ecuio_signal_file_free(file);
    BigLine b(512 + (decoded.size() + why.size()) * 6);
    cli::Line& l = b.line;
    l.raw("{\"type\":\"evaluation\"");
    l.key("decoded");
    if (signals != nullptr) {
        cli::word(l, decoded.c_str());
    } else {
        l.raw("null");
    }
    l.key("status");
    cli::word(l, ecuio_status_string(st));
    if (st != ECUIO_OK) {
        l.key("why");
        cli::word(l, why.c_str());
    }
    l.key("rows");
    l.u64(sum.rows);
    l.key("events");
    l.u64(sum.events);
    l.key("fired");
    l.u64(sum.fired);
    l.ch('}');
    write_line(out, l);
}

struct ConditionSetFree {
    void operator()(ecuio_condition_set_t* s) const
    {
        ecuio_condition_set_free(s);
    }
};

using JudgedSet = std::unique_ptr<ecuio_condition_set_t, ConditionSetFree>;

bool load_judged(Output& out, const char* path, JudgedSet& judged)
{
    if (path == nullptr) {
        return true;
    }
    ecuio_status_t st = ECUIO_OK;
    std::string why;
    judged.reset(load_conditions_file(path, &st, &why));
    if (judged == nullptr) {
        write_start(out);
        write_error(out, st, why.c_str());
        return false;
    }
    return true;
}

uint64_t recorded_min_sweep_us(const char* folder)
{
    const std::string path = std::string(folder) + "/events.log";
    std::FILE* f = std::fopen(path.c_str(), "r");
    if (f == nullptr) {
        return 0;
    }
    const char lead[] = "min sweep  ";
    uint64_t us = 0;
    char line[256];
    for (int n = 0; n < 64 && std::fgets(line, sizeof line, f) != nullptr;
         ++n) {
        if (line[0] == '\n' || line[0] == '\r') {
            break;
        }
        if (n == 0 && std::strncmp(line, "ecuio session recording, format ",
                                   32) != 0) {
            break;
        }
        if (std::strncmp(line, lead, sizeof lead - 1) == 0) {
            char* end = nullptr;
            const unsigned long long ms =
                std::strtoull(line + sizeof lead - 1, &end, 10);
            if (end != line + sizeof lead - 1 &&
                std::strncmp(end, " ms", 3) == 0 &&
                ms <= ECUIO_FOCUS_MIN_SWEEP_MAX_MS) {
                us = ms * 1000;
            }
            break;
        }
    }
    std::fclose(f);
    return us;
}

} // namespace

// A recording checked offline (ADR-0049): the frames check runs
// whatever the reader makes of the folder (one with frames.csv alone
// still has its frames checked), then the lines: what the reader found,
// each finding, the summary. A failed check is an error line, exit 3.
int run_info(const InfoArgs& args)
{
    Output out;
    JudgedSet judged;
    if (!load_judged(out, args.conditions, judged)) {
        return ended(out, kExitConnect);
    }
    std::unique_ptr<ecuio_recording_t, RecordingCloser> r;
    ecuio_recording_t* opened = nullptr;
    const ecuio_status_t open_rc =
        ecuio_recording_open(args.folder, nullptr, nullptr, &opened);
    r.reset(opened);
    const std::string open_detail = ecuio_last_error_detail();

    Findings found;
    ecuio_check_summary_t summary{};
    const ecuio_status_t rc = ecuio_recording_check(
        args.folder, &args.options, nullptr, keep_finding, &found, &summary);
    if (rc != ECUIO_OK) {
        write_start(out);
        if (found.out_of_memory) {
            write_error(out, ECUIO_ERR_OUT_OF_MEMORY,
                        "the findings didn't fit in memory");
        } else {
            write_error(out, rc);
        }
        return ended(out, kExitConnect);
    }

    write_start(out);
    char buf[2048];
    if (open_rc == ECUIO_OK) {
        ecuio_recording_info_t info{};
        ecuio_recording_get_info(r.get(), &info);
        ecuio_recording_signals_t signal_file{};
        ecuio_recording_get_signals(r.get(), &signal_file);
        ecuio_recording_conditions_t conditions{};
        ecuio_recording_get_conditions(r.get(), &conditions);
        cli::Line l(buf, sizeof buf);
        cli::opened_line(l, 0, info, signal_file, conditions);
        write_line(out, l);
        for (uint32_t k = 0; k < info.signal_count; ++k) {
            ecuio_recording_signal_t s{};
            ecuio_recording_get_signal(r.get(), k, &s);
            write_signal_line(out, r.get(), 0, k, s);
        }
        for (uint32_t k = 0; k < info.marker_count; ++k) {
            ecuio_recording_marker_t m{};
            ecuio_recording_get_marker(r.get(), k, &m);
            BigLine b(256 + static_cast<size_t>(m.label_length) * 6);
            cli::marker_line(b.line, 0, k, m);
            write_line(out, b.line);
        }
        write_condition_lines(out, r.get(), 0, info);
    } else {
        BigLine b(1024 + open_detail.size() * 6);
        cli::open_failed_line(b.line, 0, open_rc, open_detail.c_str());
        write_line(out, b.line);
    }
    for (const ecuio_check_finding_t& f : found.list) {
        cli::Line l(buf, sizeof buf);
        cli::finding_line(l, f);
        write_line(out, l);
    }
    if (judged != nullptr) {
        write_evaluation(out, args.folder, args.profile, judged.get());
    }
    cli::Line l(buf, sizeof buf);
    cli::summary_line(l, summary, args.options,
                      recorded_min_sweep_us(args.folder));
    write_line(out, l);
    return ended(out, kExitOk);
}

// info's arguments read and checked, then run_info
int cmd_info(int argc, char** argv)
{
    InfoArgs info;
    info.options.gap_us = ECUIO_CHECK_DEFAULT_GAP_US;
    info.options.rate_drop_x100 = ECUIO_CHECK_DEFAULT_RATE_DROP_X100;
    info.options.settle_us = ECUIO_CHECK_DEFAULT_SETTLE_US;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        const bool has_value = i + 1 < argc;
        if ((a == "--gap" || a == "--settle") && has_value) {
            int64_t us = 0;
            if (!cli::parse_seconds(argv[++i], us) || us <= 0) {
                std::fprintf(stderr,
                             "havne-cli: %s takes seconds, more than 0\n",
                             a.c_str());
                return kExitUsage;
            }
            (a == "--gap" ? info.options.gap_us : info.options.settle_us) =
                static_cast<uint64_t>(us);
        } else if (a == "--rate-drop" && has_value) {
            if (!cli::parse_rate_drop(argv[++i], info.options.rate_drop_x100)) {
                std::fprintf(stderr, "havne-cli: --rate-drop takes a "
                                     "multiple of the median, more than "
                                     "1\n");
                return kExitUsage;
            }
        } else if (a == "--conditions" && has_value &&
                   info.conditions == nullptr) {
            info.conditions = argv[++i];
        } else if (a == "--conditions") {
            std::fprintf(stderr,
                         "havne-cli: --conditions takes one condition file\n");
            return kExitUsage;
        } else if (a == "--profile" && has_value && info.profile == nullptr) {
            info.profile = argv[++i];
        } else if (a == "--profile") {
            std::fprintf(stderr, "havne-cli: --profile takes one profile name\n");
            return kExitUsage;
        } else if (a.rfind("--", 0) == 0) {
            std::fprintf(stderr, "havne-cli: unexpected '%s'\n", argv[i]);
            usage(stderr);
            return kExitUsage;
        } else if (info.folder != nullptr) {
            std::fprintf(stderr, "havne-cli: info takes one recording\n");
            return kExitUsage;
        } else {
            info.folder = argv[i];
        }
    }
    if (info.folder == nullptr) {
        std::fprintf(stderr, "havne-cli: info needs a recording's folder\n");
        usage(stderr);
        return kExitUsage;
    }
    if (info.profile != nullptr && info.conditions == nullptr) {
        std::fprintf(stderr, "havne-cli: --profile goes with --conditions\n");
        return kExitUsage;
    }
    return run_info(info);
}

} // namespace cmd
