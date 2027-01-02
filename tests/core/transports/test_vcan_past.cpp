#include "../test_condition_recording_support.h"
#include "ecuio/sim.h"
#include "recording/recording_rows.h"
#include "test_vcan_fixture_support.h"
#include "vcan_session_support.h"
#include "vcan_sim.h"

#include <cstdint>
#include <cstring>
#include <utility>

namespace {
using namespace std::chrono_literals;
using vcan_bus::Sim;
using vcan_bus::wait_for;

constexpr char kFile[] = R"j({"havne_signals": 4, "name": "Past three ways",
 "source": {"name": "Havne's tests"},
 "ecus": [{"id": "pcm", "rx": "7E8"}],
 "signals": [
  {"key": "ld", "name": "Count", "ecu": "pcm",
   "read": {"service": "22", "number": "1000"},
   "field": {"byte": 0, "bits": 16}},
  {"key": "accel", "name": "Count Rate", "kind": "computed", "unit": "u/s",
   "expr": "rate(ld)"},
  {"key": "calm", "name": "Count Rate Smoothed", "kind": "computed",
   "unit": "u/s", "expr": "smooth(rate(ld), 0.3)"},
  {"key": "seen", "name": "Count Total", "kind": "computed", "unit": "u",
   "expr": "total(ld / 1000)"},
  {"key": "step", "name": "Count Step", "kind": "computed", "unit": "u",
   "expr": "ld - prev(ld)"}]})j";

constexpr char kConditions[] =
    R"({"havne_conditions": 1, "conditions": [
 {"key": "surge", "name": "Surge",
  "when": {"signal": ["key:accel"], "unit": "u/s", "above": 1000}},
 {"key": "fell", "name": "Fell",
  "when": {"signal": ["key:accel"], "unit": "u/s", "below": -1000}}]})";

struct Car {
    ecuio_signal_file_t* file = nullptr;
    std::string profile;
    uint16_t ld = 0, accel = 0, calm = 0, seen = 0, step = 0;

    Car()
    {
        EXPECT_EQ(ecuio_signal_file_load(kFile, sizeof kFile - 1, &file),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        if (file == nullptr) {
            return;
        }
        profile = ecuio_signal_file_profile(file);
        EXPECT_EQ(ecuio_profile_register(profile.c_str(),
                                         ecuio_signal_file_set(file), nullptr),
                  ECUIO_OK);
        ld = ecuio_signal_file_find(file, "ld")->id;
        accel = ecuio_signal_file_find(file, "accel")->id;
        calm = ecuio_signal_file_find(file, "calm")->id;
        seen = ecuio_signal_file_find(file, "seen")->id;
        step = ecuio_signal_file_find(file, "step")->id;
    }
    ~Car()
    {
        EXPECT_EQ(ecuio_profile_unregister(profile.c_str()), ECUIO_OK);
        ecuio_signal_file_free(file);
    }
    Car(const Car&) = delete;
    Car& operator=(const Car&) = delete;
    const ecuio_signal_set_t* set() const { return ecuio_signal_file_set(file); }
    std::vector<std::pair<uint16_t, const char*>> outputs() const
    {
        return {{ld, "Count"},
                {accel, "Count Rate"},
                {calm, "Count Rate Smoothed"},
                {seen, "Count Total"},
                {step, "Count Step"}};
    }
    void judge(ecuio_session_t* s) const
    {
        ecuio_condition_set_t* conditions = nullptr;
        ASSERT_EQ(ecuio_condition_set_load(kConditions, sizeof kConditions - 1,
                                           &conditions),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(ecuio_session_set_conditions(s, conditions, file), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_condition_set_free(conditions);
    }
};

struct Batch {
    uint64_t t = 0;
    std::vector<std::pair<uint16_t, double>> values;
    const double* find(uint16_t id) const
    {
        for (const auto& v : values) {
            if (v.first == id) {
                return &v.second;
            }
        }
        return nullptr;
    }
};

struct Tap {
    std::mutex m;
    std::vector<Batch> batches;
    std::vector<ecuio_condition_event_t> events;
    std::atomic<uint64_t> frames{0};

    static void on_values(const ecuio_value_batch_t* b, void* user)
    {
        Tap* self = static_cast<Tap*>(user);
        Batch batch;
        batch.t = b->timestamp_us;
        for (uint32_t i = 0; i < b->count; ++i) {
            batch.values.emplace_back(b->values[i].signal_id,
                                      b->values[i].value);
        }
        std::lock_guard<std::mutex> lock(self->m);
        self->batches.push_back(std::move(batch));
    }
    static void on_events(const ecuio_condition_event_t* e, uint32_t count,
                          void* user)
    {
        Tap* self = static_cast<Tap*>(user);
        std::lock_guard<std::mutex> lock(self->m);
        self->events.insert(self->events.end(), e, e + count);
    }
    static void on_frame(const ecuio_frame_t*, void* user)
    {
        static_cast<Tap*>(user)->frames.fetch_add(1);
    }
    void listen(ecuio_session_t* s)
    {
        EXPECT_EQ(ecuio_register_values_callback(s, on_values, this),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_register_conditions_callback(s, on_events, this),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_register_frame_callback(s, on_frame, this), ECUIO_OK);
    }
    size_t size()
    {
        std::lock_guard<std::mutex> lock(m);
        return batches.size();
    }
};

std::string text_of(double v)
{
    std::string s;
    ecuio_recording_rows::append_value(s, v);
    return s;
}

uint64_t bits_of(double v)
{
    uint64_t b = 0;
    std::memcpy(&b, &v, sizeof b);
    return b;
}

void wave(Sim& sim, uint16_t id, int from, int to)
{
    for (int i = from; i < to; ++i) {
        const int phase = i % 40;
        EXPECT_EQ(ecuio_sim_set_value(sim.get(), id,
                                      (phase < 20 ? phase : 40 - phase) * 100.0),
                  ECUIO_OK);
        std::this_thread::sleep_for(20ms);
    }
}

uint64_t first_row_us(const fs::path& folder)
{
    uint64_t first = UINT64_MAX;
    ecuio_frames_read_t read{};
    EXPECT_EQ(
        ecuio_recording_read_frames(
            folder.generic_u8string().c_str(), 0, 0,
            [](void* user, const ecuio_frame_t* f, uint64_t) {
                uint64_t* at = static_cast<uint64_t*>(user);
                *at = *at == UINT64_MAX ? f->timestamp_us : *at;
                return 0;
            },
            &first, &read),
        ECUIO_OK);
    return first;
}

struct Live {
    Root root;
    Tap tap;
    fs::path folder;
    ecuio_recorder_state_t state{};

    void run(const Car& car, int steps, int attach_at)
    {
        Sim sim("mock://sim?profile=" + car.profile + "&seed=5");
        ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
        vcan_bus::SocketSession s("?profile=" + car.profile +
                                  "&identify=0&diagnose=0");
        ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
        tap.listen(s.get());
        ecuio_recorder_t* recorder = open_recorder(root);
        ASSERT_NE(recorder, nullptr);
        folder = folder_of(recorder);
        if (attach_at == 0) {
            car.judge(s.get());
            ASSERT_EQ(ecuio_session_record(s.get(), recorder), ECUIO_OK)
                << ecuio_last_error_detail();
        }
        ASSERT_EQ(ecuio_session_start(s.get()), ECUIO_OK);
        wave(sim, car.ld, 0, attach_at);
        if (attach_at != 0) {
            ASSERT_EQ(ecuio_session_record(s.get(), recorder), ECUIO_OK)
                << ecuio_last_error_detail();
        }
        wave(sim, car.ld, attach_at, steps);
        ecuio_session_close(s.get());
        EXPECT_EQ(ecuio_recorder_get_state(recorder, &state), ECUIO_OK);
        close_recorder(&recorder);
        EXPECT_EQ(state.records_dropped, 0u);
    }
};

struct Replay {
    Tap tap;
    ecuio_replay_faults_t faults{};

    void run(const Car& car, const fs::path& folder, const std::string& query,
             bool judged)
    {
        Session s(("replay://" + folder.generic_u8string() +
                   "?speed=max&profile=" + car.profile + query)
                      .c_str());
        ASSERT_NE(s.s, nullptr);
        tap.listen(s.s);
        if (judged) {
            car.judge(s.s);
        }
        ecuio_session_info_t info{};
        ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(s.s), ECUIO_OK);
        EXPECT_TRUE(wait_for(
            [&] {
                EXPECT_EQ(ecuio_session_get_replay_faults(s.s, &faults),
                          ECUIO_OK);
                return tap.frames.load() + faults.dropped + faults.overflowed >=
                       info.replay_frames;
            },
            30000ms))
            << "every row delivered or dropped";
        for (size_t seen = SIZE_MAX; seen != tap.size();) {
            seen = tap.size();
            std::this_thread::sleep_for(150ms);
        }
    }
};

struct Past {
    enum Kind { Prev, Rate, Smooth, Total } kind;
    double seconds = 0;
    double last = 0, out = 0;
    uint64_t last_us = 0;
    bool sampled = false, has_out = false;

    explicit Past(Kind k, double s = 0) : kind(k), seconds(s) {}

    bool run(bool fed, double x, uint64_t t, double* result)
    {
        const bool after = !sampled || t > last_us;
        const bool fresh = sampled && t - last_us <= ECUIO_VALUE_STALE_US;
        if (!fed || !after) {
            *result = out;
            return has_out && (kind == Total || !after || fresh);
        }
        const double dt = static_cast<double>(t - last_us) / 1e6;
        const double before = last;
        const double sum = has_out ? out : 0.0;
        const bool had = has_out;
        last = x;
        last_us = t;
        sampled = true;
        has_out = true;
        switch (kind) {
        case Prev:
            has_out = fresh;
            out = before;
            break;
        case Rate:
            has_out = fresh;
            out = (x - before) / dt;
            break;
        case Smooth:
            out = fresh && had ? out + (x - out) * (dt / (seconds + dt)) : x;
            break;
        case Total:
            out = fresh ? sum + (before + x) / 2.0 * dt : sum;
            break;
        }
        *result = out;
        return has_out;
    }
};

void expect_as_the_table_says(const Car& car, const std::vector<Batch>& got)
{
    Past accel(Past::Rate), calm(Past::Smooth, 0.3), seen(Past::Total),
        step(Past::Prev);
    uint64_t before = 0;
    size_t worked = 0;
    for (const Batch& b : got) {
        const double* x = b.find(car.ld);
        if (x == nullptr) {
            EXPECT_TRUE(b.find(car.accel) == nullptr) << b.t;
            continue;
        }
        ASSERT_TRUE(worked == 0 || b.t > before) << "the table's frames advance";
        before = b.t;
        ++worked;
        double r = 0, p = 0, s = 0, t = 0;
        const bool has_rate = accel.run(true, *x, b.t, &r);
        const bool has_prev = step.run(true, *x, b.t, &p);
        const bool has_calm = calm.run(has_rate, r, b.t, &s);
        ASSERT_TRUE(seen.run(true, *x / 1000.0, b.t, &t));
        const std::pair<uint16_t, std::pair<bool, double>> want[] = {
            {car.accel, {has_rate, r}},
            {car.calm, {has_calm, s}},
            {car.seen, {true, t}},
            {car.step, {has_prev, *x - p}}};
        for (const auto& w : want) {
            const double* g = b.find(w.first);
            EXPECT_EQ(g != nullptr, w.second.first) << w.first << " at " << b.t;
            if (g != nullptr && w.second.first) {
                EXPECT_EQ(bits_of(*g), bits_of(w.second.second))
                    << w.first << " at " << b.t;
            }
        }
    }
    EXPECT_GT(worked, 20u);
}

std::vector<Batch> from_row(const std::vector<Batch>& live, uint64_t from)
{
    std::vector<Batch> out;
    for (const Batch& b : live) {
        if (b.t >= from) {
            out.push_back(b);
            out.back().t -= from;
        }
    }
    return out;
}

void expect_same_batches(const Car& car, const std::vector<Batch>& a,
                         const std::vector<Batch>& b)
{
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); ++i) {
        EXPECT_EQ(a[i].t, b[i].t) << i;
        for (const auto& out : car.outputs()) {
            const double* x = a[i].find(out.first);
            const double* y = b[i].find(out.first);
            ASSERT_EQ(x != nullptr, y != nullptr) << out.second << " at " << i;
            if (x != nullptr) {
                EXPECT_EQ(bits_of(*x), bits_of(*y)) << out.second << " at " << i;
            }
        }
    }
}

std::vector<std::string> sample_texts(const fs::path& folder, const Car& car,
                                      const char* key, bool through_frames)
{
    std::vector<std::string> out;
    ecuio_recording_t* r = nullptr;
    const std::string f = folder.generic_u8string();
    EXPECT_EQ(through_frames ? ecuio_recording_open_frames(f.c_str(), car.set(),
                                                           nullptr, nullptr, &r)
                             : ecuio_recording_open(f.c_str(), nullptr, nullptr,
                                                    &r),
              ECUIO_OK)
        << ecuio_last_error_detail();
    uint32_t k = 0;
    if (r == nullptr) {
        return out;
    }
    if (ecuio_recording_find_signal(r, key, &k) != ECUIO_OK) {
        ADD_FAILURE() << key << ": " << ecuio_last_error_detail();
        ecuio_recording_close(r);
        return out;
    }
    ecuio_recording_signal_t sig{};
    EXPECT_EQ(ecuio_recording_get_signal(r, k, &sig), ECUIO_OK);
    uint64_t t = sig.first_us;
    while (t != ECUIO_RECORDING_NONE && out.size() < sig.samples + 1) {
        char buf[64];
        uint64_t at = 0;
        EXPECT_EQ(ecuio_recording_text_at(r, k, t, buf, sizeof buf, &at),
                  ECUIO_OK);
        EXPECT_EQ(at, t);
        out.emplace_back(buf);
        EXPECT_EQ(ecuio_recording_step(r, k, t, ECUIO_RECORDING_STEP_FORWARD,
                                       &t),
                  ECUIO_OK);
    }
    EXPECT_EQ(out.size(), sig.samples);
    ecuio_recording_close(r);
    return out;
}

std::vector<std::string> live_texts(const std::vector<Batch>& batches,
                                    uint16_t id)
{
    std::vector<std::string> out;
    for (const Batch& b : batches) {
        if (const double* v = b.find(id)) {
            out.push_back(text_of(*v));
        }
    }
    return out;
}

int keep_event(void* user, const ecuio_condition_event_t* e)
{
    static_cast<std::vector<ecuio_condition_event_t>*>(user)->push_back(*e);
    return 0;
}

void expect_same_events(const std::vector<ecuio_condition_event_t>& a,
                        const std::vector<ecuio_condition_event_t>& b,
                        uint64_t b_from)
{
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); ++i) {
        EXPECT_EQ(a[i].timestamp_us, b[i].timestamp_us + b_from) << i;
        EXPECT_EQ(a[i].condition, b[i].condition) << i;
        EXPECT_EQ(a[i].state, b[i].state) << i;
        EXPECT_EQ(a[i].flags, b[i].flags) << i;
        EXPECT_EQ(a[i].term, b[i].term) << i;
        EXPECT_EQ(bits_of(a[i].value), bits_of(b[i].value)) << i;
    }
}

class PastThreeWaysTest : public vcan_bus::RequireBus
{};
}

TEST_F(PastThreeWaysTest, ALiveSessionItsReplayAndItsReadBackAgree)
{
    const Car car;
    Live live;
    live.run(car, 200, 0);
    ASSERT_FALSE(live.folder.empty());
    const std::vector<Batch> session = live.tap.batches;
    expect_as_the_table_says(car, session);
    const uint64_t start = first_row_us(live.folder);
    ASSERT_NE(start, UINT64_MAX);
    ASSERT_GE(live.tap.events.size(), 8u) << "the set's two conditions moved";

    Replay again;
    again.run(car, live.folder, "", true);
    expect_same_batches(car, from_row(session, start), again.tap.batches);
    expect_same_events(live.tap.events, again.tap.events, start);

    for (const bool through_frames : {false, true}) {
        SCOPED_TRACE(through_frames ? "the frames decoded" : "signals.csv");
        for (const auto& out : car.outputs()) {
            EXPECT_EQ(sample_texts(live.folder, car, out.second,
                                   through_frames),
                      live_texts(session, out.first))
                << out.second << " as signals.csv holds it";
        }
    }

    std::vector<ecuio_condition_event_t> judged;
    ecuio_condition_set_t* set = nullptr;
    ASSERT_EQ(ecuio_condition_set_load(kConditions, sizeof kConditions - 1,
                                       &set),
              ECUIO_OK);
    ecuio_recording_evaluation_t sum{};
    ASSERT_EQ(ecuio_recording_evaluate(live.folder.generic_u8string().c_str(),
                                       set, car.set(), car.file, keep_event,
                                       &judged, &sum),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_condition_set_free(set);
    expect_same_events(live.tap.events, judged, 0);
    const std::vector<Cond> lines = cond_lines(live.folder);
    ASSERT_EQ(lines.size(), live.tap.events.size());
    for (size_t i = 0; i < lines.size(); ++i) {
        const ecuio_condition_event_t& e = live.tap.events[i];
        EXPECT_EQ(lines[i].key, e.condition == 0 ? "surge" : "fell") << i;
        EXPECT_EQ(lines[i].state, e.state == ECUIO_CONDITION_ON ? "on" : "off")
            << i;
        EXPECT_EQ(lines[i].t_us, e.timestamp_us) << i;
        EXPECT_EQ(lines[i].term, e.term) << i;
        EXPECT_EQ(lines[i].value, text_of(e.value)) << i;
    }
}

TEST_F(PastThreeWaysTest, AReplayWithFaultsHoldsTheTableOnWhatItDelivers)
{
    const Car car;
    Live live;
    live.run(car, 150, 0);
    ASSERT_FALSE(live.folder.empty());
    size_t whole = 0;
    for (const Batch& b : live.tap.batches) {
        whole += b.find(car.ld) != nullptr ? 1 : 0;
    }
    for (const char* faults :
         {"drop:20", "stall:4:3500", "truncate:20", "drop:10,truncate:10"}) {
        SCOPED_TRACE(faults);
        Replay r;
        r.run(car, live.folder, std::string("&seed=3&faults=") + faults, false);
        expect_as_the_table_says(car, r.tap.batches);
        size_t delivered = 0;
        size_t alone = 0;
        for (const Batch& b : r.tap.batches) {
            delivered += b.find(car.ld) != nullptr ? 1 : 0;
            alone += b.find(car.ld) != nullptr && b.find(car.accel) == nullptr
                         ? 1
                         : 0;
        }
        if (std::strstr(faults, "stall") != nullptr) {
            EXPECT_GT(r.faults.stalled, 0u);
            EXPECT_GE(alone, 2u) << "the first sample and a gap past 3 s";
            EXPECT_EQ(delivered, whole) << "a stall only moves rows";
        } else {
            EXPECT_GT(r.faults.dropped + r.faults.truncated, 0u);
            EXPECT_LT(delivered, whole) << "a cut reply is no sample";
        }
    }
}

TEST_F(PastThreeWaysTest, ARecordingBegunMidSessionIsReadWithEachCallEmpty)
{
    const Car car;
    Live live;
    live.run(car, 200, 100);
    ASSERT_FALSE(live.folder.empty());
    const uint64_t start = first_row_us(live.folder);
    ASSERT_NE(start, UINT64_MAX);
    const std::vector<Batch> recorded = from_row(live.tap.batches, start);
    size_t first = 0;
    while (first < recorded.size() && recorded[first].find(car.ld) == nullptr) {
        ++first;
    }
    ASSERT_LT(first + 2, recorded.size());
    const double* carried = recorded[first].find(car.seen);
    ASSERT_NE(carried, nullptr);
    EXPECT_GT(*carried, 0.0) << "the session had been totalling";
    EXPECT_NE(recorded[first].find(car.accel), nullptr)
        << "and had a sample before the recording's first";

    Replay again;
    again.run(car, live.folder, "", false);
    ASSERT_EQ(again.tap.batches.size(), recorded.size());
    const Batch& begun = again.tap.batches[first];
    EXPECT_TRUE(begun.find(car.accel) == nullptr) << "no sample before it";
    EXPECT_TRUE(begun.find(car.step) == nullptr);
    ASSERT_NE(begun.find(car.seen), nullptr);
    EXPECT_EQ(*begun.find(car.seen), 0.0) << "a total starts at 0";
    for (size_t i = first + 1; i < recorded.size(); ++i) {
        const Batch& was = recorded[i];
        const Batch& now = again.tap.batches[i];
        if (was.find(car.ld) == nullptr) {
            continue;
        }
        for (const uint16_t id : {car.accel, car.step}) {
            ASSERT_EQ(was.find(id) != nullptr, now.find(id) != nullptr) << i;
            if (was.find(id) != nullptr) {
                EXPECT_EQ(bits_of(*was.find(id)), bits_of(*now.find(id)))
                    << id << " at " << i;
            }
        }
        ASSERT_NE(now.find(car.seen), nullptr);
        EXPECT_NEAR(*now.find(car.seen), *was.find(car.seen) - *carried,
                    1e-9)
            << "the same sum less what came before";
    }

    const std::string rows = text_of(*carried);
    const auto kept = sample_texts(live.folder, car, "Count Total", false);
    const auto read = sample_texts(live.folder, car, "Count Total", true);
    ASSERT_FALSE(kept.empty());
    ASSERT_FALSE(read.empty());
    EXPECT_EQ(kept.front(), rows) << "signals.csv keeps what the session showed";
    EXPECT_EQ(read.front(), "0")
        << "its frames read with every call empty";
}
