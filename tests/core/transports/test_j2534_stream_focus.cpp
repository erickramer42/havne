
#include "goes_quiet.h"
#include "test_j2534_stream_support.h"
#include "unpicked_support.h"
#include "../../test_paths.h"

#if ECUIO_HAVE_J2534

namespace {
uint16_t obd2_id_of(const ecuio_signal_set_t* set, uint8_t pid)
{
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t& d = set->defs[i];
        if (d.mux_offset == 0 && d.mux_length == 2 &&
            d.mux_key == (0x4100u | pid)) {
            return d.id;
        }
    }
    ADD_FAILURE() << "no def reads PID " << int(pid);
    return 0;
}

struct CarSession {
    const char* profile;
    ecuio_session_t* s = nullptr;
    explicit CarSession(const char* name) : profile(name)
    {
        EXPECT_EQ(ecuio_profile_register(name, car_sized::set(), nullptr),
                  ECUIO_OK);
        char uri[700];
        snprintf(uri, sizeof(uri), "j2534://%s?profile=%s", FAKE_J2534_DLL_PATH,
                 name);
        EXPECT_EQ(ecuio_session_create(uri, &s), ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~CarSession()
    {
        if (s != nullptr) {
            EXPECT_EQ(ecuio_session_close(s), ECUIO_OK);
            ecuio_session_destroy(s);
        }
        EXPECT_EQ(ecuio_profile_unregister(profile), ECUIO_OK);
    }
    CarSession(const CarSession&) = delete;
    CarSession& operator=(const CarSession&) = delete;

    int32_t state(uint32_t* episodes = nullptr) const
    {
        int32_t last = -1;
        uint32_t count = 0;
        EXPECT_EQ(ecuio_session_get_error_state(s, &last, &count), ECUIO_OK);
        if (episodes != nullptr) {
            *episodes = count;
        }
        return last;
    }
    void settle(int32_t want, const char* ended)
    {
        const auto by =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(12000);
        while (!items_settled(s)) {
            ASSERT_EQ(state(), want) << ended;
            ASSERT_LT(std::chrono::steady_clock::now(), by)
                << "identification and diagnostics never settled";
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
};

constexpr int64_t kCheckMs = 500;

unsigned long writes_now()
{
    unsigned long n = 0;
    page_write_count(&n);
    return n;
}

TEST_F(J2534AdoptionTest, AnUnpickedSessionWithOneSilentModuleStaysOk)
{
    KnobGuard absent("ECUIO_FAKE_ABSENT_ECU", "7E9");
    KnobGuard silent("ECUIO_FAKE_UNSUPPORTED_NRC", "0");
    CarSession car("j2534-one-module-car");
    ASSERT_NE(car.s, nullptr);
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(car.s, &info), ECUIO_OK);
    ASSERT_NE(info.flags & ECUIO_SESSION_INFO_PICK_ONLY, 0u);
    ASSERT_EQ(ecuio_session_start(car.s), ECUIO_OK);
    ASSERT_NO_FATAL_FAILURE(car.settle(
        ECUIO_OK, "one module's silence was taken for the vehicle's"));
    ecuio_channel_identity_t engine_ecu{};
    ASSERT_EQ(ecuio_session_get_channel_identity(car.s, 0, &engine_ecu),
              ECUIO_OK);
    EXPECT_NE(engine_ecu.flags & ECUIO_IDENTITY_VIN, 0u);
    uint32_t silent_items = 0;
    for (uint32_t i = 0; i < engine_ecu.items; ++i) {
        silent_items +=
            engine_ecu.list[i].outcome == ECUIO_IDENTITY_UNANSWERED ? 1u : 0u;
    }
    EXPECT_GE(silent_items, 1u)
        << "the case needs an item the live ECU leaves unanswered";
    ecuio_channel_support_t module{};
    ASSERT_EQ(ecuio_session_get_channel_support(car.s, 1, &module), ECUIO_OK);
    EXPECT_NE(module.flags & ECUIO_SUPPORT_CLOSED, 0u);
    uint32_t episodes = 0;
    EXPECT_EQ(car.state(&episodes), ECUIO_OK);
    EXPECT_EQ(episodes, 0u);

    ASSERT_TRUE(goes_quiet(writes_now, 200, 5000));
    const unsigned long before = writes_now();
    {
        KnobGuard dead("ECUIO_FAKE_READ_STATUS", "7");
        ASSERT_TRUE(
            state_reaches(car.s, ECUIO_ERR_TRANSPORT_HARD_FAILURE, 5000));
    }
    ASSERT_TRUE(state_reaches(car.s, ECUIO_OK, 10000));
    unsigned long last = writes_now();
    auto since = std::chrono::steady_clock::now();
    const auto give_up = since + std::chrono::milliseconds(20000);
    while (std::chrono::steady_clock::now() - since <
           std::chrono::milliseconds(2000)) {
        ASSERT_EQ(car.state(), ECUIO_OK)
            << "the unanswered items asked again took the link down";
        ASSERT_LT(std::chrono::steady_clock::now(), give_up)
            << "the writes never stopped";
        const unsigned long seen = writes_now();
        if (seen != last) {
            last = seen;
            since = std::chrono::steady_clock::now();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_GT(last, before) << "the recovery asked the unanswered items again";
    EXPECT_EQ(car.state(&episodes), ECUIO_OK);
    EXPECT_EQ(episodes, 1u) << "the adapter's failure, and nothing since";
}

TEST_F(J2534AdoptionTest,
       AnUnpickedSessionOnASilentVehicleChecksItAndFindsItAwake)
{
    const CheckEvery checks(kCheckMs);
    const char* const kEveryEcu = "FFFFFFFF";
    KnobGuard absent("ECUIO_FAKE_ABSENT_ECU", kEveryEcu);
    CarSession car("j2534-quiet-car");
    ASSERT_NE(car.s, nullptr);
    StreamCapture cap;
    ASSERT_EQ(ecuio_register_frame_callback(car.s, capture_cb, &cap), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(car.s), ECUIO_OK);
    ASSERT_TRUE(state_reaches(car.s, ECUIO_ERR_VEHICLE_TIMEOUT, 10000))
        << "what it asked went unanswered";
    ASSERT_NO_FATAL_FAILURE(car.settle(
        ECUIO_ERR_VEHICLE_TIMEOUT, "the timeout ended with nothing answered"));
    const auto settled_at = std::chrono::steady_clock::now();
    EXPECT_GT(writes_now(), 0u);
    fake_control::reset(fake_page());
    ASSERT_TRUE(
        fake_control::set(fake_page(), "ECUIO_FAKE_ABSENT_ECU", kEveryEcu));

    const auto first_by = settled_at + std::chrono::milliseconds(8000);
    while (writes_now() == 0) {
        ASSERT_EQ(car.state(), ECUIO_ERR_VEHICLE_TIMEOUT)
            << "an idle pass with nothing picked ended the timeout";
        ASSERT_LT(std::chrono::steady_clock::now(), first_by)
            << "no check within 8 s";
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - settled_at);
    EXPECT_GE(waited.count(), kCheckMs / 2)
        << "nothing is asked again before an interval has passed";
    ASSERT_NO_FATAL_FAILURE(expect_request(0, 7u, 0x7E0, 0x22, 0x10, 0x00))
        << "the engine ECU's first request";
    std::this_thread::sleep_for(std::chrono::milliseconds(kCheckMs / 4));
    EXPECT_EQ(writes_now(), 1u) << "one request, once";
    EXPECT_EQ(car.state(), ECUIO_ERR_VEHICLE_TIMEOUT)
        << "its silence changes nothing";
    EXPECT_EQ(cap.count.load(), 0);

    KnobGuard module("ECUIO_FAKE_MODULE_DIDS", "7E9:1000=11");
    ASSERT_TRUE(
        fake_control::set(fake_page(), "ECUIO_FAKE_ABSENT_ECU", nullptr));
    ASSERT_TRUE(state_reaches(car.s, ECUIO_OK, 8000))
        << "no check found the vehicle awake";
    ASSERT_NO_FATAL_FAILURE(expect_request(1, 7u, 0x7E0, 0x22, 0x10, 0x01))
        << "the engine ECU's again";
    ASSERT_GE(cap.count.load(), 1);
    EXPECT_EQ(cap.arbitration_ids[0], 0x7E8u);
    const unsigned char answer[3] = {0x7F, 0x22, 0x31};
    ASSERT_EQ(cap.payload_lens[0], 3u);
    EXPECT_EQ(memcmp(cap.payloads[0], answer, 3), 0);
    ASSERT_TRUE(wait_for(
        [&] {
            ecuio_channel_identity_t id{};
            return ecuio_session_get_channel_identity(car.s, 0, &id) ==
                       ECUIO_OK &&
                   (id.flags & ECUIO_IDENTITY_VIN) != 0 && items_settled(car.s);
        },
        10000))
        << "the identification was never read";
    EXPECT_TRUE(goes_quiet(writes_now, kCheckMs * 3 / 2, 10000))
        << "with the link OK nothing is asked";
    uint32_t episodes = 0;
    EXPECT_EQ(car.state(&episodes), ECUIO_OK);
    EXPECT_EQ(episodes, 0u) << "a vehicle not responding is no episode";
}

TEST_F(J2534AdoptionTest, AFocusUnderPollIsJudgedByThePolledPid)
{
    char uri[700];
    snprintf(uri, sizeof(uri), "j2534://%s?profile=obd2&poll=0x0C",
             FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    ASSERT_NE(set, nullptr);
    const uint16_t rpm = obd2_id_of(set, 0x0C);
    const uint16_t speed = obd2_id_of(set, 0x0D);
    EXPECT_EQ(ecuio_session_set_focus(session, &speed, 1),
              ECUIO_ERR_INVALID_ARGUMENT);
    ASSERT_EQ(ecuio_session_set_focus(session, &rpm, 1), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    EXPECT_EQ(ecuio_session_set_focus(session, &speed, 1),
              ECUIO_ERR_INVALID_ARGUMENT);

    wait_for_writes(get_write_count, 5, 200);
    for (unsigned long i = 0; i < 5; ++i) {
        expect_write(i, 0x01, 0x0C);
    }
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    EXPECT_EQ(ecuio_session_set_focus(session, &rpm, 1),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_session_destroy(session);
}

} // namespace

#endif
