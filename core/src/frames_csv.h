// File/layer: core/src/frames_csv.h | internal, C++17, Qt-free, header-only;
//             ALL platforms
// Testing: UNIT: CoreTest (test_core); SimRecordingTest (test_obd2); FUZZ:
//          fuzz_replay_file
//
// Reading a recording's frames.csv (ADR-0017): its header row, one row at
// a time into a frame, and the recording's path as fopen takes it. Shared
// by replay:// (replay_transport.cpp) and the simulated ECU's recording
// (sim_recording.h), so both read a file the same way; the frames check
// (recording_check.cpp) reads its rows too, and the reader its sizes.

#ifndef ECUIO_FRAMES_CSV_H
#define ECUIO_FRAMES_CSV_H

#include "access_cut.h"
#include "ecuio/core.h"
#include "ecuio/recording.h"
#include "error_detail.h"
#include "file_ptr.h"
#include "hex.h"

#ifdef _WIN32
#include "win_utf8.h"
#include <share.h>
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ecuio_frames_csv {

/* frames.csv's header row is its format version (ADR-0017) */
constexpr const char* kHeader = "host_us,timestamp_us,id,flags,data";
/* A whole-message row: two 20-digit times, an id and flags, and
 * ECUIO_FRAME_DATA_MAX bytes as spaced hex (3 characters a byte) */
constexpr size_t kLineMax = 64 + 3 * ECUIO_FRAME_DATA_MAX;

/* A row as the reader parsed it */
struct row {
    uint64_t host_us = 0;
    uint64_t timestamp_us = 0;
};

/* The step from one row to the next in session time: the recording's
 * timestamp_us, or its host_us when timestamp_us steps backwards (a raw
 * adapter clock wrapping, as j2534_clock.h stands the host in) */
inline uint64_t step_us(const row& prev, const row& cur)
{
    if (cur.timestamp_us >= prev.timestamp_us) {
        return cur.timestamp_us - prev.timestamp_us;
    }
    return cur.host_us >= prev.host_us ? cur.host_us - prev.host_us : 0;
}

/* The recording's path in the form fopen takes, converted once in attach,
 * so the worker opens it again without allocating */
struct native_path {
#ifdef _WIN32
    std::vector<wchar_t> wide;
#else
    std::string narrow;
#endif
    /* False when the UTF-8 doesn't convert; may throw bad_alloc */
    bool set(const std::string& utf8)
    {
#ifdef _WIN32
        wide.assign(utf8.size() + 1, L'\0');
        return ecuio_utf8_to_wide(utf8.c_str(), wide.data(), wide.size());
#else
        narrow = utf8;
        return true;
#endif
    }
    /* Shared for reading and writing, as fopen is elsewhere: _wfopen_s
     * would lock the recording against the app and the user, and a file
     * changed under it is ECUIO_ERR_RECORDING_CHANGED */
    FILE* open() const
    {
#ifdef _WIN32
        return _wfsopen(wide.data(), L"rb", _SH_DENYNO);
#else
        return std::fopen(narrow.c_str(), "rb");
#endif
    }
};

inline ecuio_files::file_ptr open_file(const std::string& utf8)
{
    native_path p;
    if (!p.set(utf8)) {
        return nullptr;
    }
    return ecuio_files::file_ptr(p.open());
}

/* A byte offset, past 2 GiB too */
inline bool seek_to(FILE* f, uint64_t offset)
{
#ifdef _WIN32
    return _fseeki64(f, static_cast<__int64>(offset), SEEK_SET) == 0;
#else
    return fseeko(f, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

/* The file's size; it is left at its start */
inline uint64_t file_size(FILE* f)
{
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END) != 0) {
        return 0;
    }
    const __int64 n = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END) != 0) {
        return 0;
    }
    const off_t n = ftello(f);
#endif
    (void)seek_to(f, 0);
    return n > 0 ? static_cast<uint64_t>(n) : 0;
}

/* One line without its ending (LF or CRLF). False at the end of the file;
 * *too_long when the line doesn't fit kLineMax; *torn, when given, for the
 * file's last bytes with no newline after them: a write cut short (a
 * crash, a pulled cable, a power cut), which ADR-0049 drops and
 * counts rather than refuses. */
inline bool read_line(FILE* f, std::vector<char>& buf, bool* too_long,
                      bool* torn = nullptr)
{
    *too_long = false;
    if (torn != nullptr) {
        *torn = false;
    }
    /* No lock is held here: the worker's wait block ends before the next
     * read. clang-tidy 22's analyzer loses the unique_lock's unlock. */
    // NOLINTNEXTLINE(clang-analyzer-unix.BlockInCriticalSection)
    if (std::fgets(buf.data(), static_cast<int>(buf.size()), f) == nullptr) {
        return false;
    }
    size_t n = std::strlen(buf.data());
    if (n > 0 && buf[n - 1] == '\n') {
        buf[--n] = '\0';
    } else if (!std::feof(f)) {
        *too_long = true;
        return true;
    } else if (torn != nullptr) {
        *torn = true;
    }
    if (n > 0 && buf[n - 1] == '\r') {
        buf[--n] = '\0';
    }
    return true;
}

inline bool parse_decimal(const char*& p, uint64_t* out)
{
    if (*p < '0' || *p > '9') {
        return false;
    }
    uint64_t v = 0;
    for (; *p >= '0' && *p <= '9'; ++p) {
        const uint64_t d = static_cast<uint64_t>(*p - '0');
        if (v > (UINT64_MAX - d) / 10) {
            return false;
        }
        v = v * 10 + d;
    }
    *out = v;
    return true;
}

inline bool parse_hex32(const char*& p, uint32_t* out)
{
    if (p[0] != '0' || (p[1] != 'x' && p[1] != 'X')) {
        return false;
    }
    p += 2;
    uint32_t v = 0;
    int digits = 0;
    for (int d; (d = ecuio_hex::value(*p)) >= 0; ++p) {
        if (++digits > 8) {
            return false;
        }
        v = (v << 4) | static_cast<uint32_t>(d);
    }
    *out = v;
    return digits > 0;
}

/* One data row into *r and *frame. On failure, *why says which field. */
inline bool parse_row(const char* line, row* r, ecuio_frame_t* frame, const char** why)
{
    const char* p = line;
    if (!parse_decimal(p, &r->host_us) || *p++ != ',') {
        *why = "host_us isn't a decimal count";
        return false;
    }
    if (!parse_decimal(p, &r->timestamp_us) || *p++ != ',') {
        *why = "timestamp_us isn't a decimal count";
        return false;
    }
    if (!parse_hex32(p, &frame->arbitration_id) || *p++ != ',') {
        *why = "id isn't 0x-prefixed hex";
        return false;
    }
    if (!parse_hex32(p, &frame->flags) || *p++ != ',') {
        *why = "flags isn't 0x-prefixed hex";
        return false;
    }
    if (!ecuio_kline_agrees(frame->arbitration_id, frame->flags)) {
        *why = "the K-line flag and the id's tag disagree";
        return false;
    }
    uint16_t n = 0;
    while (*p != '\0') {
        const int hi = ecuio_hex::value(p[0]);
        const int lo = hi >= 0 ? ecuio_hex::value(p[1]) : -1;
        if (lo < 0 || (p[2] != ' ' && p[2] != '\0') ||
            (p[2] == ' ' && p[3] == '\0')) {
            *why = "data isn't hex byte pairs separated by spaces";
            return false;
        }
        if (n == ECUIO_FRAME_DATA_MAX) {
            *why = "data is longer than a frame holds";
            return false;
        }
        frame->data[n++] = static_cast<uint8_t>((hi << 4) | lo);
        p += (p[2] == ' ') ? 3 : 2;
    }
    frame->data_length = n;
    frame->timestamp_us = r->timestamp_us;
    return true;
}

/* Reads the header row; false (with the detail set) when it isn't
 * frames.csv's */
inline bool read_header(FILE* f, std::vector<char>& buf)
{
    bool too_long = false;
    if (!read_line(f, buf, &too_long) || too_long) {
        ecuio_detail_set("the recording's frames.csv is empty");
        return false;
    }
    const char* line = buf.data();
    if (static_cast<unsigned char>(line[0]) == 0xEF &&
        static_cast<unsigned char>(line[1]) == 0xBB &&
        static_cast<unsigned char>(line[2]) == 0xBF) {
        line += 3; /* a byte-order mark, should an editor add one */
    }
    if (std::strcmp(line, kHeader) != 0) {
        ecuio_detail_set("not a Havne frames.csv, or a newer format: the "
                         "header row isn't %s",
                         kHeader);
        return false;
    }
    return true;
}

inline bool is_absolute(const std::string& p)
{
#ifdef _WIN32
    return ecuio_is_absolute_path(p.c_str());
#else
    return !p.empty() && p[0] == '/';
#endif
}

inline std::string folder_of(const char* utf8)
{
    std::string folder = utf8;
    while (folder.size() > 1 &&
           (folder.back() == '/' || folder.back() == '\\')) {
        folder.pop_back();
    }
    return folder;
}

/* A recording's path to its frames.csv: a path ending in .csv is the
 * file, anything else the folder holding it */
inline void to_file(std::string& path)
{
    const bool csv = path.size() >= 4 &&
                     (path.compare(path.size() - 4, 4, ".csv") == 0 ||
                      path.compare(path.size() - 4, 4, ".CSV") == 0);
    if (!csv) {
        path = folder_of(path.c_str()) + "/" ECUIO_REC_FRAMES;
    }
}

} // namespace ecuio_frames_csv

#endif /* ECUIO_FRAMES_CSV_H */
