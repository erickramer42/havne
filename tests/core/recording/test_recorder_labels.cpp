#include "../test_condition_recording_support.h"
#include "../core_test_support.h"

#include <thread>

#include "../../../core/src/request/request_setup.h"
#include "../../../core/src/signal/signal_labels.h"

namespace {
uint16_t id_of(const ecuio_session_t* s, const char* name)
{
    const ecuio_signal_set_t* set =
        ecuio_session_signal_set(const_cast<ecuio_session_t*>(s));
    for (uint32_t i = 0; i < set->count; ++i) {
        if (std::strcmp(set->defs[i].name, name) == 0) {
            return set->defs[i].id;
        }
    }
    ADD_FAILURE() << name;
    return 0;
}

std::string label_of(const ecuio_session_t* s, const char* name)
{
    char buf[32] = "";
    uint32_t length = 99;
    EXPECT_EQ(ecuio_session_get_signal_label(s, id_of(s, name), buf,
                                             sizeof buf, &length),
              ECUIO_OK);
    EXPECT_EQ(length, std::strlen(buf));
    return buf;
}

struct Judged {
    ecuio_request_engine e;
    uint32_t published = 0;

    Judged() { EXPECT_TRUE(ecuio_engine_init(&e, 1)); }
    void set(ecuio_session_t* s, uint8_t layout, uint8_t mask)
    {
        e.chans[0].label_layout = layout;
        e.chans[0].label_mask = mask;
        ++e.chans[0].generation;
        ecuio_publish_support(s, e, 0, s->module_rx[0], published);
    }
};

std::string joined(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& l : lines) {
        out += l + "|";
    }
    return out;
}

int count_of(const std::vector<std::string>& lines, const std::string& want)
{
    const std::string tail = "  " + want;
    return static_cast<int>(std::count_if(
        lines.begin(), lines.end(), [&](const std::string& l) {
            return l.size() >= tail.size() &&
                   l.compare(l.size() - tail.size(), tail.size(), tail) == 0;
        }));
}
}

TEST(SignalLabelSessionTest, TheCarsOwnAnswerNamesItsSensorsAndNothingElse)
{
    Session s("mock://x?profile=obd2");
    EXPECT_EQ(label_of(s.s, "O2 S1 Voltage"), "O2 S1 Voltage")
        << "a car that answers neither PID keeps the static names";
    Judged j;
    j.set(s.s, ECUIO_LABEL_PID1D, 0xFF);
    const char* const banks[8] = {"B1S1", "B1S2", "B2S1", "B2S2",
                                  "B3S1", "B3S2", "B4S1", "B4S2"};
    for (uint32_t i = 0; i < 8; ++i) {
        const std::string n = std::to_string(i + 1);
        EXPECT_EQ(label_of(s.s, ("O2 S" + n + " Voltage").c_str()),
                  std::string("O2 ") + banks[i] + " Voltage");
        EXPECT_EQ(label_of(s.s, ("O2 S" + n + " Lambda (V)").c_str()),
                  std::string("O2 ") + banks[i] + " Lambda (V)");
    }
    EXPECT_EQ(label_of(s.s, "RPM"), "RPM") << "any other signal, its name";
}

TEST(SignalLabelSessionTest, AFilterThatPutsEveryDefOnOneChannelStillLabels)
{
    Session s("mock://x?profile=obd2");
    s.s->module_rx[0] = 0x7E9;
    Judged j;
    j.set(s.s, ECUIO_LABEL_PID1D, 0x0F);
    EXPECT_EQ(label_of(s.s, "O2 S4 Voltage"), "O2 B2S2 Voltage");
}

TEST(SignalLabelSessionTest, PidOneDWithoutABankRulesOutItsTrims)
{
    Session s("mock://x?profile=obd2");
    const auto gone = [&] {
        std::vector<std::string> names;
        const ecuio_signal_set_t* set = ecuio_session_signal_set(s.s);
        for (const uint16_t id : core_test::unsupported_ids(s.s)) {
            for (uint32_t i = 0; i < set->count; ++i) {
                if (set->defs[i].id == id &&
                    (std::strstr(set->defs[i].name, "Fuel Trim B3") != nullptr ||
                     std::strstr(set->defs[i].name, "Fuel Trim B4") != nullptr)) {
                    names.push_back(set->defs[i].name);
                }
            }
        }
        return joined(names);
    };
    Judged j;
    j.set(s.s, ECUIO_LABEL_NONE, 0);
    EXPECT_EQ(gone(), "") << "a car that answers neither PID, or both";
    j.set(s.s, ECUIO_LABEL_PID1D, 0x0F);
    EXPECT_EQ(gone(), "Short Term Fuel Trim B3|Long Term Fuel Trim B3|"
                      "Short Term Fuel Trim B4|Long Term Fuel Trim B4|");
    j.set(s.s, ECUIO_LABEL_PID1D, 0x2F);
    EXPECT_EQ(gone(), "Short Term Fuel Trim B4|Long Term Fuel Trim B4|")
        << "one sensor of bank 3 is a bank 3";
    j.set(s.s, ECUIO_LABEL_PID1D, 0x4F);
    EXPECT_EQ(gone(), "Short Term Fuel Trim B3|Long Term Fuel Trim B3|");
    j.set(s.s, ECUIO_LABEL_PID13, 0x0F);
    EXPECT_EQ(gone(), "") << "PID 13 names two banks and judges no other";
}

TEST(SignalLabelSessionTest, BadArgumentsAnswerByStatus)
{
    Session s("mock://x?profile=obd2");
    char buf[32];
    uint32_t length = 0;
    const uint16_t id = id_of(s.s, "O2 S1 Voltage");
    EXPECT_EQ(ecuio_session_get_signal_label(nullptr, id, buf, sizeof buf,
                                             &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, id, buf, sizeof buf,
                                             nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, id, nullptr, 8, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, 0xFFFF, buf, sizeof buf,
                                             &length),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, id, buf, 8, &length),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a buffer too small for the text";
    ASSERT_EQ(ecuio_session_get_signal_label(s.s, id, nullptr, 0, &length),
              ECUIO_OK);
    EXPECT_EQ(length, std::strlen("O2 S1 Voltage"));
    length = 0;
    ASSERT_EQ(ecuio_session_get_signal_label(s.s, id, buf, 0, &length),
              ECUIO_OK)
        << "a buffer with no room asks the length too";
    EXPECT_EQ(length, std::strlen("O2 S1 Voltage"));
}

TEST(SignalLabelSessionTest, ARecorderAttachedLaterSaysWhatTheSessionHadJudged)
{
    Root root;
    Session s("mock://x?profile=obd2");
    Judged j;
    j.set(s.s, ECUIO_LABEL_PID1D, 0xFF);
    ecuio_recorder_t* r = open_recorder(root);
    ASSERT_NE(r, nullptr);
    const fs::path folder = folder_of(r);
    ASSERT_EQ(ecuio_session_record(s.s, r), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_recorder_close(r, "done"), ECUIO_OK);
    const std::vector<std::string> named = kind_lines(folder, "named");
    EXPECT_EQ(count_of(named, "O2 B1S1 Voltage"), 1) << joined(named);
    EXPECT_EQ(count_of(named, "O2 B4S2 Short Term Trim"), 1) << joined(named);

    ecuio_recording_t* rec = nullptr;
    ASSERT_EQ(ecuio_recording_open(folder.string().c_str(), nullptr, nullptr,
                                   &rec),
              ECUIO_OK)
        << "a reader skips the kind it doesn't know: "
        << ecuio_last_error_detail();
    ecuio_recording_info_t info{};
    ASSERT_EQ(ecuio_recording_get_info(rec, &info), ECUIO_OK);
    EXPECT_GE(info.signal_count, 1u);
    ecuio_recording_close(rec);
}

TEST(SignalLabelSessionTest, ALabelThatMovesIsRecordedWhenItMoves)
{
    Recorded m("");
    ASSERT_NE(m.recorder, nullptr);
    m.record();
    Judged j;
    j.set(m.session.s, ECUIO_LABEL_PID13, 0x0F);
    j.set(m.session.s, ECUIO_LABEL_PID13, 0x0F);
    j.set(m.session.s, ECUIO_LABEL_NONE, 0);
    m.close();
    const std::vector<std::string> named = kind_lines(m.folder, "named");
    EXPECT_EQ(count_of(named, "O2 B1S1 Voltage"), 1)
        << "judged once, the same answer again says nothing: " << joined(named);
    EXPECT_EQ(count_of(named, "O2 S1 Voltage"), 1)
        << "back to the static name: " << joined(named);
    EXPECT_EQ(label_of(m.session.s, "O2 S1 Voltage"), "O2 S1 Voltage");
}

TEST(SignalLabelSessionTest, AnAttachShortOfMemoryLeavesTheRecorderForTheNextTry)
{
    Session s("mock://x?profile=obd2");
    Judged j;
    j.set(s.s, ECUIO_LABEL_PID1D, 0xFF);
    Root root;
    ecuio_recorder_t* r = open_recorder(root);
    ASSERT_NE(r, nullptr);
    const unsigned long before = news_on_this_thread();
    ASSERT_EQ(ecuio_session_record(s.s, r), ECUIO_OK)
        << ecuio_last_error_detail();
    const unsigned long news = news_on_this_thread() - before;
    ASSERT_EQ(ecuio_recorder_close(r, "counted"), ECUIO_OK);
    ASSERT_GT(news, 3u);
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        r = open_recorder(root);
        ASSERT_NE(r, nullptr);
        const fs::path folder = folder_of(r);
        bool threw = false;
        ecuio_status_t rc = ECUIO_OK;
        fail_new_on_this_thread(n);
        try {
            rc = ecuio_session_record(s.s, r);
        } catch (...) {
            threw = true;
        }
        fail_new_on_this_thread(0);
        ASSERT_FALSE(threw) << "the attach threw at allocation " << n;
        if (rc != ECUIO_OK) {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(ecuio_session_record(s.s, r), ECUIO_OK)
                << "at " << n << ": " << ecuio_last_error_detail();
        }
        ASSERT_EQ(ecuio_recorder_close(r, "the test's turn"), ECUIO_OK);
        const std::vector<std::string> named = kind_lines(folder, "named");
        EXPECT_EQ(count_of(named, "O2 B1S1 Voltage"), 1)
            << "at " << n << ": " << joined(named);
    }
    EXPECT_GT(refused, 0u);
}

namespace {
struct LateJudgment {
    ecuio_session_t* session = nullptr;
    Judged* judged = nullptr;
    std::thread publisher;

    static void run(void* user)
    {
        LateJudgment* l = static_cast<LateJudgment*>(user);
        l->publisher = std::thread(
            [l] { l->judged->set(l->session, ECUIO_LABEL_PID1D, 0x0F); });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
};
}

TEST(SignalLabelSessionTest, AJudgmentBetweenTheAttachsReadAndItsStoreIsRecorded)
{
    Recorded m("");
    ASSERT_NE(m.recorder, nullptr);
    Judged j;
    j.set(m.session.s, ECUIO_LABEL_PID1D, 0xFF);
    LateJudgment late;
    late.session = m.session.s;
    late.judged = &j;
    ecuio_session_test_after_label_read(&LateJudgment::run, &late);
    m.record();
    ecuio_session_test_after_label_read(nullptr, nullptr);
    late.publisher.join();
    m.close();
    const std::vector<std::string> named = kind_lines(m.folder, "named");
    EXPECT_EQ(count_of(named, "O2 B4S2 Voltage"), 1) << joined(named);
    EXPECT_EQ(count_of(named, "O2 S8 Voltage"), 1)
        << "the judgment that landed in the window: " << joined(named);
}

TEST(SignalLabelSessionTest, AReplayShowsTheLabelItsRecordingNamedAtThatTime)
{
    Root root;
    fs::create_directories(root.path);
    std::string key;
    {
        Session probe("mock://x?profile=obd2");
        const ecuio_signal_set_t* set = ecuio_session_signal_set(probe.s);
        std::vector<ecuio_signal_key_t> keys(set->count);
        uint32_t count = 0;
        ASSERT_EQ(ecuio_signal_set_keys(set, nullptr, keys.data(), set->count,
                                        &count),
                  ECUIO_OK);
        for (uint32_t i = 0; i < count; ++i) {
            if (std::strcmp(set->defs[i].name, "O2 S1 Voltage") == 0) {
                key = keys[i].text;
            }
        }
    }
    ASSERT_FALSE(key.empty());
    std::string frames = "host_us,timestamp_us,id,flags,data\n";
    for (int i = 0; i < 4; ++i) {
        const std::string t = std::to_string(100000 * i);
        frames += t + "," + t + ",0x7E8,0x0,41 0C 1F 40\n";
    }
    std::ofstream(root.path / "frames.csv", std::ios::binary) << frames;
    std::ofstream(root.path / "events.log", std::ios::binary)
        << "ecuio session recording, format 4\n\n"
        << "10:00:00.000  +0.000  note  start\n"
        << "10:00:00.150  +0.150  named  " << key << "  O2 B1S1 Voltage\n";
    const std::string uri = "replay://" + (root.path / "frames.csv").generic_u8string() +
                            "?profile=obd2&speed=max";
    Session s(uri.c_str());
    EXPECT_EQ(label_of(s.s, "O2 S1 Voltage"), "O2 S1 Voltage");
    ASSERT_EQ(ecuio_session_start(s.s), ECUIO_OK);
    const auto give_up =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (label_of(s.s, "O2 S1 Voltage") != "O2 B1S1 Voltage" &&
           std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_EQ(label_of(s.s, "O2 S1 Voltage"), "O2 B1S1 Voltage");
    EXPECT_EQ(label_of(s.s, "O2 S2 Voltage"), "O2 S2 Voltage");
}

TEST(SignalLabelSessionTest, AReplayedLabelWaitsForTheRowItPrecedesAtASlowSpeed)
{
    Root root;
    fs::create_directories(root.path);
    std::string key;
    {
        Session probe("mock://x?profile=obd2");
        const ecuio_signal_set_t* set = ecuio_session_signal_set(probe.s);
        std::vector<ecuio_signal_key_t> keys(set->count);
        uint32_t count = 0;
        ASSERT_EQ(ecuio_signal_set_keys(set, nullptr, keys.data(), set->count,
                                        &count),
                  ECUIO_OK);
        for (uint32_t i = 0; i < count; ++i) {
            if (std::strcmp(set->defs[i].name, "O2 S1 Voltage") == 0) {
                key = keys[i].text;
            }
        }
    }
    ASSERT_FALSE(key.empty());
    std::ofstream(root.path / "frames.csv", std::ios::binary)
        << "host_us,timestamp_us,id,flags,data\n"
        << "0,0,0x7E8,0x0,41 0C 1F 40\n"
        << "1500000,1500000,0x7E8,0x0,41 0C 1F 40\n";
    std::ofstream(root.path / "events.log", std::ios::binary)
        << "ecuio session recording, format 4\n\n"
        << "10:00:00.000  +0.000  note  start\n"
        << "10:00:01.400  +1.400  named  " << key << "  O2 B1S1 Voltage\n";
    const std::string uri = "replay://" + (root.path / "frames.csv").generic_u8string() +
                            "?profile=obd2&speed=1";
    Session s(uri.c_str());
    ASSERT_EQ(ecuio_session_start(s.s), ECUIO_OK);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_EQ(label_of(s.s, "O2 S1 Voltage"), "O2 S1 Voltage")
        << "the label showed before the row after it was due";
    const auto give_up =
        std::chrono::steady_clock::now() + std::chrono::seconds(6);
    while (label_of(s.s, "O2 S1 Voltage") != "O2 B1S1 Voltage" &&
           std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_EQ(label_of(s.s, "O2 S1 Voltage"), "O2 B1S1 Voltage");
}

TEST(SignalLabelSessionTest, ALoopedReplayShowsTheDefaultLabelAgainEachPass)
{
    Root root;
    fs::create_directories(root.path);
    std::string key;
    {
        Session probe("mock://x?profile=obd2");
        const ecuio_signal_set_t* set = ecuio_session_signal_set(probe.s);
        std::vector<ecuio_signal_key_t> keys(set->count);
        uint32_t count = 0;
        ASSERT_EQ(ecuio_signal_set_keys(set, nullptr, keys.data(), set->count,
                                        &count),
                  ECUIO_OK);
        for (uint32_t i = 0; i < count; ++i) {
            if (std::strcmp(set->defs[i].name, "O2 S1 Voltage") == 0) {
                key = keys[i].text;
            }
        }
    }
    ASSERT_FALSE(key.empty());
    std::ofstream(root.path / "frames.csv", std::ios::binary)
        << "host_us,timestamp_us,id,flags,data\n"
        << "0,0,0x7E8,0x0,41 0C 1F 40\n"
        << "1000000,1000000,0x7E8,0x0,41 0C 1F 40\n"
        << "2000000,2000000,0x7E8,0x0,41 0C 1F 40\n";
    std::ofstream(root.path / "events.log", std::ios::binary)
        << "ecuio session recording, format 4\n\n"
        << "10:00:00.000  +0.000  note  start\n"
        << "10:00:00.900  +0.900  named  " << key << "  O2 B1S1 Voltage\n";
    const std::string uri = "replay://" + (root.path / "frames.csv").generic_u8string() +
                            "?profile=obd2&speed=1&loop=1";
    Session s(uri.c_str());
    ASSERT_EQ(ecuio_session_start(s.s), ECUIO_OK);
    const auto give_up =
        std::chrono::steady_clock::now() + std::chrono::seconds(12);
    while (label_of(s.s, "O2 S1 Voltage") != "O2 B1S1 Voltage" &&
           std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_EQ(label_of(s.s, "O2 S1 Voltage"), "O2 B1S1 Voltage");
    while (label_of(s.s, "O2 S1 Voltage") != "O2 S1 Voltage" &&
           std::chrono::steady_clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(label_of(s.s, "O2 S1 Voltage"), "O2 S1 Voltage")
        << "the second pass kept the first pass's label";
}
