// File/layer: tests/test_plugin_wrap.cpp | C++17, Qt-free, every platform
// Testing: UNIT: PluginWrapTest (test_signals)

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>
#include <ecuio/signals.h>
#include <ecuio/vin.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "json.h"              /* core/src: a written plugin's members */
#include "sha256.h"            /* core/src: a lineage's hash */
#include "signal_file_build.h" /* core/src: a variant's bytes */
#include "plugin_wrap_support.h"

#ifndef ECUIO_TEST_FIXTURES
#error "tests/CMakeLists.txt defines ECUIO_TEST_FIXTURES, tests/fixtures"
#endif

using namespace plugin_wrap_test;

// The bytes of a wrap are a function of the input alone, the same on
// every run and platform: this text is what every build must write.
// The input has CRLF line ends, a tab, UTF-8 beyond ASCII, an escape
// and numbers of each kind the writer tells apart.
TEST(PluginWrapTest, AWrapsBytesAreTheSameEverywhere)
{
    const std::string in =
        "{\r\n\t\"havne_signals\": 1,\r\n"
        "  \"name\": \"Caf\xC3\xA9 \\u00e9 \\\"daily\\\"\",\r\n"
        "  \"source\": {\"name\": \"By hand\", \"license\": \"MIT\"},\r\n"
        "  \"x-numbers\": [0.1, 1e21, -0, 1.0, 12345678901234567890, 1E2, "
        "0.30000000000000004],\r\n"
        "  \"ecus\": [{\"id\": \"pcm\", \"rx\": \"7e8\"}],\r\n"
        "  \"signals\": [{\"key\": \"oil\", \"name\": \"Oil\", \"ecu\": "
        "\"pcm\",\r\n"
        "    \"read\": {\"service\": \"22\", \"number\": \"F40D\"},\r\n"
        "    \"field\": {\"byte\": 0}, \"scale\": 0.5, \"offset\": -40}]\r\n"
        "}\r\n";
    const std::string want =
        "{\n"
        "  \"havne_plugin\": 1,\n"
        "  \"id\": \"caf-daily\",\n"
        "  \"name\": \"Caf\xC3\xA9 \xC3\xA9 \\\"daily\\\"\",\n"
        "  \"version\": \"1.0.0\",\n"
        "  \"requires\": {\n"
        "    \"core\": \"0.8.0\"\n"
        "  },\n"
        "  \"lineage\": \"@LINEAGE@\",\n"
        "  \"source\": {\n"
        "    \"name\": \"By hand\",\n"
        "    \"license\": \"MIT\"\n"
        "  },\n"
        "  \"tiers\": [\n"
        "    \"data\"\n"
        "  ],\n"
        "  \"ecus\": [\n"
        "    {\n"
        "      \"id\": \"pcm\",\n"
        "      \"rx\": \"7e8\"\n"
        "    }\n"
        "  ],\n"
        "  \"variants\": [\n"
        "    {\n"
        "      \"id\": \"base\",\n"
        "      \"files\": [\n"
        "        \"data/base.json\"\n"
        "      ]\n"
        "    }\n"
        "  ],\n"
        "  \"files\": {\n"
        "    \"data/base.json\": {\n"
        "      \"havne_signals\": 1,\n"
        "      \"name\": \"Caf\xC3\xA9 \xC3\xA9 \\\"daily\\\"\",\n"
        "      \"x-numbers\": [\n"
        "        0.1,\n"
        "        1e+21,\n"
        "        -0,\n"
        "        1.0,\n"
        "        12345678901234567168,\n"
        "        100.0,\n"
        "        0.30000000000000004\n"
        "      ],\n"
        "      \"signals\": [\n"
        "        {\n"
        "          \"key\": \"oil\",\n"
        "          \"name\": \"Oil\",\n"
        "          \"ecu\": \"pcm\",\n"
        "          \"read\": {\n"
        "            \"service\": \"22\",\n"
        "            \"number\": \"F40D\"\n"
        "          },\n"
        "          \"field\": {\n"
        "            \"byte\": 0\n"
        "          },\n"
        "          \"scale\": 0.5,\n"
        "          \"offset\": -40\n"
        "        }\n"
        "      ]\n"
        "    }\n"
        "  }\n"
        "}\n";
    auto with = [&want](const std::string& lineage) {
        std::string w = want;
        w.replace(w.find("@LINEAGE@"), 9, lineage);
        return w;
    };

    const std::string text = ok(wrap(in));
    /* The first 32 hex digits of the SHA-256 of the bytes given, pinned
     * so a build that hashes anything else differs */
    EXPECT_EQ(text, with("06e18defa83820f32c3918d85cb9e3d0"));
    EXPECT_EQ(ok(wrap(in)), text) << "a second wrap gives the same bytes";
    EXPECT_FALSE(has(text, "\r"));

    /* The same file with LF line ends: only its hash differs */
    std::string lf = in;
    lf.erase(std::remove(lf.begin(), lf.end(), '\r'), lf.end());
    EXPECT_EQ(ok(wrap(lf)),
              with(ecuio_sha256::hex_of(lf.data(), lf.size()).substr(0, 32)));
    EXPECT_NE(ok(wrap(lf)), text);
}

// The id, the variant and the match come from the options when given
TEST(PluginWrapTest, TheOptionsNameTheIdTheVariantAndTheMatch)
{
    ecuio_plugin_wrap_options_t o = options();
    o.id = "my-car-2";
    o.variant = "my2019";
    o.wmi = "ZZZ,ZZ9ABC";
    o.years[0] = 2015;
    o.years[1] = 2030;
    const std::string text = ok(wrap(file_a(), &o));
    Plugin p = load(text);
    ASSERT_TRUE(p);
    EXPECT_STREQ(info_of(p.get()).id, "my-car-2");
    EXPECT_STREQ(info_of(p.get()).name, "Daily driver extras");
    EXPECT_EQ(variants_of(p.get()), Strings{"my2019"});
    EXPECT_EQ(files_of(text), Strings{"data/my2019.json"});
    const Value doc = parsed(text);
    const Value& rule = doc.find("match")->items.at(0);
    ASSERT_EQ(rule.find("wmi")->items.size(), 2u);
    EXPECT_EQ(rule.find("wmi")->items[0].text, "ZZZ");
    EXPECT_EQ(rule.find("wmi")->items[1].text, "ZZ9ABC");
    EXPECT_EQ(rule.find("years")->items.at(0).whole, 2015);
    EXPECT_EQ(rule.find("years")->items.at(1).whole, 2030);

    auto matches = [&p](const char* wmi, uint16_t year) {
        ecuio_vin_info_t v{};
        std::strncpy(v.wmi, wmi, sizeof v.wmi - 1);
        v.wmi_length = static_cast<uint8_t>(std::strlen(wmi));
        v.model_year = year;
        uint32_t n = 99;
        EXPECT_EQ(ecuio_plugin_match(p.get(), &v, nullptr, 0, &n), ECUIO_OK);
        return n;
    };
    EXPECT_EQ(matches("ZZZ", 2021), 1u);
    EXPECT_EQ(matches("ZZ9ABC", 2015), 1u);
    EXPECT_EQ(matches("ZZZ", 2031), 0u);
    EXPECT_EQ(matches("ZZY", 2021), 0u);

    /* Codes alone: a match of any year */
    ecuio_plugin_wrap_options_t codes = options();
    codes.wmi = "ZZZ";
    const std::string any = ok(wrap(file_a(), &codes));
    EXPECT_EQ(parsed(any).find("match")->items.at(0).find("years"), nullptr);

    /* Every default: the same bytes as no options at all */
    const ecuio_plugin_wrap_options_t none = options();
    EXPECT_EQ(ok(wrap(file_a(), &none)), ok(wrap(file_a())));
    Plugin d = load(ok(wrap(file_a())));
    uint32_t n = 99;
    ecuio_vin_info_t v{};
    std::strncpy(v.wmi, "ZZZ", sizeof v.wmi - 1);
    v.wmi_length = 3;
    v.model_year = 2021;
    EXPECT_EQ(ecuio_plugin_match(d.get(), &v, nullptr, 0, &n), ECUIO_OK);
    EXPECT_EQ(n, 0u);

    /* An options struct from a later header, longer than this one: what
     * lies past the struct is never read, and the flag bit a later field
     * comes with is what this core refuses */
    struct Later {
        ecuio_plugin_wrap_options_t known;
        uint32_t newer[2];
    };
    Later later{};
    later.known = options();
    later.known.struct_size = sizeof later;
    later.newer[0] = 0xFFFFFFFFu;
    later.newer[1] = 7;
    EXPECT_EQ(ok(wrap(file_a(), &later.known)), ok(wrap(file_a())));
    later.known.flags = 1;
    EXPECT_EQ(refused(wrap(file_a(), &later.known)),
              "the options' flags and reserved words are zero");
}

// A lineage is the start of the SHA-256 of the bytes wrapped; the loader
// takes one of 32 lower-case hex digits and refuses any other
TEST(PluginWrapTest, ALineageIsTheStartOfTheWrappedFilesHash)
{
    const std::string a = file_a();
    Plugin p = load(ok(wrap(a)));
    ASSERT_TRUE(p);
    const std::string want =
        ecuio_sha256::hex_of(a.data(), a.size()).substr(0, 32);
    EXPECT_EQ(lineage_of(p.get()), want);
    EXPECT_EQ(want.size(), size_t{ECUIO_PLUGIN_LINEAGE_LEN});
    /* The options change the plugin, never where it comes from */
    ecuio_plugin_wrap_options_t o = options();
    o.id = "other";
    Plugin named = load(ok(wrap(a, &o)));
    EXPECT_EQ(lineage_of(named.get()), want);
    Plugin other = load(ok(wrap(file_b())));
    EXPECT_NE(lineage_of(other.get()), want);

    /* A manifest with none */
    const std::string hand =
        packed(kPcm, R"({"id": "base", "files": ["a.json"]})",
               "\"a.json\": " + data(sig("oil", "F40D", "pcm")));
    Plugin none = load(hand);
    ASSERT_TRUE(none);
    EXPECT_EQ(lineage_of(none.get()), "");

    char buffer[ECUIO_PLUGIN_LINEAGE_LEN + 1] = {};
    EXPECT_EQ(ecuio_plugin_lineage(nullptr, buffer, sizeof buffer),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_lineage(p.get(), nullptr, sizeof buffer),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_lineage(p.get(), buffer, ECUIO_PLUGIN_LINEAGE_LEN),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "no room for the NUL";
    EXPECT_EQ(ecuio_plugin_lineage(none.get(), buffer, 1), ECUIO_OK);
    EXPECT_EQ(ecuio_plugin_lineage(none.get(), buffer, 0),
              ECUIO_ERR_INVALID_ARGUMENT);

    auto lineage_refusal = [](const std::string& value) {
        const std::string text =
            packed(kPcm, R"({"id": "base", "files": ["a.json"]})",
                   "\"a.json\": " + data(sig("oil", "F40D", "pcm")), "1.0.0",
                   "\"lineage\": " + value + ", ");
        ecuio_plugin_t* p = nullptr;
        EXPECT_EQ(
            ecuio_plugin_load(text.data(), text.size(), nullptr, nullptr, &p),
            ECUIO_ERR_INVALID_ARGUMENT)
            << value;
        return std::string(ecuio_last_error_detail());
    };
    const std::string good(32, 'a');
    Plugin taken_p =
        load(packed(kPcm, R"({"id": "base", "files": ["a.json"]})",
                    "\"a.json\": " + data(sig("oil", "F40D", "pcm")), "1.0.0",
                    "\"lineage\": \"0123456789abcdef0123456789abcdef\", "));
    ASSERT_TRUE(taken_p);
    EXPECT_EQ(lineage_of(taken_p.get()), "0123456789abcdef0123456789abcdef");
    for (const std::string& bad :
         {"\"" + std::string(31, 'a') + "\"",
          "\"" + std::string(33, 'a') + "\"",
          "\"" + std::string(31, 'a') + "A\"",
          "\"" + std::string(31, 'a') + "g\"",
          "\"" + std::string(31, 'a') + "/\"",
          "\"" + std::string(31, 'a') + ":\"",
          "\"" + std::string(31, 'a') + "`\"", std::string("\"\"")}) {
        EXPECT_TRUE(has(lineage_refusal(bad), "\"lineage\" ") &&
                    has(lineage_refusal(bad), " takes 32 of 0-9 and a-f"))
            << bad << ": " << lineage_refusal(bad);
    }
    EXPECT_TRUE(
        has(lineage_refusal("7"), "\"lineage\" is a number, not a string"));
}

// Each refusal says why, and gives no text
TEST(PluginWrapTest, EveryRefusalSaysWhy)
{
    const std::string a = file_a();
    const std::string one = ok(wrap(a));

    /* The file, in the signal-file loader's words and the file's lines */
    EXPECT_EQ(refused(wrap("{\"havne_signals\": 1,\n \"name\": 7}")),
              "line 2, column 10: \"name\" is a number, not a string");
    EXPECT_FALSE(refused(wrap("")).empty());
    EXPECT_EQ(refused(put(one, "v", "{\"havne_signals\": 1,\n \"name\": 7}")),
              "line 2, column 10: \"name\" is a number, not a string");
    /* A declared session needs format 3's publisher block, which neither
     * call writes */
    const std::string declared =
        R"({"havne_signals":1,"name":"S","source":{"name":"t"},)"
        R"("ecus":[{"id":"tcm","rx":"7E9","session":"extended"}],"signals":[)"
        R"({"key":"x","name":"X","ecu":"tcm","read":{"service":"22",)"
        R"("number":"D100"},"field":{"byte":0}}]})";
    const std::string session_words =
        "the file's ecu 'tcm' declares the extended session, which only a "
        "format 3 plugin carries, beside its publisher block: give the "
        "session on the \"ecus\" entry of a manifest that starts with "
        "\"havne_plugin\": 3";
    EXPECT_EQ(refused(wrap(declared)), session_words);
    EXPECT_EQ(refused(put(one, "v", declared)), session_words);
    /* A packed plugin given as the file, and a file as the plugin */
    EXPECT_TRUE(has(refused(wrap(one)), "a signal file starts with "
                                        "\"havne_signals\""));
    EXPECT_EQ(refused(put(a, "v", a)),
              "the plugin, line 1, column 1: a plugin's manifest starts with "
              "\"havne_plugin\"");
    EXPECT_EQ(refused(drop(a, "v")),
              "line 1, column 1: a plugin's manifest starts with "
              "\"havne_plugin\"");

    /* The options */
    ecuio_plugin_wrap_options_t o = options();
    o.struct_size = sizeof o - 1;
    EXPECT_EQ(refused(wrap(a, &o)),
              "the options' struct_size is smaller than the options");
    o = options();
    o.struct_size = 0;
    EXPECT_FALSE(refused(wrap(a, &o)).empty());
    o = options();
    o.flags = 1;
    EXPECT_EQ(refused(wrap(a, &o)),
              "the options' flags and reserved words are zero");
    for (size_t i = 0; i < 6; ++i) {
        o = options();
        o.reserved[i] = 1;
        EXPECT_EQ(refused(wrap(a, &o)),
                  "the options' flags and reserved words are zero")
            << i;
    }
    for (const char* bad : {"", "-a", "a-", "A", "a_b", "a b",
                            "abcdefghijabcdefghijabcdefghijab"}) {
        o = options();
        o.id = bad;
        EXPECT_EQ(refused(wrap(a, &o)),
                  "the plugin's id '" + std::string(bad) +
                      "' takes 1 to 31 of a-z, 0-9 and -, a letter or digit "
                      "at each end")
            << bad;
    }
    for (const char* bad :
         {"", "a/../b", "Base", "abcdefghijabcdefghijabcde"}) {
        o = options();
        o.variant = bad;
        const std::string why =
            "the variant's id '" + std::string(bad) +
            "' takes 1 to 24 of a-z, 0-9 and -, a letter or digit at each end";
        EXPECT_EQ(refused(wrap(a, &o)), why) << bad;
        EXPECT_EQ(refused(put(one, bad, file_b())), why) << bad;
    }
    o = options();
    o.id = "abcdefghijabcdefghijabcdefghija"; /* 31: the most */
    o.variant = "abcdefghijabcdefghijabcd";   /* 24: the most */
    EXPECT_FALSE(ok(wrap(a, &o)).empty());

    /* The match: years only with codes, and the loader's rules for both */
    for (int which = 0; which < 2; ++which) {
        o = options();
        o.years[which] = 2020;
        EXPECT_EQ(refused(wrap(a, &o)),
                  "model years go with manufacturer codes: a match needs its "
                  "wmi")
            << which;
        o.wmi = "ZZZ";
        EXPECT_TRUE(
            has(refused(wrap(a, &o)), "takes a whole number from 1980 to 2039"))
            << which;
    }
    o = options();
    o.wmi = "ZZZ";
    o.years[0] = 2020;
    o.years[1] = 2010;
    EXPECT_EQ(refused(wrap(a, &o)),
              "a match's years runs from 2020 back to 2010");
    for (const char* bad : {"", "zzz", "ZZ", "ZZZ,", "ZZZ, ZZY", "ZZI"}) {
        o = options();
        o.wmi = bad;
        const std::string why = refused(wrap(a, &o));
        EXPECT_TRUE(has(why, "manufacturer code")) << bad << ": " << why;
        EXPECT_FALSE(has(why, "line ")) << "no place in a text never seen";
    }

    /* A drop: a variant the plugin lacks, and its only one */
    const std::string two = ok(put(one, "track", file_b()));
    EXPECT_EQ(refused(drop(two, "wet")), "the plugin has no variant 'wet'");
    EXPECT_EQ(refused(drop(one, "base")),
              "variant 'base' is the plugin's only one, and a plugin keeps "
              "one");
    EXPECT_EQ(refused(drop(one, "wet")), "the plugin has no variant 'wet'");

    /* A version with no minor left */
    const std::string top = packed(
        kPcm,
        R"({"id": "base", "files": ["a.json"]}, {"id": "v", "files": ["a.json"]})",
        "\"a.json\": " + data(sig("oil", "F40D", "pcm")), "1.65535.0");
    EXPECT_EQ(refused(put(top, "w", file_b())),
              "version 1.65535.0 has no minor left to raise: 65535 is the "
              "most");
    EXPECT_EQ(refused(drop(top, "v")),
              "version 1.65535.0 has no minor left to raise: 65535 is the "
              "most");
    const std::string near_top =
        packed(kPcm, R"({"id": "base", "files": ["a.json"]})",
               "\"a.json\": " + data(sig("oil", "F40D", "pcm")), "1.65534.3");
    Plugin last = load(ok(put(near_top, "w", file_b())));
    ASSERT_TRUE(last);
    EXPECT_STREQ(info_of(last.get()).version, "1.65535.0");
}

// A put the plugin can't hold is refused in the loader's words, with no
// place, and says the file can be a plugin of its own when it can
TEST(PluginWrapTest, APutThePluginCantHoldSuggestsAPluginOfItsOwn)
{
    const std::string advice = "; the file can be a plugin of its own";

    /* One ECU past what a session reads */
    std::string ecus;
    std::string signals;
    for (unsigned i = 1; i <= ECUIO_MAX_CHANNELS; ++i) {
        char ecu[80];
        std::snprintf(ecu, sizeof ecu,
                      "%s{\"id\": \"e%u\", \"rx\": \"%03X\", \"tx\": \"%03X\"}",
                      i > 1 ? ", " : "", i, 0x700u + i, 0x600u + i);
        ecus += ecu;
        char did[8];
        std::snprintf(did, sizeof did, "%04X", 0xF400u + i);
        signals += std::string(i > 1 ? ", " : "") +
                   sig("a" + std::to_string(i), did, "e" + std::to_string(i));
    }
    const std::string full = ok(wrap(file("Full", "S", ecus, signals)));
    const std::string past =
        refused(put(full, "v",
                    file("V", "S", R"({"id": "e33", "rx": "7EC"})",
                         sig("egt", "F40E", "e33"))));
    EXPECT_EQ(past, "ecu 'e33' is past the 32 ECUs one session reads, the "
                    "base's counted" +
                        advice);

    /* Two ID widths */
    const std::string wide =
        refused(put(ok(wrap(file_a())), "v",
                    file("V", "S", R"({"id": "wide", "rx": "18DAF110"})",
                         sig("egt", "F40E", "wide"))));
    EXPECT_TRUE(has(wide, "one session carries one width")) << wide;
    EXPECT_TRUE(has(wide, advice)) << wide;
    EXPECT_FALSE(has(wide, "line ")) << wide;

    /* One variant more than a plugin holds */
    std::string many = ok(wrap(file_a()));
    for (int i = 1; i < 32; ++i) {
        many = ok(put(many, ("v" + std::to_string(i)).c_str(), file_b()));
    }
    Plugin m = load(many);
    ASSERT_TRUE(m);
    EXPECT_EQ(info_of(m.get()).variant_count, 32u);
    EXPECT_EQ(refused(put(many, "v32", file_b())),
              "\"variants\" lists more than 32" + advice);
    /* Replacing one of the 32 still fits */
    EXPECT_FALSE(ok(put(many, "v31", file_a())).empty());

    /* A file that a wrap refuses too gets no such advice: written out,
     * two spaces a level, its one signal is past a set's bytes */
    std::string padding = "[[[[[[[[[[[[[[[[[[[[[";
    for (int i = 0; i < 150000; ++i) {
        padding += i == 0 ? "1" : ",1";
    }
    padding += "]]]]]]]]]]]]]]]]]]]]]";
    const std::string heavy = file(
        "Heavy", "S", kPcm,
        R"({"key": "oil", "name": "Oil", "ecu": "pcm", "x-pad": )" + padding +
            R"(, "read": {"service": "22", "number": "F40D"}, "field": {"byte": 0}})");
    ASSERT_LT(heavy.size(), size_t{ECUIO_SIGNAL_FILE_MAX_BYTES});
    const std::string alone = refused(wrap(heavy));
    EXPECT_TRUE(has(alone, "variant 'base''s files don't make one signal file"))
        << alone;
    const std::string into = refused(put(ok(wrap(file_a())), "v", heavy));
    EXPECT_TRUE(has(into, "variant 'v''s files don't make one signal file"))
        << into;
    EXPECT_FALSE(has(into, advice)) << into;
}

// NULLs are refused before anything is read, the inputs' bounds are the
// loaders', and a refusal leaves no text
TEST(PluginWrapTest, TheCallsRefuseNullsAndInputsPastTheirBounds)
{
    const std::string a = file_a();
    const std::string one = ok(wrap(a));
    char* out = reinterpret_cast<char*>(1);
    size_t length = 77;

    EXPECT_EQ(ecuio_plugin_wrap(a.data(), a.size(), nullptr, nullptr, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(length, 0u);
    length = 77;
    EXPECT_EQ(ecuio_plugin_wrap(nullptr, 5, nullptr, &out, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(length, 0u);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
    /* No bytes at all is a file refused, not a NULL */
    out = reinterpret_cast<char*>(1);
    EXPECT_EQ(ecuio_plugin_wrap(nullptr, 0, nullptr, &out, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(out, nullptr);

    out = reinterpret_cast<char*>(1);
    EXPECT_EQ(ecuio_plugin_put_variant(nullptr, 5, "v", a.data(), a.size(),
                                       &out, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    out = reinterpret_cast<char*>(1);
    EXPECT_EQ(ecuio_plugin_put_variant(one.data(), one.size(), "v", nullptr, 5,
                                       &out, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(ecuio_plugin_put_variant(one.data(), one.size(), "v", a.data(),
                                       a.size(), nullptr, &length),
              ECUIO_ERR_NULL_ARGUMENT);

    out = reinterpret_cast<char*>(1);
    EXPECT_EQ(ecuio_plugin_drop_variant(nullptr, 5, "v", &out, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    out = reinterpret_cast<char*>(1);
    EXPECT_EQ(ecuio_plugin_drop_variant(one.data(), one.size(), nullptr, &out,
                                        &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(ecuio_plugin_drop_variant(one.data(), one.size(), "base", nullptr,
                                        &length),
              ECUIO_ERR_NULL_ARGUMENT);

    /* A length is optional; the text ends in a NUL either way */
    out = nullptr;
    ASSERT_EQ(ecuio_plugin_wrap(a.data(), a.size(), nullptr, &out, nullptr),
              ECUIO_OK);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(std::string(out), one);
    ecuio_plugin_text_free(out);
    ecuio_plugin_text_free(nullptr);

    /* A signal file one byte past its bound, padded with spaces */
    std::string big = a;
    big.append(ECUIO_SIGNAL_FILE_MAX_BYTES + 1 - big.size(), ' ');
    EXPECT_FALSE(refused(wrap(big)).empty());
    EXPECT_FALSE(refused(put(one, "v", big)).empty());
    big.pop_back();
    EXPECT_EQ(ok(wrap(big)).size(), one.size()) << "at the bound it is taken";

    /* A packed plugin one byte past its bound */
    std::string huge = one;
    huge.append(ECUIO_PLUGIN_PACKAGE_MAX + 1 - huge.size(), ' ');
    EXPECT_TRUE(has(refused(put(huge, "v", a)), "the plugin, "));
    EXPECT_FALSE(refused(drop(huge, "base")).empty());
}

