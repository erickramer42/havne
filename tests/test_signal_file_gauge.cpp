// File/layer: tests/test_signal_file_gauge.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SignalFileTest (test_signals)

#include "test_signal_file_support.h"

namespace {

/* An 8-bit signal in deg C reading -40 to 215, with the JSON after "gauge" */
std::string gauged(const std::string& gauge)
{
    return one(
        R"({"key":"a","name":"A","read":{"service":"22","number":"D100"},)"
        R"("field":{"byte":0},"offset":-40,"unit":"degC","gauge":)" +
        gauge + "}");
}

} // namespace

// A field must end within the 4096 bytes a reply holds; one ending at the
// last byte loads
TEST(SignalFileTest, AFieldEndingPastTheReplyIsRefused)
{
    const auto signal = [](const std::string& kind, const std::string& field) {
        return one(R"({"key":"a","name":"A",)" + kind +
                   R"("read":{"service":"22","number":"D100"},"field":)" +
                   field + "}");
    };
    const std::string enumeration = R"("kind":"enum","values":{"1":"One"},)";
    const std::string text = R"("kind":"text",)";
    for (const std::string& fits :
         {signal("", R"({"byte":4092})"),
          signal("", R"({"byte":4091,"bits":16})"),
          signal("", R"({"byte":4092,"bits":4,"bit":4,"order":"le"})"),
          signal(enumeration, R"({"byte":4092})"),
          signal(text, R"({"byte":4090,"bytes":3})")}) {
        EXPECT_NE(load(fits), nullptr) << ecuio_last_error_detail() << "\n"
                                       << fits;
    }
    for (const std::string& past :
         {signal("", R"({"byte":4092,"bits":16})"),
          signal("", R"({"byte":4092,"bits":4,"bit":6,"order":"le"})"),
          signal(enumeration, R"({"byte":4092,"bits":16})"),
          signal(text, R"({"byte":4090,"bytes":4})")}) {
        const std::string why = refusal(past);
        EXPECT_NE(
            why.find(
                "signal 'a''s field ends past the 4096 bytes a reply holds"),
            std::string::npos)
            << why;
    }
}

// A def's key is the file's own name for it, the inverse of find: each
// own def names its key, and a base set's def (extends), another set's
// def with the same ID, a copy, and NULLs give ""
TEST(SignalFileTest, EachOwnDefNamesItsKeyAndNoOtherDefDoes)
{
    File f = load(kExample);
    ASSERT_NE(f, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_set_t* set = ecuio_signal_file_set(f.get());
    const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
    ASSERT_EQ(set->count, obd2->count + 3) << "the file's Boost stands for obd2's";
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t* def = &set->defs[i];
        const char* key = ecuio_signal_file_key(f.get(), def);
        ASSERT_NE(key, nullptr) << def->name;
        if (i < obd2->count - 1) {
            EXPECT_STREQ(key, "") << "the base's " << def->name;
            EXPECT_STREQ(ecuio_signal_file_key(f.get(), &obd2->defs[i]), "")
                << "obd2's own " << def->name;
        } else {
            EXPECT_NE(std::string(key), "") << def->name;
            EXPECT_EQ(ecuio_signal_file_find(f.get(), key), def) << key;
        }
    }
    EXPECT_STREQ(
        ecuio_signal_file_key(f.get(), ecuio_signal_file_find(f.get(), "tft")),
        "tft");
    EXPECT_STREQ(ecuio_signal_file_key(
                     f.get(), ecuio_signal_file_find(f.get(), "boost")),
                 "boost")
        << "a computed def has its key too";

    /* By address, never by ID: a copy and another file's def aren't it */
    const ecuio_signal_def_t copy = *ecuio_signal_file_find(f.get(), "tft");
    EXPECT_STREQ(ecuio_signal_file_key(f.get(), &copy), "");
    File other = load(kExample);
    ASSERT_NE(other, nullptr);
    EXPECT_STREQ(ecuio_signal_file_key(
                     f.get(), ecuio_signal_file_find(other.get(), "tft")),
                 "");

    EXPECT_STREQ(ecuio_signal_file_key(nullptr, &copy), "");
    EXPECT_STREQ(ecuio_signal_file_key(f.get(), nullptr), "");

    /* A file that extends nothing: every def is its own, each keyed */
    File alone = load(one(kNumber));
    ASSERT_NE(alone, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_set_t* s = ecuio_signal_file_set(alone.get());
    ASSERT_EQ(s->count, 1u);
    EXPECT_STREQ(ecuio_signal_file_key(alone.get(), &s->defs[0]), "a");
}

/* The field's reach follows its scale's sign and its own: a negative
 * scale reads its span backwards (8 bits at -0.5 from 100: -27.5 to 100)
 * and a signed field reads below zero (8 signed bits: -128 to 127) */
TEST(SignalFileTest, AFieldsReachFollowsItsScaleAndItsSign)
{
    struct Case {
        const char* field;
        const char* gauge;
        bool kept;
    };
    const char* const backwards =
        R"("field":{"byte":0},"scale":-0.5,"offset":100)";
    const char* const signed8 = R"("field":{"byte":0,"signed":true})";
    const Case cases[] = {
        {backwards, R"({"min":-27.5,"max":-10})", true},  /* its lowest */
        {backwards, R"({"min":100,"max":200})", true},    /* its highest */
        {backwards, R"({"min":-40,"max":0})", true},      /* overlapping */
        {backwards, R"({"min":-60,"max":-28})", false},   /* under it */
        {backwards, R"({"min":100.5,"max":200})", false}, /* over it */
        {signed8, R"({"min":-128,"max":-100})", true},    /* its lowest */
        {signed8, R"({"min":120,"max":200})", true},      /* overlapping */
        {signed8, R"({"min":-200,"max":-129})", false},   /* under it */
        {signed8, R"({"min":128,"max":200})", false},     /* over it */
    };
    for (const Case& k : cases) {
        File f = load(one(std::string(R"({"key":"a","name":"A","read":)"
                                      R"({"service":"22","number":"D100"},)") +
                          k.field + R"(,"gauge":)" + k.gauge + "}"));
        EXPECT_EQ(static_cast<bool>(f), k.kept)
            << k.field << " " << k.gauge << ": " << ecuio_last_error_detail();
        if (!k.kept) {
            EXPECT_NE(std::string(ecuio_last_error_detail())
                          .find("but its field reads only"),
                      std::string::npos)
                << ecuio_last_error_detail();
        }
    }
}

TEST(SignalFileTest, EveryGaugeRefusalSaysWhy)
{
    struct Case {
        const char* gauge;
        const char* words;
    };
    const Case cases[] = {
        {"[]", "signal 'a''s gauge is a list, not an object"},
        {R"({"max":1})", "gauge needs \"min\" and \"max\""},
        {R"({"min":0})", "gauge needs \"min\" and \"max\""},
        {R"({"min":"0","max":1})", "gauge min is a string, not a number"},
        {R"({"min":0,"max":null})", "gauge max is"},
        {R"({"min":0,"max":1,"warn_low":true})", "gauge warn_low is"},
        {R"({"min":0,"max":1,"warn_high":[]})", "gauge warn_high is a list"},
        {R"({"min":0,"max":1,"high":1})",
         "unknown key 'high' in signal 'a''s gauge"},
        {R"({"min":5,"max":5})", "gauge max 5 isn't above its min 5"},
        {R"({"min":9,"max":5})", "gauge max 5 isn't above its min 9"},
        {R"({"min":0,"max":10,"warn_low":-0.5})",
         "gauge warn_low -0.5 is outside its range, 0 to 10"},
        {R"({"min":0,"max":10,"warn_low":10.5})",
         "gauge warn_low 10.5 is outside"},
        {R"({"min":0,"max":10,"warn_high":-0.5})",
         "gauge warn_high -0.5 is outside"},
        {R"({"min":0,"max":10,"warn_high":10.5})",
         "gauge warn_high 10.5 is outside"},
        {R"({"min":0,"max":10,"warn_low":5,"warn_high":5})",
         "gauge warn_high 5 isn't above its warn_low 5"},
        {R"({"min":0,"max":10,"warn_low":6,"warn_high":5})",
         "gauge warn_high 5 isn't above its warn_low 6"},
        {R"({"min":250,"max":400})",
         "gauge runs 250 to 400, but its field reads only -40 to 215: "
         "is the gauge in another unit than 'degC'?"},
        {R"({"min":-100,"max":-41})", "but its field reads only -40 to 215"},
    };
    for (const Case& c : cases) {
        const std::string words = refusal(gauged(c.gauge));
        EXPECT_NE(words.find("line 1, column"), std::string::npos) << words;
        EXPECT_NE(words.find(c.words), std::string::npos)
            << c.gauge << ": " << words;
    }
}

namespace {

/* A file with a source block of the given members */
std::string sourced(const std::string& members)
{
    return R"({"havne_signals":1,"name":"Sourced","source":{)" + members +
           R"(},"ecus":[{"id":"pcm","rx":"7E8"}],"signals":[{"key":"a",)"
           R"("name":"A",)"
           R"("read":{"service":"22","number":"D100"},"field":{"byte":0}}]})";
}

ecuio_signal_source_t source_of(const File& f)
{
    ecuio_signal_source_t s{};
    s.struct_size = sizeof s;
    EXPECT_EQ(ecuio_signal_file_source(f.get(), &s), ECUIO_OK);
    return s;
}

} // namespace

TEST(SignalFileTest, ItsSourceRefusesWhatItCantFill)
{
    File f = load(sourced(R"("name":"S")"));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    ecuio_signal_source_t s{};
    s.struct_size = sizeof s;
    /* Each refusal says why: no earlier call's words are left to read */
    const auto stale = [] {
        ecuio_signal_file_t* bad = nullptr;
        EXPECT_EQ(ecuio_signal_file_load("{", 1, &bad),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_STRNE(ecuio_last_error_detail(), "");
    };
    stale();
    EXPECT_EQ(ecuio_signal_file_source(nullptr, &s), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the source needs a file and a struct to fill");
    stale();
    EXPECT_EQ(ecuio_signal_file_source(f.get(), nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the source needs a file and a struct to fill");
    std::memset(&s, 0x5A, sizeof s);
    s.struct_size = sizeof s - 1;
    stale();
    EXPECT_EQ(ecuio_signal_file_source(f.get(), &s),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the source's struct_size is " + std::to_string(sizeof s - 1) +
                  ", under its " + std::to_string(sizeof s) + " bytes");
    EXPECT_EQ(static_cast<unsigned char>(s.name[0]), 0x5Au) << "untouched";
    EXPECT_EQ(s.struct_size, sizeof s - 1) << "untouched";
}

// Creative Commons' share-alike licenses, as SPDX writes them in any
// case or with spaces; any other license, or a name inside a longer
// word, isn't
TEST(SignalFileTest, AShareAlikeLicenseIsKnownInEachSpelling)
{
    const struct {
        const char* license;
        bool share_alike;
    } cases[] = {
        {"CC-BY-SA-4.0", true},
        {"cc-by-sa-3.0", true},
        {"CC BY-SA 4.0", true},
        {"CC-BY-SA", true},
        {"CC-BY-NC-SA-4.0", true},
        {"MIT OR CC-BY-SA-4.0", true},
        {"(CC-BY-SA-2.0-UK)", true},
        {"CC-BY-SA-4.0+", true},
        {"CC-BY-4.0", false},
        {"CC-BY-NC-4.0", false},
        {"MIT", false},
        {"XCC-BY-SA-4.0", false},
        {"1CC-BY-SA", false},
        {"NOT-CC-BY-SA-4.0", false},
        {"CC-BY-SAX", false},
        {"CC-BY-SA4", false},
    };
    for (const auto& c : cases) {
        File f = load(sourced(std::string(R"("name":"S","license":")") +
                              c.license + "\""));
        ASSERT_TRUE(f) << ecuio_last_error_detail();
        EXPECT_EQ(source_of(f).flags,
                  c.share_alike ? ECUIO_SOURCE_SHARE_ALIKE : 0u)
            << c.license;
    }
    File none = load(sourced(R"("name":"S")"));
    ASSERT_TRUE(none);
    EXPECT_EQ(source_of(none).flags, 0u) << "no license, none";
}

// A file's text is the bytes it was read from, spacing and line ends
// as they were, borrowed for the file's life
TEST(SignalFileTest, ItsTextIsTheBytesItWasReadFrom)
{
    const std::string bytes = "{ \"havne_signals\":1,\r\n  \"name\":\"T\","
                              "\"source\":{\"name\":\"S\"},\r\n\"ecus\":[{"
                              "\"id\":\"pcm\",\"rx\":\"7E8\"}],\"signals\":["
                              "{\"key\":\"a\",\"name\":\"A\",\"read\":{"
                              "\"service\":\"22\",\"number\":\"D100\"},"
                              "\"field\":{\"byte\":0}}]  }\n";
    File f = load(bytes);
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    size_t length = 99;
    const char* text = ecuio_signal_file_text(f.get(), &length);
    ASSERT_NE(text, nullptr);
    EXPECT_EQ(length, bytes.size());
    EXPECT_EQ(std::string(text, length), bytes);
    EXPECT_EQ(text[length], '\0');
    EXPECT_EQ(ecuio_signal_file_text(f.get(), nullptr), text)
        << "the same text each call, a NULL length skipped";

    length = 99;
    EXPECT_STREQ(ecuio_signal_file_text(nullptr, &length), "");
    EXPECT_EQ(length, 0u);
}
