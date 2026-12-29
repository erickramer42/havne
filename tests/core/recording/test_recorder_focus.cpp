
#include "test_recorder_support.h"

#include <memory>

namespace {
constexpr uint32_t kWideDefs = ECUIO_PROFILE_MAX_REQUESTS;
std::vector<ecuio_signal_def_t> g_wide_defs;
ecuio_signal_set_t g_wide_set;

std::string wide_name(uint32_t k)
{
    char head[24];
    std::snprintf(head, sizeof head, "Wide %04u%s", k,
                  k % 7 == 0    ? " \"q\""
                  : k % 11 == 0 ? " a,b"
                                : "");
    std::string name = head;
    name.resize(sizeof(ecuio_signal_def_t{}.name) - 1, 'x');
    return name;
}

void register_wide_profile()
{
    static bool done = false;
    if (done) {
        return;
    }
    g_wide_defs.assign(kWideDefs, ecuio_signal_def_t{});
    for (uint32_t k = 0; k < kWideDefs; ++k) {
        ecuio_signal_def_t& d = g_wide_defs[k];
        d.id = static_cast<uint16_t>(1000 + k);
        d.message_id = 0x300;
        d.kind = ECUIO_VALUE_UINT;
        d.bit_length = 8;
        d.scale = 1;
        const std::string name = wide_name(k);
        std::memcpy(d.name, name.data(), name.size());
    }
    g_wide_set = ecuio_signal_set_t{};
    g_wide_set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    g_wide_set.count = kWideDefs;
    g_wide_set.defs = g_wide_defs.data();
    ASSERT_EQ(ecuio_profile_register("rec-wide", &g_wide_set, nullptr),
              ECUIO_OK);
    done = true;
}

std::vector<uint16_t> wide_picks_twice()
{
    std::vector<uint16_t> ids;
    for (int round = 0; round < 2; ++round) {
        for (uint32_t k = kWideDefs; k-- > 0;) {
            ids.push_back(static_cast<uint16_t>(1000 + k));
        }
    }
    return ids;
}

std::vector<std::string> wide_keys_last_first()
{
    std::vector<std::string> keys;
    for (uint32_t k = kWideDefs; k-- > 0;) {
        keys.push_back(k == 0 ? std::string("300::0.0:8")
                              : "id:" + std::to_string(1000 + k));
    }
    return keys;
}

void split_names(const std::string& text, std::vector<std::string>* out)
{
    const char* p = text.data();
    const char* end = p + text.size();
    std::string name;
    bool last = false;
    while (!last && ecuio_recording_rows::next_field(p, end, name, &last)) {
        out->push_back(name);
    }
}

std::vector<std::string> activity_of(const std::string& events,
                                     const std::string& kind)
{
    std::vector<std::string> out;
    for (const std::string& line : lines_of(events)) {
        const size_t at = line.find("  " + kind + "  ");
        if (line.size() > 14 && line[2] == ':' && line[12] == ' ' &&
            line[14] == '+' && at != std::string::npos &&
            line.find("  ", 14) == at) {
            out.push_back(line.substr(at + kind.size() + 4));
        }
    }
    return out;
}

struct FocusRecording {
    Root root;
    std::unique_ptr<Recording> rec;

    explicit FocusRecording(const char* profile = "rec-test",
                            bool attach_now = true, uint32_t note_lines = 0)
    {
        register_profile();
        rec = std::make_unique<Recording>(
            root, (std::string("mock://focus?profile=") + profile).c_str(), 0,
            nullptr, std::vector<const char*>{}, note_lines, attach_now);
    }
    void focus(const std::vector<uint16_t>& ids, uint32_t flags = 0,
               uint32_t min_ms = 0) const
    {
        EXPECT_EQ(ecuio_session_set_focus_with(
                      rec->session, ids.empty() ? nullptr : ids.data(),
                      static_cast<uint32_t>(ids.size()), min_ms, flags),
                  ECUIO_OK);
    }
    std::string finish() const
    {
        EXPECT_EQ(rec->finish(), ECUIO_OK);
        return rec->file("events.log");
    }
};

void expect_in_order(const std::string& events,
                     const std::vector<std::string>& lines)
{
    size_t from = 0;
    for (const std::string& line : lines) {
        const size_t at = events.find("\n" + line, from);
        ASSERT_NE(at, std::string::npos) << line << " in " << events;
        from = at + 1;
    }
}

void expect_before_first_signal(const std::string& events,
                                const std::string& line)
{
    const size_t at = events.find("\n" + line);
    ASSERT_NE(at, std::string::npos) << line << " in " << events;
    const size_t first = events.find("\nsignal  ");
    ASSERT_NE(first, std::string::npos) << events;
    EXPECT_LT(at, first) << line << " comes before the first signal line";
}

void expect_no_line(const std::string& events, const char* word)
{
    EXPECT_EQ(events.find(std::string("\n") + word + "  "), std::string::npos)
        << events;
}

using Lines = std::vector<std::string>;
} // namespace

TEST(RecorderTest, TheHeaderHoldsTheFocusAndTheLinkAtTheAttach)
{
    {
        const FocusRecording r("rec-test", false);
        const uint16_t picks[2] = {2, 1};
        ASSERT_EQ(ecuio_session_set_focus(r.rec->session, picks, 2), ECUIO_OK);
        r.rec->attach();
        const std::string events = r.finish();
        expect_in_order(events, {"frame flags  complete\n",
                                 "focus  101::0:t0,100::0.0:8\n", "signal  "});
        expect_before_first_signal(events, "focus  101::0:t0,100::0.0:8\n");
        expect_no_line(events, "link");
        expect_no_line(events, "min sweep");
    }
    {
        const FocusRecording r("rec-test", false);
        r.focus({2, 1}, ECUIO_FOCUS_DEFAULT_PICK);
        r.rec->attach();
        const std::string events = r.finish();
        expect_in_order(events, {"frame flags  complete\n",
                                 "pick  101::0:t0,100::0.0:8\n", "signal  "});
        expect_before_first_signal(events, "pick  101::0:t0,100::0.0:8\n");
        expect_no_line(events, "focus");
    }
    {
        SCOPED_TRACE("the mock asks nothing, so nothing is paced");
        const FocusRecording r("rec-test", false);
        ASSERT_EQ(ecuio_session_start(r.rec->session), ECUIO_OK);
        r.focus({1}, 0, 250);
        r.rec->attach();
        const std::string events = r.finish();
        expect_in_order(events,
                        {"focus  100::0.0:8\n",
                         "link  healthy (state 0, 0 episodes)\n", "signal  "});
        expect_before_first_signal(events,
                                   "link  healthy (state 0, 0 episodes)\n");
        expect_no_line(events, "min sweep");
    }
}

TEST(RecorderTest, AFocusChangedAfterTheAttachIsAnActivityLine)
{
    {
        const FocusRecording r;
        r.focus({1});
        r.focus({2, 1, 2}, ECUIO_FOCUS_DEFAULT_PICK);
        r.focus({});
        r.focus({}, ECUIO_FOCUS_NO_ROWS);
        const std::string events = r.finish();
        EXPECT_EQ(activity_of(events, "focus"),
                  (Lines{"1 signal: 100::0.0:8", "none: every signal asked",
                         "no rows: nothing of the set asked"}));
        EXPECT_EQ(activity_of(events, "pick"),
                  (Lines{"2 signals: 101::0:t0,100::0.0:8"}));
        const size_t pick = events.find("  pick  2 signals: ");
        EXPECT_TRUE(events.find("  focus  1 signal: ") < pick &&
                    pick < events.find("  focus  none: "))
            << events;
        expect_no_line(events, "focus");
    }
    {
        register_wide_profile();
        const FocusRecording r("rec-wide");
        r.focus(wide_picks_twice());
        const Lines lines = activity_of(r.finish(), "focus");
        ASSERT_GE(lines.size(), 2u);
        const std::string first = std::to_string(kWideDefs) + " signals: ";
        ASSERT_EQ(lines[0].rfind(first, 0), 0u) << lines[0];
        Lines names;
        split_names(lines[0].substr(first.size()), &names);
        for (size_t k = 1; k < lines.size(); ++k) {
            ASSERT_EQ(lines[k].rfind("more: ", 0), 0u) << lines[k];
            EXPECT_LE(lines[k].size(), 6u + 4096u);
            split_names(lines[k].substr(6), &names);
        }
        EXPECT_EQ(names, wide_keys_last_first());

        const std::string copy = r.root.utf8("copy");
        ecuio_export_options_t o{};
        o.format = ECUIO_EXPORT_FOLDER;
        o.folder_utf8 = r.rec->folder.c_str();
        o.out_path_utf8 = copy.c_str();
        ecuio_export_report_t report{};
        ASSERT_EQ(ecuio_export(&o, &report), ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(
            activity_of(read_text(fs::u8path(copy) / "events.log"), "focus"),
            lines)
            << "a scrubbed copy keeps them";
    }
    {
        SCOPED_TRACE("a line comes only on a change");
        const FocusRecording r("rec-test", false);
        r.focus({1});
        r.rec->attach();
        r.focus({1});
        r.focus({1}, 0, 250);
        r.focus({1}, ECUIO_FOCUS_DEFAULT_PICK);
        r.focus({1}, ECUIO_FOCUS_DEFAULT_PICK);
        r.focus({});
        r.focus({});
        const std::string events = r.finish();
        expect_in_order(events, {"focus  100::0.0:8\n"});
        EXPECT_EQ(activity_of(events, "pick"), Lines{"1 signal: 100::0.0:8"});
        EXPECT_EQ(activity_of(events, "focus"),
                  Lines{"none: every signal asked"});
    }
    {
        const FocusRecording r;
        r.focus({});
        EXPECT_TRUE(activity_of(r.finish(), "focus").empty());
    }
    {
        SCOPED_TRACE("a line into a full note queue is counted dropped");
        const FocusRecording r("rec-test", true, 4);
        ecuio_recorder_t* rec = r.rec->recorder;
        ASSERT_NO_FATAL_FAILURE(hold_writer(rec));
        ecuio_recorder_state_t st{};
        for (uint32_t i = 0; i <= 4 && st.notes_dropped == 0; ++i) {
            ASSERT_EQ(ecuio_recorder_note(rec, "a queued note"), ECUIO_OK);
            ASSERT_EQ(ecuio_recorder_get_state(rec, &st), ECUIO_OK);
        }
        ASSERT_EQ(st.notes_dropped, 1u) << "the queue never filled";
        r.focus({1});
        ASSERT_EQ(ecuio_recorder_get_state(rec, &st), ECUIO_OK);
        EXPECT_EQ(st.notes_dropped, 2u);
        ecuio_recorder_test_hold(rec, 0);
        const std::string events = r.finish();
        EXPECT_TRUE(activity_of(events, "focus").empty()) << events;
        EXPECT_NE(events.find("a queued note"), std::string::npos) << events;
    }
}
