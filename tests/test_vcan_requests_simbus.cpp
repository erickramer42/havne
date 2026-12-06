
#include "case_rows.h"
#include "test_vcan_requests_support.h"

class Sim
{
public:
    explicit Sim(const std::string& uri, uint32_t options = 0)
    {
        status_ = ecuio_sim_create_with(uri.c_str(), vcan_bus::interface_name(),
                                        options, &sim_);
        detail_ = ecuio_last_error_detail();
    }
    ~Sim() { ecuio_sim_destroy(sim_); }
    Sim(const Sim&) = delete;
    Sim& operator=(const Sim&) = delete;
    ecuio_status_t status() const { return status_; }
    const std::string& detail() const { return detail_; }
    ecuio_sim_t* get() const { return sim_; }
    ecuio_sim_stats_t stats() const
    {
        ecuio_sim_stats_t s{};
        EXPECT_EQ(ecuio_sim_get_stats(sim_, &s), ECUIO_OK);
        return s;
    }

private:
    ecuio_sim_t* sim_ = nullptr;
    ecuio_status_t status_ = ECUIO_ERR_NO_TRANSPORT;
    std::string detail_;
};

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

namespace {
} // namespace

TEST_F(SimBusTest, AnotherNodeOnTheReplyIdSilencesItForGood)
{
    vcan_bus::Fd bus = vcan_bus::open_raw();
    ASSERT_TRUE(bus.ok());
    Sim sim("mock://sim", ECUIO_SIM_ALLOW_DESK_BUS);
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    const auto send = [&](uint32_t id, std::initializer_list<uint8_t> data) {
        struct can_frame f;
        std::memset(&f, 0, sizeof f);
        f.can_id = id;
        f.can_dlc = 8;
        std::copy(data.begin(), data.end(), f.data);
        ASSERT_EQ(::write(bus.get(), &f, sizeof f),
                  static_cast<ssize_t>(sizeof f));
    };
    const auto heard_reply = [&](int ms) {
        const auto end =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        for (;;) {
            const auto left =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    end - std::chrono::steady_clock::now());
            if (left.count() <= 0) {
                return false;
            }
            struct can_frame f;
            if (vcan_bus::read_for(bus.get(), &f, sizeof f,
                                   static_cast<int>(left.count())) ==
                    static_cast<long>(sizeof f) &&
                (f.can_id & CAN_SFF_MASK) == 0x7E8u) {
                return true;
            }
        }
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

struct Values {
    std::mutex mutex;
    std::map<uint16_t, double> number;
    std::map<uint16_t, std::string> text;
    static void on_values(const ecuio_value_batch_t* b, void* user)
    {
        auto* self = static_cast<Values*>(user);
        std::lock_guard<std::mutex> lock(self->mutex);
        for (uint32_t i = 0; i < b->count; ++i) {
            const ecuio_value_t& v = b->values[i];
            if (v.text != nullptr) {
                self->text[v.signal_id] = std::string(v.text, v.text_len);
            } else {
                self->number[v.signal_id] = v.value;
            }
        }
    }
    void listen(ecuio_session_t* s)
    {
        ASSERT_EQ(ecuio_register_values_callback(s, &Values::on_values, this),
                  ECUIO_OK);
    }
    bool has(uint16_t id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return number.count(id) != 0 || text.count(id) != 0;
    }
    double number_of(uint16_t id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return number.count(id) != 0 ? number[id] : -1.0;
    }
    std::string text_of(uint16_t id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return text.count(id) != 0 ? text[id] : std::string();
    }
};

TEST_F(SimBusTest, TheSecondModuleIsOptIn)
{
    Sim sim("mock://sim");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Values values;
    Session s("?profile=uds-generic&did=7E9:D100:u8&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    values.listen(s.get());
    std::this_thread::sleep_for(1500ms);
    EXPECT_FALSE(values.has(ECUIO_UDS_GENERIC_SIG_ID_BASE));
    EXPECT_EQ(sim.stats().replies, 1u);
}

namespace {
ecuio_signal_def_t vcan_did(uint16_t id, uint32_t rx, uint16_t did,
                            uint8_t kind, uint8_t order, uint16_t start,
                            uint8_t bits, double scale, double offset,
                            const char* name)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_length = 3;
    d.mux_key = 0x620000u | did;
    d.kind = kind;
    d.byte_order = order;
    d.start_byte = start;
    d.bit_length = bits;
    d.scale = scale;
    d.offset = offset;
    std::snprintf(d.name, sizeof d.name, "%s", name);
    return d;
}

const char* register_did_profile()
{
    static const ecuio_signal_def_t defs[] = {
        vcan_did(1, 0x7E8, 0x1E1C, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 16,
                 0.1, -40.0, "Oil Temp"),
        vcan_did(2, 0x7EA, 0xD200, ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_BE, 3, 16,
                 0.01, 0.0, "Trim"),
        vcan_did(3, 0x7EA, 0xD200, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 5, 1,
                 1.0, 0.0, "Lockup"),
        vcan_did(4, 0x7EA, 0xD201, ECUIO_VALUE_TEXT, ECUIO_BYTE_ORDER_LE, 3, 0,
                 1.0, 0.0, "MODULE-HavneSim"),
    };
    static const ecuio_channel_decl_t channels[] = {{0x7E8, 0x7E0, 0, 0, {}},
                                                    {0x7EA, 0x7E2, 0, 0, {}}};
    static ecuio_signal_set_t set{};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = 4;
    set.defs = defs;
    set.channel_count = 2;
    set.channels = channels;
    ecuio_validation_t why{};
    EXPECT_EQ(ecuio_profile_register("sim-dids", &set, &why), ECUIO_OK)
        << "code " << why.code << " at " << why.index;
    return "sim-dids";
}
} // namespace

TEST_F(SimBusTest, ASessionReadsTheValuesTheProfilesDidsWereGiven)
{
    const std::string profile = register_did_profile();
    Sim sim("mock://sim?profile=" + profile);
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
    Session s("?profile=" + profile);
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    values.listen(s.get());
    ASSERT_TRUE(wait_for(
        [&] {
            return values.has(1) && values.has(2) && values.has(3) &&
                   values.has(4);
        },
        5000ms))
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
    int32_t e = 0;
    uint32_t n = 0;
    ASSERT_EQ(ecuio_session_get_error_state(s.get(), &e, &n), ECUIO_OK);
    EXPECT_EQ(e, ECUIO_OK);
    EXPECT_EQ(ecuio_profile_unregister(profile.c_str()), ECUIO_OK);
}

TEST_F(SimBusTest, ASimWithNoProfileTakesNoValue)
{
    Sim sim("mock://sim");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    EXPECT_EQ(ecuio_sim_set_value(sim.get(), 1, 0.0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("profile"),
              std::string::npos);
}

TEST_F(SimBusTest, ADestroyUnderAFloodEndsWithinABound)
{
    ecuio_sim_t* sim = nullptr;
    ASSERT_EQ(ecuio_sim_create("mock://sim", vcan_bus::interface_name(), &sim),
              ECUIO_OK)
        << ecuio_last_error_detail();
    std::atomic<bool> flooding{true};
    std::vector<std::thread> floods;
    for (int k = 0; k < 4; ++k) {
        floods.emplace_back([&flooding] {
            vcan_bus::Fd bus = vcan_bus::open_raw();
            struct can_frame f;
            std::memset(&f, 0, sizeof f);
            f.can_id = 0x7DF;
            f.can_dlc = 8;
            f.data[0] = 0x30;
            const auto end = std::chrono::steady_clock::now() + 4s;
            while (flooding.load() && std::chrono::steady_clock::now() < end) {
                if (::write(bus.get(), &f, sizeof f) < 0) {
                    std::this_thread::yield();
                }
            }
        });
    }
    std::this_thread::sleep_for(300ms);
    const auto start = std::chrono::steady_clock::now();
    ecuio_sim_destroy(sim);
    const auto took = std::chrono::steady_clock::now() - start;
    flooding = false;
    for (std::thread& t : floods) {
        t.join();
    }
    EXPECT_LT(took, 1s) << "the destroy waited for the flood";
}

TEST_F(SimBusTest, ASimOnABusRefusesAnAsk)
{
    Sim sim("mock://sim");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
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
