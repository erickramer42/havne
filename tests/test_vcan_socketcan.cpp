
#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "ecuio/recording.h"
#include "ecuio/socketcan.h"
#include "new_counter.h"
#include "test_vcan_fixture_support.h"
#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <linux/can/error.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

namespace {
using namespace std::chrono_literals;

struct Seen {
    uint32_t id;
    uint32_t flags;
    uint64_t t_us;
    std::vector<uint8_t> data;
};

struct Collector {
    std::mutex mutex;
    std::vector<Seen> frames;
    std::vector<std::vector<double>> values;
    std::atomic<bool> hold_first{false};
    std::atomic<bool> gate_open{false};
    std::atomic<unsigned long> news_at_10{0}, news_at_200{0};
    std::atomic<int> count{0};
    std::atomic<int> overflow_at{0};

    static void on_frame(const ecuio_frame_t* f, void* user)
    {
        auto* c = static_cast<Collector*>(user);
        const int n = ++c->count;
        if (n == 1 && c->hold_first.load()) {
            const auto limit = std::chrono::steady_clock::now() + 30s;
            while (!c->gate_open.load() &&
                   std::chrono::steady_clock::now() < limit) {
                std::this_thread::sleep_for(1ms);
            }
        }
        if ((f->flags & ECUIO_FRAME_FLAG_OVERFLOW) &&
            c->overflow_at.load() == 0) {
            c->overflow_at = n;
        }
        if (n <= 10) {
            std::lock_guard<std::mutex> lock(c->mutex);
            c->frames.push_back(
                {f->arbitration_id, f->flags, f->timestamp_us,
                 std::vector<uint8_t>(f->data, f->data + f->data_length)});
        }
        if (n == 10) {
            c->news_at_10 = new_counter::on_this_thread();
        } else if (n == 200) {
            c->news_at_200 = new_counter::on_this_thread();
        }
    }

    static void on_values(const ecuio_value_batch_t* b, void* user)
    {
        auto* c = static_cast<Collector*>(user);
        std::vector<double> v;
        for (uint32_t i = 0; i < b->count; ++i) {
            v.push_back(b->values[i].value);
        }
        std::lock_guard<std::mutex> lock(c->mutex);
        c->values.push_back(std::move(v));
    }

    std::vector<Seen> snapshot()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return frames;
    }
};

class Session
{
public:
    explicit Session(const std::string& query, Collector* c,
                     bool values = false)
    {
        const std::string uri =
            std::string("socketcan://") + vcan_bus::interface_name() + query;
        status_ = ecuio_session_create(uri.c_str(), &s_);
        detail_ = ecuio_last_error_detail();
        if (status_ != ECUIO_OK) {
            return;
        }
        ecuio_register_frame_callback(s_, Collector::on_frame, c);
        if (values) {
            ecuio_register_values_callback(s_, Collector::on_values, c);
        }
        status_ = ecuio_session_start(s_);
    }
    ~Session()
    {
        if (s_ != nullptr) {
            ecuio_session_close(s_);
            ecuio_session_destroy(s_);
        }
    }
    ecuio_status_t status() const { return status_; }
    const std::string& detail() const { return detail_; }
    ecuio_session_t* get() const { return s_; }
    int32_t state() const
    {
        int32_t e = 0;
        uint32_t n = 0;
        ecuio_session_get_error_state(s_, &e, &n);
        return e;
    }

private:
    ecuio_session_t* s_ = nullptr;
    ecuio_status_t status_ = ECUIO_ERR_NO_TRANSPORT;
    std::string detail_;
};

vcan_bus::Fd writer()
{
    vcan_bus::Fd fd = vcan_bus::open_raw();
    const int on = 1;
    if (fd.ok()) {
        ::setsockopt(fd.get(), SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &on, sizeof on);
    }
    return fd;
}

bool send(int fd, canid_t id, const std::vector<uint8_t>& data,
          bool fd_frame = false, uint8_t fd_flags = 0)
{
    if (fd_frame) {
        canfd_frame f{};
        f.can_id = id;
        f.len = static_cast<uint8_t>(data.size());
        f.flags = fd_flags;
        if (!data.empty()) {
            std::memcpy(f.data, data.data(), data.size());
        }
        return ::write(fd, &f, sizeof f) == static_cast<ssize_t>(sizeof f);
    }
    can_frame f{};
    f.can_id = id;
    f.len = static_cast<uint8_t>(data.size());
    if (!data.empty()) {
        std::memcpy(f.data, data.data(), data.size());
    }
    return ::write(fd, &f, sizeof f) == static_cast<ssize_t>(sizeof f);
}

template <typename Pred>
bool wait_for(Pred pred, std::chrono::milliseconds limit = 3000ms)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!pred()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(10ms);
    }
    return true;
}

class SocketCanBusTest : public vcan_bus::RequireBus
{};
} // namespace

TEST_F(SocketCanBusTest, FramesLostToAFullSocketAreFlagged)
{
    Collector c;
    c.hold_first = true;
    Session s("?filter=0x5A6", &c);
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    vcan_bus::Fd w = writer();
    std::this_thread::sleep_for(50ms);
    ASSERT_TRUE(send(w.get(), 0x5A6, {0, 0}));
    ASSERT_TRUE(wait_for([&] { return c.count.load() >= 1; }));
    constexpr int kSent = 5000;
    for (int i = 0; i < kSent; ++i) {
        const uint8_t b0 = static_cast<uint8_t>(i),
                      b1 = static_cast<uint8_t>(i >> 8);
        if (!send(w.get(), 0x5A6, {b0, b1})) {
            std::this_thread::sleep_for(1ms);
            --i;
        }
    }
    c.gate_open = true;
    int before = -1;
    ASSERT_TRUE(wait_for([&] {
        const int n = c.count.load();
        std::this_thread::sleep_for(300ms);
        const bool still = n == c.count.load();
        before = n;
        return still;
    }, 20s));
    EXPECT_LT(before, kSent)
        << "the socket held the whole flood: make it bigger";
    EXPECT_EQ(c.overflow_at.load(), 0)
        << "flagged before any frame queued after the loss";
    ASSERT_TRUE(send(w.get(), 0x5A6, {0xFF, 0xFF}));
    ASSERT_TRUE(wait_for([&] { return c.count.load() > before; }));
    EXPECT_EQ(c.overflow_at.load(), before + 1)
        << "the frame after the loss carries OVERFLOW";
    EXPECT_EQ(s.state(), ECUIO_OK) << "a loss isn't a link failure";
}

TEST_F(SocketCanBusTest, TheWorkerAllocatesNothingPerFrame)
{
    Collector c;
    Session s("?filter=0x5A7", &c);
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    vcan_bus::Fd w = writer();
    std::this_thread::sleep_for(50ms);
    for (int i = 0; i < 300; ++i) {
        ASSERT_TRUE(send(w.get(), 0x5A7, {static_cast<uint8_t>(i)}));
        if (i % 50 == 49) {
            std::this_thread::sleep_for(20ms);
        }
    }
    ASSERT_TRUE(wait_for([&] { return c.count.load() >= 200; }));
    EXPECT_EQ(c.news_at_200.load(), c.news_at_10.load())
        << "operator new on the worker between frames 10 and 200";
}

TEST_F(SocketCanBusTest, TheInterfaceGoingDownIsAHardFailureThatRecovers)
{
    if (::geteuid() != 0) {
        const char* required = std::getenv("ECUIO_VCAN_ROOT_REQUIRED");
        if (required != nullptr && std::string(required) == "1") {
            FAIL() << "ECUIO_VCAN_ROOT_REQUIRED=1, but not root";
        }
        GTEST_SKIP() << "needs root to set " << vcan_bus::interface_name()
                     << " down";
    }
    Collector c;
    Session s("?filter=0x5A8", &c);
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    const std::string name = vcan_bus::interface_name();
    ASSERT_EQ(std::system(("ip link set " + name + " down").c_str()), 0);
    const bool failed =
        wait_for([&] { return s.state() == ECUIO_ERR_TRANSPORT_HARD_FAILURE; });
    ASSERT_EQ(std::system(("ip link set " + name + " up").c_str()), 0);
    EXPECT_TRUE(failed) << "state " << s.state();
    vcan_bus::Fd w = writer();
    ASSERT_TRUE(wait_for(
        [&] {
            send(w.get(), 0x5A8, {1});
            return s.state() == ECUIO_OK;
        },
        8000ms))
        << "state " << s.state();
    int32_t e = 0;
    uint32_t episodes = 0;
    ecuio_session_get_error_state(s.get(), &e, &episodes);
    EXPECT_EQ(episodes, 1u);
}

namespace {
struct RecordedListener {
    ecuio_session_t* session = nullptr;
    ecuio_recorder_t* recorder = nullptr;
    Collector c;

    void open(const std::string& root, std::chrono::milliseconds open_to_attach,
              std::chrono::milliseconds attach_to_start)
    {
        ecuio_record_options_t o{};
        o.root_utf8 = root.c_str();
        ASSERT_EQ(ecuio_recorder_open(&o, &recorder), ECUIO_OK)
            << ecuio_last_error_detail();
        std::this_thread::sleep_for(open_to_attach);
        const std::string uri = std::string("socketcan://") +
                                vcan_bus::interface_name() + "?filter=0x5AA";
        ASSERT_EQ(ecuio_session_create(uri.c_str(), &session), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_register_frame_callback(session, Collector::on_frame, &c);
        ASSERT_EQ(ecuio_session_record(session, recorder), ECUIO_OK);
        std::this_thread::sleep_for(attach_to_start);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    }

    std::string close()
    {
        char folder[1024] = {};
        uint32_t len = 0;
        if (recorder != nullptr) {
            ecuio_recorder_get_folder(recorder, folder, sizeof folder, &len);
        }
        if (session != nullptr) {
            ecuio_session_close(session);
            ecuio_session_destroy(session);
            session = nullptr;
        }
        ecuio_recorder_close(recorder, nullptr);
        recorder = nullptr;
        return folder;
    }

    ~RecordedListener() { close(); }
};

std::vector<int64_t> host_us_by_first_byte(const std::string& folder, size_t n)
{
    std::vector<int64_t> out(n, -1);
    std::ifstream in(folder + "/frames.csv");
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        std::vector<std::string> cols;
        std::stringstream ss(line);
        for (std::string col; std::getline(ss, col, ',');) {
            cols.push_back(col);
        }
        if (cols.size() != 5 || cols[4].size() < 2) {
            continue;
        }
        const unsigned long byte =
            std::stoul(cols[4].substr(0, 2), nullptr, 16);
        if (byte < n) {
            out[byte] = std::stoll(cols[0]);
        }
    }
    return out;
}
} // namespace

TEST_F(SocketCanBusTest, TwoRecordingsOfOneBusLineUpOnTheirUtcStarts)
{
    const char* tmp = std::getenv("TMPDIR");
    const std::string root = std::string(tmp != nullptr ? tmp : "/tmp") +
                             "/ecuio-vcan-utc-" + std::to_string(::getpid());
    std::filesystem::remove_all(root);
    constexpr size_t kFrames = 20;
    std::string folders[2];
    {
        RecordedListener a, b;
        a.open(root + "/a", 40ms, 60ms);
        ASSERT_NE(a.session, nullptr);
        std::this_thread::sleep_for(330ms);
        b.open(root + "/b", 210ms, 270ms);
        ASSERT_NE(b.session, nullptr);

        vcan_bus::Fd w = writer();
        ASSERT_TRUE(w.ok());
        std::this_thread::sleep_for(50ms);
        for (size_t i = 0; i < kFrames; ++i) {
            ASSERT_TRUE(send(w.get(), 0x5AA, {static_cast<uint8_t>(i), 0x55}));
            std::this_thread::sleep_for(10ms);
        }
        ASSERT_TRUE(wait_for([&] {
            return a.c.count.load() >= static_cast<int>(kFrames) &&
                   b.c.count.load() >= static_cast<int>(kFrames);
        })) << a.c.count.load()
            << " and " << b.c.count.load() << " frames";
        folders[0] = a.close();
        folders[1] = b.close();
    }

    uint64_t utc[2] = {};
    std::vector<int64_t> host[2];
    for (int k = 0; k < 2; ++k) {
        ecuio_recording_t* r = nullptr;
        ASSERT_EQ(
            ecuio_recording_open(folders[k].c_str(), nullptr, nullptr, &r),
            ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_recording_info_t info{};
        ASSERT_EQ(ecuio_recording_get_info(r, &info), ECUIO_OK);
        ecuio_recording_close(r);
        utc[k] = info.utc_start_us;
        ASSERT_GT(utc[k], 0u);
        host[k] = host_us_by_first_byte(folders[k], kFrames);
    }
    EXPECT_GT(utc[1] - utc[0], 500000u) << "b started after a";

    std::vector<int64_t> diff;
    for (size_t i = 0; i < kFrames; ++i) {
        ASSERT_GE(host[0][i], 0) << "frame " << i << " not in a's frames.csv";
        ASSERT_GE(host[1][i], 0) << "frame " << i << " not in b's frames.csv";
        diff.push_back((static_cast<int64_t>(utc[0]) + host[0][i]) -
                       (static_cast<int64_t>(utc[1]) + host[1][i]));
    }
    std::sort(diff.begin(), diff.end());
    const int64_t median = diff[kFrames / 2];
    const int64_t worst =
        std::max(std::abs(diff.front()), std::abs(diff.back()));
    std::printf("[ utc ] a - b per frame: median %lld us, worst %lld us\n",
                static_cast<long long>(median), static_cast<long long>(worst));
    EXPECT_LE(std::abs(median), 1500) << "median " << median << " us";
    EXPECT_LE(worst, 20000) << "worst " << worst << " us";
    std::filesystem::remove_all(root);
}

TEST_F(SocketCanBusTest,
       OutOfMemoryAnywhereInARequestingCreateIsAnsweredNotThrown)
{
    const std::string uri =
        std::string("socketcan://") + vcan_bus::interface_name() +
        "?profile=uds-generic&did=7E8:D100:u8,7E9:D101:u8,7EA:D102:u8,"
        "7EB:D103:u8,7EC:D104:u8,7ED:D105:u8";
    const uint32_t modules = 6;
    ecuio_session_t* s = nullptr;
    const unsigned long before = new_counter::on_this_thread();
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK)
        << ecuio_last_error_detail();
    const unsigned long news = new_counter::on_this_thread() - before;
    ecuio_session_destroy(s);
    ASSERT_GT(news, 5u);
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        s = nullptr;
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        new_counter::fail_new(n);
        try {
            rc = ecuio_session_create(uri.c_str(), &s);
        } catch (...) {
            threw = true;
        }
        new_counter::fail_new(0);
        ASSERT_FALSE(threw) << "create threw at allocation " << n;
        if (rc == ECUIO_OK) {
            ASSERT_NE(s, nullptr) << "at " << n;
            ecuio_session_info_t info{};
            EXPECT_EQ(ecuio_session_get_info(s, &info), ECUIO_OK);
            EXPECT_EQ(info.module_count, modules) << "at " << n;
            ecuio_channel_support_t last{};
            EXPECT_EQ(ecuio_session_get_channel_support(s, modules - 1, &last),
                      ECUIO_OK)
                << "at " << n;
            ecuio_session_destroy(s);
        } else {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(s, nullptr) << "at " << n;
        }
    }
    EXPECT_GT(refused, 0u);
}
