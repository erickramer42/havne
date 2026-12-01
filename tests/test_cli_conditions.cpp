// File/layer: tests/test_cli_conditions.cpp | test_cli, Qt-free, C++17
// Testing: UNIT: CliConditionTest (test_cli)
//
// cli/condition_lines.h: conditions check's arguments and its lines, over
// sets core's loader read; a recording's closed line from a real recorder
// (internal.h's writer hold and dispatch).

#include "test_cli_support.h"
#include "condition_lines.h"
#include "line_ring.h"
#include "temp_name.h"

#include <gtest/gtest.h>

#include <ecuio/internal.h>
#include <ecuio/profile.h>
#include <ecuio/recording.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

std::string why_of(std::vector<std::string> w)
{
    Args a(std::move(w));
    cli::ConditionsCheckArgs args;
    std::string why;
    EXPECT_FALSE(
        cli::parse_conditions_check(a.argc(), a.argv.data(), &args, &why));
    return why;
}

struct Loaded {
    ecuio_condition_set_t* set = nullptr;
    explicit Loaded(const std::string& json)
    {
        EXPECT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
                  ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~Loaded() { ecuio_condition_set_free(set); }
    Loaded(const Loaded&) = delete;
    Loaded& operator=(const Loaded&) = delete;
};

/* Condition i's line, resolved against signals when against is set */
std::string def_line(const Loaded& l, uint32_t i,
                     const ecuio_signal_set_t* signals, bool against,
                     size_t* bound = nullptr)
{
    ecuio_condition_info_t info{};
    ecuio_condition_term_t terms[ECUIO_CONDITION_MAX_TERMS] = {};
    ecuio_condition_binding_t binding{};
    EXPECT_EQ(ecuio_condition_set_get(l.set, i, &info), ECUIO_OK);
    for (uint32_t k = 0; k < info.term_count; ++k) {
        EXPECT_EQ(ecuio_condition_set_get_term(l.set, i, k, &terms[k]),
                  ECUIO_OK);
    }
    EXPECT_EQ(ecuio_condition_set_resolve(l.set, i, signals, nullptr, &binding),
              ECUIO_OK);
    std::vector<char> buf(cli::condition_def_bytes(info));
    cli::Line line(buf.data(), buf.size());
    cli::condition_def_line(line, info, terms, against ? &binding : nullptr,
                            signals);
    EXPECT_FALSE(line.full());
    if (bound != nullptr) {
        *bound = buf.size();
    }
    return std::string(line.data(), line.size());
}

std::string file_of(const std::string& conditions)
{
    return R"({"havne_conditions":1,"conditions":[)" + conditions + "]}";
}

const ecuio_signal_set_t* obd2()
{
    const ecuio_signal_set_t* set = nullptr;
    EXPECT_EQ(ecuio_profile_lookup("obd2", &set), ECUIO_OK);
    return set;
}

} // namespace

TEST(CliConditionTest, ChecksBadFormsAreUsage)
{
    EXPECT_EQ(why_of({}), "conditions check takes a condition file");
    EXPECT_EQ(why_of({""}), "conditions check takes a condition file");
    EXPECT_EQ(why_of({"--profile", "obd2"}),
              "conditions check takes a condition file");
    EXPECT_EQ(why_of({"a.json", "b.json"}), "conditions check takes one file");
    EXPECT_EQ(why_of({"a.json", "--signals"}),
              "--signals takes one signal file");
    EXPECT_EQ(why_of({"a.json", "--signals", ""}),
              "--signals takes one signal file");
    EXPECT_EQ(why_of({"a.json", "--signals", "s.json", "--signals", "t.json"}),
              "--signals takes one signal file");
    EXPECT_EQ(why_of({"a.json", "--profile"}),
              "--profile takes one profile name");
    EXPECT_EQ(why_of({"a.json", "--profile", "obd2", "--profile", "mock"}),
              "--profile takes one profile name");
    EXPECT_EQ(
        why_of({"a.json", "--signals", "s.json", "--profile", "obd2"}),
        "conditions check takes one of --signals, --profile and --plugin");
    EXPECT_EQ(
        why_of({"a.json", "--plugin", "p", "--profile", "obd2"}),
        "conditions check takes one of --signals, --profile and --plugin");
    EXPECT_EQ(
        why_of({"a.json", "--plugin", "p", "--signals", "s.json"}),
        "conditions check takes one of --signals, --profile and --plugin");
    EXPECT_EQ(why_of({"a.json", "--plugin"}), "--plugin takes one package");
    EXPECT_EQ(why_of({"a.json", "--plugin", "p", "--plugin", "q"}),
              "--plugin takes one package");
    EXPECT_EQ(why_of({"a.json", "--plugin", "p", "--variant"}),
              "--variant takes one variant's id");
    EXPECT_EQ(why_of({"a.json", "--variant", "base"}),
              "--variant names a --plugin's variant");
    EXPECT_EQ(why_of({"a.json", "--profile", "obd2", "--variant", "base"}),
              "--variant names a --plugin's variant");
    EXPECT_EQ(why_of({"a.json", "--package", "p"}), "unexpected '--package'");
    EXPECT_EQ(why_of({"--", "a.json"}), "unexpected '--'");
}

TEST(CliConditionTest, AgainstASetEachTermSaysWhatItTookAndTheConditionWhyNot)
{
    Loaded l(file_of(
        R"({"key":"revs","name":"Revs","when":{"signal":["id:1001","obd2.rpm"],)"
        R"("unit":"RPM","below":500}},)"
        R"({"key":"psi","name":"Psi","when":{"all":[{"link":"timeout"},)"
        R"({"signal":["obd2.map"],"unit":"psi","above":20},)"
        R"({"signal":["key:none"],"equals":1}]}},)"
        R"({"key":"off","name":"Off","enabled":false,"when":{"check":"gap"}})"));
    ASSERT_NE(l.set, nullptr);
    EXPECT_EQ(
        def_line(l, 0, obd2(), true),
        "{\"type\":\"condition_def\",\"key\":\"revs\",\"name\":\"Revs\","
        "\"enabled\":true,\"join\":\"all\",\"terms\":[{\"kind\":\"signal\","
        "\"signal\":[\"id:1001\",\"obd2.rpm\"],\"unit\":\"RPM\","
        "\"test\":\"below\",\"level\":500,\"clear\":null,"
        "\"max_age_us\":null,\"resolved\":{\"reference\":\"obd2.rpm\","
        "\"id\":7003,\"name\":\"RPM\",\"unit\":\"RPM\"}}],\"for_us\":0,"
        "\"clear_for_us\":0,\"alert\":null,\"record\":null,\"mark\":false,"
        "\"available\":true,\"why\":null,\"why_term\":null}");
    const std::string psi = def_line(l, 1, obd2(), true);
    EXPECT_NE(psi.find("{\"kind\":\"link\",\"link\":\"timeout\"},"),
              std::string::npos)
        << "a link term has nothing to resolve: " << psi;
    EXPECT_NE(
        psi.find("\"resolved\":{\"reference\":\"obd2.map\",\"id\":11088,"
                 "\"name\":\"Intake Manifold Pressure\",\"unit\":\"kPa\"}"),
        std::string::npos)
        << "the def a term can't be judged on is still named: " << psi;
    EXPECT_NE(
        psi.find("\"signal\":[\"key:none\"],\"unit\":null,\"test\":\"equals\","
                 "\"level\":1,\"clear\":null,\"max_age_us\":null,"
                 "\"resolved\":null}"),
        std::string::npos)
        << psi;
    EXPECT_NE(psi.find("\"available\":false,\"why\":\"unit\",\"why_term\":1}"),
              std::string::npos)
        << psi;
    const std::string off = def_line(l, 2, obd2(), true);
    EXPECT_NE(
        off.find("\"available\":false,\"why\":\"disabled\",\"why_term\":null}"),
        std::string::npos)
        << off;
    /* Against no signals at all (the raw profile) a signal term has none */
    const std::string raw = def_line(l, 0, nullptr, true);
    EXPECT_NE(raw.find("\"resolved\":null}],"), std::string::npos) << raw;
    EXPECT_NE(
        raw.find("\"available\":false,\"why\":\"no_signal\",\"why_term\":0}"),
        std::string::npos)
        << raw;
}

/* conditions check's read of a condition: each term, the slots past them
 * zero, and the binding; a read core refuses is its status, for the
 * command's error line, never a line of what wasn't read */
TEST(CliConditionTest, ATermOrBindingCoreRefusesIsItsStatus)
{
    Loaded l(
        file_of(R"({"key":"revs","name":"Revs","when":{"signal":["obd2.rpm"],)"
                R"("unit":"RPM","below":500}})"));
    ASSERT_NE(l.set, nullptr);
    ecuio_condition_info_t info{};
    ASSERT_EQ(ecuio_condition_set_get(l.set, 0, &info), ECUIO_OK);
    ASSERT_EQ(info.term_count, 1u);
    ecuio_condition_term_t terms[ECUIO_CONDITION_MAX_TERMS];
    std::memset(terms, 0xAB, sizeof terms);
    ecuio_condition_binding_t binding;
    std::memset(&binding, 0xAB, sizeof binding);
    ASSERT_EQ(cli::read_terms(l.set, 0, info, terms, obd2(), nullptr, &binding),
              ECUIO_OK);
    EXPECT_STREQ(terms[0].unit, "RPM");
    EXPECT_EQ(binding.why, ECUIO_CONDITION_WHY_NONE);
    const ecuio_condition_term_t zero{};
    for (uint32_t k = 1; k < ECUIO_CONDITION_MAX_TERMS; ++k) {
        EXPECT_EQ(std::memcmp(&terms[k], &zero, sizeof zero), 0)
            << "slot " << k << " is left as it was";
    }
    /* A term past the condition's */
    ecuio_condition_info_t more = info;
    more.term_count = 2;
    EXPECT_EQ(cli::read_terms(l.set, 0, more, terms, obd2(), nullptr, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    /* A file whose set isn't the one given */
    const std::string json =
        R"({"havne_signals":1,"name":"Desk","source":{"name":"A test"},)"
        R"("extends":"obd2",)"
        R"("ecus":[{"id":"pcm","rx":"7E8"}],"signals":[{"key":"boost",)"
        R"("name":"Boost","ecu":"pcm","read":{"service":"01","number":"0B"},)"
        R"("field":{"byte":0,"bits":8},"unit":"kPa"}]})";
    ecuio_signal_file_t* file = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(json.data(), json.size(), &file), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(cli::read_terms(l.set, 0, info, terms, obd2(), file, &binding),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(cli::read_terms(l.set, 0, info, terms, obd2(), file, nullptr),
              ECUIO_OK)
        << "with no binding asked the file isn't read";
    ecuio_signal_file_free(file);
}

TEST(CliConditionTest, EachWordIsTheFilesOwn)
{
    EXPECT_STREQ(cli::term_test_word(ECUIO_TERM_ABOVE), "above");
    EXPECT_STREQ(cli::term_test_word(ECUIO_TERM_BELOW), "below");
    EXPECT_STREQ(cli::term_test_word(ECUIO_TERM_EQUALS), "equals");
    EXPECT_STREQ(cli::term_test_word(ECUIO_TERM_DIFFERS), "differs");
    EXPECT_STREQ(cli::term_test_word(0), "unknown");
    EXPECT_STREQ(cli::term_link_word(ECUIO_TERM_LINK_NOT_OK), "not_ok");
    EXPECT_STREQ(cli::term_link_word(ECUIO_TERM_LINK_TIMEOUT), "timeout");
    EXPECT_STREQ(cli::term_link_word(ECUIO_TERM_LINK_REQUEST_FAILED),
                 "request_failed");
    EXPECT_STREQ(cli::term_link_word(ECUIO_TERM_LINK_HARD_FAILURE),
                 "hard_failure");
    EXPECT_STREQ(cli::term_link_word(5), "unknown");
    EXPECT_STREQ(cli::term_check_word(ECUIO_CHECK_GAP), "gap");
    EXPECT_STREQ(cli::term_check_word(ECUIO_CHECK_RATE_DROP), "rate_drop");
    EXPECT_STREQ(cli::term_check_word(ECUIO_CHECK_LATE_ID), "late_id");
    EXPECT_STREQ(cli::term_check_word(ECUIO_CHECK_OVERFLOW), "overflow");
    EXPECT_STREQ(cli::term_check_word(ECUIO_CHECK_ISOTP), "isotp");
    EXPECT_STREQ(cli::term_check_word(ECUIO_CHECK_LINK), "unknown");
    EXPECT_STREQ(cli::condition_why_word(ECUIO_CONDITION_WHY_DISABLED),
                 "disabled");
    EXPECT_STREQ(cli::condition_why_word(ECUIO_CONDITION_WHY_NO_SIGNAL),
                 "no_signal");
    EXPECT_STREQ(cli::condition_why_word(ECUIO_CONDITION_WHY_UNIT), "unit");
    EXPECT_STREQ(cli::condition_why_word(ECUIO_CONDITION_WHY_NOT_A_NUMBER),
                 "not_a_number");
    EXPECT_STREQ(cli::condition_why_word(ECUIO_CONDITION_WHY_ENUM_ORDER),
                 "enum_order");
    EXPECT_STREQ(cli::condition_why_word(ECUIO_CONDITION_WHY_NO_LINK),
                 "no_link");
    EXPECT_STREQ(cli::condition_why_word(ECUIO_CONDITION_WHY_NO_CHECK),
                 "no_check");
    EXPECT_STREQ(cli::condition_why_word(99), "unknown");
}

/* A frame's events are each a line, or each counted: never neither */
TEST(CliConditionTest, AFramesEventsAreWrittenOrCounted)
{
    ecuio_condition_event_t events[3] = {};
    events[0].condition = 1;
    events[0].state = ECUIO_CONDITION_ON;
    events[0].flags = ECUIO_CONDITION_FIRED;
    events[1].condition = 0;
    events[2].condition = 1;
    const std::vector<std::string> keys = {"hot", "revs"};
    std::vector<std::string> lines;
    int refuse = -1; /* the push to refuse, counted from 0 */
    const auto push = [&lines, &refuse](const char* line, size_t n) {
        if (static_cast<int>(lines.size()) == refuse) {
            refuse = -2;
            return false;
        }
        lines.emplace_back(line, n);
        return true;
    };
    const auto keys_written = [&lines] {
        std::string out;
        for (const std::string& l : lines) {
            const size_t at = l.find("\"key\":\"") + 7;
            out += l.substr(at, l.find('"', at) - at) + " ";
        }
        lines.clear();
        return out;
    };

    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, false, push),
              0u);
    EXPECT_EQ(keys_written(), "revs hot revs ");
    /* The frame's own line was dropped: its events go with it, counted */
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, false, false, push),
              3u);
    EXPECT_EQ(keys_written(), "");
    /* Past --count the stream has ended: nothing written, nothing lost */
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, false, true, push),
              0u);
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, true, push),
              0u);
    EXPECT_EQ(keys_written(), "");
    /* A line the ring has no room for */
    refuse = 1;
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, false, push),
              1u);
    EXPECT_EQ(keys_written(), "revs revs ");
    /* An event of a condition the stream has no key for */
    events[1].condition = 2;
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, false, push),
              1u);
    EXPECT_EQ(keys_written(), "revs revs ");
    EXPECT_EQ(cli::write_condition_events(events, 0, keys, false, false, push),
              0u);
}

/* A link change's events have no frame: written whatever the frame
 * before them, never past --count, and a link term's line names the
 * link's state */
TEST(CliConditionTest, ALinkChangesEventsAreWrittenWithNoFrameOfTheirOwn)
{
    ecuio_condition_event_t events[2] = {};
    events[0].timestamp_us = 2000000;
    events[0].condition = 0;
    events[0].state = ECUIO_CONDITION_ON;
    events[0].flags = ECUIO_CONDITION_FIRED | ECUIO_CONDITION_LINK;
    events[0].term = 1;
    events[0].code = ECUIO_ERR_VEHICLE_TIMEOUT;
    events[1] = events[0];
    events[1].condition = 1;
    events[1].term = 0;
    events[1].value = 3500;
    events[1].code = 0;
    const std::vector<std::string> keys = {"quiet", "revs"};
    const std::vector<uint8_t> link_terms = {0x2, 0x0}; /* quiet's term 1 */
    std::vector<std::string> lines;
    const auto push = [&lines](const char* line, size_t n) {
        lines.emplace_back(line, n);
        return true;
    };
    EXPECT_EQ(cli::write_condition_events(events, 2, keys, false, false, push,
                                          &link_terms),
              0u);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0],
              "{\"type\":\"condition\",\"t_us\":2000000,\"key\":\"quiet\","
              "\"state\":\"on\",\"fired\":true,\"stale\":false,\"value\":0,"
              "\"term\":1,\"link\":\"timeout\"}\n");
    EXPECT_EQ(lines[1].find("\"link\""), std::string::npos)
        << "a signal term's event names no link";
    lines.clear();
    EXPECT_EQ(cli::write_condition_events(events, 2, keys, false, true, push,
                                          &link_terms),
              0u);
    EXPECT_TRUE(lines.empty()) << "past --count";
    /* Without the flag, an event of an unwritten frame is lost */
    events[1].flags = ECUIO_CONDITION_FIRED;
    EXPECT_EQ(cli::write_condition_events(events, 2, keys, false, false, push,
                                          &link_terms),
              1u);
    EXPECT_EQ(lines.size(), 1u);
}

TEST(CliConditionTest, TheLinksStateIsWordedAsALinkTermNamesIt)
{
    EXPECT_STREQ(cli::link_state_word(ECUIO_OK), "ok");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_VEHICLE_TIMEOUT), "timeout");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_REQUEST_FAILED),
                 "request_failed");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_TRANSPORT_HARD_FAILURE),
                 "hard_failure");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_RECORDING_CHANGED), "not_ok");
    ecuio_condition_event_t e{};
    e.code = ECUIO_ERR_TRANSPORT_HARD_FAILURE;
    char one[cli::kConditionLineBytes];
    cli::Line line(one, sizeof one);
    cli::condition_event_line(line, e, "k", true);
    const std::string text(line.data(), line.size());
    EXPECT_NE(text.find(",\"term\":0,\"link\":\"hard_failure\"}"),
              std::string::npos)
        << text;
}

TEST(CliConditionTest,
     TheClosedLineCountsLostEventsAndAnArmedOnesWindowsOnlyWhenSome)
{
    {
        char buf[128];
        cli::Line a(buf, sizeof buf);
        cli::recording_closed_line(a, true, 0);
        EXPECT_EQ(std::string(a.data(), a.size()),
                  R"({"type":"recording","state":"closed","whole":true})");
        cli::Line b(buf, sizeof buf);
        cli::recording_closed_line(b, false, UINT64_MAX);
        EXPECT_EQ(std::string(b.data(), b.size()),
                  R"({"type":"recording","state":"closed","whole":false,)"
                  R"("conditions_lost":18446744073709551615})");
    }
    {
        char buf[192];
        ecuio_recorder_state_t st{};
        st.windows = 3;
        cli::Line a(buf, sizeof buf);
        cli::recording_closed_line(a, true, 0, &st);
        EXPECT_EQ(std::string(a.data(), a.size()),
                  R"({"type":"recording","state":"closed","whole":true,)"
                  R"("windows":3})");
        st.preroll_short = 1;
        cli::Line b(buf, sizeof buf);
        cli::recording_closed_line(b, true, 0, &st);
        EXPECT_EQ(std::string(b.data(), b.size()),
                  R"({"type":"recording","state":"closed","whole":true,)"
                  R"("windows":3,"preroll_short":1})");
    }
}

namespace {

} // namespace

