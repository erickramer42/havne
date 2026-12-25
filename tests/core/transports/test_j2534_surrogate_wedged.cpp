#include "test_j2534_surrogate_support.h"

#include "session_log_dir.h"

#include "../../../core/src/transports/j2534_surrogate_client.h"

#if ECUIO_HAVE_J2534

TEST(J2534SurrogateTest, UnresponsiveChildFailsFastAfterTwoMissedDeadlines)
{
    using clock = std::chrono::steady_clock;
    ecuio_j2534_sur_handle_t* h = nullptr;
    {
        EnvArm arm("ECUIO_FAKE_IOCTL_DELAY_MS", "20000");
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    }
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    const std::string path = ecuio_j2534_sur_log_path(h);
    ecuio_j2534_sur_set_transact_ms(h, 200);

    const auto missed_from = clock::now();
    unsigned char out[8] = {};
    uint32_t out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_ERR_SURROGATE_FAILED);

    EXPECT_EQ(ecuio_j2534_sur_disconnect_channel(h, channel),
              ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_LT(clock::now() - missed_from, std::chrono::milliseconds(4000))
        << "the handle's shortened deadline";

    auto t0 = clock::now();
    EXPECT_EQ(ecuio_j2534_sur_stop_msg_filter(h, channel, 1),
              ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_LT(clock::now() - t0, std::chrono::milliseconds(500));

    t0 = clock::now();
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_LT(clock::now() - t0, std::chrono::milliseconds(1000));

    const std::string log = read_session_log(path);
    EXPECT_NE(log.find("child unresponsive"), std::string::npos) << log;
    EXPECT_NE(log.find("close: the child didn't shut down cleanly "
                       "(unresponsive, killed)"),
              std::string::npos)
        << log;
}

TEST(J2534SurrogateTest, ACloseNamesHowTheChildEnded)
{
    {
        PageScope scope;
        fake_control::Page* page = scope.page;
        ASSERT_NE(page, nullptr);

        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        const std::string path = ecuio_j2534_sur_log_path(h);
        const DWORD pid = fake_control::opener_pid(page);
        ASSERT_NE(pid, 0u)
            << "the fake's PassThruOpen didn't record its process";
        ASSERT_NE(pid, GetCurrentProcessId())
            << "the fake ran in the test, not the child";

        HANDLE child = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        ASSERT_NE(child, nullptr);
        ASSERT_TRUE(TerminateProcess(child, 9));
        EXPECT_EQ(WaitForSingleObject(child, 5000), WAIT_OBJECT_0);
        CloseHandle(child);

        unsigned long channel = 0;
        EXPECT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel),
                  ECUIO_ERR_SURROGATE_FAILED);
        EXPECT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel),
                  ECUIO_ERR_SURROGATE_FAILED);
        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_ERR_SURROGATE_FAILED);
        const std::string log = read_session_log(path);
        size_t writes = 0;
        for (size_t at = log.find("transact: ov_write failed");
             at != std::string::npos;
             at = log.find("transact: ov_write failed", at + 1)) {
            ++writes;
        }
        EXPECT_EQ(writes, 1u) << log;
        EXPECT_NE(log.find("close: the child had already exited "
                           "(code " ECUIO_TEST_KILLED_CODE ")"),
                  std::string::npos)
            << log;
    }
    {
        ecuio_j2534_sur_handle_t* h = nullptr;
        {
            EnvArm arm("ECUIO_FAKE_EXIT_ON_CLOSE", "1");
            ASSERT_EQ(
                ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                ECUIO_OK);
        }
        const std::string path = ecuio_j2534_sur_log_path(h);
        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_ERR_SURROGATE_FAILED);
        const std::string log = read_session_log(path);
        EXPECT_NE(
            log.find(
                "close: the child didn't shut down cleanly (exit code 11)"),
            std::string::npos)
            << log;
    }
}

TEST(J2534SurrogateTest, RequestIdMismatchMakesTheChildUnresponsive)
{
    using clock = std::chrono::steady_clock;
    ecuio_j2534_sur_handle_t* h = nullptr;
    {
        char twice[8];
        snprintf(twice, sizeof(twice), "%u",
                 static_cast<unsigned>(ECUIO_SUR_OP_CONNECT));
        EnvArm arm("ECUIO_SUR_TEST_REPLY_TWICE", twice);
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    }
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    const std::string path = ecuio_j2534_sur_log_path(h);

    unsigned char out[8] = {};
    uint32_t out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_ERR_SURROGATE_FAILED) << "read the connect's second reply";

    const auto t0 = clock::now();
    const uint8_t msg[6] = {0x00, 0x00, 0x07, 0xE0, 0x01, 0x0C};
    uint32_t written = 0;
    EXPECT_EQ(ecuio_j2534_sur_write_frame(h, channel, msg, sizeof(msg), 0, 0,
                                          &written),
              ECUIO_ERR_SURROGATE_FAILED);

    unsigned long again = 0;
    EXPECT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &again),
              ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the surrogate stopped answering during PassThruConnect");
    const unsigned char mask[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    const unsigned char id[4] = {0x00, 0x00, 0x07, 0xE8};
    unsigned long filter = 0;
    EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(h, channel, ECUIO_PT_PASS_FILTER,
                                               mask, 4, id, 4, nullptr, 0, 0,
                                               &filter),
              ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the surrogate stopped answering during "
                 "PassThruStartMsgFilter");
    char fw[ECUIO_SUR_TEXT_MAX], dll[ECUIO_SUR_TEXT_MAX],
        api[ECUIO_SUR_TEXT_MAX];
    EXPECT_EQ(ecuio_j2534_sur_read_version(h, fw, dll, api),
              ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_EQ(ecuio_j2534_sur_inject_test_frame(h, msg, sizeof(msg), 0, 0),
              ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_LT(clock::now() - t0, std::chrono::milliseconds(500));
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_ERR_SURROGATE_FAILED)
        << "a child out of step is killed, not shut down";

    const std::string log = read_session_log(path);
    EXPECT_NE(log.find("DESYNC"), std::string::npos) << log;
    EXPECT_NE(log.find("child unresponsive"), std::string::npos) << log;
    EXPECT_EQ(log.find("OP_WRITE:"), std::string::npos)
        << "a write reached the child after the mismatch\n" << log;
}

static ecuio_j2534_sur_handle_t* open_skewed(uint32_t opcode)
{
    char op[8];
    snprintf(op, sizeof(op), "%u", static_cast<unsigned>(opcode));
    EnvArm arm("ECUIO_SUR_TEST_SKEW", op);
    ecuio_j2534_sur_handle_t* h = nullptr;
    EXPECT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
              ECUIO_OK);
    return h;
}

TEST(J2534SurrogateTest, ARepliesClaimPastTheWireIsRefused)
{
    {
        ecuio_j2534_sur_handle_t* h = open_skewed(ECUIO_SUR_OP_READ);
        ASSERT_NE(h, nullptr);
        const std::string path = ecuio_j2534_sur_log_path(h);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        ecuio_pt_rx_t f = {};
        bool got = true;
        EXPECT_EQ(ecuio_j2534_sur_read_msg(h, channel, &f, 50, &got),
                  ECUIO_ERR_TRANSPORT_HARD_FAILURE);
        EXPECT_FALSE(got);
        unsigned char out[8] = {};
        uint32_t out_len = 0;
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                        nullptr, 0, out, sizeof(out), &out_len),
                  ECUIO_ERR_SURROGATE_FAILED)
            << "the pipe is out of step: no later call reaches the child";
        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_ERR_SURROGATE_FAILED);

        const std::string log = read_session_log(path);
        EXPECT_NE(log.find(std::to_string(ECUIO_SUR_MAX_FRAMES_PER_READ + 1) +
                           " frame(s) on the reply to op=5 (skew?); child "
                           "unresponsive"),
                  std::string::npos)
            << log;
    }
    {
        ecuio_j2534_sur_handle_t* h = open_skewed(ECUIO_SUR_OP_CONNECT);
        ASSERT_NE(h, nullptr);
        const std::string path = ecuio_j2534_sur_log_path(h);
        unsigned long channel = 0;
        EXPECT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel),
                  ECUIO_ERR_SURROGATE_FAILED);
        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_ERR_SURROGATE_FAILED);

        const std::string log = read_session_log(path);
        EXPECT_NE(log.find("1 frame(s) on the reply to op=2 (skew?); child "
                           "unresponsive"),
                  std::string::npos)
            << log;
    }
    {
        ecuio_j2534_sur_handle_t* h = open_skewed(ECUIO_SUR_OP_IOCTL);
        ASSERT_NE(h, nullptr);
        const std::string path = ecuio_j2534_sur_log_path(h);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        unsigned char out[8] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
        uint32_t out_len = 1234;
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                        nullptr, 0, out, sizeof(out), &out_len),
                  ECUIO_ERR_SURROGATE_FAILED);
        EXPECT_EQ(out_len, 0u) << "a refused reply reports no length";
        EXPECT_EQ(out[0], 0xAA) << "a refused reply copies nothing";

        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                        nullptr, 0, out, sizeof(out), &out_len),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);

        const std::string log = read_session_log(path);
        EXPECT_NE(log.find("ioctl: data_len=65 exceeds the wire limit (skew?)"),
                  std::string::npos)
            << log;
    }
}

TEST(J2534SurrogateTest, LateReadReplyIsDroppedAndLogged)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    EnvArm lenient("ECUIO_FAKE_LENIENT_READ", "1");
    {
        EnvArm arm("ECUIO_FAKE_READ_DELAY_MS", "1500");
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    }
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    const std::string path = ecuio_j2534_sur_log_path(h);

    const unsigned char late[8] = {0xA1, 1, 2, 3, 4, 5, 6, 7};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, late, 8, 100, 0), ECUIO_OK);
    ecuio_pt_rx_t f = {};
    bool got = false;
    EXPECT_EQ(ecuio_j2534_sur_read_msg(h, 0, &f, 50, &got),
              ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    EXPECT_FALSE(got);

    const unsigned char next[8] = {0xB2, 1, 2, 3, 4, 5, 6, 7};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, next, 8, 200, 0), ECUIO_OK);
    SurCapture cap;
    ASSERT_TRUE(wait_until(
        [&]() { drain_sur_frames(h, &cap); return cap.count.load() >= 1; },
        5000, 50));
    EXPECT_EQ(cap.count.load(), 1);
    EXPECT_EQ(memcmp(cap.payloads[0], next, 8), 0)
        << "the late reply's frame was delivered";
    EXPECT_NE(cap.rx_status[0] & ECUIO_PT_BUFFER_OVERFLOW, 0u)
        << "the dropped frame's loss went unmarked";

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    const std::string log = read_session_log(path);
    EXPECT_NE(log.find("drain_pending: dropped 1 frame(s) from the late reply"),
              std::string::npos) << log;
}

TEST(J2534SurrogateTest, ALateQuietLossMarksTheNextFrame)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    EnvArm lenient("ECUIO_FAKE_LENIENT_READ", "1");
    PageScope scope;
    ASSERT_NE(scope.page, nullptr);
    {
        EnvArm arm("ECUIO_FAKE_READ_DELAY_MS", "1500");
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    }
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    ASSERT_TRUE(fake_control::set(scope.page, "ECUIO_FAKE_READ_STATUS", "0x12"));

    ecuio_pt_rx_t f = {};
    bool got = false;
    EXPECT_EQ(ecuio_j2534_sur_read_msg(h, 0, &f, 50, &got),
              ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    std::this_thread::sleep_for(std::chrono::milliseconds(1800));
    ASSERT_TRUE(fake_control::set(scope.page, "ECUIO_FAKE_READ_STATUS", nullptr));

    const unsigned char next[8] = {0xB2, 1, 2, 3, 4, 5, 6, 7};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, next, 8, 200, 0), ECUIO_OK);
    SurCapture cap;
    ASSERT_TRUE(wait_until(
        [&]() { drain_sur_frames(h, &cap); return cap.count.load() >= 1; },
        5000, 50));
    EXPECT_NE(cap.rx_status[0] & ECUIO_PT_BUFFER_OVERFLOW, 0u)
        << "a late reply that dropped no frame but reported a loss went unmarked";
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

TEST(J2534SurrogateTest, ABrokenPipeLeavesTheHandleUnresponsive)
{
    PageScope scope;
    ASSERT_NE(scope.page, nullptr);
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
              ECUIO_OK);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    ASSERT_TRUE(fake_control::set(scope.page, "ECUIO_FAKE_EXIT_ON_READ", "1"));

    ecuio_pt_rx_t f = {};
    bool got = false;
    EXPECT_EQ(ecuio_j2534_sur_read_msg(h, 0, &f, 50, &got),
              ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    EXPECT_TRUE(h->unresponsive);
    const auto from = std::chrono::steady_clock::now();
    unsigned char out[8] = {};
    uint32_t out_len = 0;
    EXPECT_NE(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_OK);
    EXPECT_LT(std::chrono::steady_clock::now() - from,
              std::chrono::milliseconds(100));
    ASSERT_TRUE(
        fake_control::set(scope.page, "ECUIO_FAKE_EXIT_ON_READ", nullptr));
    (void)ecuio_j2534_sur_close(h);
}

TEST(J2534SurrogateTest, ASplitRequestIsAssembledNotTakenForAClosedPipe)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    {
        EnvArm arm("ECUIO_SUR_TEST_SPLIT_REQUEST", "8");
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
    }
    const std::string path = ecuio_j2534_sur_log_path(h);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    unsigned char mask[4] = {};
    unsigned char pattern[4] = {};
    unsigned long filter_id = 0;
    EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(
                  h, channel, ECUIO_PT_PASS_FILTER, mask, sizeof(mask), pattern,
                  sizeof(pattern), nullptr, 0, 0, &filter_id),
              ECUIO_OK);
    EXPECT_EQ(ecuio_j2534_sur_stop_msg_filter(h, channel, filter_id), ECUIO_OK);
    EXPECT_EQ(ecuio_j2534_sur_disconnect_channel(h, channel), ECUIO_OK);
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    const std::string log = read_session_log(path);
    EXPECT_NE(log.find("read in two pieces, 8 bytes"), std::string::npos)
        << log;
}

#ifndef _WIN32

TEST(J2534SurrogateTest, AHostIgnoringSigchldClosesItsChildCleanly)
{
    fake_control::Page* page = fake_control::create_for_this_process();
    ASSERT_NE(page, nullptr);
    fake_control::reset(page);
    struct sigaction ignore{};
    struct sigaction old{};
    ignore.sa_handler = SIG_IGN;
    ASSERT_EQ(sigaction(SIGCHLD, &ignore, &old), 0);
    ecuio_j2534_sur_handle_t* h = nullptr;
    const ecuio_status_t opened =
        ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h);
    const DWORD pid = fake_control::opener_pid(page);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    unsigned long channel = 0;
    const ecuio_status_t connected =
        opened == ECUIO_OK ? ecuio_j2534_sur_connect_channel(h, 0, 0, &channel)
                           : opened;
    const ecuio_status_t closed = ecuio_j2534_sur_close(h);
    const bool gone = wait_until(
        [pid] { return kill(static_cast<pid_t>(pid), 0) != 0; }, 5000);
    ecuio_j2534_sur_handle_t* missing = nullptr;
    const ecuio_status_t refused = ecuio_j2534_sur_open(
        "/ecuio-definitely-missing/libj2534.so", fake_dll_arch(), &missing);
    const std::string detail = ecuio_last_error_detail();
    sigaction(SIGCHLD, &old, nullptr);
    fake_control::reset(page);
    ASSERT_EQ(opened, ECUIO_OK);
    EXPECT_EQ(connected, ECUIO_OK);
    EXPECT_EQ(closed, ECUIO_OK);
    ASSERT_NE(pid, 0u);
    EXPECT_TRUE(gone) << "the child outlived its close";
    EXPECT_EQ(refused, ECUIO_ERR_LOAD_FAILED) << detail;
    EXPECT_EQ(missing, nullptr);
}

TEST(J2534SurrogateTest, TheKeeperReapsTheChildOnlyUnderTheHandlesLock)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
              ECUIO_OK);
    const std::string stat = "/proc/" + std::to_string(h->pid) + "/stat";
    const auto state = [&stat] {
        std::ifstream in(stat);
        std::string line;
        std::getline(in, line);
        const size_t paren = line.rfind(')');
        return paren == std::string::npos || paren + 2 >= line.size()
                   ? '-'
                   : line[paren + 2];
    };
    bool zombie = false;
    bool reaped = false;
    {
        std::lock_guard<std::mutex> g(h->m);
        EXPECT_EQ(kill(h->pid, SIGKILL), 0);
        zombie = wait_until([&state] { return state() == 'Z'; }, 2000);
        reaped = wait_until([&state] { return state() != 'Z'; }, 300);
    }
    uint32_t code = 0;
    EXPECT_TRUE(ecuio_sur_client::child_exited(h, 2000, &code));
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_ERR_SURROGATE_FAILED);
    EXPECT_TRUE(zombie);
    EXPECT_FALSE(reaped) << "the keeper reaped the child outside the lock";
    EXPECT_EQ(code, 137u);
}

TEST(J2534SurrogateTest, ASessionWithNoLogLeavesTheHostsOutputAlone)
{
    const char* old = getenv("TMPDIR");
    const std::string kept = old != nullptr ? old : "";
    setenv("TMPDIR", "/ecuio-definitely-missing", 1);
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    ecuio_j2534_sur_handle_t* h = nullptr;
    const ecuio_status_t opened =
        ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h);
    const std::string path =
        opened == ECUIO_OK ? ecuio_j2534_sur_log_path(h) : "x";
    const ecuio_status_t closed = ecuio_j2534_sur_close(h);
    const std::string out = testing::internal::GetCapturedStdout();
    const std::string err = testing::internal::GetCapturedStderr();
    if (old != nullptr) {
        setenv("TMPDIR", kept.c_str(), 1);
    } else {
        unsetenv("TMPDIR");
    }
    ASSERT_EQ(opened, ECUIO_OK);
    EXPECT_EQ(closed, ECUIO_OK);
    EXPECT_EQ(path, "");
    EXPECT_EQ(out, "");
    EXPECT_EQ(err, "");
}

#endif

#endif
