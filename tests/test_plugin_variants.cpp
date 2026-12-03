// File/layer: tests/test_plugin_variants.cpp | C++17, Qt-free, every platform
// Testing: UNIT: PluginTest (test_signals)

#include "test_plugin_support.h"

namespace {

/* A fixture file's refusal against plugin p: INVALID_ARGUMENT, the count
 * untouched, and the detail */
std::string values_refusal(const ecuio_plugin_t* p, const std::string& json)
{
    uint32_t count = 77;
    EXPECT_EQ(
        ecuio_plugin_values(p, json.data(), json.size(), nullptr, 0, &count),
        ECUIO_ERR_INVALID_ARGUMENT)
        << json;
    EXPECT_EQ(count, 77u) << "the count is untouched on a refusal";
    return ecuio_last_error_detail();
}

} // namespace

TEST(PluginTest, EveryFixtureRefusalSaysWhy)
{
    Folder f = example_folder();
    Plugin p = load_folder(f);
    ASSERT_NE(p, nullptr);
    const std::string head = R"({"havne_fixtures": 1, "values": )";
    const struct {
        std::string json;
        std::string words;
    } cases[] = {
        {"[]", "line 1, column 1: "},
        {R"({"values": []})", "starts with \"havne_fixtures\""},
        {R"({"havne_fixtures": 2, "values": []})", "is format 2"},
        {R"({"havne_fixtures": 1})", "needs \"values\""},
        {R"({"havne_fixtures": 1, "values": [], "tint": 1})",
         "unknown key 'tint'"},
        {head + "[]}", "lists 1 to 4096 entries"},
        {head + R"([{"variant": "base", "signal": "oil_temp"}]})",
         "needs \"variant\", \"signal\" and \"value\""},
        {head +
             R"([{"variant": "base", "signal": "oil_temp", "value": 1, "at": 2}]})",
         "unknown key 'at'"},
        {head + R"([{"variant": "my2020", "signal": "oil_temp", "value": 1}]})",
         "no variant 'my2020'"},
        /* The words name it, and it's still a refusal, not memory */
        {head +
             R"([{"variant": "out of memory", "signal": "oil_temp", "value": 1}]})",
         "no variant 'out of memory'"},
        {head +
             R"([{"variant": "base", "signal": "clutch_slip", "value": 1}]})",
         "variant 'base' has no signal 'clutch_slip'"},
        {head + R"([{"variant": "base", "signal": "boost", "value": 1}]})",
         "'boost' isn't a number or an enum"},
        {head + R"([{"variant": "base", "signal": "oil_temp", "value": "1"}]})",
         "\"value\""},
        {head + R"([{"variant": "base", "signal": "oil_temp", "value": 1},)"
                R"( {"variant": "base", "signal": "oil_temp", "value": 2}]})",
         "line 1, column 119: 'oil_temp' of variant 'base' is given twice"},
    };
    for (const auto& c : cases) {
        const std::string why = values_refusal(p.get(), c.json);
        EXPECT_NE(why.find(c.words), std::string::npos)
            << c.json << "\n  said: " << why;
        EXPECT_EQ(why.find('\n'), std::string::npos) << why;
    }
    /* The same signal key in two variants is two fixtures */
    const std::string both =
        head + R"([{"variant": "base", "signal": "gear", "value": 1},)"
               R"( {"variant": "my2019", "signal": "gear", "value": 1}]})";
    uint32_t count = 0;
    EXPECT_EQ(ecuio_plugin_values(p.get(), both.data(), both.size(), nullptr, 0,
                                  &count),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(count, 2u);

    /* A text signal is refused as a computed one is */
    Plugin text(load_packed(packed(
        kHead,
        R"({"havne_signals": 1, "signals": [{"key": "part", "name": "Part",)"
        R"( "kind": "text", "ecu": "pcm", "read": {"service": "22",)"
        R"( "number": "F187"}, "field": {"byte": 0}}]})")));
    ASSERT_NE(text, nullptr) << ecuio_last_error_detail();
    EXPECT_NE(
        values_refusal(
            text.get(),
            head + R"([{"variant": "base", "signal": "part", "value": 1}]})")
            .find("'part' isn't a number or an enum"),
        std::string::npos);

    EXPECT_EQ(ecuio_plugin_values(nullptr, "{}", 2, nullptr, 0, &count),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_values(p.get(), nullptr, 2, nullptr, 0, &count),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_values(p.get(), "{}", 2, nullptr, 1, &count),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_values(p.get(), "{}", 2, nullptr, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
}

// A name a variant's signal file can't make a profile name from is
// refused at the manifest, where it stands
TEST(PluginTest, ANameThatMakesNoProfileIsRefused)
{
    for (const std::string& name : {std::string("!!!"), std::string(60, 'a')}) {
        std::string head = kHead;
        head.replace(head.find("\"name\": \"P\""), 11,
                     "\"name\": \"" + name + "\"");
        const std::string why = packed_refusal(packed(head, kData));
        EXPECT_NE(why.find("\"name\""), std::string::npos) << why;
        EXPECT_NE(why.find("profile name"), std::string::npos) << why;
        EXPECT_EQ(why.find("variant 'base'"), std::string::npos)
            << "refused at the name, not by a variant's copy: " << why;
    }
}

// A variant's files together hold a car's signals (ADR-0065 section 6):
// each data file keeps a data file's bound, the merged list a set's, each
// ECU its module's requests, and the variant's one signal file reads back
// only as a set's written copy
TEST(PluginTest, AVariantHoldsMoreSignalsThanOneFileMay)
{
    /* n signals keyed <prefix><i>, each a DID of its own from first on,
     * asked of ECU e<ecu> */
    const auto file = [](const char* prefix, unsigned ecu, unsigned n,
                         unsigned first = 0x1000) {
        std::string s = R"({"havne_signals": 1, "signals": [)";
        for (unsigned i = 0; i < n; ++i) {
            char sig[200];
            std::snprintf(
                sig, sizeof sig,
                R"(%s{"key": "%s%u", "name": "%s%u", "ecu": "e%u", "read": {"service": "22", "number": "%04X"}, "field": {"byte": 0}})",
                i ? ", " : "", prefix, i, prefix, i, ecu, first + i);
            s += sig;
        }
        return s + "]}";
    };
    /* A package of the given files, f0.json on, one variant of them all,
     * with an ECU for each */
    const auto package = [](const std::vector<std::string>& files) {
        std::string ecus;
        std::string names;
        std::string bodies;
        for (size_t i = 0; i < files.size(); ++i) {
            char e[80];
            std::snprintf(e, sizeof e,
                          R"(%s{"id": "e%u", "rx": "%03X", "tx": "%03X"})",
                          i ? ", " : "", static_cast<unsigned>(i),
                          0x700u + static_cast<unsigned>(i),
                          0x600u + static_cast<unsigned>(i));
            ecus += e;
            const std::string name = "f" + std::to_string(i) + ".json";
            names += std::string(i ? ", " : "") + "\"" + name + "\"";
            bodies +=
                std::string(i ? ", " : "") + "\"" + name + "\": " + files[i];
        }
        return std::string(
                   R"({"havne_plugin": 1, "id": "p", "name": "P", "version": "1.0.0",)"
                   R"( "requires": {"core": "0.1.0"}, "source": {"name": "t"},)"
                   R"( "tiers": ["data"], "ecus": [)") +
               ecus + R"(], "variants": [{"id": "base", "files": [)" + names +
               R"(]}], "files": {)" + bodies + "}}";
    };
    const unsigned most = ECUIO_MODULE_MAX_REQUESTS;
    static_assert(ECUIO_SIGNAL_FILE_MAX_SIGNALS == ECUIO_MODULE_MAX_REQUESTS,
                  "a full data file asks one module its most");

    /* Two full files on two ECUs: twice a data file's signals */
    ecuio_status_t s = ECUIO_ERR_INVALID_ARGUMENT;
    Plugin two =
        load_packed(package({file("a", 0, most), file("b", 1, most)}), &s);
    ASSERT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_signal_file_t* merged = ecuio_plugin_variant_file(two.get(), 0);
    ASSERT_NE(merged, nullptr);
    const ecuio_signal_set_t* set = ecuio_signal_file_set(merged);
    EXPECT_EQ(set->count, 2 * most);
    EXPECT_EQ(set->channel_count, 2u);
    EXPECT_EQ(set, ecuio_plugin_variant_set(two.get(), 0));
    const std::string& copy = ecuio_sf::bytes_of(*merged);
    ASSERT_FALSE(copy.empty());
    ecuio_signal_file_t* back = reinterpret_cast<ecuio_signal_file_t*>(1);
    EXPECT_EQ(ecuio_signal_file_load(copy.data(), copy.size(), &back),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "the copy is no data file";
    EXPECT_EQ(back, nullptr);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("\"signals\" lists 2048, more than 1024"),
              std::string::npos)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_signal_file_load_with(copy.data(), copy.size(),
                                          ECUIO_SIGNAL_FILE_LOAD_SET, &back),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_signal_set_t& read = *ecuio_signal_file_set(back);
    ASSERT_EQ(read.count, set->count);
    EXPECT_EQ(std::memcmp(read.defs, set->defs, sizeof *set->defs * set->count),
              0);
    ecuio_signal_file_free(back);

    /* One data file a signal past its own bound, on two ECUs so no
     * module is past its most: refused in the file, by its bound */
    std::string long_file = file("a", 0, most);
    long_file.insert(
        long_file.size() - 2,
        R"(, {"key": "z", "name": "Z", "ecu": "e1", "read": {"service": "22", "number": "1000"}, "field": {"byte": 0}})");
    const std::string long_package = package({long_file, file("b", 1, 1)});
    std::string why = packed_refusal(long_package);
    EXPECT_NE(why.find("\"signals\" lists 1025, more than 1024"),
              std::string::npos)
        << why;
    const size_t list =
        long_package.find("\"signals\": [", long_package.find("\"f0.json\""));
    ASSERT_NE(list, std::string::npos);
    ASSERT_EQ(why.rfind("line 1, column ", 0), 0u) << why;
    const size_t column = std::stoul(why.substr(15));
    EXPECT_GT(column, list) << "in the first file's list: " << why;
    EXPECT_LE(column, list + 13) << "at the list's start: " << why;

    /* Two files asking one ECU more than its most between them */
    why = packed_refusal(package(
        {file("a", 0, most), file("b", 0, 1, 0x1000 + most), file("c", 2, 1)}));
    EXPECT_NE(why.find("the signals ask ecu 'e0' more than 1024 requests"),
              std::string::npos)
        << why;
    /* The same DIDs asked again cost no request: within the most */
    Plugin shared =
        load_packed(package({file("a", 0, most), file("b", 0, most)}), &s);
    EXPECT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();

    /* A set's most signals, and a file's worth more */
    const unsigned files_most =
        ECUIO_SIGNAL_SET_MAX_SIGNALS / ECUIO_SIGNAL_FILE_MAX_SIGNALS;
    std::vector<std::string> car;
    for (unsigned i = 0; i < files_most; ++i) {
        car.push_back(file(("s" + std::to_string(i) + "x").c_str(), i, most));
    }
    Plugin whole = load_packed(package(car), &s);
    ASSERT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_plugin_variant_set(whole.get(), 0)->count,
              ECUIO_SIGNAL_SET_MAX_SIGNALS);
    car.push_back(file("over", files_most, 1));
    why = packed_refusal(package(car));
    EXPECT_NE(why.find("lists 16385, more than 16384"), std::string::npos)
        << why;
}

TEST(PluginTest, AVariantsFileNamesEachOfItsOwnDefsKeys)
{
    {
        SCOPED_TRACE("a variant is one signal file that reads back as its set");
        Folder f = example_folder();
        Plugin p = load_folder(f);
        ASSERT_TRUE(p);
        EXPECT_EQ(ecuio_plugin_variant_file(nullptr, 0), nullptr);
        EXPECT_EQ(ecuio_plugin_variant_file(p.get(), 2), nullptr);
        for (uint32_t i = 0; i < 2; ++i) {
            const std::string id = variant_id(p.get(), i);
            const ecuio_signal_file_t* file =
                ecuio_plugin_variant_file(p.get(), i);
            ASSERT_NE(file, nullptr) << id;
            EXPECT_EQ(ecuio_signal_file_set(file),
                      ecuio_plugin_variant_set(p.get(), i));
            EXPECT_STREQ(ecuio_signal_file_profile(file),
                         ("plugin.example-sim." + id).c_str());
            EXPECT_STREQ(ecuio_signal_file_extends(file), "obd2");
            EXPECT_EQ(file->plugin, "example-sim,1.0.0," + id);

            const std::string& json = ecuio_sf::bytes_of(*file);
            ASSERT_FALSE(json.empty()) << id << ": the text reads back";
            EXPECT_NE(
                json.find("\"notes\": \"Plugin example-sim 1.0.0, variant " +
                          id + ": its files' signals merged\""),
                std::string::npos)
                << json.substr(0, 300);
            ecuio_signal_file_t* back = nullptr;
            ASSERT_EQ(ecuio_signal_file_load(json.data(), json.size(), &back),
                      ECUIO_OK)
                << ecuio_last_error_detail();
            const ecuio_signal_set_t& a = *ecuio_signal_file_set(back);
            const ecuio_signal_set_t& b = *ecuio_signal_file_set(file);
            ASSERT_EQ(a.count, b.count);
            ASSERT_EQ(a.channel_count, b.channel_count);
            ASSERT_EQ(a.enum_count, b.enum_count);
            ASSERT_EQ(a.computed_count, b.computed_count);
            EXPECT_EQ(std::memcmp(a.defs, b.defs, sizeof *a.defs * a.count), 0);
            EXPECT_EQ(std::memcmp(a.channels, b.channels,
                                  sizeof *a.channels * a.channel_count),
                      0);
            EXPECT_EQ(
                std::memcmp(a.enums, b.enums, sizeof *a.enums * a.enum_count),
                0);
            const ecuio_signal_def_t* t =
                ecuio_signal_file_find(back, "trans_temp");
            ASSERT_NE(t, nullptr);
            EXPECT_EQ(t->scale, i == 0 ? 0.1 : 0.01);
            ecuio_signal_file_free(back);
        }
    }
    {
        SCOPED_TRACE("a variants file names each of its own defs keys");
        Folder f = example_folder();
        Plugin p = load_folder(f);
        ASSERT_TRUE(p) << ecuio_last_error_detail();
        const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
        for (uint32_t v = 0; v < 2; ++v) {
            const ecuio_signal_file_t* file =
                ecuio_plugin_variant_file(p.get(), v);
            ASSERT_NE(file, nullptr);
            const ecuio_signal_set_t* set = ecuio_signal_file_set(file);
            uint32_t keyed = 0;
            for (uint32_t i = 0; i < set->count; ++i) {
                const char* key = ecuio_signal_file_key(file, &set->defs[i]);
                if (i < obd2->count - 1) {
                    EXPECT_STREQ(key, "") << set->defs[i].name;
                    continue;
                }
                ASSERT_NE(std::string(key), "") << set->defs[i].name;
                EXPECT_EQ(ecuio_plugin_variant_find(p.get(), v, key),
                          &set->defs[i])
                    << key;
                ++keyed;
            }
            EXPECT_EQ(keyed, set->count - (obd2->count - 1));
        }
        const ecuio_signal_file_t* late = ecuio_plugin_variant_file(p.get(), 1);
        EXPECT_STREQ(ecuio_signal_file_key(late, ecuio_plugin_variant_find(
                                                     p.get(), 1, "trans_temp")),
                     "trans_temp")
            << "the later file's def in the earlier's place";
        EXPECT_STREQ(ecuio_signal_file_key(late, ecuio_plugin_variant_find(
                                                     p.get(), 0, "trans_temp")),
                     "")
            << "the other variant's def";
    }
    {
        SCOPED_TRACE("a variant takes the newest format of its files");
        const std::string read =
            R"("field":{"byte":0},"read":{"service":"22","number":)";
        Folder f;
        f.files["manifest.json"] =
            R"json({"havne_plugin":1,"id":"formats","name":"Formats",
          "version":"1.0.0","requires":{"core":"0.1.0"},"source":{"name":"Havne's tests"},
          "tiers":["data"],"ecus":[{"id":"pcm","rx":"7E8"}],
          "variants":[{"id":"first","files":["a.json"]},
                      {"id":"both","files":["a.json","b.json"]}]})json";
        f.files["a.json"] =
            R"({"havne_signals":1,"signals":[{"key":"p","name":"P",)" + read +
            R"("D100"}},{"key":"q","name":"Q",)" + read +
            R"("D101"}},{"key":"r","name":"R","kind":"computed","expr":"p - q"},)"
            R"({"key":"d","name":"D","kind":"computed","expr":"p * q"}]})";
        f.files["b.json"] =
            R"j({"havne_signals":2,"signals":[{"key":"r","name":"R","kind":"computed",)j"
            R"j("expr":"max(p, q)"},{"key":"s","name":"S","kind":"computed",)j"
            R"j("expr":"if(p > q, p, q)"}]})j";
        Plugin p = load_folder(f);
        ASSERT_TRUE(p) << ecuio_last_error_detail();

        const ecuio_signal_file_t* first =
            ecuio_plugin_variant_file(p.get(), 0);
        const ecuio_signal_file_t* both = ecuio_plugin_variant_file(p.get(), 1);
        EXPECT_EQ(ecuio_signal_file_format(first), 1u);
        EXPECT_EQ(ecuio_signal_file_format(both), 2u)
            << "the newest of its files";
        EXPECT_NE(ecuio_sf::bytes_of(*first).find("\"havne_signals\": 1"),
                  std::string::npos);
        EXPECT_NE(ecuio_sf::bytes_of(*both).find("\"havne_signals\": 2"),
                  std::string::npos)
            << "the recording's copy says the format its signals need";
        EXPECT_STREQ(ecuio_signal_file_expr(
                         both, ecuio_plugin_variant_find(p.get(), 1, "r")),
                     "max(p, q)")
            << "the later file's expression in the earlier's place";
        EXPECT_STREQ(ecuio_signal_file_expr(
                         first, ecuio_plugin_variant_find(p.get(), 0, "r")),
                     "p - q");

        const auto program = [&](uint32_t v, const char* key) {
            const ecuio_signal_def_t* d =
                ecuio_plugin_variant_find(p.get(), v, key);
            return ecuio_plugin_variant_set(p.get(), v)
                ->computed[d->table_first];
        };
        const ecuio_computed_t a = program(0, "d");
        const ecuio_computed_t b = program(1, "d");
        EXPECT_EQ(std::memcmp(&a, &b, sizeof a), 0);
        EXPECT_EQ(program(1, "r").steps[2], ECUIO_COMPUTED_MAX);
        EXPECT_EQ(program(1, "s").steps[5], ECUIO_COMPUTED_IF);

        f.files["c.json"] =
            R"j({"havne_signals":1,"signals":[{"key":"t","name":"T","kind":"computed",)j"
            R"j("expr":"min(p, q)"}]})j";
        std::string& m = f.files["manifest.json"];
        m.replace(m.find(R"("a.json","b.json"])"),
                  std::strlen(R"("a.json","b.json"])"),
                  R"("a.json","b.json","c.json"])");
        const std::string got = folder_refusal(f);
        EXPECT_EQ(got.rfind("c.json, line 1, column ", 0), 0u) << got;
        EXPECT_NE(
            got.find(
                "expr 'min(p, q)' uses min(), which needs \"havne_signals\": 2 "
                "(at character 1)"),
            std::string::npos)
            << got;
    }
}

/* A computed replacement in one file read through obd2.<key> in another:
 * the reader's file's format decides, not the replacement's */
TEST(PluginTest, AComputedReplacementIsJudgedByItsReadersFormat)
{
    const auto folder = [](int reader, int replacement) {
        Folder f;
        f.files["manifest.json"] =
            R"json({"havne_plugin":1,"id":"formats","name":"Formats",
          "version":"1.0.0","requires":{"core":"0.1.0"},"source":{"name":"Havne's tests"},
          "tiers":["data"],"ecus":[{"id":"pcm","rx":"7E8"}],
          "variants":[{"id":"both","files":["a.json","b.json"]}]})json";
        f.files["a.json"] =
            R"j({"havne_signals":)j" + std::to_string(reader) +
            R"j(,"extends":"obd2","signals":[{"key":"c","name":"C","kind":"computed",)j"
            R"j("expr":"obd2.speed + 1"}]})j";
        f.files["b.json"] =
            R"j({"havne_signals":)j" + std::to_string(replacement) +
            R"j(,"signals":[{"key":"s","name":"Vehicle Speed","kind":"computed",)j"
            R"j("expr":"obd2.rpm * 0"}]})j";
        return f;
    };
    Folder taken = folder(2, 1);
    EXPECT_TRUE(load_folder(taken)) << ecuio_last_error_detail();
    Folder refused = folder(1, 2);
    const std::string got = folder_refusal(refused);
    EXPECT_EQ(got.rfind("b.json, line 1, column ", 0), 0u) << got;
    EXPECT_NE(got.find("signal 's' replaces 'Vehicle Speed', which 'C' reads: "
                       "a computed signal read by another needs "
                       "\"havne_signals\": 2"),
              std::string::npos)
        << got;
}
