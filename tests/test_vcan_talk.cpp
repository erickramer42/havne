// File/layer: tests/test_vcan_talk.cpp | test-only, C++17, Qt-free, Linux only
// Testing: HARNESS: SocketCanTalkTest (test_vcan)
//
// A talk through a requesting socketcan:// session on the bus (ADR-0066
// section 2.4, core/src/socketcan_send.h), handed over by the test seam
// (ecuio_session_test_talk): a request longer than a frame crosses to the
// kernel's ISO-TP and to the simulated ECU's, a send that can't finish is
// never sent again, and nothing is on the bus between a seed and its key
// (both ECUs strict: any request between spends the seed).

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/sim.h"
#include "fake_ecus.h"
#include "sim_security.h"
#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <linux/can/error.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;
using Bytes = std::vector<uint8_t>;

/* The seam's numbers (internal.h) */
constexpr int kPlain = 0;
constexpr int kTaken = 0;
constexpr int kAnswered = 1;
constexpr int kRefused = 2;
constexpr int kUnsent = 4;

template <typename Pred>
bool wait_for(Pred pred, std::chrono::milliseconds limit)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!pred()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(5ms);
    }
    return true;
}

/* The whole messages a session delivered from the engine ECU */
struct Replies {
    std::mutex mutex;
    std::vector<Bytes> got;

    static void on_frame(const ecuio_frame_t* f, void* user)
    {
        auto* self = static_cast<Replies*>(user);
        if (f->arbitration_id != vcan_bus::kReply ||
            (f->flags & ECUIO_FRAME_FLAG_ERROR) != 0) {
            return;
        }
        const std::lock_guard<std::mutex> lock(self->mutex);
        self->got.emplace_back(f->data, f->data + f->data_length);
    }

};

/* A started uds-generic session in the extended session, its replies
 * collected; closed and destroyed when it goes */
class Session
{
public:
    explicit Session(const std::string& query =
                         "?profile=uds-generic&did=D200:u16&session=03",
                     bool started = true)
    {
        const std::string uri =
            std::string("socketcan://") + vcan_bus::interface_name() + query;
        status_ = ecuio_session_create(uri.c_str(), &s_);
        detail_ = ecuio_last_error_detail();
        if (status_ == ECUIO_OK) {
            status_ =
                ecuio_register_frame_callback(s_, Replies::on_frame, &replies);
        }
        if (status_ == ECUIO_OK && started) {
            status_ = ecuio_session_start(s_);
        }
    }
    /* A session made not started */
    ecuio_status_t start() { return ecuio_session_start(s_); }
    ~Session()
    {
        if (s_ != nullptr) {
            ecuio_session_close(s_);
            ecuio_session_destroy(s_);
        }
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ecuio_status_t status() const { return status_; }
    const std::string& detail() const { return detail_; }
    ecuio_session_t* get() const { return s_; }
    Replies replies;

private:
    ecuio_session_t* s_ = nullptr;
    ecuio_status_t status_ = ECUIO_ERR_NO_TRANSPORT;
    std::string detail_;
};

struct Ended {
    int offer = -1;
    int end = 0;
    uint8_t nrc = 0;
};

/* Hands the session a talk for the engine ECU; kind and window_ms as the
 * seam's */
bool hand(const Session& s, const Bytes& pdu, uint8_t echo, int kind = kPlain,
          uint32_t window_ms = 1000)
{
    return ecuio_session_test_talk(s.get(), 0, pdu.data(),
                                   static_cast<uint32_t>(pdu.size()), echo,
                                   kind, window_ms) == ECUIO_OK;
}

/* Waits for the result of the talk handed over */
bool ended(const Session& s, Ended* out,
           std::chrono::milliseconds limit = 5000ms)
{
    *out = Ended{};
    return wait_for(
        [&] {
            return ecuio_session_test_talk_result(s.get(), &out->offer,
                                                  &out->end, &out->nrc) == 1;
        },
        limit);
}

/* The link's state and its failure episodes */
int32_t state_of(const Session& s, uint32_t* episodes = nullptr)
{
    int32_t state = 0;
    uint32_t count = 0;
    (void)ecuio_session_get_error_state(s.get(), &state, &count);
    if (episodes != nullptr) {
        *episodes = count;
    }
    return state;
}

/* A request of three frames that is no key: 2C 01 and 16 bytes */
Bytes long_request()
{
    Bytes req = {0x2C, 0x01};
    for (uint8_t i = 0; i < 16; ++i) {
        req.push_back(static_cast<uint8_t>(0xA0 + i));
    }
    return req;
}

/* A frame as a raw listener read it */
struct BusFrame {
    uint32_t id = 0;
    uint8_t data[8] = {};
    uint8_t len = 0;
};

/* Every classic frame waiting on a raw socket, in the bus's order */
std::vector<BusFrame> drain(const vcan_bus::Fd& bus)
{
    std::vector<BusFrame> out;
    can_frame f{};
    while (vcan_bus::read_for(bus.get(), &f, sizeof f, 0) ==
           static_cast<long>(sizeof f)) {
        BusFrame b;
        b.id = f.can_id & CAN_EFF_MASK;
        b.len = f.len;
        std::memcpy(b.data, f.data, sizeof b.data);
        out.push_back(b);
    }
    return out;
}

/* Where the first frame on id whose first byte is pci stands, -1 for none */
int index_of(const std::vector<BusFrame>& frames, uint32_t id, uint8_t pci,
             size_t from = 0)
{
    for (size_t i = from; i < frames.size(); ++i) {
        if (frames[i].id == id && frames[i].data[0] == pci) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void put(const vcan_bus::Fd& bus, uint32_t id, const Bytes& data)
{
    can_frame f{};
    f.can_id = vcan_bus::can_id(id);
    f.len = 8;
    std::memcpy(f.data, data.data(), data.size() < 8 ? data.size() : 8);
    ASSERT_EQ(::write(bus.get(), &f, sizeof f), static_cast<ssize_t>(sizeof f));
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

/* A plain talk the engine ECU answers in one frame, in any session: a
 * guest's read (core's own 10 03 and 3E 00 are no talk) */
const Bytes kRead = {0x22, 0x1E, 0x1C};

/* One module, no session to enter and nothing asked but its rotation */
const char* const kOneModule =
    "?profile=uds-generic&did=D200:u16&identify=0&diagnose=0";
/* One module with nothing to read, only two DIDs to scan: a talk handed
 * over before the start is the session's first request */
const char* const kScanOnly =
    "?profile=uds-generic&did=D200-D201&identify=0&diagnose=0";

class SocketCanTalkTest : public ::testing::Test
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
        clean();
        fake_ecu::security_strict() = true;
    }
    void TearDown() override { clean(); }

    static void clean()
    {
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_strict() = false;
    }

    /* The whole unlock through a session, of an ECU that is strict: the
     * seed of the 16-byte level, its key (18 bytes, so a First Frame, the
     * ECU's Flow Control and two Consecutive Frames), then the gated DID */

};

} // namespace

/* One module silent at a long request, three times over: each ends
 * unsent and counts no failed write, the link stays OK, and the engine
 * ECU is asked on. */
TEST_F(SocketCanTalkTest, NoFlowControlFromOneModuleLeavesTheLinkOk)
{
    vcan_bus::Ecu ecu; /* the engine ECU; nothing answers for 0x7E9 */
    Session s("?profile=uds-generic&did=1E1C:u16,7E9:D201:u16"
              "&identify=0&diagnose=0"); /* a DID it has in any session */
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    const Bytes request = long_request();
    for (int i = 0; i < 3; ++i) {
        const unsigned before = ecu.answered();
        Ended e;
        ASSERT_EQ(ecuio_session_test_talk(s.get(), 1, request.data(), 18, 2,
                                          kPlain, 0),
                  ECUIO_OK);
        ASSERT_TRUE(ended(s, &e));
        ASSERT_EQ(e.offer, kTaken);
        EXPECT_EQ(e.end, kUnsent) << i;
        uint32_t episodes = 0;
        EXPECT_EQ(state_of(s, &episodes), ECUIO_OK) << i;
        EXPECT_EQ(episodes, 0u) << i;
        EXPECT_TRUE(wait_for([&] { return ecu.answered() > before; }, 2000ms))
            << "the engine ECU is asked on";
    }
}

/* An ECU that refuses a long request straight after its First Frame: the
 * talk settles refused and the send ends with it. Its Flow Control,
 * should one still come, brings no Consecutive Frame: that frame would
 * put a one-shot out with no talk behind it. */
TEST_F(SocketCanTalkTest, ARefusalAfterTheFirstFrameEndsTheSend)
{
    const Bytes request = long_request();
    /* A run whose refusal came after N_Bs (the case was starved) tests
     * nothing and runs again, three at most */
    for (int run = 0; run < 3; ++run) {
        vcan_bus::Fd bus = vcan_bus::open_raw();
        ASSERT_TRUE(bus.ok());
        Session s(kOneModule);
        ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
        ASSERT_TRUE(hand(s, request, 2));
        /* The case is the ECU */
        std::vector<BusFrame> seen;
        const auto see = [&](const std::function<bool()>& done) {
            return wait_for(
                [&] {
                    for (const BusFrame& f : drain(bus)) {
                        seen.push_back(f);
                    }
                    return done();
                },
                3000ms);
        };
        ASSERT_TRUE(
            see([&] { return index_of(seen, vcan_bus::kRequest, 0x10) >= 0; }));
        put(bus, vcan_bus::kReply, {0x03, 0x7F, 0x2C, 0x22});
        put(bus, vcan_bus::kReply, {0x30, 0x00, 0x00});
        Ended e;
        ASSERT_TRUE(ended(s, &e, 3000ms));
        if (e.end == kUnsent && run < 2) {
            continue;
        }
        EXPECT_EQ(e.offer, kTaken);
        ASSERT_EQ(e.end, kRefused);
        EXPECT_EQ(e.nrc, 0x22);
        /* The rotation goes on, with nothing more of the request */
        const auto rotation = [&] {
            size_t n = 0;
            for (const BusFrame& f : seen) {
                n += f.id == vcan_bus::kRequest && f.data[0] == 0x03 &&
                             f.data[1] == 0x22
                         ? 1
                         : 0;
            }
            return n;
        };
        const size_t before = rotation();
        ASSERT_TRUE(see([&] { return rotation() >= before + 2; }))
            << "the next requests go";
        for (const BusFrame& f : seen) {
            if (f.id == vcan_bus::kRequest) {
                EXPECT_NE(f.data[0] & 0xF0, 0x20)
                    << "a Consecutive Frame of a request already answered";
            }
        }
        /* and the sender is free: a long request starts again */
        seen.clear();
        ASSERT_TRUE(hand(s, request, 2));
        EXPECT_TRUE(
            see([&] { return index_of(seen, vcan_bus::kRequest, 0x10) >= 0; }));
        ASSERT_TRUE(ended(s, &e, 3000ms));
        EXPECT_EQ(e.offer, kTaken);
        EXPECT_EQ(e.end, kUnsent) << "no Flow Control this time";
        return;
    }
}

/* On a link not yet proven, the ECU's Flow Control is an ECU answering
 * at this rate: the request's Consecutive Frames follow it at once, where
 * an echo alone would have them wait the quiet time out, past any ECU's
 * wait for the next frame. */
TEST_F(SocketCanTalkTest, AFlowControlProvesTheRateSoTheSendGoesOn)
{
    Unproven unproven(2000000);
    for (int run = 0; run < 3; ++run) { /* a starved run again, as above */
        vcan_bus::Fd bus = vcan_bus::open_raw();
        ASSERT_TRUE(bus.ok());
        /* handed over before the start: the session's first request */
        Session s(kScanOnly, false);
        ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
        ASSERT_TRUE(hand(s, long_request(), 2));
        ASSERT_EQ(s.start(), ECUIO_OK);
        std::vector<BusFrame> seen;
        const auto see = [&](uint8_t pci, std::chrono::milliseconds limit) {
            return wait_for(
                [&] {
                    for (const BusFrame& f : drain(bus)) {
                        if (f.id != 0x7DF) { /* the attach's probe */
                            seen.push_back(f);
                        }
                    }
                    return index_of(seen, vcan_bus::kRequest, pci) >= 0;
                },
                limit);
        };
        ASSERT_TRUE(see(0x10, 3000ms));
        ASSERT_EQ(seen.size(), 1u) << "nothing went before the First Frame";
        put(bus, vcan_bus::kReply, {0x30, 0x00, 0x00});
        const bool whole = see(0x22, 1000ms); /* half the quiet time */
        if (whole) {
            put(bus, vcan_bus::kReply, {0x02, 0x6C, 0x01});
        }
        Ended e;
        ASSERT_TRUE(ended(s, &e, 4000ms));
        if (e.end == kUnsent && run < 2) {
            continue;
        }
        ASSERT_TRUE(whole) << "the send waited for the quiet time: end "
                           << e.end;
        EXPECT_EQ(e.end, kAnswered);
        return;
    }
}
