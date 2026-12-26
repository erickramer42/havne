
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
        uint32_t asked;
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

TEST_F(Elm327SessionTest, AnAnsweredReAskClosesTheCutDidsHold)
{
    const LogDir logs("elm327-cut-did-closed");
    set_knobs([](fake_elm327::knobs& k) { k.cut_gap_ms = 8; });
    const auto held_again = [&] {
        const std::string text = logs.only_log();
        size_t n = 0;
        for (size_t at = text.find("NO DATA after a cut reply");
             at != std::string::npos;
             at = text.find("NO DATA after a cut reply", at + 1)) {
            ++n;
        }
        return n;
    };
    size_t before = 0;
    {
        Session s;
        ecuio_channel_support_t sup{};
        ASSERT_NO_FATAL_FAILURE(scan_to_its_end(s, "F19F-F1A0", &sup, 4000));
        ASSERT_TRUE(
            wait_for([&] { return s.cap.count("62 F1 A0") >= 1; }, 3000));
        before = held_again();
        const uint32_t asked = fake_count("22F1A0");
        set_knobs([](fake_elm327::knobs& k) { k.no_data_on = "22F1A0"; });
        ASSERT_TRUE(
            wait_for([&] { return fake_count("22F1A0") >= asked + 3; }, 5000));
    }
    EXPECT_EQ(held_again(), before)
        << "a NO DATA after the answer is the ECU's, not a cut's rest";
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

TEST_F(Elm327SessionTest, ABannerCutShortAfterAReplyGetsItsSetupAgain)
{
    Session s;
    ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
    const uint32_t before = fake_resets();
    set_knobs([](fake_elm327::knobs& k) { k.banner_cut_after = "010C"; });
    ASSERT_TRUE(wait_for([&] { return fake_resets() > before; }, 3000))
        << "a banner with no line end yet was dropped";
    const size_t heard = s.cap.count("41 0C");
    EXPECT_TRUE(
        wait_for([&] { return s.cap.count("41 0C") > heard + 2; }, 3000));
    uint32_t episodes = 99;
    EXPECT_EQ(s.state(&episodes), ECUIO_OK);
    EXPECT_EQ(episodes, 0u);
}

TEST_F(Elm327SessionTest, BufferFullInAReplyFlagsTheNextFrame)
{
    Session s;
    ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
    {
        std::lock_guard<std::mutex> g(s.cap.m);
        for (const Capture::Frame& f : s.cap.frames) {
            ASSERT_EQ(f.flags & ECUIO_FRAME_FLAG_OVERFLOW, 0u);
        }
    }
    set_knobs([](fake_elm327::knobs& k) { k.buffer_full_on = "010C"; });
    EXPECT_TRUE(wait_for(
        [&] {
            std::lock_guard<std::mutex> g(s.cap.m);
            for (const Capture::Frame& f : s.cap.frames) {
                if ((f.flags & ECUIO_FRAME_FLAG_OVERFLOW) != 0) {
                    return true;
                }
            }
            return false;
        },
        3000));
}

TEST_F(Elm327SessionTest, LinesThatNeverGoQuietEndTheReplyAtItsTotalBound)
{
    const LogDir logs("elm327-chatter");
    {
        Session s;
        ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
        s.start();
        ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
        const ShortTimeouts timeouts(200, 0);
        set_knobs([](fake_elm327::knobs& k) { k.chatter_on = "010C"; });
        ASSERT_TRUE(wait_for(
            [] {
                return on_fake<bool>(
                    [](fake_elm327::adapter& a) { return a.k.chatter_on == nullptr; });
            },
            3000));
        std::this_thread::sleep_for(std::chrono::milliseconds(1800));
    }
    const std::string log = logs.only_log();
    EXPECT_NE(log.find("no prompt for 1200 ms in all, lines still coming"),
              std::string::npos)
        << log;
}

TEST_F(Elm327SessionTest, PendingRepliesKeepAReplyOpenPastTheTotalBound)
{
    const LogDir logs("elm327-pending-long");
    {
        Session s;
        ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
        s.start();
        ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
        const ShortTimeouts timeouts(200, 0);
        set_knobs([](fake_elm327::knobs& k) {
            k.pending = true;
            k.pending_count = 120;
            k.pending_gap_ms = 20;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(2600));
    }
    const std::string log = logs.only_log();
    EXPECT_EQ(log.find("lines still coming"), std::string::npos) << log;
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
