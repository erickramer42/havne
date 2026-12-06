// File/layer: tests/test_j2534_surrogate_reads.cpp | GTest, HARNESS tier
// Testing: HARNESS: J2534SurrogateTest (test_j2534_surrogate)

#include "test_j2534_surrogate_support.h"

#include "session_log_dir.h"

#include <filesystem>
#include <regex>

#ifdef _WIN32

namespace {

std::wstring to_wide(const std::string& utf8)
{
    wchar_t buf[MAX_PATH + 64] = {};
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, buf, MAX_PATH + 64);
    return buf;
}

std::string to_utf8(const std::wstring& wide)
{
    char buf[3 * (MAX_PATH + 64)] = {};
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, buf, sizeof(buf),
                        nullptr, nullptr);
    return buf;
}

void write_file(const std::wstring& path, const std::string& text)
{
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(f, INVALID_HANDLE_VALUE);
    DWORD wrote = 0;
    WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr);
    CloseHandle(f);
}

void set_written(const std::wstring& path, const FILETIME& at)
{
    const HANDLE f =
        CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(f, INVALID_HANDLE_VALUE);
    SetFileTime(f, nullptr, nullptr, &at);
    CloseHandle(f);
}

/* shares read and write but not delete, as most readers do */
HANDLE hold_for_reading(const std::wstring& path)
{
    return CreateFileW(path.c_str(), GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

std::wstring kept_name_at(const FILETIME& at)
{
    SYSTEMTIME utc, t;
    FileTimeToSystemTime(&at, &utc);
    SystemTimeToTzSpecificLocalTime(nullptr, &utc, &t);
    wchar_t name[64];
    swprintf(name, 64, L"ecuio-surrogate.%04u%02u%02u-%02u%02u%02u-%03u.log",
             unsigned{t.wYear}, unsigned{t.wMonth}, unsigned{t.wDay},
             unsigned{t.wHour}, unsigned{t.wMinute}, unsigned{t.wSecond},
             unsigned{t.wMilliseconds});
    return name;
}

bool is_per_spawn_log_in(const SessionLogDir& dir, const std::string& path)
{
    const std::filesystem::path p(to_wide(path));
    return p.parent_path() == dir.path() &&
           std::regex_match(
               p.filename().wstring(),
               std::wregex(L"ecuio-surrogate-[0-9]+-[0-9]+\\.log"));
}

} // namespace

TEST(J2534SurrogateTest, EarlierSessionLogIsKept)
{
    {
        const SessionLogDir dir;
        const std::string fixed_name = "ecuio-surrogate.log";
        ecuio_j2534_sur_handle_t* a = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &a),
                  ECUIO_OK);
        const std::string path_a = ecuio_j2534_sur_log_path(a);
        ASSERT_EQ(ecuio_j2534_sur_close(a), ECUIO_OK);
        ASSERT_EQ(path_a, to_utf8((dir.path() / fixed_name).wstring()));
        const std::string log_a = read_session_log(path_a);
        ASSERT_NE(log_a.find("open: child pid"), std::string::npos) << log_a;

        ecuio_j2534_sur_handle_t* b = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &b),
                  ECUIO_OK);
        const std::string path_b = ecuio_j2534_sur_log_path(b);
        ASSERT_EQ(ecuio_j2534_sur_close(b), ECUIO_OK);
        EXPECT_EQ(path_b, path_a)
            << "the second session should take the fixed name";
        EXPECT_NE(read_session_log(path_b), log_a);

        /* The first session's log, byte for byte, under a kept name. */
        const std::wstring folder = dir.path().wstring() + L"\\";
        WIN32_FIND_DATAW fd;
        HANDLE find =
            FindFirstFileW((folder + L"ecuio-surrogate.*.log").c_str(), &fd);
        ASSERT_NE(find, INVALID_HANDLE_VALUE) << "no kept log";
        std::wstring kept;
        do {
            if (read_session_log(to_utf8(folder + fd.cFileName)) == log_a) {
                kept = fd.cFileName;
            }
        } while (kept.empty() && FindNextFileW(find, &fd));
        FindClose(find);
        ASSERT_FALSE(kept.empty()) << "the first session's log wasn't kept";
        /* "ecuio-surrogate." + "YYYYMMDD-HHMMSS-mmm" + ".log" */
        EXPECT_EQ(kept.size(), 16u + 19u + 4u) << to_utf8(kept);
    }
    {
        const SessionLogDir dir;
        ecuio_j2534_sur_handle_t* a = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &a),
                  ECUIO_OK);
        const std::string path_a = ecuio_j2534_sur_log_path(a);
        ASSERT_EQ(ecuio_j2534_sur_close(a), ECUIO_OK);
        const std::string log_a = read_session_log(path_a);
        ASSERT_NE(log_a.find("open: child pid"), std::string::npos) << log_a;

        const HANDLE reader = hold_for_reading(to_wide(path_a));
        ASSERT_NE(reader, INVALID_HANDLE_VALUE);
        ecuio_j2534_sur_handle_t* b = nullptr;
        const ecuio_status_t opened =
            ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &b);
        const std::string path_b =
            b != nullptr ? ecuio_j2534_sur_log_path(b) : "";
        if (b != nullptr) {
            EXPECT_EQ(ecuio_j2534_sur_close(b), ECUIO_OK);
        }
        CloseHandle(reader);
        ASSERT_EQ(opened, ECUIO_OK);
        EXPECT_TRUE(is_per_spawn_log_in(dir, path_b)) << path_b;
        EXPECT_NE(read_session_log(path_b).find("open: child pid"),
                  std::string::npos);
        EXPECT_EQ(read_session_log(path_a), log_a)
            << "the first session's log is whole";
    }
    {
        const SessionLogDir dir;
        const std::wstring fixed =
            (dir.path() / L"ecuio-surrogate.log").wstring();
        write_file(fixed, "the last session's log\n");
        FILETIME at;
        GetSystemTimeAsFileTime(&at);
        set_written(fixed, at);
        const std::wstring taken = (dir.path() / kept_name_at(at)).wstring();
        write_file(taken, "a copy put back\n");
        set_written(taken, at);

        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        const std::string path = ecuio_j2534_sur_log_path(h);
        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
        EXPECT_EQ(path, to_utf8(fixed)) << "the fixed name is not stuck";
        EXPECT_EQ(read_session_log(to_utf8(taken)), "a copy put back\n");
        ULARGE_INTEGER later;
        later.LowPart = at.dwLowDateTime;
        later.HighPart = at.dwHighDateTime;
        later.QuadPart += 10000;
        FILETIME next;
        next.dwLowDateTime = later.LowPart;
        next.dwHighDateTime = later.HighPart;
        EXPECT_EQ(read_session_log(
                      to_utf8((dir.path() / kept_name_at(next)).wstring())),
                  "the last session's log\n");
    }
}

/* Per J2534-1, a read asking for more messages than arrived, with a
 * nonzero timeout, returns ERR_TIMEOUT TOGETHER WITH those messages.
 * The spec-mode fake emulates exactly that. The child's first call
 * asks for one message, so it returns as soon as one has arrived, and
 * its call for the rest of the batch is such a short read: the second
 * message comes back under ERR_TIMEOUT and must be delivered, from the
 * same response. An empty read holds its timeout and is quiet. Knob
 * armed BEFORE open: the child snapshots the environment at spawn (same
 * discipline as ECUIO_FAKE_IOCTL_DELAY_MS). */
TEST(J2534SurrogateTest, SpecTimeoutReadDeliversPartialBatch)
{
    SetEnvironmentVariableA("ECUIO_FAKE_SPEC_READ_SEMANTICS", "1");
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    const unsigned char f0[8] = {0x41, 0x0C, 0x1F, 0x40, 0, 0, 0, 0};
    const unsigned char f0b[8] = {0x41, 0x0D, 0x20, 0, 0, 0, 0, 0};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, f0, 8, 4242, 0),
              ECUIO_OK);
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, f0b, 8, 4243, 0), ECUIO_OK);

    const auto ms_since = [](std::chrono::steady_clock::time_point t) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t).count();
    };
    ecuio_pt_rx_t f1 = {};
    bool got1 = false;
    auto t = std::chrono::steady_clock::now();
    const ecuio_status_t st1 =
        ecuio_j2534_sur_read_msg(h, 0, &f1, 50, &got1);
    const auto held1 = ms_since(t);

    /* The rest of the batch, from the client's cache */
    ecuio_pt_rx_t f2 = {};
    bool got2 = false;
    const ecuio_status_t st2 =
        ecuio_j2534_sur_read_msg(h, 0, &f2, 50, &got2);

    ecuio_pt_rx_t f3 = {};
    bool got3 = false;
    t = std::chrono::steady_clock::now();
    const ecuio_status_t st3 = ecuio_j2534_sur_read_msg(h, 0, &f3, 50, &got3);
    const auto held3 = ms_since(t);

    /* Restore BEFORE assertions (knob-leak discipline) */
    SetEnvironmentVariableA("ECUIO_FAKE_SPEC_READ_SEMANTICS", nullptr);

    EXPECT_EQ(st1, ECUIO_OK);
    EXPECT_TRUE(got1);
    EXPECT_EQ(memcmp(f1.data, f0, 8), 0);
    EXPECT_EQ(f1.data_size, 8u);
    EXPECT_EQ(f1.timestamp, 4242u);
    EXPECT_LT(held1, 45) << "the read held its timeout past its message";

    /* The child's second call asked for 15 with 1 ms; one queued: spec
     * mode returned it WITH ERR_TIMEOUT, and it was delivered */
    EXPECT_EQ(st2, ECUIO_OK);
    EXPECT_TRUE(got2) << "the short batch's message was dropped";
    EXPECT_EQ(memcmp(f2.data, f0b, 8), 0);
    EXPECT_EQ(f2.timestamp, 4243u);

    /* Empty queue, nonzero timeout: quiet, not delivered, not hard. */
    EXPECT_EQ(st3, ECUIO_ERR_VEHICLE_TIMEOUT);
    EXPECT_FALSE(got3);
    EXPECT_GE(held3, 45) << "the empty read came back before its timeout";

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

/* Count-trust rule, surrogate half: a vendor returning a hard error
 * without touching pNumMsgs leaves the caller's count dirty. Without
 * ecuio_trusted_count the child's static read batch would deliver up to
 * 16 stale/zero frames and the client reports the batch as healthy.
 * The knob is sticky in the child (env inherited at spawn; the
 * parent's clear never propagates), so recovery is not observable
 * here: instead the follow-up ioctl proves request correlation
 * survived the poisoned request. */
TEST(J2534SurrogateTest, HardErrorUntouchedCountDeliversNoFrames)
{
    SetEnvironmentVariableA("ECUIO_FAKE_UNTOUCHED_COUNT_STATUS", "7");
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    SetEnvironmentVariableA("ECUIO_FAKE_UNTOUCHED_COUNT_STATUS", nullptr);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    ecuio_pt_rx_t f = {};
    bool got = false;
    const ecuio_status_t st =
        ecuio_j2534_sur_read_msg(h, 0, &f, 50, &got);

    EXPECT_EQ(st, ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    EXPECT_FALSE(got);

    /* No desync and a live channel after the poisoned request. */
    unsigned char out[8] = {};
    uint32_t out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_OK);
    EXPECT_EQ(out_len, 4u);
    EXPECT_EQ(get_u32(out), 13800u);

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

TEST(J2534SurrogateTest, TheFakeFollowsTheSpecOnFiltersAndFlags)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
              ECUIO_OK);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    const unsigned char frame[8] = {0, 0, 0x07, 0xE8, 0x41, 0x0C, 0x1F, 0x40};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, frame, 8, 5, 0), ECUIO_OK);
    ecuio_pt_rx_t rx = {};
    bool got = false;
    (void)ecuio_j2534_sur_read_msg(h, channel, &rx, 50, &got);
    EXPECT_FALSE(got) << "no filter, nothing received";

    const uint8_t mask[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t pattern[4] = {0, 0, 0x07, 0xE8};
    unsigned long filter_id = 0;
    ASSERT_EQ(ecuio_j2534_sur_start_msg_filter(h, channel, ECUIO_PT_PASS_FILTER,
                                               mask, 4, pattern, 4, nullptr, 0,
                                               0, &filter_id),
              ECUIO_OK);
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, frame, 8, 6,
                                                ECUIO_PT_CAN_29BIT_ID),
              ECUIO_OK);
    ASSERT_EQ(ecuio_j2534_sur_read_msg(h, channel, &rx, 500, &got), ECUIO_OK);
    ASSERT_TRUE(got);
    EXPECT_EQ(rx.rx_status, ECUIO_PT_CAN_29BIT_ID);

    EXPECT_NE(ecuio_j2534_sur_stop_msg_filter(h, channel, filter_id + 100),
              ECUIO_OK);
    EXPECT_EQ(ecuio_j2534_sur_stop_msg_filter(h, channel, filter_id), ECUIO_OK);
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, frame, 8, 7, 0), ECUIO_OK);
    (void)ecuio_j2534_sur_read_msg(h, channel, &rx, 50, &got);
    EXPECT_FALSE(got) << "the stopped filter passes nothing";

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

TEST(J2534SurrogateTest, AStrictReadWaitsOutItsTimeoutForAMatchingFrame)
{
    EnvArm delay("ECUIO_FAKE_REPLY_DELAY_MS", "250");
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
              ECUIO_OK);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    const uint8_t mask[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t pattern[4] = {0, 0, 0x07, 0xE8};
    unsigned long filter_id = 0;
    ASSERT_EQ(ecuio_j2534_sur_start_msg_filter(h, channel, ECUIO_PT_PASS_FILTER,
                                               mask, 4, pattern, 4, nullptr, 0,
                                               0, &filter_id),
              ECUIO_OK);

    const unsigned char other[8] = {0, 0, 0x07, 0xE9, 0x41, 0x0C, 0x1F, 0x40};
    const unsigned char req[6] = {0, 0, 0x07, 0xE0, 0x01, 0x0C};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, other, 8, 1, 0), ECUIO_OK);
    uint32_t written = 0;
    ASSERT_EQ(ecuio_j2534_sur_write_frame(h, channel, req, 6, 0, 1000,
                                          &written),
              ECUIO_OK);

    using clock = std::chrono::steady_clock;
    ecuio_pt_rx_t rx = {};
    bool got = false;
    clock::time_point t0 = clock::now();
    ASSERT_EQ(ecuio_j2534_sur_read_msg(h, channel, &rx, 1500, &got), ECUIO_OK);
    EXPECT_TRUE(got) << "the matching frame due inside the Timeout";
    EXPECT_GE(clock::now() - t0, std::chrono::milliseconds(200));

    t0 = clock::now();
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, other, 8, 2, 0), ECUIO_OK);
    (void)ecuio_j2534_sur_read_msg(h, channel, &rx, 400, &got);
    EXPECT_FALSE(got);
    EXPECT_GE(clock::now() - t0, std::chrono::milliseconds(350))
        << "no match: TIMEOUT only after the Timeout";

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

/* A vendor's DataSize past Data on a seed reply, frames logged: the
 * log's hex and its cut read inside the message, and the child lives */
TEST(J2534SurrogateTest, FrameLogStaysInsideAnOversizedMessage)
{
    SetEnvironmentVariableA("ECUIO_SUR_LOG_FRAMES", "1");
    SetEnvironmentVariableA("ECUIO_FAKE_DATASIZE_PAST", "1");
    EnvArm lenient("ECUIO_FAKE_LENIENT_READ", "1");
    ecuio_j2534_sur_handle_t* h = nullptr;
    const ecuio_status_t opened =
        ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h);
    SetEnvironmentVariableA("ECUIO_SUR_LOG_FRAMES", nullptr);
    SetEnvironmentVariableA("ECUIO_FAKE_DATASIZE_PAST", nullptr);
    ASSERT_EQ(opened, ECUIO_OK);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    const unsigned char seed[8] = {0, 0, 0x07, 0xE8, 0x67, 0x01, 0xAB, 0xCD};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, seed, 8, 1, 0), ECUIO_OK);
    ecuio_pt_rx_t f = {};
    bool got = false;
    EXPECT_EQ(ecuio_j2534_sur_read_msg(h, 0, &f, 500, &got), ECUIO_OK);
    EXPECT_TRUE(got);
    unsigned char out[8] = {};
    uint32_t out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_OK)
        << "the child ended on the frame's log line";

    const std::string path = ecuio_j2534_sur_log_path(h);
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    const std::string log = read_session_log(path);
    const size_t at = log.find("OP_READ frame");
    ASSERT_NE(at, std::string::npos) << log;
    const size_t eol = log.find('\n', at);
    EXPECT_LT((eol == std::string::npos ? log.size() : eol) - at,
              3u * ECUIO_SUR_MSG_MAX + 256u);
    EXPECT_EQ(log.find("AB CD", at), std::string::npos) << "the seed uncut";
}

#endif // _WIN32
