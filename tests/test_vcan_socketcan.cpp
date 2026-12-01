// File/layer: tests/test_vcan_socketcan.cpp | test-only, C++17, Qt-free, Linux only
// Testing: HARNESS: SocketCanBusTest (test_vcan)

#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "ecuio/recording.h"
#include "ecuio/socketcan.h"
#include "new_counter.h"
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

/* A frame as the tests compare it, without the 4 KB payload */
struct Seen {
    uint32_t id;
    uint32_t flags;
    uint64_t t_us;
    std::vector<uint8_t> data;
};

/* What a session delivered, filled on its worker */
struct Collector {
    std::mutex mutex;
    std::vector<Seen> frames;
    std::vector<std::vector<double>> values; /* each batch's numbers */
    std::atomic<bool> hold_first{false}; /* the first frame waits on a gate */
    std::atomic<bool> gate_open{false};
    std::atomic<unsigned long> news_at_10{0}, news_at_200{0};
    std::atomic<int> count{0};
    std::atomic<int> overflow_at{0}; /* the first frame flagged, 1-based */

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
        if (n <= 10) { /* the first ten kept; past them only counted */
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

/* A started session on the bus, closed and destroyed when it goes */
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

/* A raw socket that writes classic and FD frames */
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
    // An RTR frame has no data, and an empty vector's data() may be null,
    // which memcpy mustn't get even for no bytes (UBSan's nonnull check)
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

class SocketCanBusTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        std::string why;
        if (!vcan_bus::available(&why)) {
            const char* required = std::getenv("ECUIO_VCAN_REQUIRED");
            if (required != nullptr && std::string(required) == "1") {
                FAIL() << "ECUIO_VCAN_REQUIRED=1, but " << why;
            }
            GTEST_SKIP() << why;
        }
    }
};

} // namespace

TEST_F(SocketCanBusTest, FramesLostToAFullSocketAreFlagged)
{
    Collector c;
    c.hold_first = true; /* the worker stops reading until the flood is over */
    Session s("?filter=0x5A6", &c);
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    vcan_bus::Fd w = writer();
    std::this_thread::sleep_for(50ms);
    /* The worker must be inside the gate before the flood: a read made
     * mid-flood frees a slot, and the next frame queued carries the loss */
    ASSERT_TRUE(send(w.get(), 0x5A6, {0, 0}));
    ASSERT_TRUE(wait_for([&] { return c.count.load() >= 1; }));
    constexpr int kSent = 5000;
    for (int i = 0; i < kSent; ++i) {
        const uint8_t b0 = static_cast<uint8_t>(i),
                      b1 = static_cast<uint8_t>(i >> 8);
        if (!send(w.get(), 0x5A6, {b0, b1})) {
            std::this_thread::sleep_for(
                1ms); /* ENOBUFS: the writer's own queue */
            --i;
        }
    }
    c.gate_open = true;
    /* Drained: the count holds still for a while */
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
    /* The kernel stamps a frame with the drop count when it queues it, so
     * the first one queued after the loss carries it */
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

/* Needs CAP_NET_ADMIN to set the interface down: CI's linux-build runs it
 * again with sudo and ECUIO_VCAN_ROOT_REQUIRED=1, which makes a skip a
 * failure */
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
    /* Back up: the worker reopens on its backoff, and a frame is heard */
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

/* One listener with a recorder, its steps apart by the waits given, so a
 * zero or a UTC start taken at the wrong step shows as their difference */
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

    /* The folder, once the files are closed */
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

/* frames.csv's host_us by the frame's first byte */
std::vector<int64_t> host_us_by_first_byte(const std::string& folder, size_t n)
{
    std::vector<int64_t> out(n, -1);
    std::ifstream in(folder + "/frames.csv");
    std::string line;
    std::getline(in, line); /* the header */
    while (std::getline(in, line)) {
        /* host_us,timestamp_us,id,flags,data */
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

/* ADR-0049 section 5: two recordings stamped by one machine's clock line
 * up on their UTC starts to about a millisecond. Two listeners record the
 * same frames, started apart and each with its own waits between the
 * recorder's open, the attach and the start; each frame's UTC time (the
 * recording's UTC start plus the row's host_us) must agree between them */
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
    /* Each UTC start is kept to the millisecond, so the two differ by up
     * to 1 ms from that alone; the rest is each worker's dispatch */
    EXPECT_LE(std::abs(median), 1500) << "median " << median << " us";
    EXPECT_LE(worst, 20000) << "worst " << worst << " us";
    std::filesystem::remove_all(root);
}

/* Out of memory at each of create's allocations in turn, for a session
 * that asks six modules on the bus: OK or OUT_OF_MEMORY, nothing thrown,
 * a session handed back only with OK, every module in it */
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
