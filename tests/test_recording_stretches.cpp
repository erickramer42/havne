// File/layer: tests/test_recording_stretches.cpp | test_core, Qt-free, C++17
// Testing: UNIT: RecordingStretchesTest (test_core)

#include "test_recording_support.h"

// ---- The navigation aids (ADR-0056's appendix "the navigation aids") -----

namespace {

/* A signal of a written drive: its name, unit, rank and value by ms */
struct Track {
    const char* name;
    const char* unit;
    unsigned rank;
    double (*at)(uint64_t ms);
};

/* Every track sampled each 100 ms from 0 to end_ms */
void write_drive(const Folder& f, const std::vector<Track>& tracks,
                 uint64_t end_ms)
{
    std::vector<std::string> lines;
    for (const Track& t : tracks) {
        lines.push_back(std::string(t.name) + ",number," + t.unit + ",1," +
                        std::to_string(t.rank));
    }
    f.write("events.log", events_v2(lines));
    std::string csv = std::string(kBom) + rows::kSignalsHeader + "\n";
    for (uint64_t ms = 0; ms <= end_ms; ms += 100) {
        for (const Track& t : tracks) {
            csv += std::to_string(ms * 1000) + "," + t.name + ",";
            rows::append_value(csv, t.at(ms));
            csv += std::string(",") + t.unit + "\n";
        }
    }
    f.write("signals.csv", csv);
}

/* A pull from 5 s (40 to 110 km/h by 10 s, then the limiter's flat speed
 * to 12 s) and a cruise from 20 s to 45 s at 100 km/h, 30 km/h between */
double drive_speed(uint64_t ms)
{
    if (ms < 5000) {
        return 40.0;
    }
    if (ms < 10000) {
        return 40.0 + static_cast<double>(ms - 5000) * 0.014;
    }
    if (ms < 12000) {
        return 110.0;
    }
    if (ms >= 20000 && ms < 45000) {
        return (ms / 100) % 2 == 0 ? 99.6 : 100.4;
    }
    return 30.0;
}

double drive_throttle(uint64_t ms)
{
    if (ms >= 5000 && ms < 12000) {
        return 95.0;
    }
    if (ms >= 20000 && ms < 45000) {
        return (ms / 100) % 2 == 0 ? 19.0 : 21.0;
    }
    return 10.0;
}

double drive_rpm(uint64_t ms)
{
    return 1000.0 + drive_speed(ms) * 40.0;
}

/* Both kinds, the pull ending at top speed, which the drive fixture's
 * expectations below assume */
ecuio_stretch_rules_t both_kinds()
{
    ecuio_stretch_rules_t r{};
    r.kinds = ECUIO_STRETCH_PULLS | ECUIO_STRETCH_CRUISES;
    r.flags = ECUIO_STRETCH_PULL_ENDS_AT_TOP_SPEED;
    r.throttle = UINT32_MAX;
    r.engine_load = UINT32_MAX;
    r.vehicle_speed = UINT32_MAX;
    r.engine_speed = UINT32_MAX;
    return r;
}

std::vector<ecuio_recording_stretch_t>
stretches_of(const Reader& r, const ecuio_stretch_rules_t& rules, uint64_t from,
             uint64_t to)
{
    uint32_t n = 99;
    EXPECT_EQ(ecuio_recording_stretches(r.r, &rules, from, to, nullptr, 0, &n),
              ECUIO_OK);
    std::vector<ecuio_recording_stretch_t> out(n);
    uint32_t again = 0;
    EXPECT_EQ(
        ecuio_recording_stretches(r.r, &rules, from, to, out.data(), n, &again),
        ECUIO_OK);
    EXPECT_EQ(again, n);
    return out;
}

uint32_t role_of(const Reader& r, uint32_t role)
{
    uint32_t at = 7;
    EXPECT_EQ(ecuio_recording_role_signal(r.r, role, &at), ECUIO_OK);
    return at;
}

/* A road log's shape: every signal read in one poll loop at 3 to 4 Hz,
 * its steps uneven. The instants the cases measure from are sampled
 * exactly, the loop's own sample within 100 ms of one left out. */
const uint64_t kLogInstants[] = {12000, 13300, 20000, 24000, 24925, 28000,
                                 34000, 37000, 38400, 41000, 43200, 47000};

std::vector<uint64_t> log_times(uint64_t end_ms)
{
    static const uint64_t kSteps[] = {250, 330, 290, 310, 270};
    std::vector<uint64_t> out(std::begin(kLogInstants), std::end(kLogInstants));
    size_t n = 0;
    for (uint64_t ms = 0; ms <= end_ms; ms += kSteps[n++ % 5]) {
        bool near = false;
        for (uint64_t at : kLogInstants) {
            near = near || (ms > at ? ms - at : at - ms) < 100;
        }
        if (!near) {
            out.push_back(ms);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

void write_log(const Folder& f, const std::vector<Track>& tracks,
               uint64_t end_ms)
{
    std::vector<std::string> lines;
    for (const Track& t : tracks) {
        lines.push_back(std::string(t.name) + ",number," + t.unit + ",1," +
                        std::to_string(t.rank));
    }
    f.write("events.log", events_v2(lines));
    std::string csv = std::string(kBom) + rows::kSignalsHeader + "\n";
    for (uint64_t ms : log_times(end_ms)) {
        for (const Track& t : tracks) {
            csv += std::to_string(ms * 1000) + "," + t.name + ",";
            rows::append_value(csv, t.at(ms));
            csv += std::string(",") + t.unit + "\n";
        }
    }
    f.write("signals.csv", csv);
}

/* The value at ms on the line through knots, held past its ends */
double along(const std::vector<std::pair<uint64_t, double>>& knots, uint64_t ms)
{
    if (ms <= knots.front().first) {
        return knots.front().second;
    }
    for (size_t i = 1; i < knots.size(); ++i) {
        if (ms <= knots[i].first) {
            const double span =
                static_cast<double>(knots[i].first - knots[i - 1].first);
            return knots[i - 1].second +
                   (knots[i].second - knots[i - 1].second) *
                       static_cast<double>(ms - knots[i - 1].first) / span;
        }
    }
    return knots.back().second;
}

/* The log's drive. Part throttle through 3000 rpm from 4 s to 9 s; a
 * stab at the throttle from 12 s to 13.3 s (+8 km/h, +180 rpm); a pull
 * through an upshift from 20 s to 28 s, the lift between its gears 925 ms
 * from its first sample to the next at the level, engine speed ending
 * under where it began; a pull from 34 s whose lift is 1.4 s; and 2.2 s
 * after that one's throttle closes, a pull in top gear from 43.2 s to
 * 47 s (+15 km/h, +2000 rpm). */
double log_throttle(uint64_t ms)
{
    if (ms >= 12000 && ms <= 13300) {
        return 90.0;
    }
    if ((ms >= 20000 && ms < 24000) || (ms >= 24925 && ms <= 28000) ||
        (ms >= 34000 && ms < 37000) || (ms >= 38400 && ms < 41000) ||
        (ms >= 43200 && ms <= 47000)) {
        return 95.0;
    }
    if (ms >= 4000 && ms < 9000) {
        return 45.0;
    }
    return (ms >= 24000 && ms < 24925) || (ms >= 37000 && ms < 38400) ? 20.0
                                                                      : 12.0;
}

double log_speed(uint64_t ms)
{
    return along({{4000, 50.0},
                  {9000, 65.0},
                  {12000, 65.0},
                  {13300, 73.0},
                  {20000, 90.0},
                  {24000, 112.0},
                  {24925, 114.0},
                  {28000, 130.0},
                  {34000, 80.0},
                  {37000, 100.0},
                  {38400, 101.0},
                  {41000, 118.0},
                  {43200, 120.0},
                  {47000, 135.0}},
                 ms);
}

const uint64_t kLogEndMs = 52000;

ecuio_stretch_rules_t pulls_only()
{
    ecuio_stretch_rules_t r = both_kinds();
    r.kinds = ECUIO_STRETCH_PULLS;
    return r;
}

} // namespace

TEST(RecordingStretchesTest, EachRoleIsPickedByItsUnitAndName)
{
    Folder f;
    f.write(
        "events.log",
        events_v2({"Commanded Throttle,number,%,1,0",
                   "Relative Throttle Position,number,%,1,0",
                   "Throttle Position,number,%,1,0",
                   "Accelerator Pedal D,number,%,1,3",
                   "Engine Load,number,%,1,0", "Wheel Speed,number,MPH,1,0",
                   "Engine Speed,number,RPM,0,0", "Speed Note,text,km/h,0,0"}));
    f.write("signals.csv", std::string(kBom) + rows::kSignalsHeader +
                               "\n"
                               "1000,Commanded Throttle,1,%\n"
                               "1000,Relative Throttle Position,1,%\n"
                               "1000,Throttle Position,1,%\n"
                               "1000,Accelerator Pedal D,1,%\n"
                               "1000,Engine Load,1,%\n"
                               "1000,Wheel Speed,1,MPH\n"
                               "1000,Engine Speed,800,RPM\n"
                               "1000,Speed Note,x,km/h\n");
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(role_of(r, ECUIO_RECORDING_ROLE_THROTTLE),
              r.index_of("Accelerator Pedal D"))
        << "the ranked one, neither relative nor commanded";
    EXPECT_EQ(role_of(r, ECUIO_RECORDING_ROLE_ENGINE_LOAD),
              r.index_of("Engine Load"));
    EXPECT_EQ(role_of(r, ECUIO_RECORDING_ROLE_VEHICLE_SPEED),
              r.index_of("Wheel Speed"))
        << "mph in any case, never a text signal";
    EXPECT_EQ(role_of(r, ECUIO_RECORDING_ROLE_ENGINE_SPEED),
              r.index_of("Engine Speed"));

    uint32_t at = 0;
    EXPECT_EQ(ecuio_recording_role_signal(r.r, 0, &at),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recording_role_signal(r.r, 5, &at),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recording_role_signal(nullptr, 1, &at),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_role_signal(r.r, 1, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);

    Folder none;
    write_span_folder(none);
    Reader n(none.utf8());
    ASSERT_EQ(n.rc, ECUIO_OK);
    EXPECT_EQ(role_of(n, ECUIO_RECORDING_ROLE_THROTTLE), UINT32_MAX);
    EXPECT_EQ(role_of(n, ECUIO_RECORDING_ROLE_VEHICLE_SPEED), UINT32_MAX);
}

namespace {

/* A cancel that stops at its nth ask (0: never), counting its asks */
struct StopAt {
    int at = 0;
    int asked = 0;
    static int ask(void* user)
    {
        auto* s = static_cast<StopAt*>(user);
        return ++s->asked == s->at ? 1 : 0;
    }
};

} // namespace

/* find_with asks its cancel once the arguments pass and before each
 * second whose rows it reads, never one its summary passes by: a stop at
 * each ask ends the search CANCELED with nothing found */
TEST(RecordingStretchesTest, ACancelStopsAFindAtItsNextSecond)
{
    Folder f;
    write_drive(f,
                {{"Throttle Position", "%", 0, drive_throttle},
                 {"Vehicle Speed", "km/h", 0, drive_speed},
                 {"RPM", "rpm", 0, drive_rpm}},
                60000);
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_recording_find_t rising = threshold(
        r.index_of("Vehicle Speed"), 100, 0, ECUIO_RECORDING_FIND_RISING);
    const uint64_t plain = r.find(rising, 0);
    ASSERT_EQ(plain, 9300000u);

    StopAt never;
    uint64_t at = 0;
    ASSERT_EQ(
        ecuio_recording_find_with(r.r, &rising, 0, StopAt::ask, &never, &at),
        ECUIO_OK);
    EXPECT_EQ(at, plain);
    EXPECT_EQ(never.asked, 3)
        << "once, then second 0 that arms it and second 9 that fires";
    for (int k = 1; k <= never.asked; ++k) {
        StopAt stop{k};
        at = 0;
        EXPECT_EQ(
            ecuio_recording_find_with(r.r, &rising, 0, StopAt::ask, &stop, &at),
            ECUIO_ERR_CANCELED);
        EXPECT_EQ(at, ECUIO_RECORDING_NONE);
        EXPECT_EQ(stop.asked, k);
        EXPECT_STREQ(ecuio_last_error_detail(), "the search was canceled");
    }

    /* An engine start and a marker ask once before they look */
    ecuio_recording_find_t start{};
    start.kind = ECUIO_RECORDING_FIND_ENGINE_START;
    ecuio_recording_find_t marker{};
    marker.kind = ECUIO_RECORDING_FIND_MARKER;
    marker.label_utf8 = "lap";
    for (const ecuio_recording_find_t* what : {&start, &marker}) {
        StopAt once;
        EXPECT_EQ(
            ecuio_recording_find_with(r.r, what, 0, StopAt::ask, &once, &at),
            ECUIO_OK);
        EXPECT_GE(once.asked, 1);
        StopAt first{1};
        EXPECT_EQ(
            ecuio_recording_find_with(r.r, what, 0, StopAt::ask, &first, &at),
            ECUIO_ERR_CANCELED);
        EXPECT_EQ(at, ECUIO_RECORDING_NONE);
        EXPECT_EQ(first.asked, 1);
    }

    /* A refusal comes before any ask; a NULL cancel is the plain call */
    StopAt refused;
    ecuio_recording_find_t bad = rising;
    bad.flags = 1;
    EXPECT_EQ(
        ecuio_recording_find_with(r.r, &bad, 0, StopAt::ask, &refused, &at),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(refused.asked, 0);
    ASSERT_EQ(ecuio_recording_find_with(r.r, &rising, 0, nullptr, nullptr, &at),
              ECUIO_OK);
    EXPECT_EQ(at, plain);

    /* stretches_with asks the same way before each second's rows: never
     * stopping gives the plain call's stretches, a stop at each ask ends
     * the call there with a count of 0, a refusal asks nothing and a
     * NULL cancel is the plain call */
    ecuio_stretch_rules_t rules = both_kinds();
    const std::vector<ecuio_recording_stretch_t> stretched =
        stretches_of(r, rules, 0, 60000000);
    ASSERT_EQ(stretched.size(), 2u);
    StopAt whole;
    ecuio_recording_stretch_t got[4] = {};
    uint32_t n = 0;
    ASSERT_EQ(ecuio_recording_stretches_with(r.r, &rules, 0, 60000000,
                                             StopAt::ask, &whole, got, 4, &n),
              ECUIO_OK);
    ASSERT_EQ(n, 2u);
    for (uint32_t k = 0; k < n; ++k) {
        EXPECT_EQ(got[k].from_us, stretched[k].from_us);
        EXPECT_EQ(got[k].to_us, stretched[k].to_us);
    }
    EXPECT_EQ(whole.asked, 62) << "once, then each of the 61 seconds";
    for (int k = 1; k <= whole.asked; ++k) {
        StopAt stop{k};
        n = 99;
        ASSERT_EQ(ecuio_recording_stretches_with(
                      r.r, &rules, 0, 60000000, StopAt::ask, &stop, got, 4, &n),
                  ECUIO_ERR_CANCELED)
            << "at " << k;
        EXPECT_EQ(n, 0u);
        EXPECT_EQ(stop.asked, k) << "asked again after its stop";
        EXPECT_STREQ(ecuio_last_error_detail(), "the search was canceled");
    }
    StopAt unasked;
    ecuio_stretch_rules_t none = rules;
    none.kinds = 0;
    EXPECT_EQ(ecuio_recording_stretches_with(r.r, &none, 0, 60000000,
                                             StopAt::ask, &unasked, got, 4, &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(unasked.asked, 0);
    ASSERT_EQ(ecuio_recording_stretches_with(r.r, &rules, 0, 60000000, nullptr,
                                             nullptr, got, 4, &n),
              ECUIO_OK);
    EXPECT_EQ(n, 2u);
}

TEST(RecordingStretchesTest, TheFallbacksAreFlagged)
{
    Folder load;
    write_drive(load,
                {{"Engine Load", "%", 0, drive_throttle},
                 {"Vehicle Speed", "km/h", 0, drive_speed}},
                60000);
    Reader l(load.utf8());
    ASSERT_EQ(l.rc, ECUIO_OK);
    const std::vector<ecuio_recording_stretch_t> by_load =
        stretches_of(l, both_kinds(), 0, 60000000);
    ASSERT_EQ(by_load.size(), 2u);
    EXPECT_EQ(by_load[0].flags, ECUIO_RECORDING_STRETCH_BY_LOAD);
    EXPECT_EQ(by_load[1].flags, ECUIO_RECORDING_STRETCH_NO_THROTTLE);

    Folder rpm;
    write_drive(rpm,
                {{"Throttle Position", "%", 0, drive_throttle},
                 {"RPM", "rpm", 0, drive_rpm}},
                60000);
    Reader e(rpm.utf8());
    ASSERT_EQ(e.rc, ECUIO_OK);
    const std::vector<ecuio_recording_stretch_t> by_rpm =
        stretches_of(e, both_kinds(), 0, 60000000);
    ASSERT_EQ(by_rpm.size(), 1u) << "no speed: no cruise";
    EXPECT_EQ(by_rpm[0].flags, ECUIO_RECORDING_STRETCH_BY_ENGINE_SPEED);
    EXPECT_EQ(by_rpm[0].signal, e.index_of("RPM"));
    EXPECT_EQ(by_rpm[0].to_us, 11900000u) << "engine speed keeps the whole run";
}

TEST(RecordingStretchesTest, StretchesRefuseRulesTheyCantRun)
{
    Folder f;
    write_span_folder(f);
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK);
    uint32_t n = 0;
    ecuio_recording_stretch_t one{};
    const ecuio_stretch_rules_t good = both_kinds();
    EXPECT_EQ(ecuio_recording_stretches(r.r, &good, 0, 1, nullptr, 0, &n),
              ECUIO_OK);
    EXPECT_EQ(n, 0u) << "no throttle, load or speed: nothing found";
    EXPECT_EQ(ecuio_recording_stretches(nullptr, &good, 0, 1, nullptr, 0, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stretches(r.r, nullptr, 0, 1, nullptr, 0, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stretches(r.r, &good, 0, 1, nullptr, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stretches(r.r, &good, 0, 1, nullptr, 1, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stretches(r.r, &good, 5, 5, &one, 1, &n),
              ECUIO_ERR_INVALID_ARGUMENT);

    const auto refused = [&](void (*spoil)(ecuio_stretch_rules_t&),
                             const char* why) {
        ecuio_stretch_rules_t bad = both_kinds();
        spoil(bad);
        EXPECT_EQ(ecuio_recording_stretches(r.r, &bad, 0, 1, &one, 1, &n),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << why;
    };
    refused([](ecuio_stretch_rules_t& b) { b.kinds = 0; }, "no kind");
    refused([](ecuio_stretch_rules_t& b) { b.kinds = 0x4; }, "unknown kind");
    refused([](ecuio_stretch_rules_t& b) { b.flags = 0x2; }, "an unknown flag");
    refused([](ecuio_stretch_rules_t& b) { b.flags |= 0x80000000u; },
            "an unknown flag beside the known one");
    refused([](ecuio_stretch_rules_t& b) { b.reserved[0] = 1; }, "reserved");
    refused([](ecuio_stretch_rules_t& b) { b.reserved[1] = 1; }, "reserved");
    refused([](ecuio_stretch_rules_t& b) { b.pull_min_rise = -1; },
            "a negative rise");
    refused([](ecuio_stretch_rules_t& b) { b.pull_min_rise = NAN; },
            "a NaN rise");
    refused([](ecuio_stretch_rules_t& b) { b.pull_min_gain = -0.5; },
            "a negative gain");
    refused([](ecuio_stretch_rules_t& b) { b.pull_min_gain = NAN; },
            "a NaN gain");
    refused([](ecuio_stretch_rules_t& b) { b.pull_level = -1; }, "negative");
    refused([](ecuio_stretch_rules_t& b) { b.cruise_speed_band = NAN; }, "NaN");
    refused([](ecuio_stretch_rules_t& b) { b.cruise_floor = -0.5; },
            "negative floor");
    refused([](ecuio_stretch_rules_t& b) { b.vehicle_speed = 99; },
            "an index past the signals");
    ecuio_stretch_rules_t text = both_kinds();
    text.throttle = r.index_of("VIN");
    EXPECT_EQ(ecuio_recording_stretches(r.r, &text, 0, 1, &one, 1, &n),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a text signal in a role";
}

TEST(RecordingStretchesTest, WithNoEngineSpeedAPullGainsItsSpeed)
{
    Folder f;
    write_log(f,
              {{"Throttle Position", "%", 0, log_throttle},
               {"Vehicle Speed", "km/h", 0, log_speed}},
              kLogEndMs);
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint64_t end = kLogEndMs * 1000 + 1;
    const std::vector<ecuio_recording_stretch_t> found =
        stretches_of(r, pulls_only(), 0, end);
    ASSERT_EQ(found.size(), 3u) << "the stab's 8 km/h is under the gain";
    EXPECT_EQ(found[0].from_us, 20000000u);
    EXPECT_EQ(found[2].from_us, 43200000u);

    /* The gain the user sets: 5 km/h lets the stab in, 16 drops the pull
     * in top gear, which is why engine speed's climb is the floor
     * wherever the log has it */
    ecuio_stretch_rules_t rules = pulls_only();
    rules.pull_min_gain = 5.0;
    EXPECT_EQ(stretches_of(r, rules, 0, end).size(), 4u);
    rules.pull_min_gain = 16.0;
    const std::vector<ecuio_recording_stretch_t> fast =
        stretches_of(r, rules, 0, end);
    ASSERT_EQ(fast.size(), 2u);
    EXPECT_EQ(fast[1].from_us, 34000000u);
    rules.pull_min_gain = ECUIO_STRETCH_DEFAULT_PULL_GAIN;
    EXPECT_EQ(stretches_of(r, rules, 0, end).size(), 3u);

    /* The rise is engine speed's: with none it changes nothing */
    rules = pulls_only();
    rules.pull_min_rise = 1e6;
    EXPECT_EQ(stretches_of(r, rules, 0, end).size(), 3u);

    /* The gain is in km/h: the same numbers in mph make the stab's 8 mph
     * 12.9 km/h, past it */
    Folder m;
    write_log(m,
              {{"Throttle Position", "%", 0, log_throttle},
               {"Vehicle Speed", "mph", 0, log_speed}},
              kLogEndMs);
    Reader mph(m.utf8());
    ASSERT_EQ(mph.rc, ECUIO_OK);
    EXPECT_EQ(stretches_of(mph, pulls_only(), 0, end).size(), 4u);
    rules = pulls_only();
    rules.pull_min_gain = 13.0;
    EXPECT_EQ(stretches_of(mph, rules, 0, end).size(), 3u);
}
