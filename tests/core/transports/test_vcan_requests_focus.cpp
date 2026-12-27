
#include "test_vcan_requests_support.h"

void hold_on_error(const ecuio_frame_t* f, void* user_data)
{
    auto* held = static_cast<std::atomic<bool>*>(user_data);
    if ((f->flags & ECUIO_FRAME_FLAG_ERROR) != 0 && !held->exchange(true)) {
        std::this_thread::sleep_for(200ms);
    }
}

struct BurstGate {
    std::mutex m;
    std::condition_variable cv;
    int parked = 0;
    int released = 0;

    static void on_frame(const ecuio_frame_t* f, void* user)
    {
        if ((f->flags & ECUIO_FRAME_FLAG_ERROR) == 0) {
            return;
        }
        auto* g = static_cast<BurstGate*>(user);
        std::unique_lock<std::mutex> lock(g->m);
        const int mine = ++g->parked;
        g->cv.notify_all();
        g->cv.wait_for(lock, 5s, [&] { return g->released >= mine; });
    }
    bool wait_parked(int n)
    {
        std::unique_lock<std::mutex> lock(m);
        return cv.wait_for(lock, 5s, [&] { return parked >= n; });
    }
    void release()
    {
        std::lock_guard<std::mutex> lock(m);
        ++released;
        cv.notify_all();
    }
};

struct HeldWorkerRun {
    bool on_time = false;
    bool in_order = false;
    bool held = false;
    bool segmented = false;
    uint32_t outcome = 0;
    std::string text;
};

bool warn(int fd)
{
    return put(fd, CAN_ERR_FLAG | CAN_ERR_CRTL, {0, CAN_ERR_CRTL_RX_WARNING});
}

std::chrono::steady_clock::time_point send_first_frame(int fd)
{
    const char* vin = fake_ecu::kVin;
    (void)put(fd, vcan_bus::kReply,
              {0x10, 0x14, 0x49, 0x02, 0x01, uint8_t(vin[0]), uint8_t(vin[1]),
               uint8_t(vin[2])});
    return std::chrono::steady_clock::now();
}

bool send_the_rest(int fd, std::chrono::steady_clock::time_point first,
                   std::chrono::milliseconds after_flow, HeldWorkerRun* r)
{
    if (!vcan_bus::each_frame(fd, 1000, [](const can_frame& f) {
            return f.can_id == vcan_bus::kRequest && (f.data[0] & 0xF0) == 0x30;
        })) {
        return false;
    }
    std::this_thread::sleep_for(after_flow);
    const std::string vin = fake_ecu::kVin;
    std::vector<uint8_t> cf1 = {0x21}, cf2 = {0x22};
    cf1.insert(cf1.end(), vin.begin() + 3, vin.begin() + 10);
    cf2.insert(cf2.end(), vin.begin() + 10, vin.begin() + 17);
    r->segmented =
        put(fd, vcan_bus::kReply, cf1) && put(fd, vcan_bus::kReply, cf2);
    r->on_time = std::chrono::steady_clock::now() - first <= 100ms;
    return true;
}

void send_vin_past_a_burst(int fd, BurstGate& g, HeldWorkerRun* r)
{
    constexpr int kBurst = 256;
    constexpr int kGates = 5;
    constexpr int kBatch = 50;
    constexpr int kTrailing = 12;
    static_assert(1 + kGates * kBatch + kTrailing > kBurst, "past the burst");
    if (!warn(fd) || !g.wait_parked(1)) {
        return;
    }
    (void)put(fd, vcan_bus::kReply, {0x03, 0x7F, 0x09, 0x78});
    const auto first = send_first_frame(fd);
    for (int k = 1; k <= kGates; ++k) {
        for (int i = k == 1 ? 1 : 0; i < kBatch - 1; ++i) {
            (void)put(fd, vcan_bus::kRequest, {0xFF});
        }
        (void)warn(fd);
        g.release();
        if (!g.wait_parked(k + 1)) {
            return;
        }
    }
    for (int i = 0; i < kTrailing; ++i) {
        (void)put(fd, vcan_bus::kRequest, {0xFF});
    }
    if (send_the_rest(fd, first, 0ms, r)) {
        std::this_thread::sleep_for(200ms);
        g.release();
    }
}

HeldWorkerRun run_held_worker(BurstGate* gate = nullptr)
{
    HeldWorkerRun r;
    vcan_bus::Fd bus = vcan_bus::open_raw();
    vcan_bus::Fd listener = vcan_bus::open_raw();
    EXPECT_TRUE(bus.ok() && listener.ok());
    if (!bus.ok() || !listener.ok()) {
        return r;
    }
    std::atomic<bool> stop{false};
    const can_filter reply_only{vcan_bus::kReply, CAN_SFF_MASK};
    EXPECT_EQ(setsockopt(listener.get(), SOL_CAN_RAW, CAN_RAW_FILTER,
                         &reply_only, sizeof reply_only),
              0);
    EXPECT_TRUE(vcan_bus::stamp_frames(listener.get()));
    std::thread ecu([&] {
        const int cpu = sched_getcpu();
        if (cpu >= 0) {
            cpu_set_t one;
            CPU_ZERO(&one);
            CPU_SET(cpu, &one);
            (void)pthread_setaffinity_np(pthread_self(), sizeof one, &one);
        }
        bool vin_sent = false;
        can_frame f;
        while (!stop.load()) {
            if (vcan_bus::read_for(bus.get(), &f, sizeof f, 20) !=
                    static_cast<long>(sizeof f) ||
                f.can_id != vcan_bus::kRequest || f.len < 2 || f.data[0] > 7 ||
                f.data[0] == 0) {
                continue;
            }
            if (f.data[1] == 0x09 && f.data[2] == 0x02) {
                if (vin_sent) {
                    continue;
                }
                vin_sent = true;
                if (gate != nullptr) {
                    send_vin_past_a_burst(bus.get(), *gate, &r);
                    continue;
                }
                const auto first = send_first_frame(bus.get());
                (void)warn(bus.get());
                (void)send_the_rest(bus.get(), first, 10ms, &r);
                continue;
            }
            unsigned char reply[ECUIO_PT_MSG_DATA_SIZE];
            size_t n = 0;
            if (fake_ecu::answer(f.data + 1, f.data[0], -1, reply, &n) &&
                n <= 7) {
                std::vector<uint8_t> sf = {uint8_t(n)};
                sf.insert(sf.end(), reply, reply + n);
                (void)put(bus.get(), vcan_bus::kReply, sf);
            }
        }
    });
    std::atomic<bool> held{false};
    {
        Session s("?profile=obd2&probe=0&diagnose=0",
                  gate != nullptr ? BurstGate::on_frame : hold_on_error,
                  gate != nullptr ? static_cast<void*>(gate)
                                  : static_cast<void*>(&held));
        EXPECT_EQ(s.status(), ECUIO_OK) << s.detail();
        ecuio_channel_identity_t id{};
        EXPECT_TRUE(wait_report(
            ecuio_session_get_channel_identity, s.get(), id,
            [](const auto& x) {
                return x.items > 0 &&
                       x.list[0].outcome != ECUIO_IDENTITY_UNASKED;
            },
            8000ms));
        r.outcome = id.list[0].outcome;
        r.text = id.list[0].text;
    }
    stop = true;
    ecu.join();
    std::vector<uint8_t> pcis;
    int64_t first_ns = -1, last_ns = -1;
    can_frame f{};
    int64_t ns = -1;
    while (vcan_bus::read_stamped(listener.get(), &f, 0, &ns) ==
           static_cast<long>(sizeof f)) {
        if (f.can_id == vcan_bus::kReply && f.len == 8 &&
            (f.data[0] == 0x10 || f.data[0] == 0x21 || f.data[0] == 0x22)) {
            pcis.push_back(f.data[0]);
            if (f.data[0] == 0x10) {
                first_ns = ns;
            } else if (f.data[0] == 0x22) {
                last_ns = ns;
            }
        }
    }
    r.in_order = pcis == std::vector<uint8_t>{0x10, 0x21, 0x22};
    r.on_time = r.on_time && first_ns >= 0 && last_ns >= first_ns &&
                last_ns - first_ns <= 100000000;
    r.held = held.load();
    return r;
}

TEST_F(
    SocketCanRequestTest,
    AReplyOnTimeSurvivesAWorkerHeldUpMidMessageOrInTheSocketWhenThePassBegins)
{
    for (const bool in_the_socket : {false, true}) {
        SCOPED_TRACE(in_the_socket
                         ? "a reply in the socket when the pass begins"
                         : "a worker held up mid-message");
        HeldWorkerRun r;
        for (int run = 0; run < 3 && !(r.on_time && r.in_order); ++run) {
            BurstGate gate;
            r = run_held_worker(in_the_socket ? &gate : nullptr);
        }
        if (!in_the_socket) {
            EXPECT_TRUE(r.held) << "the worker was never held";
        }
        EXPECT_TRUE(r.segmented) << "the Consecutive Frames never went";
        ASSERT_TRUE(r.on_time) << "the ECU's thread was late in three runs";
        ASSERT_TRUE(r.in_order) << "the bus reordered the VIN in three runs";
        EXPECT_EQ(r.outcome, ECUIO_IDENTITY_ANSWERED);
        EXPECT_EQ(r.text, fake_ecu::kVin);
    }
}

bool asks_the_engine(const can_frame& f)
{
    return (f.can_id & (CAN_ERR_FLAG | CAN_SFF_MASK)) == vcan_bus::kRequest;
}

unsigned requests_within(int fd, int ms)
{
    unsigned n = 0;
    (void)vcan_bus::each_frame(fd, ms, [&](const can_frame& f) {
        n += asks_the_engine(f) ? 1u : 0u;
        return false;
    });
    return n;
}

TEST_F(SocketCanRequestTest, AnUnprovenSessionIsProvenByAReplyOrByQuiet)
{
    {
        const Unproven unproven(60'000'000);
        vcan_bus::Ecu ecu;
        Session s("?profile=obd2&identify=0&diagnose=0");
        ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
        ecuio_channel_support_t sup{};
        EXPECT_TRUE(wait_report(
            ecuio_session_get_channel_support, s.get(), sup,
            [](const auto& x) {
                return (x.flags & ECUIO_SUPPORT_COMPLETE) != 0;
            },
            5000ms))
            << "the walk needs requests past the first";
        EXPECT_EQ(state_of(s), ECUIO_OK);
    }
    const Unproven unproven(25'000);
    vcan_bus::Fd listener = vcan_bus::open_raw();
    ASSERT_TRUE(listener.ok());
    Session s("?profile=obd2&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    EXPECT_GE(requests_within(listener.get(), 1500), 2u)
        << "sending stopped after the first echo";
    EXPECT_NE(state_of(s), ECUIO_ERR_TRANSPORT_HARD_FAILURE);
}

TEST_F(SocketCanRequestTest, AnErrorFrameAfterTheFirstEchoHaltsForGood)
{
    const Unproven unproven(1'000'000);
    const CarProfile profile("socketcan-halted-car");
    vcan_bus::Fd listener = vcan_bus::open_raw();
    ASSERT_TRUE(listener.ok());
    Session s("?profile=socketcan-halted-car&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    const uint16_t pick = car_sized::id_of(7);
    ASSERT_EQ(ecuio_session_set_focus(s.get(), &pick, 1), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_TRUE(vcan_bus::each_frame(listener.get(), 2000, asks_the_engine))
        << "the pick's request never went out";
    ASSERT_TRUE(put(listener.get(), CAN_ERR_FLAG | CAN_ERR_ACK, {}));
    ASSERT_TRUE(wait_for(
        [&] { return state_of(s) == ECUIO_ERR_TRANSPORT_HARD_FAILURE; },
        1000ms))
        << "an error after the first echo left the rate proven";
    EXPECT_EQ(requests_within(listener.get(), 1500), 0u)
        << "a request sent after the error";
    ASSERT_EQ(ecuio_session_set_focus(s.get(), nullptr, 0), ECUIO_OK);
    const auto still = std::chrono::steady_clock::now() + 2500ms;
    while (std::chrono::steady_clock::now() < still) {
        ASSERT_EQ(state_of(s), ECUIO_ERR_TRANSPORT_HARD_FAILURE)
            << "a halted session read as a link that can send";
        std::this_thread::sleep_for(10ms);
    }
    uint32_t episodes = 0;
    EXPECT_EQ(state_of(s, &episodes), ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    EXPECT_EQ(episodes, 1u);
}
