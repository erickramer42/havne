
#include "test_signal_expr_support.h"

namespace {
std::string as_checked(const std::string& words, uint32_t* at)
{
    const size_t open = words.find("expr '");
    const size_t close = words.find("' ", open + 6);
    const size_t place = words.rfind(" (at character ");
    if (open != 0 || close == std::string::npos || place == std::string::npos) {
        ADD_FAILURE() << "not an expr's refusal: " << words;
        return words;
    }
    *at = static_cast<uint32_t>(std::stoul(words.substr(place + 15)));
    return "the expression " + words.substr(close + 2, place - close - 2);
}
} // namespace

TEST(SignalExprTest, ARefusedExpressionSaysWhatALoadOfItSays)
{
    const char* const exprs[] = {
        "a +",
        "a + bost",
        "obd2.map - a",
        "a b",
        "a $ b",
        "(a + b",
        "3 + 4",
        "a > 3000",
        "if(a, 1, 0)",
        "(a > b) + 1",
        "max(a)",
        "min()",
        "clamp(a, 10, 1)",
        "pow(a, 2)",
        "if(a < b < c, 1, 0)",
        "a = b",
        "max(a b)",
        "max(a, b",
        "a + t",
        "a + b + c + d + n1",
        "a + b + c + d + a + b + c + d + a + b + c + d + a + b + c + d + "
        "max(a, b)",
        "abs(abs(abs(abs(abs(abs(abs(abs(abs(abs(abs(abs(abs(abs(abs(abs(abs("
        "a)))))))))))))))))",
        "a+1+2+3+4+5+6+7+8+9+10+11+12+13+14+15+16+17",
        "",
        "   ",
    };
    const std::vector<std::string> more = {
        R"({"key":"t","name":"T","kind":"text","read":{"service":"22",)"
        R"("number":"D110"},"field":{"byte":0}})",
        R"({"key":"n1","name":"N1","read":{"service":"22","number":"D111"},)"
        R"("field":{"byte":0}})",
    };
    File base = load(file_of(2, more));
    ASSERT_TRUE(base) << ecuio_last_error_detail();
    for (const char* expr : exprs) {
        std::vector<std::string> with = more;
        with.push_back(computed("e", expr));
        uint32_t at = 0;
        const std::string want = as_checked(load_words(file_of(2, with)), &at);
        const Checked c = check(base.get(), "e", expr);
        EXPECT_EQ(c.status, ECUIO_ERR_INVALID_ARGUMENT) << expr;
        EXPECT_EQ(c.detail, want) << expr;
        EXPECT_EQ(c.out.at, at) << expr;
        const Checked keyless = check(base.get(), nullptr, expr);
        EXPECT_EQ(keyless.detail, want) << expr;
        EXPECT_EQ(keyless.out.at, at) << expr;
    }
    const std::string long_one = "a" + std::string(ECUIO_EXPR_MAX_BYTES, ' ');
    const Checked c = check(base.get(), nullptr, long_one);
    EXPECT_EQ(c.detail, "the expression is longer than 256 characters");
    EXPECT_EQ(c.out.at, 1u);
    EXPECT_EQ(check(base.get(), nullptr,
                    "a" + std::string(ECUIO_EXPR_MAX_BYTES - 1, ' '))
                  .status,
              ECUIO_OK)
        << "256 bytes are taken";
    const Checked nul = check(base.get(), nullptr, std::string("a + \0b", 6));
    EXPECT_EQ(nul.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(nul.out.at, 5u) << nul.detail;
    const Checked wide = check(base.get(), nullptr, "a + \xC3\xA9");
    EXPECT_EQ(wide.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(wide.out.at, 5u) << wide.detail;
}

TEST(SignalExprTest, AConstantIsTheDoubleNearestItsDigits)
{
    File f = load(file_of(2));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    const struct {
        const char* expr;
        double want;
    } cases[] = {{"a * 0.3", 0.3},
                 {"a * 0.7", 0.7},
                 {"a * .5", 0.5},
                 {"a * 7.", 7.0},
                 {"a * 123456789.123456789", 123456789.123456789}};
    for (const auto& c : cases) {
        const Checked k = check(f.get(), nullptr, c.expr);
        ASSERT_EQ(k.status, ECUIO_OK) << c.expr << ": " << k.detail;
        ASSERT_EQ(k.out.program.constant_count, 1u) << c.expr;
        EXPECT_EQ(k.out.program.constants[0], c.want) << c.expr;
    }
}

TEST(SignalExprTest, AnEditIsJudgedInItsSignalsPlace)
{
    const std::vector<std::string> chain = {computed("e", "a + 1"),
                                            computed("e1", "e * 2"),
                                            computed("e2", "e1 + b")};
    File f = load(file_of(2, chain));
    ASSERT_TRUE(f) << ecuio_last_error_detail();

    Checked c = check(f.get(), "e", "a + e2");
    EXPECT_EQ(c.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(c.detail, load_words(file_of(
                            2, {computed("e", "a + e2"), chain[1], chain[2]})));
    EXPECT_EQ(c.detail, "signal 'e' reads 'e2', which reads 'e1', which reads "
                        "'e': computed signals can't read in a circle");
    EXPECT_EQ(c.out.at, 5u);
    c = check(f.get(), "e2", "b + 0 + e2 + e");
    EXPECT_EQ(
        c.detail,
        "signal 'e2' reads 'e2': computed signals can't read in a circle");
    EXPECT_EQ(c.out.at, 9u);
    c = check(f.get(), "e1", "1 + e2");
    EXPECT_EQ(
        c.detail,
        load_words(file_of(2, {chain[0], computed("e1", "1 + e2"), chain[2]})));
    EXPECT_EQ(c.out.at, 5u);
    EXPECT_EQ(check(f.get(), nullptr, "a + e2").status, ECUIO_OK);
    EXPECT_EQ(check(f.get(), "fresh", "a + e2").out.depth, 4u);
    c = check(f.get(), "fresh", "a + fresh");
    EXPECT_EQ(c.detail, "signal 'fresh' reads 'fresh': computed signals can't "
                        "read in a circle");
    EXPECT_EQ(c.out.at, 5u);
    c = check(f.get(), "e1", "a * 2");
    EXPECT_EQ(c.status, ECUIO_OK) << c.detail;
    EXPECT_EQ(c.out.depth, 1u);
    EXPECT_EQ(c.out.format, 2u) << "e2 reads it, which format 1 can't";

    std::vector<std::string> deep = {computed("x", "a + 1"),
                                     computed("e", "a + 1")};
    for (int k = 1; k < 8; ++k) {
        deep.push_back(
            computed("e" + std::to_string(k),
                     (k == 1 ? std::string("e") : "e" + std::to_string(k - 1)) +
                         " + 1"));
    }
    File d = load(file_of(2, deep));
    ASSERT_TRUE(d) << ecuio_last_error_detail();
    c = check(d.get(), "z", "1 + e7");
    EXPECT_EQ(c.detail, "signal 'z' sits 9 computed signals deep: a chain goes "
                        "8 deep at most");
    EXPECT_EQ(c.out.at, 5u);
    std::vector<std::string> with = deep;
    with.push_back(computed("z", "1 + e7"));
    EXPECT_EQ(c.detail, load_words(file_of(2, with)));
    c = check(d.get(), nullptr, "x + e7");
    EXPECT_EQ(c.detail, "the expression sits 9 computed signals deep: a chain "
                        "goes 8 deep at most");
    EXPECT_EQ(c.out.at, 5u) << "its deepest input";
    EXPECT_EQ(check(d.get(), nullptr, "x + e6").out.depth, 8u);
    c = check(d.get(), "e", "x + 1");
    with = deep;
    with[1] = computed("e", "x + 1");
    EXPECT_EQ(c.detail, load_words(file_of(2, with)));
    EXPECT_EQ(c.detail, "signal 'e7' sits 9 computed signals deep: a chain "
                        "goes 8 deep at most");
    EXPECT_EQ(c.out.at, 1u);

    const std::string aged = computed("p", "a + b", ",\"max_age\":{\"a\":1}");
    File g = load(file_of(2, {aged}));
    ASSERT_TRUE(g) << ecuio_last_error_detail();
    c = check(g.get(), "a", "b * 2");
    EXPECT_EQ(c.detail, "signal 'p''s max_age names 'a', a computed signal: "
                        "its own inputs carry their ages");
    EXPECT_EQ(c.out.at, 1u);
    c = check(g.get(), "b", "c * 2");
    EXPECT_EQ(c.status, ECUIO_OK) << c.detail;
    EXPECT_EQ(c.out.format, 2u) << "p reads it";
    EXPECT_EQ(check(g.get(), "c", "d * 2").out.format, 1u) << "nothing reads c";
    File t = load(file_of(
        1, {R"({"key":"t","name":"T","kind":"text","read":{"service":"22",)"
            R"("number":"D110"},"field":{"byte":0}})"}));
    ASSERT_TRUE(t) << ecuio_last_error_detail();
    EXPECT_EQ(check(t.get(), "t", "a + 1").status, ECUIO_OK);
    EXPECT_EQ(check(t.get(), "t", "t + 1").detail,
              "signal 't' reads 't': computed signals can't read in a circle");
}

TEST(SignalExprTest, ASignalInABaseDefsPlaceIsJudgedAsTheLoaderJudgesIt)
{
    const char* const head = "\"extends\":\"obd2\",";
    File plain = load(file_of(2, {}, head));
    ASSERT_TRUE(plain) << ecuio_last_error_detail();
    const ecuio_signal_def_t* map = def_read_as(plain.get(), "obd2.map");
    const ecuio_signal_def_t* baro = def_read_as(plain.get(), "obd2.baro");
    const ecuio_signal_def_t* rpm = def_read_as(plain.get(), "obd2.rpm");
    ASSERT_NE(map, nullptr);
    ASSERT_NE(baro, nullptr);
    ASSERT_NE(rpm, nullptr);
    const auto number = [](const std::string& key, const std::string& name,
                           const char* did) {
        return "{\"key\":\"" + key + "\",\"name\":\"" + name +
               "\",\"read\":{\"service\":\"22\",\"number\":\"" + did +
               "\"},\"field\":{\"byte\":0}}";
    };
    const auto named = [](const std::string& key, const std::string& name,
                          const std::string& expr) {
        return "{\"key\":\"" + key + "\",\"name\":\"" + name +
               "\",\"kind\":\"computed\",\"expr\":\"" + expr + "\"}";
    };

    const std::string own_baro = number("mybaro", baro->name, "D120");
    File f = load(file_of(2, {own_baro}, head));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    Checked c = check(f.get(), "mybaro", "a * 2");
    EXPECT_EQ(c.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(c.detail, load_words(file_of(
                            2, {named("mybaro", baro->name, "a * 2")}, head)));
    EXPECT_NE(c.detail.find("which 'Boost' reads with an age bound"),
              std::string::npos)
        << c.detail;
    EXPECT_EQ(c.out.at, 1u);

    const std::string own_map = number("mymap", map->name, "D121");
    f = load(file_of(2, {own_map}, head));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    c = check(f.get(), "mymap", "a * 2");
    EXPECT_EQ(c.status, ECUIO_OK) << c.detail;
    EXPECT_EQ(c.out.format, 2u);
    EXPECT_FALSE(load(file_of(1, {named("mymap", map->name, "a * 2")}, head)));
    f = load(file_of(2, {named("mymap", map->name, "a * 2")}, head));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    c = check(f.get(), nullptr, "obd2.map + 1");
    EXPECT_EQ(c.status, ECUIO_OK) << c.detail;
    EXPECT_EQ(c.out.format, 2u);
    EXPECT_EQ(c.out.depth, 2u);
    EXPECT_EQ(c.out.program.input_ids[0], map->id);

    const std::string text_rpm = "{\"key\":\"trpm\",\"name\":\"" +
                                 std::string(rpm->name) +
                                 "\",\"kind\":\"text\",\"read\":{\"service\":"
                                 "\"22\",\"number\":\"D122\"},"
                                 "\"field\":{\"byte\":0}}";
    f = load(file_of(2, {text_rpm, named("k", "K", "a + 1")}, head));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    c = check(f.get(), "k", "1 + obd2.rpm");
    EXPECT_EQ(c.detail,
              load_words(file_of(2, {text_rpm, named("k", "K", "1 + obd2.rpm")},
                                 head)));
    EXPECT_NE(
        c.detail.find("which 'K' reads: a computed signal reads a number"),
        std::string::npos)
        << c.detail;
    EXPECT_EQ(c.out.at, 5u);
    c = check(f.get(), nullptr, "obd2.rpm");
    EXPECT_NE(c.detail.find("which the expression reads: a computed signal "
                            "reads a number"),
              std::string::npos)
        << c.detail;

    std::vector<std::string> deep = {named("x", "X", "a + 1"),
                                     named("e", "E", "a + 1")};
    for (int k = 1; k < 7; ++k) {
        const std::string key = "e" + std::to_string(k);
        deep.push_back(
            named(key, k == 6 ? map->name : "N " + key,
                  (k == 1 ? std::string("e") : "e" + std::to_string(k - 1)) +
                      " + 1"));
    }
    f = load(file_of(2, deep, head));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    EXPECT_EQ(check(f.get(), nullptr, "obd2.map").out.depth, 8u);
    c = check(f.get(), "e", "x + 1");
    std::vector<std::string> with = deep;
    with[1] = named("e", "E", "x + 1");
    EXPECT_EQ(c.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(c.detail, load_words(file_of(2, with, head)));
    const std::string through =
        "'" + std::string(map->name) +
        "', which reads 'N e5', which reads 'N e4', which reads 'N e3', "
        "which reads 'N e2', which reads 'N e1', which reads 'E'";
    EXPECT_NE(c.detail.find("that puts 'Boost' 9 computed signals deep: a "
                            "chain goes 8 deep at most, through " +
                            through + ", which reads 'X'"),
              std::string::npos)
        << c.detail;

    c = check(f.get(), nullptr, "obd2.map + 1");
    ASSERT_EQ(c.status, ECUIO_OK) << c.detail;
    ecuio_computed_t over_boost = c.out.program;
    over_boost.input_ids[0] = ECUIO_OBD2_SIG_BOOST_ID;
    uint16_t ids[8];
    uint32_t count = 77;
    EXPECT_EQ(ecuio_signal_file_expr_leaves(f.get(), &over_boost, ids, 8, &count),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the program reads 'Boost', which reads " + through +
                  " (8 computed signals deep): that puts the program 9 "
                  "deep, and a chain goes 8 deep at most");
    c = check(f.get(), nullptr, "obd2.boost + 1");
    EXPECT_EQ(c.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(c.detail.find("which isn't one of obd2's keys"),
              std::string::npos)
        << c.detail;
}

TEST(SignalExprTest, EveryDefIsReadByTheNameItIsGiven)
{
    const std::string text =
        R"({"key":"t","name":"T","kind":"text","read":{"service":"22",)"
        R"("number":"D110"},"field":{"byte":0}})";
    File f = load(
        file_of(2, {text, computed("e", "a + 1")}, "\"extends\":\"obd2\","));
    ASSERT_TRUE(f) << ecuio_last_error_detail();
    const ecuio_signal_set_t* set = ecuio_signal_file_set(f.get());
    uint32_t named = 0;
    uint32_t unnamed = 0;
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t& d = set->defs[i];
        const std::string name = ref_of(f.get(), &d);
        const std::string key = ecuio_signal_file_key(f.get(), &d);
        if (name[0] == '!') {
            EXPECT_TRUE(key.empty()) << d.name;
            EXPECT_NE(d.flags & ECUIO_DEF_FLAG_COMPUTED, 0u) << d.name;
            EXPECT_EQ(name, std::string("!'") + d.name +
                                "' has no name in an expression: obd2's keys "
                                "name its Service 01 fields");
            ++unnamed;
            continue;
        }
        ++named;
        EXPECT_LT(name.size(), size_t{ECUIO_EXPR_REF_LEN});
        if (!key.empty()) {
            EXPECT_EQ(name, key);
        } else {
            EXPECT_EQ(name.compare(0, 5, "obd2."), 0) << name;
        }
        const Checked c = check(f.get(), nullptr, name);
        if (d.kind == ECUIO_VALUE_TEXT || d.kind == ECUIO_VALUE_HEX) {
            EXPECT_EQ(c.detail,
                      "the expression reads '" + name + "', which is text");
            continue;
        }
        ASSERT_EQ(c.status, ECUIO_OK) << name << ": " << c.detail;
        EXPECT_EQ(c.out.program.input_count, 1u) << name;
        EXPECT_EQ(c.out.program.input_ids[0], d.id) << name;
    }
    EXPECT_EQ(unnamed, 1u);
    EXPECT_GT(named, 100u);

    const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
    const auto id_of = [&](const char* name) {
        const ecuio_signal_def_t* d = def_read_as(f.get(), name);
        return d != nullptr ? d->id : uint16_t{0};
    };
    EXPECT_EQ(id_of("obd2.rpm"), ECUIO_OBD2_SIG_RPM_ID);
    EXPECT_EQ(id_of("obd2.pid_14"), ECUIO_OBD2_PID_SIG_ID(0x14, 0));
    EXPECT_EQ(id_of("obd2.pid_14_1"), ECUIO_OBD2_PID_SIG_ID(0x14, 1));
    EXPECT_EQ(id_of("obd2.pid_0c"), 0u) << "a PID with a short name goes by it";
    EXPECT_EQ(ref_of(f.get(), ecuio_signal_file_find(f.get(), "e")), "e");
    EXPECT_EQ(ref_of(f.get(), ecuio_signal_file_find(f.get(), "t")), "t");

    EXPECT_EQ(ref_of(f.get(), &obd2->defs[0]),
              "!the def isn't one of the file's");
    const ecuio_signal_def_t copy = set->defs[0];
    EXPECT_EQ(ref_of(f.get(), &copy), "!the def isn't one of the file's");
    File alone = load(file_of(1));
    ASSERT_TRUE(alone) << ecuio_last_error_detail();
    EXPECT_EQ(ref_of(alone.get(), ecuio_signal_file_find(alone.get(), "a")),
              "a");
    EXPECT_EQ(ref_of(alone.get(), &set->defs[0]),
              "!the def isn't one of the file's");

    const ecuio_signal_def_t* map = def_read_as(f.get(), "obd2.map");
    ASSERT_NE(map, nullptr);
    char small[9];
    std::memset(small, 'x', sizeof small);
    EXPECT_EQ(ecuio_signal_file_expr_ref(f.get(), map, small, 8),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the name 'obd2.map' needs a buffer of 9 bytes, and this one "
                 "holds 8");
    EXPECT_EQ(small[0], '\0');
    EXPECT_EQ(small[8], 'x');
    EXPECT_EQ(ecuio_signal_file_expr_ref(f.get(), map, small, 9), ECUIO_OK);
    EXPECT_STREQ(small, "obd2.map");
    EXPECT_EQ(ecuio_signal_file_expr_ref(f.get(), map, small, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_signal_file_expr_ref(nullptr, map, small, 9),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_signal_file_expr_ref(f.get(), nullptr, small, 9),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_signal_file_expr_ref(f.get(), map, nullptr, 9),
              ECUIO_ERR_NULL_ARGUMENT);
}
