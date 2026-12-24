//

#ifndef ECUIO_REPLAY_LABELS_H
#define ECUIO_REPLAY_LABELS_H

#include "frames_csv.h"
#include "recording/recording_rows.h"
#include "session.h"

#include <cstdio>
#include <string>
#include <vector>

namespace ecuio_replay_labels {

struct named_line {
    uint64_t host_us = 0;
    std::string key;
    std::string label;
};

constexpr size_t kLinesMax = 4096;
constexpr size_t kLabelMax = 31;

inline std::vector<named_line> read(const std::string& frames_csv)
{
    namespace rows = ecuio_recording_rows;
    std::vector<named_line> out;
    const size_t slash = frames_csv.find_last_of("/\\");
    if (slash == std::string::npos ||
        frames_csv.compare(slash + 1, std::string::npos, ECUIO_REC_FRAMES) !=
            0) {
        return out;
    }
    ecuio_frames_csv::native_path events;
    if (!events.set(frames_csv.substr(0, slash + 1) + ECUIO_REC_EVENTS)) {
        return out;
    }
    FILE* f = events.open();
    if (f == nullptr) {
        return out;
    }
    std::vector<char> buf(1024);
    bool too_long = false;
    while (out.size() < kLinesMax &&
           ecuio_frames_csv::read_line(f, buf, &too_long)) {
        rows::event_line e;
        const char* text = nullptr;
        size_t text_len = 0;
        size_t kind_len = 0;
        if (too_long ||
            !rows::parse_event_line(buf.data(), std::strlen(buf.data()), &e) ||
            !rows::split_kind(e.rest, e.rest_len, &text, &text_len,
                              &kind_len) ||
            !rows::equals(e.rest, kind_len, "named")) {
            continue;
        }
        const std::string body(text, text_len);
        const size_t gap = body.find("  ");
        if (gap == std::string::npos || gap == 0 ||
            body.size() - gap - 2 == 0 || body.size() - gap - 2 > kLabelMax) {
            continue;
        }
        out.push_back({e.ms * 1000, body.substr(0, gap), body.substr(gap + 2)});
    }
    std::fclose(f);
    return out;
}

inline void apply(ecuio_session_t* session, const named_line& n) noexcept
{
    try {
        const ecuio_signal_set_t* set = session->active_signal_set;
        if (set == nullptr || set->defs == nullptr || set->count == 0) {
            return;
        }
        std::lock_guard<std::mutex> lock(session->support_mutex);
        if (session->replay_keys_set != set) {
            std::vector<ecuio_signal_key_t> keys(set->count);
            uint32_t count = 0;
            if (ecuio_signal_set_keys(set, nullptr, keys.data(), set->count,
                                      &count) != ECUIO_OK) {
                return;
            }
            session->replay_keys.clear();
            for (uint32_t i = 0; i < count && i < set->count; ++i) {
                session->replay_keys.emplace_back(keys[i].text);
            }
            session->replay_keys_set = set;
        }
        for (size_t i = 0; i < session->replay_keys.size(); ++i) {
            if (session->replay_keys[i] == n.key) {
                session->replay_labels[set->defs[i].id] = n.label;
                return;
            }
        }
    } catch (const std::exception&) {
    }
}

}

#endif
