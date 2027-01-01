
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "ecuio/recording.h"
#include "ecuio/signals.h"
#include "../temp_folder.h"
#include "../../temp_name.h"
#include "../../test_paths.h"

namespace fs = std::filesystem;

namespace {
template <typename Predicate> bool eventually(Predicate pred, int timeout_ms)
{
    const auto end = std::chrono::steady_clock::now() +
                     std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

struct Folder : TempFolder {
    Folder() : TempFolder("ecuio-frames") {}
};

const char* const kFramesHeader = "host_us,timestamp_us,id,flags,data\n";

std::string row(uint64_t t_us, uint32_t id, const std::vector<uint8_t>& data,
                uint32_t flags = 0)
{
    char head[96];
    std::snprintf(head, sizeof head, "%llu,%llu,0x%X,0x%X,",
                  static_cast<unsigned long long>(t_us),
                  static_cast<unsigned long long>(t_us), id, flags);
    std::string out = head;
    for (size_t i = 0; i < data.size(); ++i) {
        char b[4];
        std::snprintf(b, sizeof b, i == 0 ? "%02X" : " %02X", data[i]);
        out += b;
    }
    return out + "\n";
}

struct Opened {
    ecuio_recording_t* r = nullptr;
    ecuio_status_t rc = ECUIO_ERR_NOT_IMPLEMENTED;
    Opened(const std::string& folder, const ecuio_signal_set_t* set)
    {
        rc = set != nullptr
                 ? ecuio_recording_open_frames(folder.c_str(), set, nullptr,
                                               nullptr, &r)
                 : ecuio_recording_open(folder.c_str(), nullptr, nullptr, &r);
    }
    ~Opened() { ecuio_recording_close(r); }
    Opened(const Opened&) = delete;
    Opened& operator=(const Opened&) = delete;

    ecuio_recording_info_t info() const
    {
        ecuio_recording_info_t i{};
        EXPECT_EQ(ecuio_recording_get_info(r, &i), ECUIO_OK);
        return i;
    }
    ecuio_recording_signal_t signal(uint32_t k) const
    {
        ecuio_recording_signal_t s{};
        EXPECT_EQ(ecuio_recording_get_signal(r, k, &s), ECUIO_OK);
        return s;
    }
    uint32_t find(const char* name) const
    {
        for (uint32_t k = 0; k < info().signal_count; ++k) {
            if (std::strcmp(signal(k).name, name) == 0) {
                return k;
            }
        }
        return UINT32_MAX;
    }
    std::vector<ecuio_recording_column_t>
    columns(uint32_t k, uint64_t t0, uint64_t t1, uint32_t n,
            ecuio_status_t want = ECUIO_OK) const
    {
        std::vector<ecuio_recording_column_t> c(n);
        EXPECT_EQ(ecuio_recording_query(r, &k, 1, t0, t1, c.data(), n), want);
        return c;
    }
    uint64_t samples(uint32_t k, uint64_t t0, uint64_t t1, uint32_t n) const
    {
        uint64_t total = 0;
        for (const ecuio_recording_column_t& c : columns(k, t0, t1, n)) {
            total += c.samples;
        }
        return total;
    }
    std::string text_at(uint32_t k, uint64_t t, uint64_t* at) const
    {
        char buf[256];
        EXPECT_EQ(ecuio_recording_text_at(r, k, t, buf, sizeof buf, at),
                  ECUIO_OK);
        return buf;
    }
};

const ecuio_signal_set_t* profile(const char* name)
{
    const ecuio_signal_set_t* set = nullptr;
    EXPECT_EQ(ecuio_profile_lookup(name, &set), ECUIO_OK) << name;
    return set;
}

std::string record(const Folder& root, const std::string& uri, uint64_t n)
{
    ecuio_session_t* session = nullptr;
    EXPECT_EQ(ecuio_session_create(uri.c_str(), &session), ECUIO_OK) << uri;
    if (session == nullptr) {
        return "";
    }
    ecuio_record_options_t o{};
    const std::string keep = root.utf8();
    o.root_utf8 = keep.c_str();
    ecuio_recorder_t* rec = nullptr;
    EXPECT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK);
    char folder[1024] = "";
    uint32_t len = 0;
    EXPECT_EQ(ecuio_recorder_get_folder(rec, folder, sizeof folder, &len),
              ECUIO_OK);
    EXPECT_EQ(ecuio_session_record(session, rec), ECUIO_OK);
    std::atomic<uint64_t> frames{0};
    auto count = [](const ecuio_frame_t*, void* user) {
        static_cast<std::atomic<uint64_t>*>(user)->fetch_add(1);
    };
    EXPECT_EQ(ecuio_register_frame_callback(session, count, &frames), ECUIO_OK);
    EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
    ecuio_session_info_t si{};
    EXPECT_EQ(ecuio_session_get_info(session, &si), ECUIO_OK);
    const uint64_t want = n != 0 ? n : si.replay_frames;
    EXPECT_TRUE(eventually([&] { return frames.load() >= want; }, 30000));
    ecuio_session_destroy(session);
    EXPECT_EQ(ecuio_recorder_close(rec, "the test ended"), ECUIO_OK);
    return folder;
}

void expect_same(const std::string& folder, const ecuio_signal_set_t* set)
{
    Opened rows(folder, nullptr);
    Opened frames(folder, set);
    ASSERT_EQ(rows.rc, ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(frames.rc, ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_recording_info_t ri = rows.info();
    const ecuio_recording_info_t fi = frames.info();
    EXPECT_EQ(fi.flags, ri.flags | ECUIO_RECORDING_INFO_FRAMES);
    EXPECT_EQ(fi.format, ri.format);
    EXPECT_EQ(fi.utc_start_us, ri.utc_start_us);
    EXPECT_EQ(fi.marker_count, ri.marker_count);
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    for (uint32_t k = 0; k < ri.signal_count; ++k) {
        const ecuio_recording_signal_t s = rows.signal(k);
        const uint32_t f = frames.find(s.name);
        if (s.samples == 0) {
            EXPECT_EQ(f, UINT32_MAX) << s.name << " never decoded";
            continue;
        }
        ASSERT_NE(f, UINT32_MAX) << s.name;
        pairs.emplace_back(k, f);
        const ecuio_recording_signal_t g = frames.signal(f);
        EXPECT_STREQ(g.unit, s.unit) << s.name;
        EXPECT_EQ(g.flags, s.flags) << s.name;
        EXPECT_EQ(g.decimal_places, s.decimal_places) << s.name;
        EXPECT_EQ(g.plot_rank, s.plot_rank) << s.name;
        EXPECT_EQ(g.group, s.group) << s.name;
        EXPECT_EQ(g.samples, s.samples) << s.name;
        EXPECT_EQ(g.lowest, s.lowest) << s.name;
        EXPECT_EQ(g.highest, s.highest) << s.name;
        EXPECT_EQ(g.first_us, s.first_us) << s.name;
        EXPECT_EQ(g.last_us, s.last_us) << s.name;
    }
    EXPECT_EQ(fi.signal_count, pairs.size()) << "only those that decoded";
    ASSERT_FALSE(pairs.empty());
    const uint64_t end = ri.duration_us + 1;
    struct Range {
        uint64_t t0, t1;
        uint32_t n;
    };
    std::vector<Range> ranges = {{0, end, 100}, {0, end, 400}};
    for (uint64_t s = 0; s * 1000000 < end; s += 3) {
        ranges.push_back({s * 1000000, s * 1000000 + 1000000, 50});
        ranges.push_back({s * 1000000 + 400000, s * 1000000 + 1700000, 13});
    }
    for (const auto& p : pairs) {
        const std::string name = rows.signal(p.first).name;
        for (const Range& g : ranges) {
            const auto a = rows.columns(p.first, g.t0, g.t1, g.n);
            const auto b = frames.columns(p.second, g.t0, g.t1, g.n);
            for (uint32_t c = 0; c < g.n; ++c) {
                ASSERT_EQ(b[c].samples, a[c].samples)
                    << name << " " << g.t0 << ".." << g.t1 << " col " << c;
                ASSERT_EQ(b[c].lowest, a[c].lowest) << name << " col " << c;
                ASSERT_EQ(b[c].highest, a[c].highest) << name << " col " << c;
            }
        }
        for (uint64_t t = 0; t < end; t += 700000) {
            uint64_t at_a = 0;
            uint64_t at_b = 0;
            const std::string va = rows.text_at(p.first, t, &at_a);
            const std::string vb = frames.text_at(p.second, t, &at_b);
            ASSERT_EQ(vb, va) << name << " at " << t;
            ASSERT_EQ(at_b, at_a) << name << " at " << t;
        }
        const bool text =
            (rows.signal(p.first).flags & ECUIO_RECORDING_SIGNAL_TEXT) != 0;
        for (const uint64_t to : {end, end / 2 + 1}) {
            ecuio_recording_stats_t a{};
            ecuio_recording_stats_t b{};
            ASSERT_EQ(ecuio_recording_stats(rows.r, &p.first, 1, 0, to, &a),
                      ECUIO_OK)
                << name;
            ASSERT_EQ(ecuio_recording_stats(frames.r, &p.second, 1, 0, to, &b),
                      ECUIO_OK)
                << name;
            EXPECT_EQ(b.samples, a.samples) << name << " to " << to;
            if (!text && a.samples > 0) {
                EXPECT_EQ(b.lowest, a.lowest) << name << " to " << to;
                EXPECT_EQ(b.highest, a.highest) << name << " to " << to;
                EXPECT_DOUBLE_EQ(b.mean, a.mean) << name << " to " << to;
                EXPECT_EQ(b.lowest_us, a.lowest_us) << name << " to " << to;
                EXPECT_EQ(b.highest_us, a.highest_us) << name << " to " << to;
            }
        }
        uint64_t step_a = 0;
        uint64_t step_b = 0;
        ASSERT_EQ(ecuio_recording_step(rows.r, p.first, 0,
                                       ECUIO_RECORDING_STEP_FORWARD, &step_a),
                  ECUIO_OK)
            << name;
        ASSERT_EQ(ecuio_recording_step(frames.r, p.second, 0,
                                       ECUIO_RECORDING_STEP_FORWARD, &step_b),
                  ECUIO_OK)
            << name;
        EXPECT_EQ(step_b, step_a) << name;
    }
    ecuio_stretch_rules_t rules{};
    rules.kinds = ECUIO_STRETCH_PULLS | ECUIO_STRETCH_CRUISES;
    rules.throttle = rules.engine_load = UINT32_MAX;
    rules.vehicle_speed = rules.engine_speed = UINT32_MAX;
    ecuio_recording_stretch_t found_a[32] = {};
    ecuio_recording_stretch_t found_b[32] = {};
    uint32_t count_a = 0;
    uint32_t count_b = 0;
    const ecuio_status_t sa = ecuio_recording_stretches(
        rows.r, &rules, 0, ri.duration_us, found_a, 32, &count_a);
    const ecuio_status_t sb = ecuio_recording_stretches(
        frames.r, &rules, 0, ri.duration_us, found_b, 32, &count_b);
    EXPECT_EQ(sa, ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(sb, sa);
    ASSERT_EQ(count_b, count_a);
    for (uint32_t i = 0; i < count_a && i < 32; ++i) {
        EXPECT_EQ(found_b[i].kind, found_a[i].kind) << i;
        EXPECT_EQ(found_b[i].from_us, found_a[i].from_us) << i;
        EXPECT_EQ(found_b[i].to_us, found_a[i].to_us) << i;
        EXPECT_EQ(found_b[i].flags, found_a[i].flags) << i;
        EXPECT_STREQ(frames.signal(found_b[i].signal).name,
                     rows.signal(found_a[i].signal).name)
            << i;
    }
}
} // namespace

TEST(RecordingFramesTest, AChainsRecordingDecodesFromItsFramesAlike)
{
    const std::string file = R"j({"havne_signals": 2, "name": "Frames chain",
 "source": {"name": "Havne's tests"}, "extends": "obd2", "signals": [
 {"key": "warm", "name": "Warm Flow", "kind": "computed",
  "expr": "if(obd2.coolant > 20, scaled, 0)"},
 {"key": "scaled", "name": "Scaled Flow", "kind": "computed",
  "expr": "per_rev + obd2.load"},
 {"key": "per_rev", "name": "Flow Per Rev", "kind": "computed",
  "expr": "if(obd2.rpm > 0, obd2.maf / obd2.rpm * 1000, 0)"}]})j";
    ecuio_signal_file_t* sf = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(file.data(), file.size(), &sf), ECUIO_OK)
        << ecuio_last_error_detail();
    const std::string profile_name = ecuio_signal_file_profile(sf);
    ASSERT_EQ(ecuio_profile_register(profile_name.c_str(),
                                     ecuio_signal_file_set(sf), nullptr),
              ECUIO_OK);
    {
        Folder root;
        const std::string uri =
            "replay://" + std::string(ECUIO_REPLAY_FIXTURES) +
            "/2026-10-25-engine-start?speed=max&profile=" + profile_name;
        const std::string folder = record(root, uri, 0);
        ASSERT_FALSE(folder.empty());
        expect_same(folder, ecuio_signal_file_set(sf));
        Opened frames(folder, ecuio_signal_file_set(sf));
        ASSERT_EQ(frames.rc, ECUIO_OK);
        for (const char* name : {"Warm Flow", "Scaled Flow", "Flow Per Rev"}) {
            const uint32_t k = frames.find(name);
            ASSERT_NE(k, UINT32_MAX) << name;
            EXPECT_GT(frames.signal(k).samples, 100u) << name;
        }
    }
    EXPECT_EQ(ecuio_profile_unregister(profile_name.c_str()), ECUIO_OK);
    ecuio_signal_file_free(sf);
}

TEST(RecordingFramesTest, AValueThatIsntFiniteIsNoSample)
{
    ecuio_signal_def_t d{};
    d.id = 1;
    d.message_id = 0x123;
    d.kind = ECUIO_VALUE_FLOAT;
    d.byte_order = ECUIO_BYTE_ORDER_BE;
    d.bit_length = 32;
    d.scale = 1.0;
    std::snprintf(d.name, sizeof d.name, "Float");
    ecuio_signal_set_t set{};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = 1;
    set.defs = &d;
    ASSERT_EQ(ecuio_validate_signal_set(&set, nullptr), 0);
    Folder f;
    std::string csv = kFramesHeader;
    csv += row(100000, 0x123, {0x7F, 0x80, 0x00, 0x00});
    csv += row(200000, 0x123, {0xFF, 0x80, 0x00, 0x00});
    csv += row(300000, 0x123, {0x7F, 0xC0, 0x00, 0x00});
    csv += row(400000, 0x123, {0xFF, 0xC0, 0x00, 0x00});
    csv += row(500000, 0x123, {0x3F, 0x80, 0x00, 0x00});
    f.write("frames.csv", csv);
    Opened r(f.utf8(), &set);
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t k = r.find("Float");
    ASSERT_NE(k, UINT32_MAX);
    const ecuio_recording_signal_t s = r.signal(k);
    EXPECT_EQ(s.samples, 1u);
    EXPECT_EQ(s.lowest, 1.0);
    EXPECT_EQ(s.highest, 1.0);
    EXPECT_EQ(s.first_us, 500000u);

    ecuio_recording_stats_t part{};
    ecuio_recording_stats_t whole{};
    ASSERT_EQ(ecuio_recording_stats(r.r, &k, 1, 0, 600000, &part), ECUIO_OK);
    ASSERT_EQ(ecuio_recording_stats(r.r, &k, 1, 0, 999999, &whole), ECUIO_OK);
    for (const ecuio_recording_stats_t* st : {&part, &whole}) {
        SCOPED_TRACE(st == &part ? "a part of the second" : "the second");
        EXPECT_EQ(st->samples, 1u);
        EXPECT_EQ(st->lowest, 1.0);
        EXPECT_EQ(st->highest, 1.0);
        EXPECT_EQ(st->mean, 1.0);
        EXPECT_EQ(st->lowest_us, 500000u);
        EXPECT_EQ(st->highest_us, 500000u);
    }
    uint64_t at = 0;
    ASSERT_EQ(
        ecuio_recording_step(r.r, k, 0, ECUIO_RECORDING_STEP_FORWARD, &at),
        ECUIO_OK);
    EXPECT_EQ(at, 500000u);
    ASSERT_EQ(ecuio_recording_step(r.r, k, 500000,
                                   ECUIO_RECORDING_STEP_BACKWARD, &at),
              ECUIO_OK);
    EXPECT_EQ(at, ECUIO_RECORDING_NONE) << "nothing before it";
    EXPECT_EQ(r.samples(k, 0, 1000000, 2), 1u);
}

TEST(RecordingFramesTest, ATextDefsValueReadAgainIsItsText)
{
    ecuio_signal_def_t d{};
    d.id = 1;
    d.message_id = 0x123;
    d.kind = ECUIO_VALUE_TEXT;
    d.byte_length = 4;
    d.scale = 1.0;
    std::snprintf(d.name, sizeof d.name, "Label");
    ecuio_signal_set_t set{};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = 1;
    set.defs = &d;
    ASSERT_EQ(ecuio_validate_signal_set(&set, nullptr), 0);
    Folder f;
    std::string csv = kFramesHeader;
    csv += row(100000, 0x123, {'A', 'B', '1', '2'});
    csv += row(300000, 0x123, {'C', 'D', '3', '4'});
    f.write("frames.csv", csv);
    Opened r(f.utf8(), &set);
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t k = r.find("Label");
    ASSERT_NE(k, UINT32_MAX);
    EXPECT_EQ(r.signal(k).samples, 2u);
    uint64_t at = 0;
    EXPECT_EQ(r.text_at(k, 200000, &at), "AB12");
    EXPECT_EQ(at, 100000u);
    EXPECT_EQ(r.text_at(k, 900000, &at), "CD34");
    EXPECT_EQ(at, 300000u);
}

TEST(RecordingFramesTest, TwoSendersOnOneIdTearTheirMessagesNotSpliceThem)
{
    Folder f;
    std::string csv = kFramesHeader;
    csv +=
        row(1000000, 0x7E8, {0x10, 0x0A, 0x41, 0x0C, 0x11, 0x11, 0x0D, 0x01});
    csv +=
        row(1010000, 0x7E8, {0x10, 0x0A, 0x41, 0x0C, 0x22, 0x22, 0x0D, 0x02});
    csv += row(1020000, 0x7E8, {0x21, 0x05, 0x7B, 0x0F, 0x41, 0, 0, 0});
    csv += row(1030000, 0x7E8, {0x21, 0x05, 0x7C, 0x0F, 0x42, 0, 0, 0});
    csv += row(2000000, 0x7E8, {0x04, 0x41, 0x0C, 0x1A, 0xF8, 0, 0, 0});
    f.write("frames.csv", csv);
    Opened r(f.utf8(), profile("obd2"));
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t rpm = r.find("RPM");
    ASSERT_NE(rpm, UINT32_MAX);
    EXPECT_EQ(r.signal(rpm).samples, 1u) << "the single frame's alone";
    EXPECT_EQ(r.signal(rpm).first_us, 2000000u);
    EXPECT_EQ(r.find("Vehicle Speed"), UINT32_MAX);
    EXPECT_EQ(r.samples(rpm, 1000000, 2000000, 10), 0u) << "read again";
}

TEST(RecordingFramesTest, AMessageAcrossASecondDecodesWhenItsSecondIsReadAgain)
{
    Folder f;
    std::string csv = kFramesHeader;
    for (uint64_t s = 0; s < 6; ++s) {
        const uint64_t t = s * 1000000;
        csv += row(t + 990000, 0x7E8,
                   {0x10, 0x0A, 0x41, 0x0C, 0x1A, static_cast<uint8_t>(s), 0x0D,
                    0x32});
        csv += row(t + 1005000, 0x7E8, {0x21, 0x05, 0x7B, 0x0F, 0x41, 0, 0, 0});
        csv += row(t + 1500000, 0x7E8, {0x03, 0x41, 0x0D, 0x10, 0, 0, 0, 0});
    }
    f.write("frames.csv", csv);
    Opened r(f.utf8(), profile("obd2"));
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t rpm = r.find("RPM");
    ASSERT_NE(rpm, UINT32_MAX);
    EXPECT_EQ(r.signal(rpm).samples, 6u);
    ecuio_recording_test_set_cache_limit(r.r, 0);
    for (uint64_t s = 1; s <= 6; ++s) {
        const uint64_t t = s * 1000000;
        const auto c = r.columns(rpm, t, t + 1000000, 20);
        EXPECT_EQ(c[0].samples, 1u) << "second " << s;
        EXPECT_EQ(c[0].lowest, (0x1A00 + (s - 1)) / 4.0) << "second " << s;
    }
}

TEST(RecordingFramesTest, ASecondReadAgainDecodesFromItsMark)
{
    const std::string file = R"({
  "havne_signals": 1,
  "name": "Frames test",
  "source": { "name": "Written for the test" },
  "ecus": [ { "id": "pcm", "rx": "7E8" } ],
  "signals": [
    { "key": "a", "name": "Input A", "ecu": "pcm",
      "read": { "service": "22", "number": "1111" },
      "field": { "byte": 0, "bits": 8 } },
    { "key": "b", "name": "Input B", "ecu": "pcm",
      "read": { "service": "22", "number": "2222" },
      "field": { "byte": 0, "bits": 8 } },
    { "key": "d", "name": "A less B", "kind": "computed", "expr": "a - b" }
  ]
})";
    ecuio_signal_file_t* sf = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(file.data(), file.size(), &sf), ECUIO_OK)
        << ecuio_last_error_detail();
    Folder f;
    std::string csv = kFramesHeader;
    for (uint64_t s = 0; s < 5; ++s) {
        const uint64_t t = s * 1000000;
        csv += row(t + 100000, 0x7E8,
                   {0x62, 0x11, 0x11, static_cast<uint8_t>(50 + s)},
                   ECUIO_FRAME_FLAG_REASSEMBLED);
        csv += row(t + 600000, 0x7E8,
                   {0x62, 0x22, 0x22, static_cast<uint8_t>(10 + s)},
                   ECUIO_FRAME_FLAG_REASSEMBLED);
    }
    f.write("frames.csv", csv);
    {
        Opened r(f.utf8(), ecuio_signal_file_set(sf));
        ecuio_signal_file_free(sf);
        ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
        const uint32_t d = r.find("A less B");
        ASSERT_NE(d, UINT32_MAX);
        EXPECT_EQ(r.signal(d).samples, 9u) << "every frame but the first";
        ecuio_recording_test_set_cache_limit(r.r, 0);
        for (uint64_t s = 1; s < 5; ++s) {
            const uint64_t t = s * 1000000;
            const auto c = r.columns(d, t, t + 1000000, 10);
            EXPECT_EQ(c[1].samples, 1u) << "second " << s;
            EXPECT_EQ(c[1].lowest, (50.0 + s) - (10.0 + s - 1)) << s;
        }
    }

    Folder g;
    csv = kFramesHeader;
    csv += row(100000, 0x7E8, {0x41, 0x0C, 0x1A}, ECUIO_FRAME_FLAG_REASSEMBLED);
    csv += row(2100000, 0x7E8, {0x41, 0x0C, 0x1A, 0x0D, 0x32},
               ECUIO_FRAME_FLAG_REASSEMBLED);
    g.write("frames.csv", csv);
    Opened r(g.utf8(), profile("obd2"));
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t speed = r.find("Vehicle Speed");
    ASSERT_NE(speed, UINT32_MAX);
    EXPECT_EQ(r.find("RPM"), UINT32_MAX) << "one byte holds no RPM";
    ecuio_recording_test_set_cache_limit(r.r, 0);
    const auto c = r.columns(speed, 2000000, 3000000, 10);
    EXPECT_EQ(c[1].samples, 1u);
    EXPECT_EQ(c[1].lowest, 50.0);
}

TEST(RecordingFramesTest, ASecondReadAgainTakesItsPastFunctionsFromItsMark)
{
    const std::string file = R"({
  "havne_signals": 2,
  "name": "Frames test",
  "source": { "name": "Written for the test" },
  "ecus": [ { "id": "pcm", "rx": "7E8" } ],
  "signals": [
    { "key": "a", "name": "Input A", "ecu": "pcm",
      "read": { "service": "22", "number": "1111" },
      "field": { "byte": 0, "bits": 8 } },
    { "key": "b", "name": "Input B", "ecu": "pcm",
      "read": { "service": "22", "number": "2222" },
      "field": { "byte": 0, "bits": 8 } },
    { "key": "d", "name": "Total A", "kind": "computed", "expr": "a - b" },
    { "key": "f", "name": "Total A and B", "kind": "computed",
      "expr": "d + b" }
  ]
})";
    ecuio_signal_file_t* sf = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(file.data(), file.size(), &sf), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_signal_set_t* loaded = ecuio_signal_file_set(sf);
    std::vector<ecuio_signal_def_t> defs(loaded->defs,
                                         loaded->defs + loaded->count);
    std::vector<ecuio_computed_t> computed(
        loaded->computed, loaded->computed + loaded->computed_count);
    for (const ecuio_signal_def_t& def : defs) {
        if (std::strcmp(def.name, "Total A") == 0) {
            ecuio_computed_t& c = computed[def.table_first];
            const uint16_t a = defs[0].id;
            std::memset(&c, 0, sizeof c);
            c.input_ids[0] = a;
            c.input_count = 1;
            c.steps[0] = ECUIO_COMPUTED_PUSH_INPUT | 0u;
            c.steps[1] = ECUIO_COMPUTED_TOTAL;
            c.step_count = 2;
        }
    }
    ASSERT_STREQ(defs[0].name, "Input A");
    ecuio_signal_set_t set = *loaded;
    set.defs = defs.data();
    set.computed = computed.data();
    ASSERT_EQ(ecuio_validate_signal_set(&set, nullptr), 0);
    Folder f;
    std::string csv = kFramesHeader;
    for (uint64_t s = 0; s < 5; ++s) {
        const uint64_t t = s * 1000000;
        csv += row(t + 100000, 0x7E8,
                   {0x62, 0x11, 0x11, static_cast<uint8_t>(50 + s)},
                   ECUIO_FRAME_FLAG_REASSEMBLED);
        csv += row(t + 600000, 0x7E8,
                   {0x62, 0x22, 0x22, static_cast<uint8_t>(10 + s)},
                   ECUIO_FRAME_FLAG_REASSEMBLED);
    }
    f.write("frames.csv", csv);
    Opened r(f.utf8(), &set);
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t d = r.find("Total A");
    const uint32_t chained = r.find("Total A and B");
    ASSERT_NE(d, UINT32_MAX);
    ASSERT_NE(chained, UINT32_MAX);
    EXPECT_EQ(r.signal(d).samples, 5u) << "a's frames alone feed it";
    EXPECT_EQ(r.signal(d).highest, 50.5 * 4 + 6.0);
    ecuio_recording_test_set_cache_limit(r.r, 0);
    for (uint64_t s = 1; s < 5; ++s) {
        const uint64_t t = s * 1000000;
        const double sum = 50.5 * static_cast<double>(s) +
                           static_cast<double>(s * (s - 1) / 2);
        const auto c = r.columns(d, t, t + 1000000, 10);
        EXPECT_EQ(c[1].samples, 1u) << "second " << s;
        EXPECT_EQ(c[1].lowest, sum) << "second " << s;
        const auto e = r.columns(chained, t, t + 1000000, 10);
        EXPECT_EQ(e[6].lowest, sum + 10.0 + static_cast<double>(s))
            << "b's frame takes no sample of a, second " << s;
    }
    ecuio_signal_file_free(sf);
}

TEST(RecordingFramesTest, ARecordingBegunAfterTheSingleRepliesSplitsAShortRecord)
{
    Folder f;
    std::string csv = kFramesHeader;
    for (uint64_t s = 0; s < 3; ++s) {
        csv += row(s * 1000000 + 100000, 0x7E8,
                   {0x41, 0x55, 0x80, 0x0C, 0x1A, static_cast<uint8_t>(s)},
                   ECUIO_FRAME_FLAG_REASSEMBLED);
    }
    f.write("frames.csv", csv);
    Opened r(f.utf8(), profile("obd2"));
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t rpm = r.find("RPM");
    const uint32_t trim = r.find("Rear O2 Short Trim B1");
    ASSERT_NE(rpm, UINT32_MAX) << "PID 55's one byte, then RPM";
    ASSERT_NE(trim, UINT32_MAX);
    EXPECT_EQ(r.find("Rear O2 Short Trim B3"), UINT32_MAX)
        << "no bank 3 byte, so no trim of 0C read as one";
    EXPECT_EQ(r.signal(rpm).samples, 3u);
    ecuio_recording_test_set_cache_limit(r.r, 0);
    for (uint64_t s = 0; s < 3; ++s) {
        const auto c = r.columns(rpm, s * 1000000, (s + 1) * 1000000, 1);
        EXPECT_EQ(c[0].lowest, (0x1A00 + s) / 4.0) << "second " << s;
        EXPECT_EQ(r.columns(trim, s * 1000000, (s + 1) * 1000000, 1)[0].lowest,
                  0.0)
            << s;
    }

    const auto pack = [](uint64_t s) {
        return row(s * 1000000 + 100000, 0x7E8,
                   {0x41, 0x06, 0x82, 0x0C, 0x0D, 0x32},
                   ECUIO_FRAME_FLAG_REASSEMBLED);
    };
    Folder g;
    g.write("frames.csv", kFramesHeader + pack(0) + pack(1));
    Opened idle(g.utf8(), profile("obd2"));
    ASSERT_EQ(idle.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t idle_rpm = idle.find("RPM");
    ASSERT_NE(idle_rpm, UINT32_MAX) << "a one-byte car at 844 rpm";
    EXPECT_EQ(idle.find("Vehicle Speed"), UINT32_MAX);
    EXPECT_EQ(idle.find("Short Term Fuel Trim B3"), UINT32_MAX);
    EXPECT_EQ(idle.columns(idle_rpm, 1000000, 2000000, 1)[0].lowest, 844.5);

    Folder h;
    h.write("frames.csv",
            kFramesHeader +
                row(100000, 0x7E8, {0x41, 0x06, 0x82, 0x7D},
                    ECUIO_FRAME_FLAG_REASSEMBLED) +
                pack(1) + pack(2));
    Opened both(h.utf8(), profile("obd2"));
    ASSERT_EQ(both.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t speed = both.find("Vehicle Speed");
    const uint32_t b3 = both.find("Short Term Fuel Trim B3");
    ASSERT_NE(speed, UINT32_MAX) << "seen answering both bytes: 06 and 0D";
    ASSERT_NE(b3, UINT32_MAX);
    EXPECT_EQ(both.find("RPM"), UINT32_MAX);
    ecuio_recording_test_set_cache_limit(both.r, 0);
    EXPECT_EQ(both.columns(speed, 2000000, 3000000, 1)[0].lowest, 50.0)
        << "read again from a mark that holds the table's length";
    EXPECT_EQ(both.columns(b3, 2000000, 3000000, 1)[0].lowest, -90.625);
}

TEST(RecordingFramesTest, TheOpenRefusesWhatItMust)
{
    Folder f;
    f.write("frames.csv", std::string(kFramesHeader) +
                              row(1000, 0x7E8, {0x04, 0x41, 0x0C, 0x1A, 0xF8}));
    const ecuio_signal_set_t* obd2 = profile("obd2");
    ecuio_recording_t* r = nullptr;
    const std::string folder = f.utf8();
    auto open = [&](const char* dir, const ecuio_signal_set_t* set,
                    ecuio_recording_t** out) {
        if (out != nullptr) {
            *out = reinterpret_cast<ecuio_recording_t*>(&f);
        }
        const ecuio_status_t rc =
            ecuio_recording_open_frames(dir, set, nullptr, nullptr, out);
        if (out != nullptr) {
            EXPECT_EQ(*out, nullptr);
        }
        return rc;
    };
    EXPECT_EQ(open(nullptr, obd2, &r), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(open(folder.c_str(), nullptr, &r), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(open(folder.c_str(), obd2, nullptr), ECUIO_ERR_NULL_ARGUMENT);
    ecuio_signal_set_t bad = *obd2;
    bad.layout_version = 0;
    EXPECT_EQ(open(folder.c_str(), &bad, &r), ECUIO_ERR_INVALID_ARGUMENT);

    Folder empty;
    const std::string none = empty.utf8();
    EXPECT_EQ(open(none.c_str(), obd2, &r), ECUIO_ERR_LOAD_FAILED);
    EXPECT_STREQ(ecuio_last_error_detail(), "the folder has no frames.csv");

    const struct {
        std::string text;
        const char* why;
    } refused[] = {
        {"host_us,signal,value,unit\n", "frames.csv's header row isn't "
                                        "host_us,timestamp_us,id,flags,data"},
        {std::string(kFramesHeader) + "5,5,0x7E8,0x0,04 41\n" +
             "4,4,0x7E8,0x0,04 41\n",
         "frames.csv line 3: host_us is earlier than the row before it"},
        {std::string(kFramesHeader) + "5,5,7E8,0x0,04 41\n",
         "frames.csv line 2: id isn't 0x-prefixed hex"},
    };
    for (const auto& c : refused) {
        f.write("frames.csv", c.text);
        EXPECT_EQ(open(folder.c_str(), obd2, &r), ECUIO_ERR_LOAD_FAILED);
        EXPECT_STREQ(ecuio_last_error_detail(), c.why);
        EXPECT_EQ(std::string(ecuio_last_error_detail()).find(folder),
                  std::string::npos);
    }

    f.write("events.log", "ecuio session recording, format 2 (ADR-0049)\n"
                          "signal  Gone,number,rpm,0,1\n\n");
    f.write("frames.csv", std::string(kFramesHeader) +
                              row(1000, 0x7E8, {0x04, 0x41, 0x0C, 0x1A, 0xF8}) +
                              "2000,2000,0x7E8,0x0,04 41 0C");
    Opened o(folder, obd2);
    ASSERT_EQ(o.rc, ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(o.info().rows_torn, 1u);
    EXPECT_EQ(o.info().format, ECUIO_RECORDING_FORMAT_CORE);
    EXPECT_EQ(o.info().signal_count, 1u);
    EXPECT_EQ(o.find("Gone"), UINT32_MAX);
    EXPECT_NE(o.find("RPM"), UINT32_MAX);

    f.write("events.log", "ecuio session recording, format 3 (ADR-0049)\n"
                          "label  Nothing,1,One\n\n");
    f.write("signals.csv", "host_us,signal,value,unit\n");
    EXPECT_EQ(Opened(folder, nullptr).rc, ECUIO_ERR_LOAD_FAILED)
        << "signals.csv's open refuses the label";
    Opened o3(folder, obd2);
    EXPECT_EQ(o3.rc, ECUIO_OK) << ecuio_last_error_detail();
}

