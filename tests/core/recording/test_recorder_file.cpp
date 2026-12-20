
#include "test_recorder_support.h"
#include "../../test_paths.h"

TEST(RecorderTest, TheWriterSyncsEveryTwoSeconds)
{
    Root root;
    Recording rec(root, "mock://sync");
    const uint64_t from = ecuio_recorder_test_wakes(rec.recorder);
    ASSERT_TRUE(eventually(
        [&] { return ecuio_recorder_test_wakes(rec.recorder) >= from + 2; },
        1500));
    EXPECT_EQ(ecuio_recorder_test_syncs(rec.recorder), 0u);
    ecuio_recorder_test_skew_sync(rec.recorder, 2000);
    EXPECT_TRUE(eventually(
        [&] { return ecuio_recorder_test_syncs(rec.recorder) >= 1; }, 3500));
    const uint64_t after = ecuio_recorder_test_wakes(rec.recorder);
    EXPECT_TRUE(eventually(
        [&] { return ecuio_recorder_test_wakes(rec.recorder) >= after + 2; },
        1500));
    EXPECT_EQ(ecuio_recorder_test_syncs(rec.recorder), 1u);
}

namespace {
std::string read_bytes(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

struct LoadedFile {
    std::string bytes;
    ecuio_signal_file_t* file = nullptr;
    std::string profile;

    explicit LoadedFile(const std::string& path)
        : bytes(read_bytes(fs::u8path(path)))
    {
        EXPECT_EQ(ecuio_signal_file_load(bytes.data(), bytes.size(), &file),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        if (file != nullptr) {
            profile = ecuio_signal_file_profile(file);
            EXPECT_EQ(ecuio_profile_register(profile.c_str(),
                                             ecuio_signal_file_set(file),
                                             nullptr),
                      ECUIO_OK);
        }
    }
    ~LoadedFile()
    {
        if (file != nullptr) {
            (void)ecuio_profile_unregister(profile.c_str());
        }
        ecuio_signal_file_free(file);
    }
    const ecuio_signal_set_t* set() const
    {
        return ecuio_signal_file_set(file);
    }
};

inline std::string extras()
{
    return ECUIO_SIGNAL_FIXTURES + "/extras.json";
}

struct FileRecording {
    ecuio_session_t* session = nullptr;
    ecuio_recorder_t* recorder = nullptr;
    std::string folder;
    ecuio_status_t attached = ECUIO_ERR_NULL_ARGUMENT;

    FileRecording(const Root& root, const std::string& uri,
                  const ecuio_signal_file_t* file,
                  const ecuio_signal_set_t* set = nullptr)
    {
        EXPECT_EQ(ecuio_session_create(uri.c_str(), &session), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_record_options_t o{};
        const std::string keep = root.utf8();
        o.root_utf8 = keep.c_str();
        EXPECT_EQ(ecuio_recorder_open(&o, &recorder), ECUIO_OK);
        if (recorder == nullptr || session == nullptr) {
            return;
        }
        char buf[1024];
        uint32_t len = 0;
        (void)ecuio_recorder_get_folder(recorder, buf, sizeof buf, &len);
        folder = buf;
        EXPECT_EQ(file != nullptr
                      ? ecuio_recorder_signal_file(recorder, file)
                      : ecuio_recorder_take_signals(recorder, set, nullptr, 0),
                  ECUIO_OK);
        attached = ecuio_session_record(session, recorder);
    }
    ecuio_status_t finish()
    {
        ecuio_session_destroy(session);
        session = nullptr;
        const ecuio_status_t st = ecuio_recorder_close(recorder, "done");
        recorder = nullptr;
        return st;
    }
    ~FileRecording()
    {
        ecuio_session_destroy(session);
        ecuio_recorder_close(recorder, nullptr);
    }
    fs::path path(const char* name) const { return fs::u8path(folder) / name; }
};

std::vector<std::string> decoded_rows(const fs::path& csv)
{
    std::vector<std::string> out;
    const std::vector<std::string> rows = lines_of(read_text(csv));
    for (size_t i = 1; i < rows.size(); ++i) {
        out.push_back(rows[i].substr(rows[i].find(',') + 1));
    }
    return out;
}
} // namespace

TEST(RecorderTest, AFileIsTakenOnlyForTheSessionItDecodes)
{
    register_profile();
    LoadedFile f(extras());
    ASSERT_NE(f.file, nullptr);
    Root root;
    {
        FileRecording rec(root, "mock://x?profile=rec-test", f.file);
        EXPECT_EQ(rec.attached, ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("the signal file isn't what decodes the session "
                            "(its profile is rec-test)"),
                  std::string::npos)
            << ecuio_last_error_detail();
        EXPECT_EQ(ecuio_recorder_close(rec.recorder, nullptr), ECUIO_OK);
        rec.recorder = nullptr;
    }

    ecuio_record_options_t o{};
    const std::string keep = root.utf8();
    o.root_utf8 = keep.c_str();
    ecuio_recorder_t* r = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &r), ECUIO_OK);
    EXPECT_EQ(ecuio_recorder_signal_file(nullptr, f.file),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recorder_signal_file(r, nullptr), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recorder_take_signals(nullptr, f.set(), "x", 1),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recorder_take_signals(r, nullptr, "x", 1),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recorder_take_signals(r, f.set(), nullptr, 1),
              ECUIO_ERR_NULL_ARGUMENT);
    const std::string big(ECUIO_SIGNAL_SET_MAX_BYTES + 1, ' ');
    EXPECT_EQ(ecuio_recorder_take_signals(r, f.set(), big.data(), big.size()),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a byte past a set's written copy";
    EXPECT_EQ(ecuio_recorder_signal_file(r, f.file), ECUIO_OK);
    EXPECT_EQ(ecuio_recorder_signal_file(r, f.file),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_t* s = nullptr;
    const std::string uri = "mock://z?profile=" + f.profile;
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK);
    ASSERT_EQ(ecuio_session_record(s, r), ECUIO_OK);
    EXPECT_EQ(ecuio_recorder_signal_file(r, f.file),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_destroy(s);
    EXPECT_EQ(ecuio_recorder_close(r, nullptr), ECUIO_OK);
}

TEST(RecorderTest, ASignalFileThatCantBeWrittenFailsTheRecording)
{
    LoadedFile f(extras());
    ASSERT_NE(f.file, nullptr);
    Root root;
    ecuio_record_options_t o{};
    const std::string keep = root.utf8();
    o.root_utf8 = keep.c_str();
    ecuio_recorder_t* r = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &r), ECUIO_OK);
    ecuio_recorder_test_fail_writes(r);
    ASSERT_EQ(ecuio_recorder_signal_file(r, f.file), ECUIO_OK);
    ecuio_session_t* s = nullptr;
    const std::string uri = "mock://z?profile=" + f.profile;
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK);
    ASSERT_EQ(ecuio_session_record(s, r), ECUIO_OK);
    ecuio_recorder_state_t st{};
    EXPECT_TRUE(eventually(
        [&] {
            ecuio_recorder_get_state(r, &st);
            return st.state == ECUIO_RECORDING_FAILED;
        },
        2000));
    EXPECT_STREQ(st.reason, "the disk is full");
    ecuio_session_destroy(s);
    EXPECT_EQ(ecuio_recorder_close(r, nullptr), ECUIO_ERR_RECORDING_FAILED);
}

namespace {
struct ExamplePlugin {
    std::map<std::string, std::string> files;
    ecuio_plugin_t* plugin = nullptr;
    std::string profile;

    static int read(void* user, const char* path, const char** bytes,
                    size_t* length)
    {
        auto* self = static_cast<ExamplePlugin*>(user);
        auto it = self->files.find(path);
        if (it == self->files.end()) {
            return 1;
        }
        *bytes = it->second.data();
        *length = it->second.size();
        return 0;
    }

    ExamplePlugin()
    {
        const std::string root =
            std::string(ECUIO_PLUGINS_DIR) + "/example-sim/";
        for (const char* p : {"manifest.json", "data/base.json",
                              "data/my2019.json", "fixtures/values.json"}) {
            files[p] = read_bytes(fs::u8path(root + p));
        }
        const std::string& m = files["manifest.json"];
        EXPECT_EQ(ecuio_plugin_load(m.data(), m.size(), &read, this, &plugin),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        char name[ECUIO_PROFILE_NAME_MAX + 1] = {};
        EXPECT_EQ(ecuio_plugin_register(plugin, 1, name, sizeof name),
                  ECUIO_OK);
        profile = name;
    }
    ~ExamplePlugin() { EXPECT_EQ(ecuio_plugin_free(plugin), ECUIO_OK); }
    const ecuio_signal_file_t* file() const
    {
        return ecuio_plugin_variant_file(plugin, 1);
    }
};
} // namespace

namespace {
std::string recorded_header(const std::string& name, const std::string& signals)
{
    const std::string text = R"({"havne_signals":1,"name":")" + name +
                             R"(","source":{"name":"t"},)"
                             R"("ecus":[{"id":"pcm","rx":"7E8"}],"signals":[)" +
                             signals + "]}";
    ecuio_signal_file_t* f = nullptr;
    EXPECT_EQ(ecuio_signal_file_load(text.data(), text.size(), &f), ECUIO_OK)
        << ecuio_last_error_detail();
    if (f == nullptr) {
        return "not loaded";
    }
    const std::string profile = ecuio_signal_file_profile(f);
    EXPECT_EQ(ecuio_profile_register(profile.c_str(), ecuio_signal_file_set(f),
                                     nullptr),
              ECUIO_OK);
    std::string out;
    {
        Root root;
        FileRecording rec(root, "mock://x?profile=" + profile, f);
        EXPECT_EQ(rec.attached, ECUIO_OK);
        EXPECT_EQ(rec.finish(), ECUIO_OK);
        ecuio_recording_t* r = nullptr;
        out = ecuio_recording_open(rec.folder.c_str(), nullptr, nullptr, &r) ==
                      ECUIO_OK
                  ? read_text(rec.path("events.log"))
                  : std::string("not opened: ") + ecuio_last_error_detail();
        ecuio_recording_close(r);
    }
    (void)ecuio_profile_unregister(profile.c_str());
    ecuio_signal_file_free(f);
    return out;
}
} // namespace

TEST(RecorderTest, ALineBreakInANameOrUnitIsASpace)
{
    const std::string events = recorded_header(
        "Recorder breaks",
        R"({"key":"g","name":"Gear\nX","unit":"k\r\nPa","read":{"service":"22","number":"D100"},"field":{"byte":0}})");
    EXPECT_NE(events.find("\nsignal  7E8:62D100:3.0:8,Gear X,number,k  Pa,"),
              std::string::npos)
        << events;
}

TEST(RecorderTest, AMergedSetsRecordingNamesEachPartsPlugin)
{
    const auto count_of = [](const std::string& text, const char* what) {
        size_t n = 0;
        for (size_t at = text.find(what); at != std::string::npos;
             at = text.find(what, at + 1)) {
            ++n;
        }
        return n;
    };
    ExamplePlugin p;
    ASSERT_NE(p.plugin, nullptr);
    const std::string own =
        R"({"havne_signals":3,"name":"Own","source":{"name":"Havne's tests"},)"
        R"("ecus":[{"id":"trans","rx":"7E9"}],"signals":[{"key":"fluid",)"
        R"("name":"Fluid","read":{"service":"22","number":"F410"},)"
        R"("field":{"byte":0,"bits":16},"notes":")" +
        std::string(1100000, 'n') + R"("}]})";
    ecuio_signal_file_t* mine = nullptr;
    ASSERT_EQ(ecuio_signal_file_load_with(own.data(), own.size(),
                                          ECUIO_SIGNAL_FILE_LOAD_SET, &mine),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_signal_file_t* parts[] = {
        ecuio_plugin_variant_file(p.plugin, 0), p.file(), mine};
    ecuio_signal_file_t* merged = nullptr;
    ASSERT_EQ(ecuio_signal_file_merge(parts, 3, nullptr, &merged), ECUIO_OK)
        << ecuio_last_error_detail();
    const std::string profile = ecuio_signal_file_profile(merged);
    ASSERT_EQ(ecuio_profile_register(profile.c_str(),
                                     ecuio_signal_file_set(merged), nullptr),
              ECUIO_OK);

    Root root;
    std::string first;
    {
        FileRecording rec(root, "mock://merged?profile=" + profile, merged);
        ASSERT_EQ(rec.attached, ECUIO_OK) << ecuio_last_error_detail();
        for (int i = 0; i < 20; ++i) {
            dispatch(rec.session, 0x7E9,
                     std::string("\x62\xF4\x10\x1F", 4) +
                         static_cast<char>(0x40 + i));
            dispatch(rec.session, 0x7E9,
                     std::string("\x62\xF4\x11", 3) + static_cast<char>(i % 8));
        }
        ASSERT_EQ(rec.finish(), ECUIO_OK);
        first = rec.folder;
    }
    size_t length = 0;
    const char* text = ecuio_signal_file_text(merged, &length);
    const std::string json = read_bytes(fs::u8path(first) / "signals.json");
    EXPECT_EQ(json, std::string(text, length));
    EXPECT_GT(json.size(), size_t{ECUIO_SIGNAL_FILE_MAX_BYTES});
    const std::string sha = ecuio_sha256::hex_of(json.data(), json.size());
    const std::string log = read_text(fs::u8path(first) / "events.log");
    EXPECT_NE(log.find("\nprofile  " + profile +
                       "\nsignal file  signals.json," + sha +
                       "\nplugin  example-sim,1.0.0,base"
                       "\nplugin  example-sim,1.0.0,my2019\n"),
              std::string::npos)
        << log.substr(0, 600);
    EXPECT_EQ(count_of(log, "\nplugin  "), 2u) << "none for the file alone";
    EXPECT_NE(read_text(fs::u8path(first) / "signals.csv")
                  .find(",7E9:62F410:3.0:16,8000,"),
              std::string::npos)
        << "the last part's signal, at scale 1";

    ecuio_signal_file_t* copy = nullptr;
    ASSERT_EQ(ecuio_signal_file_load_with(json.data(), json.size(),
                                          ECUIO_SIGNAL_FILE_LOAD_SET, &copy),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(profile, ecuio_signal_file_profile(copy));
    ASSERT_NE(ecuio_signal_file_find(copy, "trans_temp"), nullptr);
    EXPECT_EQ(ecuio_signal_file_find(copy, "trans_temp"),
              ecuio_signal_file_find(copy, "fluid"))
        << "the key the plugin gave the signal still finds it";
    ASSERT_EQ(ecuio_profile_register(profile.c_str(),
                                     ecuio_signal_file_set(copy), nullptr),
              ECUIO_OK);
    std::string second;
    {
        FileRecording rec(
            root, "replay://" + first + "?speed=max&profile=" + profile, copy);
        ASSERT_EQ(rec.attached, ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(ecuio_session_start(rec.session), ECUIO_OK);
        ASSERT_TRUE(eventually(
            [&] {
                ecuio_recorder_state_t st{};
                ecuio_recorder_get_state(rec.recorder, &st);
                return st.frame_rows >= 40;
            },
            10000));
        ASSERT_EQ(rec.finish(), ECUIO_OK);
        second = rec.folder;
    }
    const std::vector<std::string> a =
        decoded_rows(fs::u8path(first) / "signals.csv");
    ASSERT_GE(a.size(), 40u);
    EXPECT_EQ(a, decoded_rows(fs::u8path(second) / "signals.csv"));
    EXPECT_EQ(read_bytes(fs::u8path(second) / "signals.json"), json);
    EXPECT_EQ(count_of(read_text(fs::u8path(second) / "events.log"),
                       "\nplugin  example-sim,1.0.0,"),
              2u);

    const std::string shared = (root.path / "shared").u8string();
    ecuio_export_options_t o{};
    o.format = ECUIO_EXPORT_FOLDER;
    o.folder_utf8 = first.c_str();
    o.out_path_utf8 = shared.c_str();
    ecuio_export_report_t report{};
    ASSERT_EQ(ecuio_export(&o, &report), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(count_of(read_text(fs::u8path(shared) / "events.log"),
                       "\nplugin  example-sim,1.0.0,"),
              2u);

    EXPECT_EQ(ecuio_profile_unregister(profile.c_str()), ECUIO_OK);
    ecuio_signal_file_free(copy);
    ecuio_signal_file_free(merged);
    ecuio_signal_file_free(mine);
}
