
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

#include "json.h"
#include "plugin/plugin_loader.h"
#include "sha256.h"
#include "signal/signal_file_build.h"
#include "plugin_wrap_support.h"
#include "../../test_paths.h"

using namespace plugin_wrap_test;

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
    EXPECT_EQ(text, with("06e18defa83820f32c3918d85cb9e3d0"));
    EXPECT_EQ(ok(wrap(in)), text) << "a second wrap gives the same bytes";
    EXPECT_FALSE(has(text, "\r"));

    std::string lf = in;
    lf.erase(std::remove(lf.begin(), lf.end(), '\r'), lf.end());
    EXPECT_EQ(ok(wrap(lf)),
              with(ecuio_sha256::hex_of(lf.data(), lf.size()).substr(0, 32)));
    EXPECT_NE(ok(wrap(lf)), text);
}

TEST(PluginWrapTest, ALineageIsTheStartOfTheWrappedFilesHash)
{
    const std::string a = file_a();
    Plugin p = load(ok(wrap(a)));
    ASSERT_TRUE(p);
    const std::string want =
        ecuio_sha256::hex_of(a.data(), a.size()).substr(0, 32);
    EXPECT_EQ(lineage_of(p.get()), want);
    EXPECT_EQ(want.size(), size_t{ECUIO_PLUGIN_LINEAGE_LEN});
    ecuio_plugin_wrap_options_t o = options();
    o.id = "other";
    Plugin named = load(ok(wrap(a, &o)));
    EXPECT_EQ(lineage_of(named.get()), want);
    Plugin other = load(ok(wrap(file_b())));
    EXPECT_NE(lineage_of(other.get()), want);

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

TEST(PluginWrapTest, EveryRefusalSaysWhy)
{
    const std::string a = file_a();
    const std::string one = ok(wrap(a));

    EXPECT_EQ(refused(wrap("{\"havne_signals\": 1,\n \"name\": 7}")),
              "line 2, column 10: \"name\" is a number, not a string");
    EXPECT_FALSE(refused(wrap("")).empty());
    EXPECT_EQ(refused(put(one, "v", "{\"havne_signals\": 1,\n \"name\": 7}")),
              "line 2, column 10: \"name\" is a number, not a string");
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
    EXPECT_TRUE(has(refused(wrap(one)), "a signal file starts with "
                                        "\"havne_signals\""));
    EXPECT_EQ(refused(put(a, "v", a)),
              "the plugin, line 1, column 1: a plugin's manifest starts with "
              "\"havne_plugin\"");
    EXPECT_EQ(refused(drop(a, "v")),
              "line 1, column 1: a plugin's manifest starts with "
              "\"havne_plugin\"");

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
    o.id = "abcdefghijabcdefghijabcdefghija";
    o.variant = "abcdefghijabcdefghijabcd";
    EXPECT_FALSE(ok(wrap(a, &o)).empty());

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

    const std::string two = ok(put(one, "track", file_b()));
    EXPECT_EQ(refused(drop(two, "wet")), "the plugin has no variant 'wet'");
    EXPECT_EQ(refused(drop(one, "base")),
              "variant 'base' is the plugin's only one, and a plugin keeps "
              "one");
    EXPECT_EQ(refused(drop(one, "wet")), "the plugin has no variant 'wet'");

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

TEST(PluginWrapTest, APutThePluginCantHoldSuggestsAPluginOfItsOwn)
{
    const std::string advice = "; the file can be a plugin of its own";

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

    const std::string wide =
        refused(put(ok(wrap(file_a())), "v",
                    file("V", "S", R"({"id": "wide", "rx": "18DAF110"})",
                         sig("egt", "F40E", "wide"))));
    EXPECT_TRUE(has(wide, "one session carries one width")) << wide;
    EXPECT_TRUE(has(wide, advice)) << wide;
    EXPECT_FALSE(has(wide, "line ")) << wide;

    std::string many = ok(wrap(file_a()));
    for (int i = 1; i < 32; ++i) {
        many = ok(put(many, ("v" + std::to_string(i)).c_str(), file_b()));
    }
    Plugin m = load(many);
    ASSERT_TRUE(m);
    EXPECT_EQ(info_of(m.get()).variant_count, 32u);
    EXPECT_EQ(refused(put(many, "v32", file_b())),
              "\"variants\" lists more than 32" + advice);
    EXPECT_FALSE(ok(put(many, "v31", file_a())).empty());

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

TEST(PluginWrapTest, AWrapAndAPutWriteTheFilesNamesWithASpaceForAHiddenCharacter)
{
    const std::string hidden = file(
        "Chai\x7F"
        "ed\\nextras\xE2\x80\xAE",
        "By hand",
        R"({"id": "pcm", "rx": "7E8", "name": "E\u202eC\nU)"
        "\x7F\"}",
        sig("oil", "F40D", "pcm"));
    ecuio_signal_file_t* alone = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(hidden.data(), hidden.size(), &alone),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_signal_file_free(alone);
    const std::string name = "Chai ed extras ";
    const auto ecu_name = [](const std::string& text) {
        return parsed(text).find("ecus")->items.at(0).find("name")->text;
    };
    const auto data_name = [](const std::string& text, const char* path) {
        return parsed(text).find("files")->find(path)->find("name")->text;
    };

    const std::string wrapped = ok(wrap(hidden));
    Plugin w = load(wrapped);
    ASSERT_TRUE(w);
    EXPECT_EQ(info_of(w.get()).name, name);
    EXPECT_EQ(data_name(wrapped, "data/base.json"), name);
    EXPECT_EQ(ecu_name(wrapped), "E C U ");
    EXPECT_EQ(info_of(w.get()).id, std::string("chai-ed-extras"));

    const std::string into = ok(put(ok(wrap(file_a())), "v", hidden));
    ASSERT_TRUE(load(into));
    EXPECT_EQ(data_name(into, "data/v.json"), name);
    EXPECT_EQ(ecu_name(into), "E C U ") << "the plugin's pcm takes its name";
    EXPECT_EQ(ecus_of(into), Strings({"pcm@7E8"}));

    const std::string one = ok(put(
        into, "w",
        file("\xE2\x80\xAE"
             "7",
             "S", kPcm, sig("egt", "F40E", "pcm"))));
    EXPECT_EQ(data_name(one, "data/w.json"), " 7");
    ecuio_plugin_wrap_options_t o = options();
    o.id = "long";
    const std::string at_bound = ok(
        wrap(file(std::string(57, 'a') + "\xE2\x80\xAE...", "S", kPcm,
                  sig("oil", "F40D", "pcm")),
             &o));
    EXPECT_EQ(data_name(at_bound, "data/base.json"),
              std::string(57, 'a') + " ...");

    const std::string hand = packed(
        kPcm, R"({"id": "base", "files": ["a.json"]})",
        "\"a.json\": " + data(sig("oil", "F40D", "pcm"), "\"name\": \"A\x7F\""));
    ecuio_plugin_t* p = nullptr;
    EXPECT_EQ(ecuio_plugin_load(hand.data(), hand.size(), nullptr, nullptr, &p),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(has(ecuio_last_error_detail(), "holds a control character"));

    using ecuio_plugin_loader::unplain_length;
    EXPECT_EQ(unplain_length("\n", 1, true), 0u);
    EXPECT_EQ(unplain_length("\t", 1, true), 0u);
    EXPECT_EQ(unplain_length("\r", 1, true), 1u);
    EXPECT_EQ(unplain_length("\n", 1, false), 1u);
    EXPECT_EQ(unplain_length("\x7F", 1, true), 1u);
    EXPECT_EQ(unplain_length("\xE2\x80\xAE", 3, true), 3u);
    EXPECT_EQ(unplain_length("a", 1, false), 0u);
}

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
    out = reinterpret_cast<char*>(1);
    EXPECT_EQ(ecuio_plugin_variant_years(one.data(), one.size(), nullptr, 2010,
                                         2012, &out, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(ecuio_plugin_variant_years(nullptr, 5, "base", 2010, 2012, &out,
                                         &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_variant_years(one.data(), one.size(), "base", 2010,
                                         2012, nullptr, &length),
              ECUIO_ERR_NULL_ARGUMENT);

    out = nullptr;
    ASSERT_EQ(ecuio_plugin_wrap(a.data(), a.size(), nullptr, &out, nullptr),
              ECUIO_OK);
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(std::string(out), one);
    ecuio_plugin_text_free(out);
    ecuio_plugin_text_free(nullptr);

    std::string big = a;
    big.append(ECUIO_SIGNAL_FILE_MAX_BYTES + 1 - big.size(), ' ');
    EXPECT_FALSE(refused(wrap(big)).empty());
    EXPECT_FALSE(refused(put(one, "v", big)).empty());
    big.pop_back();
    EXPECT_EQ(ok(wrap(big)).size(), one.size()) << "at the bound it is taken";

    std::string huge = one;
    huge.append(ECUIO_PLUGIN_PACKAGE_MAX + 1 - huge.size(), ' ');
    EXPECT_TRUE(has(refused(put(huge, "v", a)), "the plugin, "));
    EXPECT_FALSE(refused(drop(huge, "base")).empty());
    EXPECT_FALSE(refused(years(huge, "base", 2010, 2012)).empty());
}

TEST(PluginWrapTest, AVariantsYearsAreSetChangedOrLeftOut)
{
    const std::string one = ok(wrap(file_a()));
    const std::string two = ok(put(one, "late", file_a()));
    const std::string set = ok(years(two, "late", 2015, 2039));
    EXPECT_TRUE(has(set, "      \"id\": \"late\",\n      \"years\": [\n"
                         "        2015,\n        2039\n      ],\n"
                         "      \"files\""))
        << set;
    EXPECT_TRUE(has(set, "\"version\": \"1.2.0\"")) << "raised as a put";
    EXPECT_EQ(ok(years(set, "late", 2015, 2039)), set)
        << "the same years change nothing";
    const std::string changed = ok(years(set, "late", 2016, 2016));
    EXPECT_TRUE(has(changed, "2016,\n        2016\n"));
    EXPECT_TRUE(has(changed, "\"version\": \"1.3.0\""));
    const std::string none = ok(years(changed, "late", 0, 0));
    EXPECT_FALSE(has(none, "\"years\""));
    EXPECT_TRUE(has(none, "\"version\": \"1.4.0\""));
    EXPECT_EQ(ok(years(two, "late", 0, 0)), two);

    EXPECT_TRUE(has(refused(years(two, "none", 2015, 2039)), "no variant"));
    EXPECT_TRUE(has(refused(years(two, "late", 1979, 2039)), "1980 to 2039"));
    EXPECT_TRUE(has(refused(years(two, "late", 2015, 2040)), "1980 to 2039"));
    EXPECT_TRUE(has(refused(years(two, "late", 2016, 2015)), "1980 to 2039"));
    EXPECT_TRUE(has(refused(years(two, "late", 0, 2015)), "1980 to 2039"));
}

