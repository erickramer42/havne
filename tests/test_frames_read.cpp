// File/layer: tests/test_frames_read.cpp | test_core, Qt-free, C++17
// Testing: UNIT: FramesReadTest (test_core)
//
// A recording's frames read back as recorded (ecuio_recording_read_frames):
// a stretch by host_us, both edges included, against a plain scan of the
// file. Each case writes into a folder of its own under TEMP/TMPDIR,
// removed at the end.

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ecuio/core.h"
#include "ecuio/recording.h"
#include "temp_name.h"

namespace fs = std::filesystem;

namespace {

/* A folder of the case's own, removed at the end */
struct Folder {
    fs::path path;
    Folder()
    {
        const char* tmp = std::getenv("TEMP");
        if (tmp == nullptr) {
            tmp = std::getenv("TMPDIR");
        }
        path = fs::path(tmp != nullptr ? tmp : "/tmp") /
               temp_name("ecuio-frames-read");
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~Folder()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    std::string utf8() const { return path.generic_u8string(); }
    void write(const std::string& text) const
    {
        std::ofstream f(path / "frames.csv",
                        std::ios::binary | std::ios::trunc);
        f << text;
    }
};

const char* const kHeader = "host_us,timestamp_us,id,flags,data\n";

/* A frames.csv row at host_us, its session time 1000 more */
std::string row(uint64_t host_us, uint32_t id = 0x7E8,
                const char* data = "41 0C 0B D7", uint32_t flags = 0)
{
    char head[96];
    std::snprintf(head, sizeof head, "%llu,%llu,0x%X,0x%X,",
                  static_cast<unsigned long long>(host_us),
                  static_cast<unsigned long long>(host_us + 1000), id, flags);
    return std::string(head) + data + "\n";
}

/* One row as the callback saw it */
struct Seen {
    uint64_t host_us = 0;
    uint64_t timestamp_us = 0;
    uint32_t id = 0;
    uint32_t flags = 0;
    std::vector<uint8_t> data;
    bool tail_zero = true;
};

struct Read {
    ecuio_status_t rc = ECUIO_ERR_NOT_IMPLEMENTED;
    ecuio_frames_read_t summary{};
    std::vector<Seen> rows;
    std::string detail;
    size_t stop_after = 0; /* 0: never stop */

    Read(const std::string& folder, uint64_t from_us, uint64_t to_us,
         size_t stop = 0)
        : stop_after(stop)
    {
        summary.rows = 99; /* the call zeroes it */
        rc = ecuio_recording_read_frames(folder.c_str(), from_us, to_us, take,
                                         this, &summary);
        const char* d = ecuio_last_error_detail();
        detail = d != nullptr ? d : "";
    }

    static int take(void* user, const ecuio_frame_t* f, uint64_t host_us)
    {
        auto* self = static_cast<Read*>(user);
        Seen s;
        s.host_us = host_us;
        s.timestamp_us = f->timestamp_us;
        s.id = f->arbitration_id;
        s.flags = f->flags;
        s.data.assign(f->data, f->data + f->data_length);
        for (size_t i = f->data_length; i < ECUIO_FRAME_DATA_MAX; ++i) {
            if (f->data[i] != 0) {
                s.tail_zero = false;
                break;
            }
        }
        self->rows.push_back(s);
        return self->stop_after != 0 && self->rows.size() >= self->stop_after;
    }
};

/* host_us 10, 20, ... for n rows from start_us, each a fixed width */
std::string even_rows(uint64_t start_us, size_t n)
{
    std::string out;
    for (size_t i = 0; i < n; ++i) {
        out += row(start_us + 10 * i);
    }
    return out;
}

} // namespace

TEST(FramesReadTest, ABackwardRowAtTheEndIsRefused)
{
    Folder dir;
    const std::string before = std::string(kHeader) + even_rows(0, 30000);
    const std::string text =
        before + row(300000) + row(300100) + row(300099) + row(300200);
    dir.write(text);
    const Read r(dir.utf8(), 300000, 300100);
    EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
    const size_t at = before.size() + row(300000).size() + row(300100).size();
    EXPECT_EQ(r.detail, "frames.csv, the row at byte " + std::to_string(at) +
                            ": host_us is earlier than the row before");
    EXPECT_EQ(r.summary.rows, 2U);
}

TEST(FramesReadTest, AStretchWithNoRowsIsAnEmptyRead)
{
    Folder dir;
    dir.write(std::string(kHeader) + row(10) + row(20) + row(30));
    const Read between(dir.utf8(), 21, 29);
    EXPECT_EQ(between.rc, ECUIO_OK) << between.detail;
    EXPECT_TRUE(between.rows.empty());
    EXPECT_EQ(between.summary.rows, 0U);
    const Read past(dir.utf8(), 31, 0);
    EXPECT_EQ(past.rc, ECUIO_OK) << past.detail;
    EXPECT_TRUE(past.rows.empty());
    const Read before(dir.utf8(), 0, 9);
    EXPECT_EQ(before.rc, ECUIO_OK) << before.detail;
    EXPECT_TRUE(before.rows.empty());

    Folder header_only;
    header_only.write(kHeader);
    const Read none(header_only.utf8(), 0, 0);
    EXPECT_EQ(none.rc, ECUIO_OK) << none.detail;
    EXPECT_TRUE(none.rows.empty());
    const Read none_from(header_only.utf8(), 5, 0);
    EXPECT_EQ(none_from.rc, ECUIO_OK) << none_from.detail;
}

TEST(FramesReadTest, AFileThatIsntAFramesCsvIsRefusedWithoutItsPath)
{
    Folder dir;
    dir.write("time,value\n1,2\n");
    const Read r(dir.utf8(), 0, 0);
    EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_NE(r.detail.find("not a Havne frames.csv"), std::string::npos)
        << r.detail;
    EXPECT_EQ(r.detail.find(dir.utf8()), std::string::npos);

    Folder empty;
    empty.write("");
    const Read e(empty.utf8(), 0, 0);
    EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(e.detail, "the recording's frames.csv is empty");
}

TEST(FramesReadTest, ABadRowIsRefusedWithItsByteAndWhy)
{
    Folder dir;
    const std::string before = std::string(kHeader) + row(10) + row(20);
    dir.write(before + "30,1030,7E8,0x0,41 0C\n" + row(40));
    const Read r(dir.utf8(), 0, 0);
    EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(r.detail, "frames.csv, the row at byte " +
                            std::to_string(before.size()) +
                            ": id isn't 0x-prefixed hex");
    EXPECT_EQ(r.summary.rows, 2U);
    EXPECT_EQ(r.detail.find(dir.utf8()), std::string::npos);
}

TEST(FramesReadTest, ARowLongerThanAFramesIsRefused)
{
    Folder dir;
    std::string data = "00";
    for (size_t i = 1; i < ECUIO_FRAME_DATA_MAX + 200; ++i) {
        data += " 00";
    }
    const std::string before = std::string(kHeader) + row(10);
    dir.write(before + row(20, 0x7E8, data.c_str()) + row(30));
    const Read r(dir.utf8(), 0, 0);
    EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(r.detail, "frames.csv, the row at byte " +
                            std::to_string(before.size()) +
                            ": the row is longer than a frame's");
}

TEST(FramesReadTest, ATornLastRowIsLeftOutAndCounted)
{
    Folder dir;
    dir.write(std::string(kHeader) + row(10) + row(20) +
              "30,1030,0x7E8,0x0,41");
    const Read r(dir.utf8(), 0, 0);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.rows.size(), 2U);
    EXPECT_EQ(r.summary.torn_rows, 1U);

    const Read stretch(dir.utf8(), 10, 30);
    EXPECT_EQ(stretch.rc, ECUIO_OK);
    EXPECT_EQ(stretch.summary.torn_rows, 1U);

    /* A stretch that ends before the torn row never reaches it */
    const Read early(dir.utf8(), 0, 15);
    EXPECT_EQ(early.rc, ECUIO_OK);
    EXPECT_EQ(early.summary.torn_rows, 0U);
}

TEST(FramesReadTest, TheCallbackStopsTheRead)
{
    Folder dir;
    dir.write(std::string(kHeader) + even_rows(10, 10));
    const Read r(dir.utf8(), 20, 0, 3);
    EXPECT_EQ(r.rc, ECUIO_ERR_CANCELED);
    EXPECT_EQ(r.rows.size(), 3U);
    EXPECT_EQ(r.summary.rows, 3U);
}

TEST(FramesReadTest, ArgumentsAreChecked)
{
    Folder dir;
    dir.write(std::string(kHeader) + row(10));
    ecuio_frames_read_t s{};
    s.rows = 7;
    s.torn_rows = 7;
    EXPECT_EQ(
        ecuio_recording_read_frames(nullptr, 0, 0, Read::take, nullptr, &s),
        ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(s.rows, 0U);
    EXPECT_EQ(s.torn_rows, 0U);
    EXPECT_EQ(ecuio_recording_read_frames(dir.utf8().c_str(), 0, 0, nullptr,
                                          nullptr, &s),
              ECUIO_ERR_NULL_ARGUMENT);
    s.rows = 7;
    EXPECT_EQ(ecuio_recording_read_frames(dir.utf8().c_str(), 20, 10,
                                          Read::take, nullptr, &s),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(s.rows, 0U);

    /* to_us 0 is the end whatever from_us is; a NULL summary is fine */
    std::vector<int> calls;
    const auto count = [](void* user, const ecuio_frame_t*, uint64_t) {
        static_cast<std::vector<int>*>(user)->push_back(1);
        return 0;
    };
    EXPECT_EQ(ecuio_recording_read_frames(dir.utf8().c_str(), 10, 0, count,
                                          &calls, nullptr),
              ECUIO_OK);
    EXPECT_EQ(calls.size(), 1U);
    EXPECT_EQ(ecuio_recording_read_frames(dir.utf8().c_str(), 10, 10, count,
                                          &calls, nullptr),
              ECUIO_OK);
    EXPECT_EQ(calls.size(), 2U);
}
