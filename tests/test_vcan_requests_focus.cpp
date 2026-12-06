// File/layer: tests/test_vcan_requests_focus.cpp | test-only, C++17, Qt-free, Linux only
// Testing: HARNESS: SocketCanRequestTest (test_vcan)

#include "test_vcan_requests_support.h"

/* Holds the worker 200 ms on the first error frame it dispatches */
void hold_on_error(const ecuio_frame_t* f, void* user_data)
{
    auto* held = static_cast<std::atomic<bool>*>(user_data);
    if ((f->flags & ECUIO_FRAME_FLAG_ERROR) != 0 && !held->exchange(true)) {
        std::this_thread::sleep_for(200ms);
    }
}

/* A callback that parks the worker on each error frame it dispatches
 * until the test lets it go (the ECU's thread queues what the worker
 * reads next while it is parked) */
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

/* The VIN's First Frame and Consecutive Frames with a whole read burst of
 * frames between them, all read in the worker's one pass: the worker is
 * parked on an error frame (the primer), then on one in each batch of 50
 * (the next batch queued while it is parked, so the socket's queue never
 * holds more than a batch and a few), and the burst's last frames are
 * the fillers queued behind the final gate. The Consecutive Frames go
 * after them, while the worker is parked on the final gate for 200 ms, so
 * they are still in the socket when the next pass begins.
 * kBurst is socketcan_transport.h's kReadBurst */
bool send_vin_past_a_burst(int fd, BurstGate& g, const char* vin,
                           std::chrono::steady_clock::time_point* first,
                           bool* segmented, bool* on_time)
{
    constexpr int kBurst = 256;
    constexpr int kGates = 5;
    constexpr int kBatch = 50;
    constexpr int kTrailing = 12;
    static_assert(1 + kGates * kBatch + kTrailing > kBurst, "past the burst");
    const std::vector<uint8_t> warning = {
        0, CAN_ERR_CRTL_RX_WARNING, 0, 0, 0, 0, 0, 0};
    const std::vector<uint8_t> filler = {0xFF, 0, 0, 0, 0, 0, 0, 0};
    if (!put(fd, CAN_ERR_FLAG | CAN_ERR_CRTL, warning) || !g.wait_parked(1)) {
        return false;
    }
    /* Response pending: the request's wait is 5 s, not the 100 ms that
     * would end it at the top of the next pass, before any read */
    (void)put(fd, vcan_bus::kReply, {0x03, 0x7F, 0x09, 0x78, 0, 0, 0, 0});
    (void)put(fd, vcan_bus::kReply,
              {0x10, 0x14, 0x49, 0x02, 0x01, uint8_t(vin[0]), uint8_t(vin[1]),
               uint8_t(vin[2])});
    *first = std::chrono::steady_clock::now();
    for (int k = 1; k <= kGates; ++k) {
        for (int i = k == 1 ? 1 : 0; i < kBatch - 1; ++i) {
            (void)put(fd, vcan_bus::kRequest, filler);
        }
        (void)put(fd, CAN_ERR_FLAG | CAN_ERR_CRTL, warning);
        g.release();
        if (!g.wait_parked(k + 1)) {
            return false;
        }
    }
    for (int i = 0; i < kTrailing; ++i) {
        (void)put(fd, vcan_bus::kRequest, filler);
    }
    can_frame f;
    bool flowed = false;
    const auto end = std::chrono::steady_clock::now() + 1s;
    while (!flowed && std::chrono::steady_clock::now() < end) {
        flowed = vcan_bus::read_for(fd, &f, sizeof f, 20) ==
                     static_cast<long>(sizeof f) &&
                 f.can_id == vcan_bus::kRequest && (f.data[0] & 0xF0) == 0x30;
    }
    if (!flowed) {
        return false;
    }
    std::vector<uint8_t> cf1 = {0x21}, cf2 = {0x22};
    for (int k = 3; k < 10; ++k) {
        cf1.push_back(uint8_t(vin[k]));
    }
    for (int k = 10; k < 17; ++k) {
        cf2.push_back(uint8_t(vin[k]));
    }
    *segmented =
        put(fd, vcan_bus::kReply, cf1) && put(fd, vcan_bus::kReply, cf2);
    *on_time = std::chrono::steady_clock::now() - *first <= 100ms;
    std::this_thread::sleep_for(200ms);
    g.release();
    return true;
}

/* N_Cr is the gap between frames on the bus, not between their reads:
 * the VIN's First Frame, then an error frame the session's callback
 * holds the worker on, while the ECU sends its Consecutive Frames 10 ms
 * after the Flow Control. The worker reads them 200 ms late, past N_Cr
 * (150 ms), and the VIN is still whole. The ECU answers 09 02 once, so
 * a request asked again can't stand in for the first; other requests
 * get the fakes' Single Frames, or nothing. The ECU's thread can itself
 * be late (ASan on a loaded runner), and so can the kernel's stamps: a
 * run whose last Consecutive Frame went over 100 ms after the First
 * Frame, by the ECU's clock or by the stamps a listener reads (which a
 * starved CPU can put 200 ms late, ADR-0032's appendix "frames out of
 * order"), was late on the bus too, so it tests nothing and runs again,
 * three runs at most. So does a run whose
 * frames the bus carried out of order: vcan queues each frame on the
 * sending CPU's backlog, so a thread moving between CPUs under load can
 * have its frames delivered out of order, which a real bus never does.
 * The ECU's thread stays on one CPU, and a listener checks the order */
struct HeldWorkerRun {
    bool on_time = false;
    bool in_order = false;
    bool held = false;
    bool segmented = false;
    uint32_t outcome = 0;
    std::string text;
};

HeldWorkerRun run_held_worker(BurstGate* gate = nullptr)
{
    HeldWorkerRun r;
    vcan_bus::Fd bus = vcan_bus::open_raw();
    EXPECT_TRUE(bus.ok());
    if (!bus.ok()) {
        return r;
    }
    std::atomic<bool> stop{false};
    std::atomic<bool> segmented{false};
    std::atomic<bool> on_time{false};
    vcan_bus::Fd listener = vcan_bus::open_raw();
    EXPECT_TRUE(listener.ok());
    /* Only the VIN's frames: the fillers would fill its queue */
    const can_filter reply_only{vcan_bus::kReply, CAN_SFF_MASK};
    EXPECT_EQ(setsockopt(listener.get(), SOL_CAN_RAW, CAN_RAW_FILTER,
                         &reply_only, sizeof reply_only),
              0);
    const int stamps = 1;
    EXPECT_EQ(setsockopt(listener.get(), SOL_SOCKET, SO_TIMESTAMPNS, &stamps,
                         sizeof stamps),
              0);
    std::thread ecu([&] {
        const int cpu = sched_getcpu();
        if (cpu >= 0) {
            cpu_set_t one;
            CPU_ZERO(&one);
            CPU_SET(cpu, &one);
            (void)pthread_setaffinity_np(pthread_self(), sizeof one, &one);
        }
        const char* vin = fake_ecu::kVin; /* 17 characters: 20 bytes */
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
                    auto first = std::chrono::steady_clock::now();
                    bool seg = false, ontime = false;
                    (void)send_vin_past_a_burst(bus.get(), *gate, vin, &first,
                                                &seg, &ontime);
                    segmented = seg;
                    on_time = ontime;
                    continue;
                }
                (void)put(bus.get(), vcan_bus::kReply,
                          {0x10, 0x14, 0x49, 0x02, 0x01, uint8_t(vin[0]),
                           uint8_t(vin[1]), uint8_t(vin[2])});
                const auto first = std::chrono::steady_clock::now();
                (void)put(bus.get(), CAN_ERR_FLAG | CAN_ERR_CRTL,
                          {0, CAN_ERR_CRTL_RX_WARNING, 0, 0, 0, 0, 0, 0});
                bool flowed = false;
                const auto end = std::chrono::steady_clock::now() + 1s;
                while (!flowed && std::chrono::steady_clock::now() < end) {
                    flowed = vcan_bus::read_for(bus.get(), &f, sizeof f, 20) ==
                                 static_cast<long>(sizeof f) &&
                             f.can_id == vcan_bus::kRequest &&
                             (f.data[0] & 0xF0) == 0x30;
                }
                if (!flowed) {
                    continue;
                }
                std::this_thread::sleep_for(10ms);
                std::vector<uint8_t> cf1 = {0x21}, cf2 = {0x22};
                for (int k = 3; k < 10; ++k) {
                    cf1.push_back(uint8_t(vin[k]));
                }
                for (int k = 10; k < 17; ++k) {
                    cf2.push_back(uint8_t(vin[k]));
                }
                segmented = put(bus.get(), vcan_bus::kReply, cf1) &&
                            put(bus.get(), vcan_bus::kReply, cf2);
                on_time = std::chrono::steady_clock::now() - first <= 100ms;
                continue;
            }
            unsigned char reply[ECUIO_PT_MSG_DATA_SIZE];
            size_t n = 0;
            if (fake_ecu::answer(f.data + 1, f.data[0], -1, reply, &n) &&
                n <= 7) {
                std::vector<uint8_t> sf = {uint8_t(n)};
                sf.insert(sf.end(), reply, reply + n);
                sf.resize(8, vcan_bus::kPad);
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
    /* The VIN's frames as the bus carried them, 10, 21, 22, and the
     * kernel's stamps of the first and last */
    std::vector<uint8_t> pcis;
    int64_t first_ns = -1, last_ns = -1;
    for (;;) {
        can_frame f;
        iovec iov{&f, sizeof f};
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(timespec))];
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof control;
        if (!listener.ok() ||
            recvmsg(listener.get(), &msg, MSG_DONTWAIT) !=
                static_cast<ssize_t>(sizeof f)) {
            break;
        }
        int64_t ns = -1;
        for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c != nullptr;
             c = CMSG_NXTHDR(&msg, c)) {
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_TIMESTAMPNS) {
                timespec ts;
                std::memcpy(&ts, CMSG_DATA(c), sizeof ts);
                ns = static_cast<int64_t>(ts.tv_sec) * 1000000000 + ts.tv_nsec;
            }
        }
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
    r.on_time = on_time.load() && first_ns >= 0 && last_ns >= first_ns &&
                last_ns - first_ns <= 100000000;
    r.held = held.load();
    r.segmented = segmented.load();
    return r;
}

TEST_F(SocketCanRequestTest, AReplyOnTimeSurvivesAWorkerHeldUpMidMessage)
{
    HeldWorkerRun r;
    for (int run = 0; run < 3 && !(r.on_time && r.in_order); ++run) {
        r = run_held_worker();
    }
    EXPECT_TRUE(r.held) << "the worker was never held";
    EXPECT_TRUE(r.segmented) << "the Consecutive Frames never went";
    ASSERT_TRUE(r.on_time) << "the ECU's thread was late in three runs";
    ASSERT_TRUE(r.in_order) << "the bus reordered the VIN in three runs";
    EXPECT_EQ(r.outcome, ECUIO_IDENTITY_ANSWERED);
    EXPECT_EQ(r.text, fake_ecu::kVin);
}

TEST_F(SocketCanRequestTest, AReplyInTheSocketWhenThePassBeginsIsOnTime)
{
    HeldWorkerRun r;
    for (int run = 0; run < 3 && !(r.on_time && r.in_order); ++run) {
        BurstGate gate;
        r = run_held_worker(&gate);
    }
    EXPECT_TRUE(r.segmented) << "the Consecutive Frames never went";
    ASSERT_TRUE(r.on_time) << "the ECU's thread was late in three runs";
    ASSERT_TRUE(r.in_order) << "the bus reordered the VIN in three runs";
    EXPECT_EQ(r.outcome, ECUIO_IDENTITY_ANSWERED);
    EXPECT_EQ(r.text, fake_ecu::kVin);
}

/* On the wire: every request is a Single Frame of 8 bytes to 0x7E0, and
 * each First Frame from 0x7E8 gets exactly one Flow Control frame, Clear
 * To Send with block size 0 and STmin 0, before its Consecutive Frames */
TEST_F(SocketCanRequestTest,
       RequestsAreSingleFramesAndEachFirstFrameGetsOneFlowControl)
{
    vcan_bus::Fd listener = vcan_bus::open_raw();
    ASSERT_TRUE(listener.ok());
    vcan_bus::Ecu ecu;
    Session s("?profile=obd2&probe=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();

    unsigned requests = 0, first_frames = 0, flow_controls = 0;
    bool fc_awaited = false;
    const auto end = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < end) {
        struct can_frame f;
        if (vcan_bus::read_for(listener.get(), &f, sizeof f, 100) !=
            static_cast<long>(sizeof f)) {
            continue;
        }
        const uint32_t id = f.can_id & CAN_SFF_MASK;
        const uint8_t pci = f.data[0] >> 4;
        if (id == 0x7E0) {
            EXPECT_EQ(f.len, 8u) << "ISO 15765-4: DLC 8";
            if (pci == 0) {
                ++requests;
            } else if (pci == 3) {
                ++flow_controls;
                EXPECT_TRUE(fc_awaited) << "a Flow Control frame unasked";
                EXPECT_EQ(f.data[0], 0x30);
                EXPECT_EQ(f.data[1], 0x00);
                EXPECT_EQ(f.data[2], 0x00);
                fc_awaited = false;
            } else {
                ADD_FAILURE() << "PCI type " << int(pci) << " to the ECU";
            }
        } else if (id == 0x7E8 && pci == 1) {
            ++first_frames;
            EXPECT_FALSE(fc_awaited)
                << "a First Frame before the last's Flow Control";
            fc_awaited = true;
        } else if (id == 0x7E8 && pci == 2) {
            EXPECT_FALSE(fc_awaited)
                << "a Consecutive Frame before Flow Control";
        }
    }
    EXPECT_GT(requests, 10u);
    EXPECT_GE(first_frames, 1u) << "the VIN at least";
    EXPECT_EQ(flow_controls, first_frames);
}

/* Requesting sessions on vcan created while it lives start with the
 * rate unproven, as on a real controller, with this quiet time */
class Unproven
{
public:
    explicit Unproven(int64_t quiet_us)
    {
        ecuio_socketcan_set_vcan_unproven(quiet_us);
    }
    ~Unproven() { ecuio_socketcan_set_vcan_unproven(0); }
    Unproven(const Unproven&) = delete;
    Unproven& operator=(const Unproven&) = delete;
};

/* The session's requests (0x7E0) a raw listener reads within ms */
unsigned requests_within(int fd, int ms)
{
    unsigned n = 0;
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
            end - std::chrono::steady_clock::now());
        if (left.count() <= 0) {
            return n;
        }
        can_frame f{};
        if (vcan_bus::read_for(fd, &f, sizeof f,
                               static_cast<int>(left.count())) ==
                static_cast<long>(sizeof f) &&
            (f.can_id & CAN_ERR_FLAG) == 0 &&
            (f.can_id & CAN_SFF_MASK) == vcan_bus::kRequest) {
            ++n;
        }
    }
}

/* Unproven, the first echo proves nothing yet: the ECU's reply does (the
 * quiet time here outlasts the test), and the rotation runs */
TEST_F(SocketCanRequestTest, AnUnprovenSessionIsProvenByTheEcusReply)
{
    Unproven unproven(60'000'000);
    vcan_bus::Ecu ecu;
    Session s("?profile=obd2&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    ecuio_channel_support_t sup{};
    EXPECT_TRUE(wait_report(
        ecuio_session_get_channel_support, s.get(), sup,
        [](const auto& x) { return (x.flags & ECUIO_SUPPORT_COMPLETE) != 0; },
        5000ms))
        << "the walk needs requests past the first";
    int32_t e = -1;
    uint32_t n = 0;
    ASSERT_EQ(ecuio_session_get_error_state(s.get(), &e, &n), ECUIO_OK);
    EXPECT_EQ(e, ECUIO_OK);
}

/* Unproven with no ECU: once N_As passes after the echo with no error
 * frame, the rate is proven and requests go on (each unanswered) */
TEST_F(SocketCanRequestTest, AnUnprovenSessionIsProvenByQuietAfterItsEcho)
{
    Unproven unproven(25'000); /* N_As */
    vcan_bus::Fd listener = vcan_bus::open_raw();
    ASSERT_TRUE(listener.ok());
    Session s("?profile=obd2&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    EXPECT_GE(requests_within(listener.get(), 1500), 2u)
        << "sending stopped after the first echo";
    int32_t e = -1;
    uint32_t n = 0;
    ASSERT_EQ(ecuio_session_get_error_state(s.get(), &e, &n), ECUIO_OK);
    EXPECT_NE(e, ECUIO_ERR_TRANSPORT_HARD_FAILURE);
}

/* The desk bus's adapter (ADR-0040's appendix of 2026-11-02): the frame
 * echoed, then the controller reported the missing ACK. An error frame
 * after the first echo, within the quiet time, halts the sending as one
 * before it does */
TEST_F(SocketCanRequestTest, AnErrorFrameAfterTheFirstEchoHalts)
{
    Unproven unproven(1'000'000); /* long, so the test's wake can't miss it */
    vcan_bus::Fd listener = vcan_bus::open_raw();
    ASSERT_TRUE(listener.ok());
    Session s("?profile=obd2&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    can_frame f{};
    bool first = false;
    const auto end = std::chrono::steady_clock::now() + 2000ms;
    while (!first && std::chrono::steady_clock::now() < end) {
        first = vcan_bus::read_for(listener.get(), &f, sizeof f, 100) ==
                    static_cast<long>(sizeof f) &&
                (f.can_id & CAN_SFF_MASK) == vcan_bus::kRequest;
    }
    ASSERT_TRUE(first) << "no first request";
    can_frame err{};
    err.can_id = CAN_ERR_FLAG | CAN_ERR_ACK;
    err.len = 8;
    ASSERT_EQ(::write(listener.get(), &err, sizeof err),
              static_cast<ssize_t>(sizeof err));
    int32_t e = -1;
    uint32_t n = 0;
    EXPECT_TRUE(wait_for(
        [&] {
            return ecuio_session_get_error_state(s.get(), &e, &n) == ECUIO_OK &&
                   e == ECUIO_ERR_TRANSPORT_HARD_FAILURE;
        },
        1000ms))
        << "an error after the first echo left the rate proven";
    EXPECT_EQ(requests_within(listener.get(), 1500), 0u)
        << "a request sent after the error";
}

/* A halted session that asks only its picks, its pick taken away: the
 * halt is for the session's life, so its hard failure stays. The idle
 * passes with nothing picked, clean reads on any other session, end
 * nothing here: OK would read as a link that can send. */
TEST_F(SocketCanRequestTest, AHaltedSessionsFailureStaysWithNothingPicked)
{
    Unproven unproven(1'000'000);
    const CarProfile profile("socketcan-halted-car");
    vcan_bus::Fd listener = vcan_bus::open_raw();
    ASSERT_TRUE(listener.ok());
    Session s("?profile=socketcan-halted-car&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    const uint16_t pick = car_sized::id_of(7);
    ASSERT_EQ(ecuio_session_set_focus(s.get(), &pick, 1), ECUIO_OK)
        << ecuio_last_error_detail();
    can_frame f{};
    bool first = false;
    const auto end = std::chrono::steady_clock::now() + 2000ms;
    while (!first && std::chrono::steady_clock::now() < end) {
        first = vcan_bus::read_for(listener.get(), &f, sizeof f, 100) ==
                    static_cast<long>(sizeof f) &&
                (f.can_id & CAN_SFF_MASK) == vcan_bus::kRequest;
    }
    ASSERT_TRUE(first) << "the pick's request never went out";
    can_frame err{};
    err.can_id = CAN_ERR_FLAG | CAN_ERR_ACK;
    err.len = 8;
    ASSERT_EQ(::write(listener.get(), &err, sizeof err),
              static_cast<ssize_t>(sizeof err));
    ASSERT_TRUE(wait_for(
        [&] { return state_of(s) == ECUIO_ERR_TRANSPORT_HARD_FAILURE; },
        1000ms));
    ASSERT_EQ(ecuio_session_set_focus(s.get(), nullptr, 0), ECUIO_OK);
    /* Past a quiet run's passes twice over */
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
