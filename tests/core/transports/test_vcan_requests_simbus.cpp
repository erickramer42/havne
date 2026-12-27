
#include "../case_rows.h"
#include "test_vcan_requests_support.h"

using vcan_bus::did_def;
using vcan_bus::Sim;
using vcan_bus::Values;

struct Rpms {
    std::mutex mutex;
    std::vector<double> rpm;
    static void on_values(const ecuio_value_batch_t* b, void* user)
    {
        auto* self = static_cast<Rpms*>(user);
        for (uint32_t i = 0; i < b->count; ++i) {
            if (b->values[i].signal_id == ECUIO_OBD2_SIG_RPM_ID) {
                std::lock_guard<std::mutex> lock(self->mutex);
                self->rpm.push_back(b->values[i].value);
            }
        }
    }
    void listen(ecuio_session_t* s)
    {
        ASSERT_EQ(ecuio_register_values_callback(s, &Rpms::on_values, this),
                  ECUIO_OK);
    }
    std::vector<double> seen()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return rpm;
    }
};

class SimBusTest : public SocketCanRequestTest
{};

TEST_F(SimBusTest, AnObd2SessionReadsTheSimulatedCar)
{
    Sim sim("mock://sim");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Rpms rpms;
    Session s("?profile=obd2");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    rpms.listen(s.get());
    ecuio_channel_support_t sup{};
    ASSERT_TRUE(wait_report(
        ecuio_session_get_channel_support, s.get(), sup,
        [](const auto& x) { return (x.flags & ECUIO_SUPPORT_COMPLETE) != 0; },
        5000ms));
    EXPECT_EQ(sup.ranges, 0x07u) << "the bitmaps at 0x00, 0x20 and 0x40";
    ecuio_channel_identity_t id{};
    ASSERT_TRUE(wait_report(
        ecuio_session_get_channel_identity, s.get(), id,
        [](const auto& x) { return (x.flags & ECUIO_IDENTITY_COMPLETE) != 0; },
        10000ms));
    char vin[ECUIO_VIN_TEXT_LEN];
    ASSERT_EQ(ecuio_identity_vin(&id, vin, sizeof vin), ECUIO_OK);
    EXPECT_STREQ(vin, "ZZZFAKE11M0000001");
    ecuio_channel_diagnostics_t d{};
    ASSERT_TRUE(wait_report(
        ecuio_session_get_channel_diagnostics, s.get(), d,
        [](const auto& x) { return (x.flags & ECUIO_DIAG_COMPLETE) != 0; },
        10000ms));
    fake_diagnostics::expect_report(d);
    ASSERT_FALSE(rpms.seen().empty());
    EXPECT_EQ(rpms.seen().front(), 0.0) << "the key on, the engine stopped";
    const ecuio_sim_stats_t st = sim.stats();
    EXPECT_GT(st.requests, 0u);
    EXPECT_GT(st.replies, 0u);
    EXPECT_EQ(st.flags, 0u);
    EXPECT_EQ(state_of(s), ECUIO_OK);
}

namespace {
CASE_ROWS(clear_clears, case_rows::None);

CASE_ROW(clear_clears, a_functional_requests_segmented_reply_completes,
         no_fixture)
{
    Sim sim("mock://sim");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Session s("?profile=obd2&txid=0x7DF&probe=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    ecuio_channel_identity_t id{};
    ASSERT_TRUE(wait_report(
        ecuio_session_get_channel_identity, s.get(), id,
        [](const auto& x) {
            return x.items > 0 && x.list[0].outcome != ECUIO_IDENTITY_UNASKED;
        },
        10000ms));
    EXPECT_EQ(id.list[0].outcome, ECUIO_IDENTITY_ANSWERED);
    char vin[ECUIO_VIN_TEXT_LEN];
    ASSERT_EQ(ecuio_identity_vin(&id, vin, sizeof vin), ECUIO_OK);
    EXPECT_STREQ(vin, "ZZZFAKE11M0000001");
    EXPECT_EQ(sim.stats().unflowed, 0u) << "a reply waited for Flow Control";
}

CASE_ROW(clear_clears, a_clear_clears_the_simulated_car, no_fixture)
{
    Sim sim("mock://sim");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Session s("?profile=obd2&probe=0&identify=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    ecuio_channel_diagnostics_t d{};
    ASSERT_TRUE(wait_report(
        ecuio_session_get_channel_diagnostics, s.get(), d,
        [](const auto& x) { return (x.flags & ECUIO_DIAG_COMPLETE) != 0; },
        8000ms));
    ASSERT_EQ(ecuio_session_clear_diagnostics(s.get(), 0, d.generation),
              ECUIO_OK);
    ASSERT_TRUE(wait_report(
        ecuio_session_get_channel_diagnostics, s.get(), d,
        [](const auto& x) {
            return x.clear == ECUIO_CLEAR_CLEARED &&
                   (x.flags & ECUIO_DIAG_COMPLETE) != 0;
        },
        8000ms));
    fake_diagnostics::expect_cleared_report(d);
    EXPECT_EQ(sim.stats().clears, 1u);
}
} // namespace

TEST_F(SimBusTest, AClearClearsTheSimulatedCar)
{
    CASE_ROWS_RUN(clear_clears);
}

TEST_F(SimBusTest, AnotherNodeOnTheReplyIdSilencesItForGood)
{
    vcan_bus::Fd bus = vcan_bus::open_raw();
    ASSERT_TRUE(bus.ok());
    Sim sim("mock://sim", ECUIO_SIM_ALLOW_DESK_BUS);
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    const auto send = [&](uint32_t id, const std::vector<uint8_t>& data) {
        ASSERT_TRUE(put(bus.get(), id, data));
    };
    const auto heard_reply = [&](int ms) {
        return vcan_bus::each_frame(bus.get(), ms, [](const can_frame& f) {
            return (f.can_id & CAN_SFF_MASK) == 0x7E8u;
        });
    };
    send(0x7E0, {0x02, 0x01, 0x00});
    ASSERT_TRUE(heard_reply(1000)) << "the sim answers";
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(sim.stats().flags, 0u) << "its own reply isn't another node";

    send(0x7E8, {0x06, 0x41, 0x00, 0xBE, 0x1F, 0xA8, 0x13});
    ASSERT_TRUE(wait_for(
        [&] { return (sim.stats().flags & ECUIO_SIM_YIELDED) != 0; }, 2000ms));
    send(0x7E0, {0x02, 0x01, 0x00});
    send(0x7E0, {0x10, 0x0A, 0x22, 0xF1, 0x90, 0x00, 0x00, 0x00});
    EXPECT_FALSE(heard_reply(500)) << "no reply, no Flow Control";
    const ecuio_sim_stats_t st = sim.stats();
    EXPECT_EQ(st.requests, 2u) << "the request after it is still counted";
    EXPECT_EQ(st.replies, 1u);
    EXPECT_EQ(st.flags, ECUIO_SIM_YIELDED);
}

TEST_F(SimBusTest, AResponsePendingIsWaitedFor)
{
    Sim sim("mock://sim?values=canned&faults=pending:3");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Rpms rpms;
    Session s("?profile=obd2&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    rpms.listen(s.get());
    ASSERT_TRUE(wait_for([&] { return sim.stats().pending >= 3; }, 15000ms))
        << "pending " << sim.stats().pending;
    const size_t before = rpms.seen().size();
    EXPECT_TRUE(wait_for([&] { return rpms.seen().size() > before; }, 10000ms))
        << "the rotation keeps answering";
    std::this_thread::sleep_for(1200ms);
    ecuio_session_timing_t t{};
    std::vector<ecuio_request_timing_t> rows(ECUIO_PROFILE_MAX_REQUESTS);
    uint32_t count = 0;
    ASSERT_EQ(ecuio_session_get_timing(s.get(), &t, rows.data(),
                                       static_cast<uint32_t>(rows.size()),
                                       &count),
              ECUIO_OK);
    ASSERT_GT(count, 0u);
    uint32_t timeouts = 0, answered = 0, slowest_us = 0;
    for (uint32_t i = 0; i < count && i < rows.size(); ++i) {
        timeouts += rows[i].timeouts;
        answered += rows[i].answered;
        slowest_us = (std::max)(slowest_us, rows[i].latency_max_us);
    }
    EXPECT_EQ(timeouts, 0u) << "a 78 extends the wait";
    EXPECT_GT(answered, 0u);
    EXPECT_GE(slowest_us, static_cast<uint32_t>(250000))
        << "a pending reply's latency is the 300 ms after its 78";
    const ecuio_sim_stats_t st = sim.stats();
    EXPECT_EQ(st.silent + st.late + st.bad_sequence + st.stalled, 0u);
    EXPECT_EQ(state_of(s), ECUIO_OK);
}

TEST_F(SimBusTest, ASessionReadsTheValuesTheProfilesDidsWereGiven)
{
    ecuio_signal_def_t lockup =
        did_def(3, 0x7EA, 0xD200, "Lockup", ECUIO_VALUE_UINT, 1);
    lockup.byte_order = ECUIO_BYTE_ORDER_LE;
    lockup.start_byte = 5;
    const vcan_bus::DidProfile profile(
        "sim-dids",
        {did_def(1, 0x7E8, 0x1E1C, "Oil Temp", ECUIO_VALUE_UINT, 16, 0.1,
                 -40.0),
         did_def(2, 0x7EA, 0xD200, "Trim", ECUIO_VALUE_INT, 16, 0.01), lockup,
         did_def(4, 0x7EA, 0xD201, "MODULE-HavneSim", ECUIO_VALUE_TEXT)},
        {{0x7E8, 0x7E0, 0, 0, {}}, {0x7EA, 0x7E2, 0, 0, {}}});
    Sim sim("mock://sim?profile=sim-dids");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    ASSERT_EQ(ecuio_sim_set_value(sim.get(), 1, 92.3), ECUIO_OK);
    ASSERT_EQ(ecuio_sim_set_value(sim.get(), 2, -12.5), ECUIO_OK);
    ASSERT_EQ(ecuio_sim_set_value(sim.get(), 3, 1.0), ECUIO_OK);
    EXPECT_EQ(ecuio_sim_set_value(sim.get(), 2, 400.0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "past a signed word at 0.01";
    EXPECT_EQ(ecuio_sim_set_value(sim.get(), 4, 1.0),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a text answers its name";
    EXPECT_EQ(ecuio_sim_set_value(sim.get(), 99, 1.0),
              ECUIO_ERR_INVALID_ARGUMENT);
    Values values;
    Session s("?profile=sim-dids");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    values.listen(s.get());
    ASSERT_TRUE(wait_for([&] { return values.has_all({1, 2, 3, 4}); }, 5000ms))
        << "requests " << sim.stats().requests << ", replies "
        << sim.stats().replies << ", unflowed " << sim.stats().unflowed;
    EXPECT_NEAR(values.number_of(1), 92.3, 1e-9);
    EXPECT_NEAR(values.number_of(2), -12.5, 1e-9);
    EXPECT_EQ(values.number_of(3), 1.0);
    EXPECT_EQ(values.text_of(4), "MODULE-HavneSim");
    ASSERT_EQ(ecuio_sim_set_value(sim.get(), 1, 104.0), ECUIO_OK);
    EXPECT_TRUE(wait_for(
        [&] { return std::fabs(values.number_of(1) - 104.0) < 1e-9; }, 5000ms))
        << "now " << values.number_of(1);
    const ecuio_sim_stats_t st = sim.stats();
    EXPECT_EQ(st.unflowed, 0u);
    EXPECT_EQ(st.flags, 0u);
    EXPECT_EQ(state_of(s), ECUIO_OK);
}

TEST_F(SimBusTest, ADestroyUnderAFloodEndsWithinABound)
{
    auto sim = std::make_unique<Sim>("mock://sim");
    ASSERT_EQ(sim->status(), ECUIO_OK) << sim->detail();
    std::atomic<bool> flooding{true};
    std::vector<std::thread> floods;
    for (int k = 0; k < 4; ++k) {
        floods.emplace_back([&flooding] {
            vcan_bus::Fd bus = vcan_bus::open_raw();
            const auto end = std::chrono::steady_clock::now() + 4s;
            while (flooding.load() && std::chrono::steady_clock::now() < end) {
                if (!put(bus.get(), vcan_bus::kFunctional, {0x30})) {
                    std::this_thread::yield();
                }
            }
        });
    }
    std::this_thread::sleep_for(300ms);
    const auto start = std::chrono::steady_clock::now();
    sim.reset();
    const auto took = std::chrono::steady_clock::now() - start;
    flooding = false;
    for (std::thread& t : floods) {
        t.join();
    }
    EXPECT_LT(took, 1s) << "the destroy waited for the flood";
}

TEST_F(SimBusTest, ASimOnABusWithNoProfileRefusesAValueAndAnAsk)
{
    Sim sim("mock://sim");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    EXPECT_EQ(ecuio_sim_set_value(sim.get(), 1, 0.0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("profile"),
              std::string::npos);
    const uint8_t q[2] = {0x01, 0x00};
    uint32_t n = 99;
    EXPECT_EQ(ecuio_sim_ask(sim.get(), 0x7E0, q, 2, ECUIO_SIM_NOW, nullptr, 0,
                            &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(n, 99u);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("bus"),
              std::string::npos);
    EXPECT_EQ(sim.stats().requests, 0u);
}

namespace {
struct BusLog {
    struct Row {
        ecuio_sim_log_event_t event;
        uint8_t first;
    };
    std::mutex mutex;
    std::vector<Row> rows;

    static void keep(const ecuio_sim_log_event_t* e, const uint8_t* data,
                     void* user)
    {
        BusLog& log = *static_cast<BusLog*>(user);
        const std::lock_guard<std::mutex> lock(log.mutex);
        log.rows.push_back({*e, e->length > 0 ? data[0] : uint8_t{0}});
    }
    template <typename Pred>
    size_t find(Pred pred, size_t before = SIZE_MAX)
    {
        const std::lock_guard<std::mutex> lock(mutex);
        for (size_t i = 0; i < rows.size() && i < before; ++i) {
            if (pred(rows[i])) {
                return i;
            }
        }
        return SIZE_MAX;
    }
};
}

TEST_F(SimBusTest, TheLogHasEachRequestItsFlowControlAndItsReplyInOrder)
{
    BusLog log;
    Sim sim("mock://sim?modules=2&values=canned&faults=pending:4", 0,
            BusLog::keep, &log);
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Session s("?profile=obd2&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    const auto vin = [](const BusLog::Row& r) {
        return r.event.kind == ECUIO_SIM_LOG_REPLY && r.first == 0x49 &&
               r.event.length >= 20 && r.event.id == 0x7E8;
    };
    const auto pending = [](const BusLog::Row& r) {
        return r.event.kind == ECUIO_SIM_LOG_REPLY &&
               r.event.flags == ECUIO_SIM_REPLY_PENDING && r.first == 0x7F &&
               r.event.length == 3;
    };
    ASSERT_TRUE(wait_for(
        [&] {
            return log.find(vin) != SIZE_MAX && log.find(pending) != SIZE_MAX;
        },
        15000ms))
        << "the VIN's segmented reply and a 78";
    ASSERT_EQ(ecuio_sim_set_log(sim.get(), nullptr, nullptr), ECUIO_OK);
    const size_t told = log.find(vin);
    EXPECT_NE(log.find(
                  [](const BusLog::Row& r) {
                      return r.event.kind == ECUIO_SIM_LOG_REQUEST &&
                             r.first == 0x09 && r.event.flags == 0;
                  },
                  told),
              SIZE_MAX)
        << "its request comes first";
    EXPECT_NE(log.find(
                  [](const BusLog::Row& r) {
                      return r.event.kind == ECUIO_SIM_LOG_FLOW &&
                             (r.first & 0xF0) == 0x30 && r.event.length >= 3 &&
                             r.event.id == 0x7E0;
                  },
                  told),
              SIZE_MAX)
        << "a reply is logged when its last frame went, after the session's "
           "Flow Control frame";
    const std::lock_guard<std::mutex> lock(log.mutex);
    EXPECT_EQ(log.rows[0].event.kind, ECUIO_SIM_LOG_REQUEST)
        << "logged from create: no reply without its request";
    for (size_t i = 0; i < log.rows.size(); ++i) {
        EXPECT_GE(log.rows[i].event.t_us, i > 0 ? log.rows[i - 1].event.t_us : 0)
            << i;
    }
}
