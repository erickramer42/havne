// File/layer: tests/test_elm327_session_scan.cpp | GTest, HARNESS tier,
//             headless CI job (every platform)
// Testing: HARNESS: Elm327SessionTest (test_elm327)

#include "test_elm327_support.h"

namespace {

void scan_to_its_end(Session& s, const char* dids, ecuio_channel_support_t* sup,
                     int ms = 3000)
{
    ASSERT_EQ(s.create(uri(std::string("?profile=uds-generic&did=") + dids +
                           "&identify=0&diagnose=0")),
              ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for(
        [&] {
            return ecuio_session_get_channel_support(s.s, 0, sup) == ECUIO_OK &&
                   (sup->flags & ECUIO_SUPPORT_SCAN_COMPLETE) != 0;
        },
        ms))
        << "scan: " << sup->scan_done << " done of " << sup->scan_total;
}

} // namespace

TEST_F(Elm327SessionTest, NoDataGoesQuietWithoutAnEpisode)
{
    set_knobs([](fake_elm327::knobs& k) { k.no_data = true; });
    Session s;
    ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
    s.start();
    ASSERT_TRUE(
        wait_for([&] { return s.state() == ECUIO_ERR_VEHICLE_TIMEOUT; }, 5000));
    uint32_t episodes = 99;
    (void)s.state(&episodes);
    EXPECT_EQ(episodes, 0u);
    set_knobs([](fake_elm327::knobs& k) { k.no_data = false; });
    EXPECT_TRUE(wait_for([&] { return s.state() == ECUIO_OK; }, 3000));
}

TEST_F(Elm327SessionTest, AScannedDidTakesTheCountDigitUntilItsReplySpansFrames)
{
    {
        Session s;
        ecuio_channel_support_t sup{};
        ASSERT_NO_FATAL_FAILURE(scan_to_its_end(s, "F19E-F1A0", &sup));
        EXPECT_EQ(sup.scan_found, 1u);
        EXPECT_EQ(sup.scan_refused, 2u);
        EXPECT_EQ(sup.scan_done, 3u) << "nothing unanswered";
        ASSERT_TRUE(
            wait_for([&] { return s.cap.count("62 F1 A0") >= 2; }, 3000))
            << "found, then polled";
        Capture::Frame f{};
        ASSERT_TRUE(s.cap.find("62 F1 A0", &f));
        EXPECT_EQ(f.data.size(), 3u + fake_ecu::kLongDidLen);
        EXPECT_EQ(fake_count("22F19E1"), 1u);
        EXPECT_EQ(fake_count("22F19F1"), 1u);
        EXPECT_EQ(fake_count("22F1A01"), 1u) << "the digit once";
        EXPECT_GE(fake_count("22F1A0"), 3u)
            << "then none: the retry and the poll";
    }
    fake_elm327::installed fresh;
    set_knobs([](fake_elm327::knobs& k) {
        k.pending = true;
        k.pending_counted = true;
    });
    Session s;
    ecuio_channel_support_t sup{};
    ASSERT_NO_FATAL_FAILURE(scan_to_its_end(s, "1E1C-1E1D", &sup));
    EXPECT_EQ(sup.scan_found, 1u);
    EXPECT_EQ(sup.scan_refused, 1u);
    EXPECT_EQ(sup.scan_done, 2u) << "nothing unanswered";
    EXPECT_EQ(fake_count("221E1C1"), 1u);
    EXPECT_EQ(fake_count("221E1D1"), 1u);
    EXPECT_GE(fake_count("221E1C"), 2u);
    EXPECT_GE(fake_count("221E1D"), 2u);
    EXPECT_EQ(s.state(), ECUIO_OK);
}

TEST_F(Elm327SessionTest, ACutDidIsAskedAgainOnceTheEcuHasSentTheRest)
{
    const struct {
        int gap_ms;
        const char* dids;
        uint32_t refused;
        uint32_t asked; /* 22F1A0 at least, the digit's ask among them */
    } rows[] = {{8, "F19E-F1A0", 2, 1}, {15, "F19F-F1A0", 1, 2}};
    for (const auto& r : rows) {
        SCOPED_TRACE(r.gap_ms);
        fake_elm327::installed fresh;
        set_knobs([&](fake_elm327::knobs& k) { k.cut_gap_ms = r.gap_ms; });
        Session s;
        ecuio_channel_support_t sup{};
        ASSERT_NO_FATAL_FAILURE(scan_to_its_end(s, r.dids, &sup, 4000));
        EXPECT_EQ(sup.scan_found, 1u);
        EXPECT_EQ(sup.scan_refused, r.refused);
        EXPECT_EQ(sup.scan_done, r.refused + 1) << "nothing unanswered";
        EXPECT_EQ(fake_count("22F1A01"), 1u) << "the digit once";
        EXPECT_GE(fake_count("22F1A0"), r.asked)
            << "NO DATA once, then the answer";
        ASSERT_TRUE(
            wait_for([&] { return s.cap.count("62 F1 A0") >= 1; }, 3000));
        EXPECT_EQ(s.state(), ECUIO_OK);
    }
}

TEST_F(Elm327SessionTest, ScanFirstAsksTheRangeBeforeTheRotation)
{
    {
        SCOPED_TRACE("scan first asks the range before the rotation");
        fake_elm327::installed fresh_fake;
        Session s;
        ASSERT_EQ(s.create(uri("?profile=uds-generic&did=1E1C&did=1E00-1E07"
                               "&scan=first&identify=0&diagnose=0")),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        s.start();
        ecuio_channel_support_t sup{};
        ASSERT_TRUE(wait_for(
            [&] {
                return ecuio_session_get_channel_support(s.s, 0, &sup) ==
                           ECUIO_OK &&
                       (sup.flags & ECUIO_SUPPORT_SCAN_COMPLETE) != 0;
            },
            3000));
        ASSERT_TRUE(wait_for([&] { return fake_count("221E1C") >= 2; }, 3000));
        const std::vector<std::string> sent = fake_commands();
        size_t last_scan = 0;
        std::vector<size_t> polls;
        for (size_t i = 0; i < sent.size(); ++i) {
            if (sent[i].rfind("221E0", 0) == 0) {
                last_scan = i;
            } else if (sent[i].rfind("221E1C", 0) == 0) {
                polls.push_back(i);
            }
        }
        ASSERT_GE(polls.size(), 2u);
        EXPECT_LT(last_scan, polls[0]) << "the rotation waits for the scan";
        EXPECT_EQ(sup.scan_done, 8u);
    }
    {
        SCOPED_TRACE("scan first belongs to uds generic");
        fake_elm327::installed fresh_fake;
        Session s;
        EXPECT_EQ(s.create(uri("?scan=first")), ECUIO_ERR_BAD_URI);
        EXPECT_NE(strstr(ecuio_last_error_detail(), "uds-generic"), nullptr)
            << ecuio_last_error_detail();
        EXPECT_EQ(s.create(uri("?profile=uds-generic&did=1E1C&scan=fast")),
                  ECUIO_ERR_BAD_URI);
        EXPECT_NE(strstr(ecuio_last_error_detail(), "turns or first"), nullptr)
            << ecuio_last_error_detail();
    }
}

TEST_F(Elm327SessionTest, NothingLeftToAskGoesQuiet)
{
    Session s;
    ASSERT_EQ(s.create(uri("?profile=uds-generic&did=1E00-1E03&identify=0")),
              ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    ecuio_channel_support_t sup{};
    ASSERT_TRUE(wait_for(
        [&] {
            return ecuio_session_get_channel_support(s.s, 0, &sup) ==
                       ECUIO_OK &&
                   (sup.flags & ECUIO_SUPPORT_SCAN_COMPLETE) != 0;
        },
        3000));
    EXPECT_EQ(sup.scan_refused, 4u);
    const auto from = std::chrono::steady_clock::now();
    ASSERT_TRUE(
        wait_for([&] { return s.state() == ECUIO_ERR_VEHICLE_TIMEOUT; }, 4000));
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - from)
                          .count();
    EXPECT_GE(took, 700) << "ten idle reads of 100 ms";
    const uint32_t requests =
        on_fake<uint32_t>([](fake_elm327::adapter& a) { return a.requests; });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(
        on_fake<uint32_t>([](fake_elm327::adapter& a) { return a.requests; }),
        requests)
        << "nothing more is asked";
}

TEST_F(Elm327SessionTest, CanErrorIsRequestsFailingUntilTheBusAnswers)
{
    using knobs_fn = void (*)(fake_elm327::knobs&);
    const struct {
        const char* why;
        knobs_fn fail;
        knobs_fn clear;
    } rows[] = {
        {"CAN ERROR", [](fake_elm327::knobs& k) { k.can_error = true; },
         [](fake_elm327::knobs& k) { k.can_error = false; }},
        {"refused", [](fake_elm327::knobs& k) { k.refuse = "010C1"; },
         [](fake_elm327::knobs& k) { k.refuse = nullptr; }},
    };
    for (const auto& r : rows) {
        SCOPED_TRACE(r.why);
        fake_elm327::installed fresh;
        Session s;
        ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
        s.start();
        ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
        ASSERT_GE(fake_count("010C1"), 1u) << "the request as typed";
        set_knobs(r.fail);
        ASSERT_TRUE(wait_for(
            [&] { return s.state() == ECUIO_ERR_REQUEST_FAILED; }, 3000));
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        uint32_t episodes = 0;
        EXPECT_EQ(s.state(&episodes), ECUIO_ERR_REQUEST_FAILED);
        EXPECT_EQ(episodes, 1u) << "one episode, however many requests fail";
        set_knobs(r.clear);
        EXPECT_TRUE(wait_for([&] { return s.state() == ECUIO_OK; }, 8000));
        (void)s.state(&episodes);
        EXPECT_EQ(episodes, 1u);
    }
}

namespace {

uint32_t fake_resets()
{
    return on_fake<uint32_t>([](fake_elm327::adapter& a) { return a.resets; });
}

} // namespace

TEST_F(Elm327SessionTest, AResetInsideAReplyGetsItsSetupAgain)
{
    Session s;
    ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
    ASSERT_GE(fake_count("010C1"), 1u) << "the request as typed";
    set_knobs([](fake_elm327::knobs& k) { k.banner_in_reply = "010C1"; });
    ASSERT_TRUE(wait_for([] { return fake_resets() >= 2; }, 3000));
    const size_t before = s.cap.count("41 0C");
    EXPECT_TRUE(
        wait_for([&] { return s.cap.count("41 0C") > before + 2; }, 3000));
    uint32_t episodes = 99;
    EXPECT_EQ(s.state(&episodes), ECUIO_OK);
    EXPECT_EQ(episodes, 0u);
}

TEST_F(Elm327SessionTest, ARecoveryResumesAWalkThatTimedOut)
{
    set_knobs([](fake_elm327::knobs& k) { k.no_data = true; });
    Session s;
    ASSERT_EQ(s.create(uri("?identify=0&diagnose=0")), ECUIO_OK);
    s.start();
    ASSERT_TRUE(
        wait_for([&] { return s.state() == ECUIO_ERR_VEHICLE_TIMEOUT; }, 5000));
    ecuio_channel_support_t sup{};
    ASSERT_EQ(ecuio_session_get_channel_support(s.s, 0, &sup), ECUIO_OK);
    EXPECT_EQ(sup.flags & ECUIO_SUPPORT_COMPLETE, 0u);
    set_knobs([](fake_elm327::knobs& k) { k.no_data = false; });
    EXPECT_TRUE(wait_for(
        [&] {
            return ecuio_session_get_channel_support(s.s, 0, &sup) ==
                       ECUIO_OK &&
                   (sup.flags & ECUIO_SUPPORT_COMPLETE) != 0;
        },
        5000));
    EXPECT_GE(fake_count("0100"), 2u) << "01 00 asked again";
}

TEST_F(Elm327SessionTest, AResetWhoseSetupFailsIsAHardFailure)
{
    Session s;
    ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
    fake_elm327::with([](fake_elm327::adapter& a) {
        a.k.refuse = "ATH1";
        a.spontaneous_reset(fake_elm327::steady_us());
    });
    ASSERT_TRUE(wait_for(
        [&] { return s.state() == ECUIO_ERR_TRANSPORT_HARD_FAILURE; }, 3000));
    set_knobs([](fake_elm327::knobs& k) { k.refuse = nullptr; });
    ASSERT_TRUE(wait_for([&] { return s.state() == ECUIO_OK; }, 10000));
    uint32_t episodes = 0;
    (void)s.state(&episodes);
    EXPECT_EQ(episodes, 1u);
}

TEST_F(Elm327SessionTest, ASleepInsideAReplysWaitIsSaidInTheLog)
{
    const LogDir logs("sleep");
    {
        ecuio_elm327_test_add_slept(30000000);
        Session s;
        ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
        s.start();
        ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
        const ShortTimeouts timeouts(2000, 0);

        set_knobs([](fake_elm327::knobs& k) { k.silent = true; });
        ASSERT_TRUE(wait_for(
            [&] { return s.state() == ECUIO_ERR_TRANSPORT_HARD_FAILURE; },
            10000));
        set_knobs([](fake_elm327::knobs& k) { k.silent = false; });
        ASSERT_TRUE(wait_for([&] { return s.state() == ECUIO_OK; }, 15000));

        uint32_t seen = 0;
        fake_elm327::with([&](fake_elm327::adapter& a) {
            seen = a.requests;
            a.k.silent = true;
        });
        ASSERT_TRUE(wait_for(
            [&] {
                return on_fake<bool>(
                    [&](fake_elm327::adapter& a) { return a.requests > seen; });
            },
            5000));
        ecuio_elm327_test_add_slept(90400000);
        uint32_t episodes = 0;
        ASSERT_TRUE(wait_for(
            [&] {
                (void)s.state(&episodes);
                return episodes >= 2;
            },
            10000));
    }
    const std::string log = logs.only_log();
    EXPECT_NE(log.find("] no line and no prompt for 2 s ("), std::string::npos)
        << log;
    const size_t said = log.find("] the machine slept 90.4 s with ");
    ASSERT_NE(said, std::string::npos) << log;
    EXPECT_NE(log.find(" out: its reply is lost", said), std::string::npos)
        << log;
    EXPECT_EQ(log.find("the machine slept 30"), std::string::npos) << log;
    EXPECT_EQ(log.find("the machine slept 120"), std::string::npos) << log;
    EXPECT_EQ(log.find("no line and no prompt for 2 s (01", said),
              std::string::npos)
        << log;
}

static std::string log_of_a_sleep_in_a_wait(const char* name, uint64_t add_us,
                                            uint32_t limit_ms,
                                            void (*arm)(fake_elm327::knobs&),
                                            void (*end)(fake_elm327::knobs&))
{
    const LogDir logs(name);
    {
        Session s;
        EXPECT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
        s.start();
        EXPECT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
        const ShortTimeouts timeouts(limit_ms, 0);
        uint32_t seen = 0;
        fake_elm327::with([&](fake_elm327::adapter& a) {
            seen = a.requests;
            arm(a.k);
        });
        EXPECT_TRUE(wait_for(
            [&] {
                return on_fake<bool>(
                    [&](fake_elm327::adapter& a) { return a.requests > seen; });
            },
            5000));
        ecuio_elm327_test_add_slept(add_us);
        set_knobs(end);
        uint32_t episodes = 0;
        EXPECT_TRUE(wait_for(
            [&] {
                (void)s.state(&episodes);
                return episodes >= 1;
            },
            15000));
        set_knobs([](fake_elm327::knobs& k) { k = fake_elm327::knobs{}; });
    }
    return logs.only_log();
}

TEST_F(Elm327SessionTest, ASleepIsSaidFromASecondOfTheWait)
{
    using knobs_fn = void (*)(fake_elm327::knobs&);
    const knobs_fn silent = [](fake_elm327::knobs& k) { k.silent = true; };
    const knobs_fn none = [](fake_elm327::knobs&) {};
    struct Row {
        const char* name;
        uint64_t add_us;
        uint32_t limit_ms;
        knobs_fn arm;
        knobs_fn end;
        std::vector<const char*> said;
        std::vector<const char*> unsaid;
    };
    const Row rows[] = {
        {"sleep-under",
         900000,
         2000,
         silent,
         none,
         {"] no line and no prompt for 2 s ("},
         {"the machine slept"}},
        {"sleep-over",
         1200000,
         2000,
         silent,
         none,
         {"] the machine slept 1.2 s with "},
         {}},
        {"sleep-line",
         90400000,
         2000,
         [](fake_elm327::knobs& k) {
             k.no_prompt = true;
             k.reply_delay_ms = 1000;
         },
         none,
         {"] the machine slept 90.4 s with "},
         {"] no line and no prompt for 2 s (01"}},
        {"sleep-read",
         90400000,
         10000,
         silent,
         [](fake_elm327::knobs& k) { k.dropped = true; },
         {"] the machine slept 90.4 s with ",
          " out: the port failed on the wake"},
         {}},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.name);
        const std::string log = log_of_a_sleep_in_a_wait(
            r.name, r.add_us, r.limit_ms, r.arm, r.end);
        for (const char* words : r.said) {
            EXPECT_NE(log.find(words), std::string::npos) << words << '\n'
                                                          << log;
        }
        for (const char* words : r.unsaid) {
            EXPECT_EQ(log.find(words), std::string::npos) << words << '\n'
                                                          << log;
        }
    }
}

TEST_F(Elm327SessionTest, ListeningDeliversTheChannelsMessages)
{
    Session s;
    listen_on(s);
    on_bus(0x7E8, {0x41, 0x0C, 0x1A, 0xF8});
    on_bus(0x7E9, {0x41, 0x0D, 0x20}); /* the receive filter's to stop */
    on_bus(0x7E8, kVinReply);
    fake_elm327::with([](fake_elm327::adapter& a) {
        const int64_t now = fake_elm327::steady_us();
        a.monitor_line("7E8 FC: 30 00 00", now);
        a.monitor_line("7E8 03 41 0D 20 AA AA AA AA <DATA ERROR", now);
        a.monitor_line("7E9 03 41 0D 20 AA AA AA AA", now);
    });
    on_bus(0x7E8, {0x41, 0x05, 0x7B});
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 05") == 1; }, 3000));
    EXPECT_EQ(s.cap.count("41 0C 1A F8"), 1u);
    Capture::Frame vin{};
    ASSERT_TRUE(s.cap.find("49 02 01", &vin));
    EXPECT_EQ(vin.data, kVinReply);
    EXPECT_EQ(vin.id, 0x7E8u);
    EXPECT_EQ(vin.flags & ECUIO_FRAME_FLAG_OVERFLOW, 0u);
    EXPECT_NE(vin.flags & ECUIO_FRAME_FLAG_REASSEMBLED, 0u)
        << "core put the monitor's lines together as it does a reply's";
    EXPECT_EQ(s.cap.count("41 0D"), 0u);
    std::vector<std::string> commands = fake_commands();
    ASSERT_GE(commands.size(), 2u);
    EXPECT_EQ(commands[commands.size() - 2], "ATPPS");
    EXPECT_EQ(commands.back(), "ATMA");
    EXPECT_EQ(
        on_fake<uint32_t>([](fake_elm327::adapter& a) { return a.requests; }),
        0u)
        << "nothing is asked";
    EXPECT_EQ(s.state(), ECUIO_OK);
}
