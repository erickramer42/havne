// File/layer: tests/test_condition_file_resolve.cpp | C++17, Qt-free, every platform
// Testing: UNIT: ConditionFileTest (test_signals)

#include "test_condition_file_support.h"
#include "test_paths.h"

namespace {

/* A fixture's bytes, by its path under tests/fixtures */
std::string fixture(const std::filesystem::path& relative)
{
    std::ifstream in(std::filesystem::path(ECUIO_TEST_FIXTURES) / relative,
                     std::ios::binary);
    EXPECT_TRUE(in.good()) << relative;
    return std::string(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
}

ecuio_condition_binding_t resolve(const Set& s, uint32_t i,
                                  const ecuio_signal_set_t* signals,
                                  const ecuio_signal_file_t* file = nullptr)
{
    ecuio_condition_binding_t b{};
    EXPECT_EQ(ecuio_condition_set_resolve(s.get(), i, signals, file, &b),
              ECUIO_OK);
    return b;
}

} // namespace

TEST(ConditionFileTest, EveryFixtureLoadsButTheOneWrittenToBeRefused)
{
    {
        SCOPED_TRACE("every fixture loads but the one written to be refused");
        namespace fs = std::filesystem;
        int loaded = 0;
        int refused = 0;
        for (const fs::directory_entry& e : fs::directory_iterator(
                 fs::path(ECUIO_TEST_FIXTURES) / "conditions")) {
            const std::string name = e.path().filename().string();
            const std::string json = fixture(fs::path("conditions") / name);
            ecuio_status_t st = ECUIO_OK;
            Set s = load(json, &st);
            if (name == "refused.json") {
                EXPECT_EQ(st, ECUIO_ERR_INVALID_ARGUMENT) << name;
                ++refused;
            } else {
                EXPECT_EQ(st, ECUIO_OK)
                    << name << ": " << ecuio_last_error_detail();
                ++loaded;
            }
        }
        EXPECT_GE(loaded, 3);
        EXPECT_EQ(refused, 1);
    }
    {
        SCOPED_TRACE("a refusal on a later line names it");
        EXPECT_EQ(
            refusal("{\n  \"havne_conditions\": 1,\n  \"conditions\": [\n"
                    "    { \"key\": \"pull\", \"name\": \"Pull\",\n"
                    "      \"when\": { \"signal\": [\"obd2.rpm\"],\n"
                    "                \"abov\": 2500 } }\n  ]\n}\n"),
            "line 6, column 17: unknown key 'abov' in condition 'pull''s when");
        EXPECT_EQ(refusal("{\"havne_conditions\":1,\n\"conditions\":[],}"),
                  "line 2, column 17: a trailing comma before '}'");
    }
}

TEST(ConditionFileTest, NullsAndTheLoadersBounds)
{
    ecuio_condition_set_t* out = reinterpret_cast<ecuio_condition_set_t*>(1);
    EXPECT_EQ(ecuio_condition_set_load("{}", 2, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_load(nullptr, 2, &out),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    out = reinterpret_cast<ecuio_condition_set_t*>(1);
    EXPECT_EQ(ecuio_condition_set_load(nullptr, 0, &out),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "no bytes at all is a file refused, not a NULL";
    EXPECT_EQ(out, nullptr);
    ecuio_condition_set_free(nullptr);
    EXPECT_EQ(ecuio_condition_set_count(nullptr), 0u);
    EXPECT_STREQ(ecuio_condition_set_name(nullptr), "");

    /* The byte bound: a file of exactly the bound loads, one more doesn't */
    const std::string head = R"({"havne_conditions":1,"notes":")";
    const std::string tail = R"(","conditions":[]})";
    const std::string most =
        head +
        std::string(ECUIO_CONDITION_FILE_MAX_BYTES - head.size() - tail.size(),
                    'n') +
        tail;
    ASSERT_EQ(most.size(), size_t{ECUIO_CONDITION_FILE_MAX_BYTES});
    EXPECT_NE(load(most), nullptr);
    ecuio_status_t st = ECUIO_OK;
    load(head + "n" + most.substr(head.size()), &st);
    EXPECT_EQ(st, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("262144"),
              std::string::npos)
        << ecuio_last_error_detail();

    /* The most conditions, and one more */
    std::string list;
    for (uint32_t i = 0; i < ECUIO_CONDITION_MAX_CONDITIONS; ++i) {
        const std::string n = std::to_string(i);
        list += std::string(i == 0 ? "" : ",") + R"({"key":"c)" + n +
                R"(","name":"C)" + n + R"(","when":{"link":"not_ok"}})";
    }
    Set full = load(file_of(list));
    ASSERT_NE(full, nullptr);
    EXPECT_EQ(ecuio_condition_set_count(full.get()),
              uint32_t{ECUIO_CONDITION_MAX_CONDITIONS});
    EXPECT_STREQ(info_of(full, 63).key, "c63");
    EXPECT_EQ(
        refusal(file_of(list +
                        R"(,{"key":"x","name":"X","when":{"link":"not_ok"}})")),
        "line 1, column 36: \"conditions\" lists 65 conditions; a file "
        "takes at most 64");

    /* The most references, the longest key, name and unit */
    const std::string key31(31, 'k');
    const std::string name40(40, 'n');
    Set wide =
        load(file_of(R"({"key":")" + key31 + R"(","name":")" + name40 +
                     R"(","when":{"signal":["id:0","id:65535","key:)" + key31 +
                     R"(","id:4","id:5","id:6","id:7","obd2.module_voltage"],)"
                     R"("unit":"0123456789abcde","above":1}})"));
    ASSERT_NE(wide, nullptr);
    EXPECT_EQ(info_of(wide, 0).key, key31);
    EXPECT_EQ(info_of(wide, 0).name, name40);
    const ecuio_condition_term_t t = term_of(wide, 0, 0);
    ASSERT_EQ(t.reference_count, uint32_t{ECUIO_CONDITION_MAX_REFERENCES});
    EXPECT_EQ(t.references[0].id, 0u);
    EXPECT_EQ(t.references[1].id, 65535u);
    EXPECT_EQ(t.references[2].text, "key:" + key31);
    EXPECT_EQ(t.references[2].text[sizeof t.references[2].text - 1], '\0');
    EXPECT_STREQ(t.references[7].text, "obd2.module_voltage");
    EXPECT_STREQ(t.unit, "0123456789abcde");
}

TEST(ConditionFileTest, TheGettersRefuseWhatTheyMustAndLeaveOutAlone)
{
    Set s = load(kExample);
    ASSERT_NE(s, nullptr);
    ecuio_condition_info_t info;
    std::memset(&info, 0x5A, sizeof info);
    const ecuio_condition_info_t info_before = info;
    EXPECT_EQ(ecuio_condition_set_get(nullptr, 0, &info),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_get(s.get(), 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_get(s.get(), 4, &info),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&info, &info_before, sizeof info), 0);

    ecuio_condition_term_t term;
    std::memset(&term, 0x5A, sizeof term);
    const ecuio_condition_term_t term_before = term;
    EXPECT_EQ(ecuio_condition_set_get_term(nullptr, 0, 0, &term),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_get_term(s.get(), 0, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_get_term(s.get(), 4, 0, &term),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_get_term(s.get(), 0, 1, &term),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a term past the condition's own count";
    EXPECT_EQ(ecuio_condition_set_get_term(s.get(), 1, 2, &term),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&term, &term_before, sizeof term), 0);
    EXPECT_EQ(ecuio_condition_set_get_term(s.get(), 1, 1, &term), ECUIO_OK);

    ecuio_check_options_t checks;
    EXPECT_EQ(ecuio_condition_set_checks(nullptr, &checks),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_checks(s.get(), nullptr),
              ECUIO_ERR_NULL_ARGUMENT);

    ecuio_condition_binding_t b;
    std::memset(&b, 0x5A, sizeof b);
    const ecuio_condition_binding_t b_before = b;
    const ecuio_signal_set_t* obd2 = profile("obd2");
    EXPECT_EQ(ecuio_condition_set_resolve(nullptr, 0, obd2, nullptr, &b),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_resolve(s.get(), 0, obd2, nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_condition_set_resolve(s.get(), 4, obd2, nullptr, &b),
              ECUIO_ERR_INVALID_ARGUMENT);
    File f = signals();
    ASSERT_NE(f, nullptr);
    EXPECT_EQ(ecuio_condition_set_resolve(s.get(), 0, obd2, f.get(), &b),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a file whose set isn't the one given";
    EXPECT_EQ(ecuio_condition_set_resolve(s.get(), 0, nullptr, f.get(), &b),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&b, &b_before, sizeof b), 0);
}

TEST(ConditionFileTest, ATermBindsToANumberInItsOwnUnit)
{
    {
        SCOPED_TRACE("a term binds to a number in its own unit");
        File f = signals();
        ASSERT_NE(f, nullptr);
        const ecuio_signal_set_t* set = ecuio_signal_file_set(f.get());
        const auto why = [&](const std::string& term, uint32_t* id = nullptr) {
            Set s = load(when(term));
            EXPECT_NE(s, nullptr);
            const ecuio_condition_binding_t b = resolve(s, 0, set, f.get());
            if (id != nullptr) {
                *id = b.signal_id[0];
            }
            EXPECT_EQ(b.why_term,
                      b.why == ECUIO_CONDITION_WHY_NONE ? UINT32_MAX : 0u);
            return b.why;
        };
        const auto id_of = [&](const char* key) {
            return uint32_t{ecuio_signal_file_find(f.get(), key)->id};
        };

        uint32_t id = 0;
        EXPECT_EQ(
            why(R"({"signal":["key:oil_pressure"],"unit":"psi","below":10})",
                &id),
            ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(id, id_of("oil_pressure"));

        EXPECT_EQ(
            why(R"({"signal":["key:oil_pressure"],"unit":"kPa","below":10})",
                &id),
            ECUIO_CONDITION_WHY_UNIT);
        EXPECT_EQ(id, id_of("oil_pressure"));
        EXPECT_EQ(
            why(R"({"signal":["key:oil_pressure"],"unit":"PSI","below":10})"),
            ECUIO_CONDITION_WHY_UNIT);
        EXPECT_EQ(
            why(R"({"signal":["key:oil_pressure"],"unit":"psi ","below":10})"),
            ECUIO_CONDITION_WHY_UNIT);
        EXPECT_EQ(
            why(R"({"signal":["key:oil_pressure"],"unit":"","below":10})"),
            ECUIO_CONDITION_WHY_UNIT);
        EXPECT_EQ(why(R"({"signal":["key:oil_pressure"],"equals":10})"),
                  ECUIO_CONDITION_WHY_UNIT)
            << "equals with no unit reads as the unit \"\"";
        EXPECT_EQ(
            why(R"({"signal":["key:oil_pressure"],"unit":"psi","equals":10})"),
            ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(why(R"({"signal":["obd2.coolant"],"unit":"C","above":100})"),
                  ECUIO_CONDITION_WHY_UNIT);

        EXPECT_EQ(why(R"({"signal":["key:count"],"unit":"","above":3})"),
                  ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(why(R"({"signal":["key:count"],"differs":3})"),
                  ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(why(R"({"signal":["key:count"],"unit":"psi","above":3})"),
                  ECUIO_CONDITION_WHY_UNIT);

        EXPECT_EQ(why(R"({"signal":["key:gear"],"equals":1})"),
                  ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(why(R"({"signal":["key:gear"],"differs":0})"),
                  ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(why(R"({"signal":["key:gear"],"unit":"","above":1})", &id),
                  ECUIO_CONDITION_WHY_ENUM_ORDER);
        EXPECT_EQ(id, id_of("gear"));
        EXPECT_EQ(why(R"({"signal":["key:gear"],"unit":"","below":1})"),
                  ECUIO_CONDITION_WHY_ENUM_ORDER);
        EXPECT_EQ(why(R"({"signal":["key:gear"],"unit":"psi","above":1})"),
                  ECUIO_CONDITION_WHY_ENUM_ORDER)
            << "the kind is judged before the unit";
        EXPECT_EQ(why(R"({"signal":["key:part"],"equals":1})"),
                  ECUIO_CONDITION_WHY_NOT_A_NUMBER);
        EXPECT_EQ(why(R"({"signal":["key:part"],"unit":"psi","above":1})"),
                  ECUIO_CONDITION_WHY_NOT_A_NUMBER);

        EXPECT_EQ(why(R"({"signal":["key:ratio"],"unit":"","above":1})", &id),
                  ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(id, id_of("ratio"));

        EXPECT_EQ(
            why(R"({"signal":["key:none","key:part","key:count"],"equals":1})",
                &id),
            ECUIO_CONDITION_WHY_NOT_A_NUMBER);
        EXPECT_EQ(id, id_of("part"));
        EXPECT_EQ(why(R"({"signal":["key:none","id:9"],"equals":1})", &id),
                  ECUIO_CONDITION_WHY_NO_SIGNAL);
        EXPECT_EQ(id, UINT32_MAX);

        EXPECT_EQ(
            why(R"({"signal":["obd2.rpm"],"unit":"RPM","above":6500})", &id),
            ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(id, uint32_t{ECUIO_OBD2_SIG_RPM_ID});

        Set keyed = load(when(R"({"signal":["key:count"],"differs":3})"));
        ASSERT_NE(keyed, nullptr);
        EXPECT_EQ(resolve(keyed, 0, set).why, ECUIO_CONDITION_WHY_NO_SIGNAL);
        EXPECT_EQ(resolve(keyed, 0, set, f.get()).why,
                  ECUIO_CONDITION_WHY_NONE);
    }
    {
        SCOPED_TRACE("an id numbered by order names nothing");
        File f = signals();
        ASSERT_NE(f, nullptr);
        const ecuio_signal_set_t* set = ecuio_signal_file_set(f.get());
        const ecuio_signal_def_t* count =
            ecuio_signal_file_find(f.get(), "count");
        ASSERT_NE(count, nullptr);
        ASSERT_GE(count->id, ECUIO_USER_SIG_ID_BASE);
        Set s = load(when(R"({"signal":["id:)" + std::to_string(count->id) +
                          R"("],"differs":3})"));
        ASSERT_NE(s, nullptr);
        const ecuio_condition_binding_t b = resolve(s, 0, set, f.get());
        EXPECT_EQ(b.why, ECUIO_CONDITION_WHY_NO_SIGNAL)
            << "a file's own signal goes by its key";
        EXPECT_EQ(b.signal_id[0], UINT32_MAX);

        ecuio_signal_def_t defs[2] = {};
        for (int i = 0; i < 2; ++i) {
            defs[i].kind = ECUIO_VALUE_UINT;
            defs[i].bit_length = 8;
            defs[i].scale = 1.0;
            defs[i].message_id = 0x7E8;
        }
        defs[0].id = ECUIO_UDS_GENERIC_SIG_ID_BASE - 1;
        defs[1].id = ECUIO_UDS_GENERIC_SIG_ID_BASE;
        ecuio_signal_set_t two{};
        two.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        two.defs = defs;
        two.count = 2;
        Set below = load(when(R"({"signal":["id:19999"],"differs":3})"));
        Set at = load(when(R"({"signal":["id:20000"],"differs":3})"));
        ASSERT_NE(below, nullptr);
        ASSERT_NE(at, nullptr);
        EXPECT_EQ(resolve(below, 0, &two).why, ECUIO_CONDITION_WHY_NONE);
        EXPECT_EQ(resolve(below, 0, &two).signal_id[0], 19999u);
        EXPECT_EQ(resolve(at, 0, &two).why, ECUIO_CONDITION_WHY_NO_SIGNAL);
    }
    {
        SCOPED_TRACE("a disabled condition says so and still resolves");
        Set s = load(file_of(
            R"({"key":"off","name":"Off","enabled":false,"when":{"any":[)"
            R"({"signal":["id:9"],"equals":1},)"
            R"({"signal":["obd2.rpm"],"unit":"RPM","above":1}]}},)"
            R"({"key":"on","name":"On","enabled":true,"when":{"link":"timeout"}})"));
        ASSERT_NE(s, nullptr);
        const ecuio_condition_binding_t b = resolve(s, 0, profile("obd2"));
        EXPECT_EQ(b.why, ECUIO_CONDITION_WHY_DISABLED);
        EXPECT_EQ(b.why_term, UINT32_MAX);
        EXPECT_EQ(b.signal_id[0], UINT32_MAX);
        EXPECT_EQ(b.signal_id[1], uint32_t{ECUIO_OBD2_SIG_RPM_ID});
        EXPECT_EQ(info_of(s, 1).flags, 0u);
        EXPECT_EQ(resolve(s, 1, profile("obd2")).why, ECUIO_CONDITION_WHY_NONE);
    }
}

