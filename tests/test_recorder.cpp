// File/layer: tests/test_recorder.cpp | test_core, Qt-free, C++17
// Testing: UNIT: RecorderTest (test_core)
//
// Each case records into a folder of its own under TEMP/TMPDIR, removed
// at the end.

#include "test_recorder_support.h"

/* Open makes <root>/<stamp>[ <label>] with the three files; the label is
 * reduced to what a folder's name may hold, and the folder is absolute */
TEST(RecorderTest, OpenMakesTheFolderAndItsFiles)
{
    Root root;
    ecuio_record_options_t o{};
    const std::string r = root.utf8() + "/deeper/still";
    o.root_utf8 = r.c_str();
    o.label_utf8 = "  Daily  driver: <\xC3\xB8l>/? ..  ";
    ecuio_recorder_t* rec = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK)
        << ecuio_last_error_detail();
    char buf[1024];
    uint32_t len = 0;
    ASSERT_EQ(ecuio_recorder_get_folder(rec, buf, sizeof buf, &len), ECUIO_OK);
    EXPECT_EQ(len, std::strlen(buf));
    const fs::path folder = fs::u8path(buf);
    EXPECT_TRUE(folder.is_absolute());
    const std::string name = folder.filename().u8string();
    ASSERT_GE(name.size(), 15u) << name;
    EXPECT_EQ(name[8], '-');
    EXPECT_EQ(name.substr(15), " Daily driver \xC3\xB8l");
    for (const char* f : {"frames.csv", "signals.csv", "events.log"}) {
        EXPECT_TRUE(fs::exists(folder / f)) << f;
    }
    EXPECT_FALSE(fs::exists(folder / "markers.csv"));
    EXPECT_FALSE(fs::exists(folder / "latency.csv"));

    /* A cut folder name says how long it is */
    char small[8];
    ASSERT_EQ(ecuio_recorder_get_folder(rec, small, sizeof small, &len),
              ECUIO_OK);
    EXPECT_EQ(std::strlen(small), 7u);
    EXPECT_EQ(len, std::strlen(buf));
    EXPECT_EQ(ecuio_recorder_close(rec, nullptr), ECUIO_OK);
}

/* The folder is the root as the caller spelled it, made absolute: a
 * relative root joins the working directory, "." and ".." go, and a
 * link in it stays (macOS's temporary directory is one, /var to
 * /private/var, and the app shows the folder relative to the root it
 * named) */
TEST(RecorderTest, TheFolderKeepsTheRootAsTheCallerSpelledIt)
{
    Root root;
    std::error_code ec;
    fs::create_directories(root.path / "real", ec);
    ASSERT_FALSE(ec) << ec.message();
    auto parent_of_folder = [](const std::string& r) {
        ecuio_record_options_t o{};
        o.root_utf8 = r.c_str();
        ecuio_recorder_t* rec = nullptr;
        EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK)
            << ecuio_last_error_detail();
        char buf[2048] = "";
        uint32_t len = 0;
        if (rec != nullptr) {
            EXPECT_EQ(ecuio_recorder_get_folder(rec, buf, sizeof buf, &len),
                      ECUIO_OK);
            EXPECT_EQ(ecuio_recorder_close(rec, nullptr), ECUIO_OK);
        }
        return fs::u8path(buf).parent_path();
    };
    EXPECT_EQ(parent_of_folder(root.utf8() + "/real/./x/../y"),
              root.path / "real" / "y");

    const std::string relative = temp_name("ecuio-recorder-relative");
    const fs::path cwd = fs::current_path();
    EXPECT_EQ(parent_of_folder(relative), cwd / relative);
    fs::remove_all(cwd / relative, ec);

#ifndef _WIN32
    /* Making a link on Windows needs a privilege; GetFullPathNameW never
     * follows one */
    fs::create_directory_symlink(root.path / "real", root.path / "link", ec);
    ASSERT_FALSE(ec) << ec.message();
    EXPECT_EQ(parent_of_folder(root.utf8() + "/link"), root.path / "link");
#endif
}

/* No out, header lines missing for their count, an empty root: each
 * refused before anything is made, the root left as it was */
TEST(RecorderTest, OpenRefusesEachBadArgument)
{
    Root root;
    const std::string r = root.utf8();
    ecuio_record_options_t o{};
    o.root_utf8 = r.c_str();
    EXPECT_EQ(ecuio_recorder_open(&o, nullptr), ECUIO_ERR_NULL_ARGUMENT);
    ecuio_recorder_t* rec = nullptr;
    o.header_line_count = 1;
    EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(rec, nullptr);
    o.header_line_count = 0;
    o.root_utf8 = "";
    EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(rec, nullptr);
    EXPECT_FALSE(fs::exists(root.path)) << "nothing made";
}

/* What open and attach refuse */
TEST(RecorderTest, OpenAndAttachRefuseWhatTheyMust)
{
    Root root;
    const std::string r = root.utf8();
    ecuio_recorder_t* rec = nullptr;
    ecuio_record_options_t o{};
    EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_ERR_NULL_ARGUMENT);
    o.root_utf8 = r.c_str();
    o.flags = ECUIO_RECORD_ARMED << 1;
    EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_ERR_INVALID_ARGUMENT);
    o.flags = 0;
    o.reserved[2] = 1;
    EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_ERR_INVALID_ARGUMENT);
    o.reserved[2] = 0;
    EXPECT_EQ(rec, nullptr);

    /* A root that can't be a folder: a file stands where it would go */
    fs::create_directories(root.path);
    {
        std::ofstream(root.path / "a-file") << "x";
    }
    const std::string under_file = r + "/a-file/inside";
    o.root_utf8 = under_file.c_str();
    EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_ERR_RECORDING_FAILED);
    EXPECT_EQ(rec, nullptr);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("can't create"),
              std::string::npos);
    EXPECT_EQ(std::string(ecuio_last_error_detail()).find("a-file"),
              std::string::npos)
        << "the detail never names the path";

    o.root_utf8 = r.c_str();
    ASSERT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK);
    /* Notes and marks before a session attaches have no zero */
    EXPECT_EQ(ecuio_recorder_note(rec, "early"), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recorder_mark(rec, "early"), ECUIO_ERR_INVALID_ARGUMENT);

    /* A started session takes a recorder (ADR-0056 section 3); a
     * recorder that has had a session takes no other */
    ecuio_session_t* started = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://started", &started), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(started), ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(started, rec), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_session_record(started, rec), ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_destroy(started);

    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://first", &s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(s, nullptr), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_record(s, rec), ECUIO_ERR_INVALID_ARGUMENT)
        << "a recorder whose session is gone takes no other";
    ecuio_recorder_t* fresh = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &fresh), ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(s, fresh), ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(s, fresh), ECUIO_ERR_INVALID_ARGUMENT);

    /* One recorder holds one session; a session holds one recorder at a
     * time */
    ecuio_session_t* other = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://other", &other), ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(other, fresh), ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_recorder_t* second = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &second), ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(s, second), ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_close(other);
    EXPECT_EQ(ecuio_session_record(other, second), ECUIO_ERR_SESSION_CLOSED);
    ecuio_session_destroy(other);
    ecuio_session_destroy(s);
    EXPECT_EQ(ecuio_recorder_close(second, nullptr), ECUIO_OK);
    EXPECT_EQ(ecuio_recorder_close(fresh, nullptr), ECUIO_OK);
    EXPECT_EQ(ecuio_recorder_close(rec, nullptr), ECUIO_OK);

    /* An armed recorder (ADR-0063 section 7) needs a condition that
     * records: none attached, or a set whose only record is switched off,
     * is refused with the words, the recorder left for a later try */
    ecuio_record_options_t armed{};
    armed.root_utf8 = r.c_str();
    armed.flags = ECUIO_RECORD_ARMED;
    ecuio_recorder_t* waiting = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&armed, &waiting), ECUIO_OK);
    ecuio_session_t* bare = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://armed", &bare), ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(bare, waiting), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(
        std::string(ecuio_last_error_detail()).rfind("no condition records", 0),
        0u)
        << ecuio_last_error_detail();
    const auto attach = [bare](const std::string& conditions) {
        const std::string json =
            R"({"havne_conditions":1,"conditions":[)" + conditions + "]}";
        ecuio_condition_set_t* set = nullptr;
        EXPECT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(ecuio_session_set_conditions(bare, set, nullptr), ECUIO_OK);
        ecuio_condition_set_free(set);
    };
    const std::string when =
        R"("when":{"signal":["obd2.rpm"],"unit":"RPM","above":2000})";
    attach(R"({"key":"marked","name":"M",)" + when + R"(,"mark":true})");
    EXPECT_EQ(ecuio_session_record(bare, waiting), ECUIO_ERR_INVALID_ARGUMENT);
    attach(R"({"key":"off","name":"O","enabled":false,)" + when +
           R"(,"record":{"before":5}})");
    EXPECT_EQ(ecuio_session_record(bare, waiting), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("enabled"),
              std::string::npos)
        << ecuio_last_error_detail();
    attach(R"({"key":"on","name":"N",)" + when + R"(,"record":{"before":5}})");
    EXPECT_EQ(ecuio_session_record(bare, waiting), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_recorder_state_t st{};
    ASSERT_EQ(ecuio_recorder_get_state(waiting, &st), ECUIO_OK);
    EXPECT_EQ(st.state, ECUIO_RECORDING_ARMED);
    EXPECT_EQ(st.windows, 0u);
    uint32_t len = 1;
    char folder[8] = "x";
    ASSERT_EQ(ecuio_recorder_get_folder(waiting, folder, sizeof folder, &len),
              ECUIO_OK);
    EXPECT_EQ(len, 0u) << "no folder before the first window";
    EXPECT_STREQ(folder, "");
    ecuio_session_destroy(bare);
    EXPECT_EQ(ecuio_recorder_close(waiting, nullptr), ECUIO_OK);
}

/* Notes after the session is destroyed still reach events.log; a note's
 * newlines are spaces, so it is one note line whatever it holds */
TEST(RecorderTest, NotesOutliveTheSessionAndStayOneLine)
{
    Root root;
    Recording rec(root, "mock://notes");
    ecuio_session_destroy(rec.session);
    rec.session = nullptr;
    ecuio_recorder_state_t st{};
    ASSERT_EQ(ecuio_recorder_get_state(rec.recorder, &st), ECUIO_OK);
    EXPECT_EQ(st.state, ECUIO_RECORDING_DETACHED);
    EXPECT_EQ(ecuio_recorder_note(rec.recorder, "Disconnected: mock://notes"),
              ECUIO_OK);
    EXPECT_EQ(ecuio_recorder_note(rec.recorder, "asleep\nlink  forged"),
              ECUIO_OK);
    ASSERT_EQ(rec.finish(), ECUIO_OK);
    const std::string events = rec.file("events.log");
    EXPECT_NE(events.find("  note  Disconnected: mock://notes\n"),
              std::string::npos)
        << events;
    EXPECT_NE(events.find("  note  asleep link  forged\n"), std::string::npos)
        << events;
    EXPECT_EQ(events.find("\nlink  forged"), std::string::npos) << events;
}

/* A failed write stops the recording, not the session: the state says
 * why, notes are refused, and close reports it but frees the handle */
TEST(RecorderTest, AFailedWriteStopsTheRecordingNotTheSession)
{
    register_profile();
    Root root;
    Recording rec(root, "mock://fail?profile=rec-test");
    ecuio_recorder_test_fail_writes(rec.recorder);
    dispatch(rec.session, kNumberId, std::string("\x02", 1));
    ecuio_recorder_state_t st{};
    ASSERT_TRUE(eventually(
        [&] {
            ecuio_recorder_get_state(rec.recorder, &st);
            return st.state == ECUIO_RECORDING_FAILED;
        },
        2000));
    EXPECT_STREQ(st.reason, "the disk is full");
    EXPECT_EQ(ecuio_recorder_note(rec.recorder, "late"),
              ECUIO_ERR_RECORDING_FAILED);
    EXPECT_EQ(ecuio_recorder_mark(rec.recorder, "late"),
              ECUIO_ERR_RECORDING_FAILED);
    /* The session takes frames as before */
    for (int i = 0; i < 50; ++i) {
        dispatch(rec.session, kNumberId, std::string("\x02", 1));
    }
    EXPECT_EQ(rec.finish(), ECUIO_ERR_RECORDING_FAILED);
}
