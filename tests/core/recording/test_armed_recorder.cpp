#include "../test_condition_recording_support.h"
#include "signal/signal_labels.h"

namespace {
constexpr uint64_t kZero = 1000000000000ULL;
constexpr uint64_t kMs = 1000;
constexpr uint64_t kS = 1000000;
constexpr uint64_t kEnd = UINT64_MAX;

struct TestClock {
    TestClock() { ecuio_recorder_test_set_clock(1, kZero); }
    ~TestClock() { ecuio_recorder_test_set_clock(0, 0); }
    void at(uint64_t t_us) { ecuio_recorder_test_set_clock(1, kZero + t_us); }
};

std::string header_line(const fs::path& folder, const char* key)
{
    const std::vector<std::string> lines = header_lines(folder, key);
    return lines.empty() ? "" : lines[0].substr(std::strlen(key) + 2);
}

std::vector<std::string> conds_of(const fs::path& folder)
{
    std::vector<std::string> out;
    for (const Cond& c : cond_lines(folder)) {
        out.push_back(c.key + "," + c.state + "," + c.flags + "," +
                      std::to_string(c.host_us / kMs));
    }
    return out;
}

using Row = std::pair<uint64_t, uint64_t>;
std::vector<Row> frame_rows(const fs::path& folder)
{
    std::vector<Row> out;
    for (const std::string& l : lines_of(folder / "frames.csv")) {
        unsigned long long host = 0;
        unsigned long long at = 0;
        if (std::sscanf(l.c_str(), "%llu,%llu,", &host, &at) == 2) {
            out.emplace_back(host, at);
        }
    }
    return out;
}

void expect_span(const fs::path& folder, uint64_t first, uint64_t last)
{
    const std::vector<Row> rows = frame_rows(folder);
    ASSERT_FALSE(rows.empty());
    EXPECT_EQ(rows.front().second, first);
    EXPECT_EQ(rows.back().second, last);
}

const char kAround[] = R"(,"record":{"before":1,"after":0.5})";

std::string high(const std::string& rest = kAround)
{
    return on_rpm("high", R"("above":2000)", rest);
}

const std::string kTurning = "," + on_rpm("turning", R"("above":500)");

struct Armed {
    TestClock clock;
    Root root;
    Session session{"mock://armed?profile=obd2"};
    ecuio_recorder_t* rec = nullptr;
    uint64_t frames = 0;

    explicit Armed(const std::string& conditions, uint32_t ring_bytes = 0,
                   bool link = false)
    {
        session.s->judges_link = link;
        EXPECT_EQ(attach_json(session.s, set_of(conditions)), ECUIO_OK);
        ecuio_record_options_t o{};
        const std::string keep = root.utf8();
        o.root_utf8 = keep.c_str();
        o.flags = ECUIO_RECORD_ARMED;
        o.ring_bytes = ring_bytes;
        EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK);
        EXPECT_EQ(ecuio_session_record(session.s, rec), ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~Armed()
    {
        destroy();
        ecuio_recorder_close(rec, nullptr);
    }
    void destroy()
    {
        ecuio_session_destroy(session.s);
        session.s = nullptr;
    }

    void rpm(uint64_t t_us, unsigned turns, uint64_t late_us = 0)
    {
        clock.at(t_us + late_us);
        engine_speed(session.s, t_us, turns);
        ++frames;
    }
    void run(uint64_t from, uint64_t to, uint64_t on = kEnd,
             uint64_t off = kEnd)
    {
        for (uint64_t k = from; k <= to; ++k) {
            rpm(k * 100 * kMs, k >= on && k <= off ? 3000 : 1000);
        }
    }
    void throttle(uint64_t t_us, unsigned percent)
    {
        clock.at(t_us);
        static ecuio_frame_t f;
        f.arbitration_id = ECUIO_OBD2_ECU_ARB_ID;
        f.timestamp_us = t_us;
        f.data[0] = 0x41;
        f.data[1] = 0x11;
        f.data[2] = static_cast<uint8_t>(percent * 255 / 100);
        f.data_length = 3;
        ecuio_session_dispatch_callbacks(session.s, &f);
        ++frames;
    }
    void link(uint64_t t_us, int32_t state)
    {
        ecuio_session_t* s = session.s;
        clock.at(t_us);
        const uint32_t episodes = state == ECUIO_OK
                                      ? s->error_count.load()
                                      : s->error_count.fetch_add(1) + 1;
        s->last_error.store(state);
        ecuio_record_link_state(s->record_link.get(), state, episodes, t_us);
        ecuio_session_dispatch_link(s, state, t_us);
    }
    void note(uint64_t t_us, const char* text)
    {
        clock.at(t_us);
        EXPECT_EQ(ecuio_recorder_note(rec, text), ECUIO_OK);
    }
    ecuio_recorder_state_t state() const
    {
        ecuio_recorder_state_t st{};
        EXPECT_EQ(ecuio_recorder_get_state(rec, &st), ECUIO_OK);
        return st;
    }
    void settle() { wait_drained(rec); }
    void hold(bool on)
    {
        ecuio_recorder_test_hold(rec, on ? 1 : 0);
        if (on) {
            settle();
        }
    }
    ecuio_recorder_state_t finish()
    {
        destroy();
        const auto taken = [](const ecuio_recorder_state_t& x) {
            return x.frame_rows + x.frames_passed + x.records_dropped +
                   x.windows;
        };
        ecuio_recorder_state_t st = state();
        uint64_t seen = taken(st);
        const auto patience = std::chrono::seconds(10);
        auto give_up = std::chrono::steady_clock::now() + patience;
        while ((st.flags & ECUIO_RECORDER_DRAINED) == 0 &&
               std::chrono::steady_clock::now() < give_up) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            st = state();
            if (taken(st) != seen) {
                seen = taken(st);
                give_up = std::chrono::steady_clock::now() + patience;
            }
        }
        EXPECT_NE(st.flags & ECUIO_RECORDER_DRAINED, 0u);
        EXPECT_EQ(st.frame_rows + st.frames_passed + st.records_dropped, frames)
            << "drained, every frame is taken";
        close_recorder(&rec);
        return st;
    }
    fs::path window(uint32_t n = 0, uint32_t of = 1)
    {
        if (rec != nullptr) {
            EXPECT_EQ(finish().windows, of);
        }
        std::vector<fs::path> out;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(root.path, ec)) {
            out.push_back(e.path());
        }
        std::sort(out.begin(), out.end());
        EXPECT_EQ(out.size(), of);
        return n < out.size() ? out[n] : fs::path();
    }
};
} // namespace

TEST(ArmedRecorderTest, AWindowRunsFromBeforeItsFiringToAfterItsEnd)
{
    Armed a(high() + kTurning);
    a.note(500 * kMs, "before the window");
    a.run(0, 32, 30);
    a.settle();
    EXPECT_EQ(a.state().state, ECUIO_RECORDING_ACTIVE);
    EXPECT_EQ(a.state().windows, 1u);
    const fs::path open = folder_of(a.rec);
    ASSERT_FALSE(open.empty());
    EXPECT_EQ(header_line(open, "trigger"), "high,1000 ms")
        << "the folder is given with its header written";
    a.note(3200 * kMs, "inside the window");
    a.settle();
    EXPECT_EQ(attach_json(a.session.s, set_of(on_rpm("other", R"("above":1)"))),
              ECUIO_ERR_IN_USE);
    a.run(33, 60, 33, 34);
    const ecuio_recorder_state_t st = a.finish();
    EXPECT_EQ(st.windows, 1u);
    EXPECT_EQ(st.preroll_short, 0u);
    EXPECT_EQ(st.records_dropped, 0u);
    EXPECT_EQ(st.frame_rows, 21u);

    const fs::path w = a.window();
    EXPECT_EQ(w, open);
    const std::vector<Row> rows = frame_rows(w);
    ASSERT_EQ(rows.size(), 21u);
    EXPECT_EQ(rows.front(), Row(0, 2 * kS))
        << "a window counts from its first frame";
    EXPECT_EQ(rows.back(), Row(2 * kS, 4 * kS));
    EXPECT_EQ(lines_of(w / "signals.csv").size(), 22u);
    EXPECT_TRUE(fs::exists(w / "conditions.json"));
    EXPECT_FALSE(header_line(w, "conditions").empty());
    EXPECT_EQ(header_line(w, "link"), "healthy (state 0, 0 episodes)");
    EXPECT_EQ(conds_of(w), (std::vector<std::string>{"turning,on,held,0",
                                                     "high,on,fired,1000",
                                                     "high,off,,1500"}));
    EXPECT_EQ(kind_lines(w, "note"),
              std::vector<std::string>{"inside the window"});
    const std::vector<std::string> ends = kind_lines(w, "end");
    ASSERT_EQ(ends.size(), 1u);
    EXPECT_EQ(ends[0].rfind("the window ended: 21 frames, 21 values", 0), 0u)
        << ends[0];

    ecuio_recording_t* opened = nullptr;
    ASSERT_EQ(ecuio_recording_open(w.generic_u8string().c_str(), nullptr,
                                   nullptr, &opened),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_recording_info_t info{};
    ASSERT_EQ(ecuio_recording_get_info(opened, &info), ECUIO_OK);
    EXPECT_EQ(info.condition_events, 3u);
    ecuio_recording_close(opened);
}

TEST(ArmedRecorderTest, TheCloseWritesTheCarriedEventsUpToAWindowsEnd)
{
    Armed a(high() + kTurning, 2048);
    a.run(0, 16, 10, 11);
    a.settle();
    a.hold(true);
    for (int i = 0; i < 100; ++i) {
        a.rpm(1700 * kMs, 1000);
    }
    a.rpm(1700 * kMs, 400, 50 * kMs);
    for (uint64_t k = 0; k < 10; ++k) {
        a.rpm((2200 + k * 100) * kMs, k % 2 == 0 ? 600 : 400);
    }
    a.hold(false);
    const ecuio_recorder_state_t st = a.finish();
    EXPECT_GE(st.records_dropped, 11u) << "the last frames found no room";
    EXPECT_EQ(st.windows, 1u);
    const fs::path w = a.window();
    size_t offs = 0;
    for (const Cond& c : cond_lines(w)) {
        offs += c.key == "turning" && c.state == "off" ? 1 : 0;
    }
    EXPECT_EQ(offs, 1u) << "the OFF at the end, none from past it";
    const std::vector<std::string> lines = lines_of(w / "events.log");
    ASSERT_FALSE(lines.empty());
    EXPECT_NE(lines.back().find("  +1.750  end  the window ended: "),
              std::string::npos)
        << "the end at the carried event's time: " << lines.back();
}

TEST(ArmedRecorderTest, AWindowTheWriterHadNotReachedCountsOnceDrained)
{
    Armed a(high());
    a.hold(true);
    a.run(0, 20, 15);
    EXPECT_EQ(a.state().windows, 0u);
    a.hold(false);
    EXPECT_EQ(a.finish().windows, 1u);
}

TEST(ArmedRecorderTest, AnOpenWindowsCloseWritesAnOperationLineStillCarried)
{
    Armed a(high(), 2048);
    a.run(0, 10, 5);
    a.settle();
    a.hold(true);
    for (int i = 0; i < 100; ++i) {
        a.rpm(1100 * kMs + i * kMs, 3000);
    }
    ecuio_record_operation(a.session.s->record_link.get(), "carried", 0x7E8,
                           6144, ECUIO_OPERATION_END_NONE);
    a.hold(false);
    EXPECT_EQ(kind_lines(a.window(), "operation"),
              (std::vector<std::string>{"dump,carried,0x7E8,6144,started"}));
}

TEST(ArmedRecorderTest, AFocusSetJustBeforeAWindowsFirstRecordIsInItsHeader)
{
    Armed a(high());
    a.run(0, 19);
    a.clock.at(1950 * kMs);
    const uint16_t rpm = ECUIO_OBD2_SIG_RPM_ID;
    ASSERT_EQ(ecuio_session_set_focus(a.session.s, &rpm, 1), ECUIO_OK)
        << ecuio_last_error_detail();
    a.run(20, 40, 30, 32);
    const fs::path w = a.window();
    expect_span(w, 2 * kS, 3800 * kMs);
    EXPECT_EQ(header_line(w, "focus"), "7E8:410C:2.0:16");
    EXPECT_TRUE(kind_lines(w, "focus").empty())
        << "the focus is the header's alone";
}

TEST(ArmedRecorderTest, ANoteAfterAClearedWindowsEndIsInNoWindow)
{
    {
        Armed a(high());
        a.run(0, 15, 10, 11);
        a.note(1900 * kMs, "after the end");
        const fs::path w = a.window();
        EXPECT_TRUE(kind_lines(w, "note").empty());
        const std::vector<std::string> lines = lines_of(w / "events.log");
        ASSERT_FALSE(lines.empty());
        EXPECT_NE(lines.back().find("  end  the window ended: "),
                  std::string::npos)
            << lines.back();
    }
    {
        Armed a(high());
        a.run(0, 27, 10, 11);
        a.settle();
        a.rpm(2700 * kMs, 3000);
        a.rpm(2800 * kMs, 1000);
        expect_span(a.window(), 0, 2800 * kMs);
    }
    {
        Armed a(
            high() +
            R"(,{"key":"wot","name":"WOT","when":{"signal":["obd2.throttle"],)"
            R"("unit":"%","above":50},"record":{"before":2,"after":0.5}})");
        a.hold(true);
        for (uint64_t k = 0; k <= 50; ++k) {
            a.run(k, k, 30, 33);
            a.throttle(k * 100 * kMs, k >= 32 && k <= 33 ? 80 : 10);
        }
        a.hold(false);
        const fs::path w = a.window();
        const std::vector<Row> rows = frame_rows(w);
        ASSERT_FALSE(rows.empty());
        EXPECT_EQ(rows.front().second, 1200 * kMs);
        EXPECT_EQ(header_line(w, "trigger"), "high,1000 ms");
    }
}

TEST(ArmedRecorderTest, AWindowWhoseFolderCantBeMadeFailsAndWritesNoRow)
{
    Armed a(high(R"(,"record":{"before":0.5})"));
    std::error_code ec;
    fs::remove_all(a.root.path, ec);
    ASSERT_FALSE(ec);
    a.run(0, 20, 10);
    a.settle();
    const ecuio_recorder_state_t st = a.state();
    EXPECT_EQ(st.state, ECUIO_RECORDING_FAILED);
    EXPECT_EQ(st.windows + st.frame_rows + st.value_rows, 0u);
}

TEST(ArmedRecorderTest, AStaleInputEndsAWindowAndItsReturnOpensAnother)
{
    {
        Armed a(on_rpm("high", R"("above":2000,"max_age":0.5)",
                       R"(,"record":{"before":0.5,"after":1})"));
        for (uint64_t k = 0; k <= 80; ++k) {
            if ((k >= 10 && k <= 20) || k >= 50) {
                a.run(k, k, 0);
            } else {
                a.throttle(k * 100 * kMs, 10);
            }
        }
        const fs::path first = a.window(0, 2);
        expect_span(first, 500 * kMs, 3500 * kMs);
        size_t stale = 0;
        for (const Cond& c : cond_lines(first)) {
            stale += c.key == "high" && c.flags == "stale" ? 1 : 0;
        }
        EXPECT_GE(stale, 1u) << "the window's end is its stale line's";
        const fs::path second = a.window(1, 2);
        expect_span(second, 4500 * kMs, 8 * kS);
        const std::vector<std::string> ends = kind_lines(second, "end");
        ASSERT_EQ(ends.size(), 1u);
        EXPECT_EQ(ends[0].rfind("done: ", 0), 0u)
            << "a window still ON ends at the close, in its words: " << ends[0];
    }
    {
        Armed a(high(std::string(R"(,"for":0.3)") + kAround));
        a.run(0, 12, 10);
        a.settle();
        EXPECT_EQ(a.state().windows, 0u)
            << "nothing is known before the gap ends";
        a.run(100, 120);
        const fs::path w = a.window();
        expect_span(w, 300 * kMs, 10 * kS);
        const std::vector<std::string> conds = conds_of(w);
        ASSERT_GE(conds.size(), 2u);
        EXPECT_EQ(conds[0], "high,on,fired,1000");
    }
}

TEST(ArmedRecorderTest, AFullRingCutsThePreRollAndCountsIt)
{
    Armed a(high(R"(,"record":{"before":5})"), 2048);
    for (uint64_t k = 0; k < 60; k += 4) {
        a.run(k, k + 3);
        a.settle();
    }
    a.run(60, 62, 60, 61);
    a.settle();
    const ecuio_recorder_state_t st = a.finish();
    EXPECT_EQ(st.records_dropped, 0u);
    EXPECT_EQ(st.windows, 1u);
    EXPECT_EQ(st.preroll_short, 1u);
    const std::vector<Row> rows = frame_rows(a.window());
    ASSERT_FALSE(rows.empty());
    EXPECT_GT(rows.front().second, 1 * kS) << "the pre-roll is cut";
    EXPECT_LT(rows.front().second, 6 * kS) << "and still holds some";
}

TEST(ArmedRecorderTest, ARingDropInAWindowEndsItsCompleteFrameFlags)
{
    Armed a(high(R"(,"record":{"before":1,"after":60})"), 2048);
    for (uint64_t k = 0; k < 12; k += 4) {
        a.run(k, k + 3, 5);
        a.settle();
    }
    ASSERT_EQ(a.state().windows, 1u);
    a.hold(true);
    a.run(12, 60, 0);
    ASSERT_GT(a.state().records_dropped, 0u);
    a.hold(false);
    a.settle();
    a.run(61, 61, 0);
    const fs::path w = a.window();
    EXPECT_EQ(header_line(w, "frame flags"), "overflow");
    EXPECT_FALSE(kind_lines(w, "drop").empty());
}

TEST(ArmedRecorderTest, ALinkLineLongAfterTheLastFrameOpensItsWindow)
{
    Armed a(R"({"key":"quiet","name":"Quiet","when":{"link":"timeout"},)"
            R"("record":{"before":1,"after":1}})",
            0, true);
    a.run(0, 20);
    a.link(3500 * kMs, ECUIO_ERR_VEHICLE_TIMEOUT);
    a.settle();
    EXPECT_EQ(a.state().windows, 1u);
    a.link(5 * kS, ECUIO_OK);
    a.run(51, 80);
    const fs::path w = a.window();
    const std::vector<Row> rows = frame_rows(w);
    ASSERT_EQ(rows.size(), 10u);
    EXPECT_EQ(rows.front(), Row(1600 * kMs, 5100 * kMs))
        << "counted from the link's line, the window's first";
    const std::vector<Cond> conds = cond_lines(w);
    ASSERT_EQ(conds.size(), 2u);
    EXPECT_EQ(conds[0].state, "on");
    EXPECT_EQ(conds[0].host_us, 0u);
    const std::vector<std::string> links = kind_lines(w, "link");
    ASSERT_EQ(links.size(), 2u);
    EXPECT_EQ(links[0], "vehicle not responding (state 8, 1 episode)");
}

TEST(ArmedRecorderTest, AWindowSaysTheLabelsInForceAtItsStartAndWhenTheyMove)
{
    Armed a(high());
    ecuio_record_link* link = a.session.s->record_link.get();
    a.clock.at(0);
    ecuio_record_labels(link, 0, ECUIO_LABEL_PID1D, 0xFF);
    a.run(0, 32, 30);
    a.clock.at(3200 * kMs);
    ecuio_record_labels(link, 0, ECUIO_LABEL_PID13, 0x0F);
    a.run(33, 60, 33, 34);
    std::string named;
    for (const std::string& l : kind_lines(a.window(), "named")) {
        named += l + "|";
    }
    EXPECT_NE(named.find("O2 B2S1 Voltage"), std::string::npos) << named;
    EXPECT_NE(named.find("O2 B1S3 Voltage"), std::string::npos) << named;
}
