// File/layer: core/src/surrogate_log_names.h | internal, not ABI-exported;
//             included by j2534_surrogate_log.cpp, test_core_link.cpp and
//             test_j2534_connect.cpp
// C++17, Qt-free, no platform headers.
// Testing: UNIT: CoreTest.SurrogateLog* (test_core); the client's use of
//     it is HARNESS (J2534SurrogateTest.EarlierSessionLogIsKept)

#ifndef ECUIO_SURROGATE_LOG_NAMES_H
#define ECUIO_SURROGATE_LOG_NAMES_H

#include <stddef.h>
#include <stdint.h>

#include <algorithm>
#include <string>
#include <vector>

/* The surrogate's session logs in TEMP (j2534_surrogate_log.cpp):
 *   - "ecuio-surrogate.log", the current session's;
 *   - "ecuio-surrogate.YYYYMMDD-HHMMSS-mmm.log", an earlier session's,
 *     kept under its last write's local time, so the names sort by time;
 *   - "ecuio-surrogate-<pid>-<n>.log", a session's that found the fixed
 *     name held by another (sessions at once: a parallel test run, the
 *     app and havne-cli), whose names don't sort by time.
 * Each kind is kept to its newest SUR_LOG_KEEP. Names are checked
 * exactly, so pruning deletes nothing else. */
constexpr size_t SUR_LOG_KEEP = 50;

inline bool sur_log_is_kept_name(const wchar_t* name)
{
    static const wchar_t kShape[] = L"ecuio-surrogate.########-######-###.log";
    size_t i = 0;
    for (; kShape[i] != L'\0'; ++i) {
        const wchar_t c = name[i];
        if (kShape[i] == L'#' ? (c < L'0' || c > L'9') : (c != kShape[i])) {
            return false;
        }
    }
    return name[i] == L'\0';
}

/* "ecuio-surrogate-" then two runs of 1 to 10 digits split by '-', then
 * ".log": a process ID and the client's session count */
template <typename C> inline bool sur_log_is_per_spawn_name(const C* name)
{
    static const char kHead[] = "ecuio-surrogate-";
    size_t i = 0;
    for (; kHead[i] != '\0'; ++i) {
        if (name[i] != static_cast<C>(kHead[i])) {
            return false;
        }
    }
    for (int run = 0; run < 2; ++run) {
        size_t digits = 0;
        while (name[i] >= L'0' && name[i] <= L'9') {
            ++i;
            if (++digits > 10) {
                return false;
            }
        }
        if (digits == 0) {
            return false;
        }
        if (run == 0 && name[i++] != L'-') {
            return false;
        }
    }
    static const char kTail[] = ".log";
    for (size_t k = 0; k < sizeof(kTail); ++k, ++i) {
        if (name[i] != static_cast<C>(kTail[k])) {
            return false;
        }
    }
    return true;
}

template <typename C> struct SurLogFileOf {
    std::basic_string<C> name;
    uint64_t written;
};
using SurLogFile = SurLogFileOf<wchar_t>;

/* The logs past the newest `keep` to delete, oldest first: by last
 * write, a name breaking a tie */
template <typename C>
inline std::vector<std::basic_string<C>>
sur_log_excess_of(std::vector<SurLogFileOf<C>> files, size_t keep)
{
    std::vector<std::basic_string<C>> out;
    if (files.size() <= keep) {
        return out;
    }
    std::sort(files.begin(), files.end(),
              [](const SurLogFileOf<C>& a, const SurLogFileOf<C>& b) {
                  return a.written != b.written ? a.written < b.written
                                                : a.name < b.name;
              });
    for (size_t i = 0; i + keep < files.size(); ++i) {
        out.push_back(files[i].name);
    }
    return out;
}

inline std::vector<std::wstring> sur_log_excess(std::vector<SurLogFile> files,
                                                size_t keep)
{
    return sur_log_excess_of<wchar_t>(std::move(files), keep);
}

#endif
