
#include "goes_quiet.h"
#include "test_j2534_stream_support.h"
#include "test_paths.h"

#ifdef _WIN32

namespace {
ecuio_session_t* open_raw_obd2()
{
    char uri[700];
    snprintf(
        uri, sizeof(uri),
        "j2534://%s?profile=obd2&filter=0x7E8&probe=0&identify=0&diagnose=0",
        FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    EXPECT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    return session;
}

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

TEST_F(J2534AdoptionTest, AFocusAsksOnlyThePickedPids)
{
    ecuio_session_t* session = open_raw_obd2();
    ASSERT_NE(session, nullptr);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    ASSERT_NE(set, nullptr);
    const uint16_t ids[] = {obd2_id_of(set, 0x0C), obd2_id_of(set, 0x0D)};
    ASSERT_EQ(ecuio_session_set_focus(session, ids, 2), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    wait_for_writes(get_write_count, 16, 250);
    uint8_t last = 0;
    for (unsigned long i = 0; i < 16; ++i) {
        const Sent w = write_at(i);
        ASSERT_GE(w.len, 6u) << "write " << i;
        EXPECT_EQ(w.b[4], 0x01u) << "write " << i;
        EXPECT_TRUE(w.b[5] == 0x0C || w.b[5] == 0x0D)
            << "write " << i << " asks PID " << int(w.b[5]);
        EXPECT_NE(w.b[5], last) << "write " << i << " repeats a pick";
        last = w.b[5];
    }

    ASSERT_EQ(ecuio_session_set_focus(session, nullptr, 0), ECUIO_OK);
    fake_control::reset(fake_page());
    wait_for_writes(get_write_count, 16, 250);
    std::set<uint8_t> pids;
    for (unsigned long i = 0; i < 16; ++i) {
        const Sent w = write_at(i);
        ASSERT_GE(w.len, 6u) << "write " << i;
        EXPECT_EQ(w.b[4], 0x01u) << "write " << i;
        pids.insert(w.b[5]);
    }
    EXPECT_GT(pids.size(), 2u) << "the whole set is asked again";
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

TEST_F(J2534AdoptionTest, ASetPastARotationIsAskedOnlyItsPicks)
{
    using car_sized::id_of;
    using car_sized::kMost;
    KnobGuard module("ECUIO_FAKE_MODULE_DIDS", "7E8:1007=2A;7E9:1003=11");
    ASSERT_EQ(ecuio_profile_register("j2534-car", car_sized::set(), nullptr),
              ECUIO_OK);
    char uri[700];
    snprintf(uri, sizeof(uri),
             "j2534://%s?profile=j2534-car&identify=0&diagnose=0",
             FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK)
        << ecuio_last_error_detail();
    const auto state = [&] {
        int32_t last = -1;
        uint32_t episodes = 0;
        EXPECT_EQ(ecuio_session_get_error_state(session, &last, &episodes),
                  ECUIO_OK);
        return last;
    };
    const auto reaches = [&](int32_t want) {
        return state_reaches(session, want, 5000);
    };
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
    EXPECT_EQ(info.module_count, 2u);
    EXPECT_NE(info.flags & ECUIO_SESSION_INFO_REQUESTS, 0u);
    EXPECT_NE(info.flags & ECUIO_SESSION_INFO_PICK_ONLY, 0u);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    unsigned long written = 77;
    get_write_count(&written);
    EXPECT_EQ(written, 0u) << "nothing is asked before a pick";
    EXPECT_EQ(state(), ECUIO_OK)
        << "a session asking nothing isn't one an ECU doesn't answer";

    const uint16_t picks[] = {id_of(kMost + 3), id_of(7)};
    ASSERT_EQ(ecuio_session_set_focus(session, picks, 2), ECUIO_OK)
        << ecuio_last_error_detail();
    wait_for_writes(get_write_count, 8, 250);
    bool engine = false;
    bool other = false;
    for (unsigned long i = 0; i < 8; ++i) {
        const Sent w = write_at(i);
        ASSERT_EQ(w.len, 7u) << "write " << i;
        const unsigned char to_engine[7] = {0, 0, 0x07, 0xE0, 0x22, 0x10, 0x07};
        const unsigned char to_other[7] = {0, 0, 0x07, 0xE1, 0x22, 0x10, 0x03};
        const bool a = memcmp(w.b, to_engine, 7) == 0;
        const bool b = memcmp(w.b, to_other, 7) == 0;
        EXPECT_TRUE(a || b) << "write " << i << " asks " << int(w.b[5])
                            << int(w.b[6]) << " of " << int(w.b[3]);
        engine = engine || a;
        other = other || b;
    }
    EXPECT_TRUE(engine && other) << "each module's pick";
    EXPECT_EQ(state(), ECUIO_OK);

    const uint16_t refused = id_of(9);
    ASSERT_EQ(ecuio_session_set_focus(session, &refused, 1), ECUIO_OK);
    ASSERT_TRUE(reaches(ECUIO_ERR_VEHICLE_TIMEOUT))
        << "picks that were all dropped still time out";
    ASSERT_EQ(ecuio_session_set_focus(session, nullptr, 0), ECUIO_OK);
    ASSERT_TRUE(reaches(ECUIO_OK)) << "nothing asked: nothing fails to answer";

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    EXPECT_EQ(ecuio_profile_unregister("j2534-car"), ECUIO_OK);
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
        while (!settled()) {
            ASSERT_EQ(state(), want) << ended;
            ASSERT_LT(std::chrono::steady_clock::now(), by)
                << "identification and diagnostics never settled";
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    bool settled() const
    {
        for (uint32_t c = 0; c < 2; ++c) {
            ecuio_channel_identity_t id{};
            ecuio_channel_diagnostics_t diag{};
            ecuio_channel_support_t sup{};
            if (ecuio_session_get_channel_support(s, c, &sup) == ECUIO_OK &&
                (sup.flags & ECUIO_SUPPORT_CLOSED) != 0) {
                continue; /* no answer to the start's probe, nothing picked */
            }
            if (ecuio_session_get_channel_identity(s, c, &id) != ECUIO_OK ||
                ecuio_session_get_channel_diagnostics(s, c, &diag) !=
                    ECUIO_OK ||
                (id.flags & ECUIO_IDENTITY_COMPLETE) == 0 ||
                (diag.flags & ECUIO_DIAG_COMPLETE) == 0) {
                return false;
            }
        }
        return true;
    }
};

struct CheckEvery {
    explicit CheckEvery(int64_t ms)
    {
        ecuio_set_unpicked_check_ms(static_cast<uint32_t>(ms));
    }
    ~CheckEvery() { ecuio_set_unpicked_check_ms(0); }
    CheckEvery(const CheckEvery&) = delete;
    CheckEvery& operator=(const CheckEvery&) = delete;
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
                   (id.flags & ECUIO_IDENTITY_VIN) != 0 && car.settled();
        },
        10000))
        << "the identification was never read";
    EXPECT_TRUE(goes_quiet(writes_now, kCheckMs * 3 / 2, 10000))
        << "with the link OK nothing is asked";
    uint32_t episodes = 0;
    EXPECT_EQ(car.state(&episodes), ECUIO_OK);
    EXPECT_EQ(episodes, 0u) << "a vehicle not responding is no episode";
}

TEST_F(J2534AdoptionTest, AFocusOnBoostAsksItsInputsAndComputesIt)
{
    ecuio_session_t* session = open_raw_obd2();
    ASSERT_NE(session, nullptr);
    const uint16_t boost = ECUIO_OBD2_SIG_BOOST_ID;
    ASSERT_EQ(ecuio_session_set_focus(session, &boost, 1), ECUIO_OK)
        << ecuio_last_error_detail();
    struct Seen {
        std::atomic<int> boosts{0};
        std::atomic<double> last{0.0};
    } seen;
    ASSERT_EQ(ecuio_register_values_callback(
                  session,
                  [](const ecuio_value_batch_t* b, void* user_data) {
                      auto* n = static_cast<Seen*>(user_data);
                      for (uint32_t i = 0; i < b->count; ++i) {
                          if (b->values[i].signal_id == ECUIO_OBD2_SIG_BOOST_ID) {
                              n->last.store(b->values[i].value);
                              ++n->boosts;
                          }
                      }
                  },
                  &seen),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    wait_for_writes(get_write_count, 16, 250);
    for (unsigned long i = 1; i < 16; ++i) {
        const Sent w = write_at(i);
        ASSERT_GE(w.len, 6u) << "write " << i;
        EXPECT_EQ(w.b[4], 0x01u) << "write " << i;
        EXPECT_TRUE(w.b[5] == 0x0B || w.b[5] == 0x33)
            << "write " << i << " asks PID " << int(w.b[5]);
    }
    wait_for([&] { return seen.boosts.load() != 0; }, 10000);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    ASSERT_GT(seen.boosts.load(), 0) << "Boost computed";
    EXPECT_EQ(seen.last.load(), 35.0 - 101.0);
}

TEST_F(J2534AdoptionTest, AMinimumTimeSpacesTheFocusSweeps)
{
    ecuio_session_t* session = open_raw_obd2();
    ASSERT_NE(session, nullptr);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    ASSERT_NE(set, nullptr);
    const uint16_t ids[] = {obd2_id_of(set, 0x0C), obd2_id_of(set, 0x0D)};
    ASSERT_EQ(ecuio_session_set_focus_with(session, ids, 2, 200, 0), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    const unsigned long want = 12;
    wait_for_writes(get_write_count, want, 500);
    unsigned long written = 0;
    get_write_count(&written);
    ASSERT_GE(written, want);
    std::vector<int64_t> sweeps;
    std::vector<int64_t> within;
    for (uint32_t i = 0; i + 2 < want; i += 2) {
        fake_control::Write a{};
        fake_control::Write b{};
        fake_control::Write c{};
        fake_control::recorded_write(fake_page(), i, &a);
        fake_control::recorded_write(fake_page(), i + 1, &b);
        fake_control::recorded_write(fake_page(), i + 2, &c);
        sweeps.push_back(static_cast<int64_t>(c.us - a.us));
        within.push_back(static_cast<int64_t>(b.us - a.us));
    }
    std::sort(sweeps.begin(), sweeps.end());
    std::sort(within.begin(), within.end());
    EXPECT_GE(sweeps[sweeps.size() / 2], 190000)
        << "sweeps came faster than the minimum";
    EXPECT_LT(within[within.size() / 2], 100000)
        << "a sweep's requests were spread over the gap";
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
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

#endif // _WIN32
