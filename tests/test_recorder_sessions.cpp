#include "test_condition_recording_support.h"

#include "car_sized_set.h"

#include "../core/src/request_setup.h"

#include <ecuio/plugin.h>

#include <cstdio>

namespace {

struct SessionsRecorded {
    struct Profile {
        Profile()
        {
            EXPECT_EQ(ecuio_profile_register("recorder-sessions-car",
                                             car_sized::set(), nullptr),
                      ECUIO_OK);
        }
        ~Profile()
        {
            EXPECT_EQ(ecuio_profile_unregister("recorder-sessions-car"),
                      ECUIO_OK);
        }
    } profile;
    Root root;
    Session session{"mock://x?profile=recorder-sessions-car"};
    ecuio_recorder_t* recorder = nullptr;
    fs::path folder;
    ecuio_request_engine e;
    uint32_t published[2] = {};

    explicit SessionsRecorded(uint32_t ring_bytes = 0)
    {
        EXPECT_TRUE(ecuio_engine_init(&e, 2));
        recorder = open_recorder(root, ring_bytes);
        if (recorder != nullptr) {
            folder = folder_of(recorder);
            EXPECT_EQ(ecuio_session_record(session.s, recorder), ECUIO_OK)
                << ecuio_last_error_detail();
        }
    }
    void at(uint32_t c, uint8_t state, uint8_t nrc = 0, uint16_t lost = 0)
    {
        ecuio_engine_channel& ch = e.chans[c];
        const bool asked = state != ECUIO_SESSION_STATE_NOT_ASKED;
        ch.session_asked = asked ? uint8_t{ECUIO_SESSION_EXTENDED} : uint8_t{0};
        ch.session_source = asked ? uint8_t{ECUIO_SESSION_SOURCE_URI}
                                  : uint8_t{ECUIO_SESSION_SOURCE_NONE};
        ch.session_step = state;
        ch.session_nrc = nrc;
        ch.session_lost = lost;
        ++ch.generation;
        ecuio_publish_support(session.s, e, c, session.s->module_rx[c],
                              published[c]);
    }
    void drained() const
    {
        const uint64_t from = ecuio_recorder_test_wakes(recorder);
        const auto give_up =
            std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (ecuio_recorder_test_wakes(recorder) < from + 2) {
            if (std::chrono::steady_clock::now() >= give_up) {
                ADD_FAILURE() << "the writer never woke twice";
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    void close()
    {
        if (recorder != nullptr) {
            EXPECT_EQ(ecuio_recorder_close(recorder, "done"), ECUIO_OK);
            recorder = nullptr;
        }
    }
    ~SessionsRecorded() { close(); }
    SessionsRecorded(const SessionsRecorded&) = delete;
    SessionsRecorded& operator=(const SessionsRecorded&) = delete;
};

std::vector<std::string> header_sessions(const fs::path& folder)
{
    std::vector<std::string> out;
    for (const std::string& l : lines_of(folder / "events.log")) {
        if (l.rfind("session  ", 0) == 0) {
            out.push_back(l);
        }
    }
    return out;
}

} // namespace

TEST(RecorderSessionTest, EachChangeIsOneTimedLine)
{
    SessionsRecorded m;
    ASSERT_NE(m.recorder, nullptr);
    m.at(1, ECUIO_SESSION_STATE_ENTERING);
    m.at(1, ECUIO_SESSION_STATE_ENTERED);
    m.at(1, ECUIO_SESSION_STATE_ENTERED);
    m.at(1, ECUIO_SESSION_STATE_ENTERING, 0, 1);
    m.at(1, ECUIO_SESSION_STATE_ENTERED, 0, 1);
    m.at(1, ECUIO_SESSION_STATE_ENTERED, 0, 2);
    m.at(0, ECUIO_SESSION_STATE_REFUSED, 0x22);
    m.at(1, ECUIO_SESSION_STATE_UNANSWERED, 0, 2);
    m.at(1, ECUIO_SESSION_STATE_ABANDONED, 0x7F, 2);
    m.at(0, ECUIO_SESSION_STATE_NOT_ASKED);
    m.close();
    EXPECT_EQ(
        kind_lines(m.folder, "session"),
        (std::vector<std::string>{
            "0x7E9,entering", "0x7E9,entered", "0x7E9,lost", "0x7E9,entering",
            "0x7E9,entered", "0x7E9,lost", "0x7E9,entered", "0x7E8,refused,22",
            "0x7E9,unanswered", "0x7E9,abandoned,7F", "0x7E8,left"}));
}

TEST(RecorderSessionTest, ASessionAskingNoneWritesNoLine)
{
    SessionsRecorded m;
    ASSERT_NE(m.recorder, nullptr);
    m.at(0, ECUIO_SESSION_STATE_NOT_ASKED);
    m.at(1, ECUIO_SESSION_STATE_NOT_ASKED);
    m.close();
    EXPECT_TRUE(kind_lines(m.folder, "session").empty());
    EXPECT_TRUE(header_sessions(m.folder).empty());
}

TEST(RecorderSessionTest, AFullRingCarriesEachModulesLatestState)
{
    SessionsRecorded m(4096);
    ASSERT_NE(m.recorder, nullptr);
    ecuio_recorder_test_hold(m.recorder, 1);
    for (int i = 0; i < 200; ++i) {
        engine_speed(m.session.s, 1000000 + i * 10000u, 800);
    }
    m.at(0, ECUIO_SESSION_STATE_ENTERING);
    m.at(1, ECUIO_SESSION_STATE_ENTERING);
    m.at(1, ECUIO_SESSION_STATE_ENTERED, 0, 1);
    ecuio_recorder_test_hold(m.recorder, 0);
    m.drained();
    engine_speed(m.session.s, 4000000, 800);
    m.close();
    EXPECT_EQ(kind_lines(m.folder, "session"),
              (std::vector<std::string>{"0x7E8,entering", "0x7E9,lost",
                                        "0x7E9,entered"}));
}

TEST(RecorderSessionTest, ACloseWritesTheStatesStillCarried)
{
    SessionsRecorded m(4096);
    ASSERT_NE(m.recorder, nullptr);
    ecuio_recorder_test_hold(m.recorder, 1);
    for (int i = 0; i < 200; ++i) {
        engine_speed(m.session.s, 1000000 + i * 10000u, 800);
    }
    m.at(1, ECUIO_SESSION_STATE_REFUSED, 0x12);
    m.close();
    EXPECT_EQ(kind_lines(m.folder, "session"),
              (std::vector<std::string>{"0x7E9,refused,12"}));
}

TEST(RecorderSessionTest, TheHeaderNamesEachModuleAskedAtTheAttach)
{
    SessionsRecorded m;
    ASSERT_NE(m.recorder, nullptr);
    m.close();
    EXPECT_TRUE(header_sessions(m.folder).empty());
    m.at(1, ECUIO_SESSION_STATE_ENTERED);
    ecuio_recorder_t* r = open_recorder(m.root);
    ASSERT_NE(r, nullptr);
    const fs::path folder = folder_of(r);
    ASSERT_EQ(ecuio_session_record(m.session.s, r), ECUIO_OK);
    m.at(1, ECUIO_SESSION_STATE_NOT_ASKED);
    ASSERT_EQ(ecuio_recorder_close(r, "done"), ECUIO_OK);
    EXPECT_EQ(header_sessions(folder),
              (std::vector<std::string>{"session  0x7E9,03"}));
    EXPECT_EQ(kind_lines(folder, "session"),
              (std::vector<std::string>{"0x7E9,left"}));
}

namespace {

const char kDeclared[] =
    R"({"havne_signals": 1, "name": "Declared", "source": {"name": "t"},)"
    R"( "ecus": [{"id": "tcm", "rx": "7E9", "session": "extended"}],)"
    R"( "signals": [{"key": "a", "name": "A", "read": {"service": "22",)"
    R"( "number": "D100"}, "field": {"byte": 0}}]})";

std::vector<std::string> declared_header(const char* query, bool allow)
{
    ecuio_signal_file_t* f = nullptr;
    EXPECT_EQ(ecuio_signal_file_load(kDeclared, sizeof kDeclared - 1, &f),
              ECUIO_OK);
    EXPECT_EQ(ecuio_profile_register("recorder-sessions-declared",
                                     ecuio_signal_file_set(f), nullptr),
              ECUIO_OK);
    const std::string store_path =
        testing::TempDir() + std::string("recorder-sessions-consent.json");
    std::remove(store_path.c_str());
    ecuio_consent_store_t* store = nullptr;
    EXPECT_EQ(ecuio_consent_store_open(store_path.c_str(), &store), ECUIO_OK);
    std::vector<std::string> out;
    {
        Root root;
        Session session(
            (std::string("mock://x?profile=recorder-sessions-declared") + query)
                .c_str());
        if (allow && session.s != nullptr) {
            EXPECT_EQ(ecuio_consent_store_give_file(
                          store, kDeclared, sizeof kDeclared - 1,
                          "Declared.json", 1795132800),
                      ECUIO_OK);
            EXPECT_EQ(ecuio_session_apply_consent(
                          session.s, store,
                          session.s->declared_prints[0].fingerprint),
                      ECUIO_OK)
                << ecuio_last_error_detail();
        }
        ecuio_recorder_t* r = open_recorder(root);
        if (r != nullptr && session.s != nullptr) {
            const fs::path folder = folder_of(r);
            EXPECT_EQ(ecuio_session_record(session.s, r), ECUIO_OK);
            EXPECT_EQ(ecuio_recorder_close(r, "done"), ECUIO_OK);
            out = header_sessions(folder);
        }
    }
    ecuio_consent_store_close(store);
    std::remove(store_path.c_str());
    std::remove((store_path + ".lock").c_str());
    EXPECT_EQ(ecuio_profile_unregister("recorder-sessions-declared"), ECUIO_OK);
    ecuio_signal_file_free(f);
    return out;
}

} // namespace

TEST(RecorderSessionTest,
     TheHeaderNamesADeclaredModuleOnlyWhenItsSessionMayBeAsked)
{
    EXPECT_EQ(declared_header("", true),
              (std::vector<std::string>{"session  0x7E9,03"}));
    EXPECT_TRUE(declared_header("", false).empty()) << "no consent";
    EXPECT_TRUE(declared_header("&session=01", true).empty());
}
