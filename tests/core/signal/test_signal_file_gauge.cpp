
#include "test_signal_file_support.h"

namespace {
std::string gauged(const std::string& gauge)
{
    return one(
        R"({"key":"a","name":"A","read":{"service":"22","number":"D100"},)"
        R"("field":{"byte":0},"offset":-40,"unit":"degC","gauge":)" +
        gauge + "}");
}
} // namespace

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

    const ecuio_signal_def_t copy = *ecuio_signal_file_find(f.get(), "tft");
    EXPECT_STREQ(ecuio_signal_file_key(f.get(), &copy), "");
    File other = load(kExample);
    ASSERT_NE(other, nullptr);
    EXPECT_STREQ(ecuio_signal_file_key(
                     f.get(), ecuio_signal_file_find(other.get(), "tft")),
                 "");

    EXPECT_STREQ(ecuio_signal_file_key(nullptr, &copy), "");
    EXPECT_STREQ(ecuio_signal_file_key(f.get(), nullptr), "");

    File alone = load(one(kNumber));
    ASSERT_NE(alone, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_set_t* s = ecuio_signal_file_set(alone.get());
    ASSERT_EQ(s->count, 1u);
    EXPECT_STREQ(ecuio_signal_file_key(alone.get(), &s->defs[0]), "a");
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
        {R"({"min":0,"max":1,"warn_low":true})", "gauge warn_low is"},
        {R"({"min":0,"max":1,"high":1})",
         "unknown key 'high' in signal 'a''s gauge"},
        {R"({"min":5,"max":5})", "gauge max 5 isn't above its min 5"},
        {R"({"min":0,"max":10,"warn_low":-0.5})",
         "gauge warn_low -0.5 is outside its range, 0 to 10"},
        {R"({"min":0,"max":10,"warn_high":10.5})",
         "gauge warn_high 10.5 is outside"},
        {R"({"min":0,"max":10,"warn_low":5,"warn_high":5})",
         "gauge warn_high 5 isn't above its warn_low 5"},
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
        {"CC-BY-4.0", false},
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


TEST(SignalFileTest, ADescriptionIsReadFlaggedAndBounded)
{
    const auto described = [](const std::string& rest) {
        return one(
            R"({"key":"a","name":"A","read":{"service":"22","number":"D100"},)"
            R"("field":{"byte":0})" +
            rest + "}");
    };
    const auto plain = load(described(""));
    ASSERT_NE(plain, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_def_t* none = ecuio_signal_file_find(plain.get(), "a");
    ASSERT_NE(none, nullptr);
    EXPECT_EQ(none->flags & ECUIO_DEF_FLAG_DESCRIBED, 0u);
    EXPECT_STREQ(ecuio_signal_file_description(plain.get(), none), "");

    const std::string longest(ECUIO_SIGNAL_DESCRIPTION_MAX, 'x');
    const auto f = load(described(R"(,"description":")" + longest + R"(")"));
    ASSERT_NE(f, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_def_t* d = ecuio_signal_file_find(f.get(), "a");
    ASSERT_NE(d, nullptr);
    EXPECT_EQ(d->flags, ECUIO_DEF_FLAG_DESCRIBED);
    EXPECT_EQ(ecuio_signal_file_description(f.get(), d), longest);
    EXPECT_EQ(ecuio_validate_signal_set(ecuio_signal_file_set(f.get()), nullptr),
              ECUIO_VALIDATE_OK);
    const ecuio_signal_def_t copy = *d;
    EXPECT_STREQ(ecuio_signal_file_description(f.get(), &copy), "")
        << "found by the def's address";
    EXPECT_STREQ(ecuio_signal_file_description(nullptr, d), "");
    EXPECT_STREQ(ecuio_signal_file_description(f.get(), nullptr), "");

    const auto shortest = load(described(R"(,"description":"x")"));
    ASSERT_NE(shortest, nullptr) << ecuio_last_error_detail();
    EXPECT_STREQ(ecuio_signal_file_description(
                     shortest.get(), ecuio_signal_file_find(shortest.get(), "a")),
                 "x");

    EXPECT_NE(refusal(described(R"(,"description":")" + longest + R"(x")"))
                  .find("description"),
              std::string::npos);
    EXPECT_NE(refusal(described(R"(,"description":"")")), "");
    EXPECT_NE(refusal(described(R"(,"description":"=1+1")")).find("description"),
              std::string::npos)
        << "a formula";
    EXPECT_NE(refusal(described(R"(,"description":7)")), "");
}
