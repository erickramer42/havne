
#include <gtest/gtest.h>

#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

#include "json.h"

namespace {
using ecuio_json::Error;
using ecuio_json::Limits;
using ecuio_json::Member;
using ecuio_json::Type;
using ecuio_json::Value;

Value ok(const std::string& text, const Limits& limits = Limits())
{
    Value v;
    Error e;
    EXPECT_TRUE(ecuio_json::parse(text.data(), text.size(), &v, &e, limits))
        << text << "\n  " << e.to_string();
    return v;
}

void refused(const std::string& text, uint32_t line, uint32_t column,
             const std::string& words, const Limits& limits = Limits())
{
    Value v;
    v.type = Type::array;
    Error e;
    EXPECT_FALSE(ecuio_json::parse(text.data(), text.size(), &v, &e, limits))
        << text;
    EXPECT_EQ(v.type, Type::null) << text;
    EXPECT_EQ(e.line, line) << text << "\n  " << e.to_string();
    EXPECT_EQ(e.column, column) << text << "\n  " << e.to_string();
    EXPECT_NE(e.words.find(words), std::string::npos)
        << text << "\n  " << e.to_string();
    EXPECT_EQ(e.words.find('\n'), std::string::npos) << e.words;
}

static_assert(noexcept(ecuio_json::parse(nullptr, 0, nullptr, nullptr)),
              "parse never throws out of core");
}  // namespace

TEST(JsonTest, EscapesAreDecoded)
{
    EXPECT_EQ(ok(R"("\" \\ \/ \b \f \n \r \t")").text,
              "\" \\ / \b \f \n \r \t");
    EXPECT_EQ(ok(R"("\u0041\u00e9\u20AC")").text, "A\xC3\xA9\xE2\x82\xAC");
    EXPECT_EQ(ok(R"("\uD83D\uDE00")").text, "\xF0\x9F\x98\x80");
    EXPECT_EQ(ok(R"("\uDBFF\uDFFF")").text, "\xF4\x8F\xBF\xBF");
    const std::string nul = ok(R"("a\u0000b")").text;
    EXPECT_EQ(nul, std::string("a\0b", 3));
}

TEST(JsonTest, RefusesWhatIsNoJsonAtAll)
{
    const struct {
        std::string text;
        uint32_t line;
        uint32_t column;
        const char* words;
    } rows[] = {
        {"{\"a\": 1 // why\n}", 1, 9, "expected ',' or '}'"},
        {"{// why\n\"a\": 1}", 1, 2, "a comment"},
        {"[/* why */ 1]", 1, 2, "a comment"},
        {"[1] // why", 1, 5, "text after the end"},
        {"NaN", 1, 1, "NaN and Infinity are not JSON numbers"},
        {"[Infinity]", 1, 2, "NaN and Infinity"},
        {"[-Infinity]", 1, 2, "NaN and Infinity"},
        {"nan", 1, 1, "expected a value, found 'n'"},
        {"01", 1, 1, "a number with a leading zero"},
        {"[-01]", 1, 2, "a number with a leading zero"},
        {"+1", 1, 1, "expected a value, found '+'"},
        {".5", 1, 1, "expected a value, found '.'"},
        {"1.", 1, 3, "expected a digit after '.'"},
        {"-", 1, 2, "expected a digit after '-', found the end"},
        {"-a", 1, 2, "expected a digit after '-'"},
        {"1e", 1, 3, "expected a digit in the exponent"},
        {"1e+", 1, 4, "expected a digit in the exponent"},
        {"0x10", 1, 2, "text after the end of the value: 'x'"},
        {"1e309", 1, 1, "past the range of a double"},
        {std::string(400, '9'), 1, 1, "past the range of a double"},
        {"[\xC3\xA9]", 1, 2, "the character U+00E9"},
        {"[\xFF]", 1, 2, "the byte 0xFF, not UTF-8"},
        {R"("\uD800")", 1, 2, "a lone surrogate"},
        {R"("x\uDC00")", 1, 3, "a lone surrogate"},
        {R"("\uD83DA")", 1, 2, "a lone surrogate"},
        {R"("\uD83DA")", 1, 2, "a lone surrogate"},
        {R"("\uD83D\uD83D")", 1, 2, "a lone surrogate"},
        {R"("\uD83Dx")", 1, 2, "a lone surrogate"},
        {R"("\uDE00\uD83D")", 1, 2, "a lone surrogate"},
        {R"("\x41")", 1, 2, "an unknown escape: \\x"},
        {R"("\u12G4")", 1, 2, "\\u takes four hex digits"},
        {"\"a\tb\"", 1, 3, "the control character 0x09 in a string"},
        {std::string("\"a\0b\"", 5), 1, 3, "0x00 in a string"},
        {"", 1, 1, "expected a value, found the end of the file"},
        {" \n ", 2, 2, "expected a value, found the end of the file"},
        {"{'a': 1}", 1, 2, "a single quote"},
        {"['a']", 1, 2, "a single quote"},
        {"{a: 1}", 1, 2, "expected a key in double quotes, found 'a'"},
        {"{\"a\" 1}", 1, 6, "expected ':' after the key, found '1'"},
        {"[1 2]", 1, 4, "expected ',' or ']', found '2'"},
        {"{\"a\": 1 \"b\": 2}", 1, 9, "expected ',' or '}', found '\"'"},
        {"tru", 1, 1, "expected a value, found 't'"},
        {"nulls", 1, 5, "text after the end of the value: 's'"},
        {"{} {}", 1, 4, "text after the end"},
        {"[1]\x01", 1, 4, "the control character 0x01"},
        {"\f[]", 1, 1, "the control character 0x0C"},
        {"{\n  \"a\": [1,", 2, 11, "inside an array opened at line 2, column 8"},
        {"{\"a\": 1", 1, 8, "inside an object opened at line 1, column 1"},
        {"{\"a\":", 1, 6, "inside an object opened at line 1, column 1"},
        {"[\"abc", 1, 6, "inside a string opened at line 1, column 2"},
        {"\"ab\\", 1, 5, "inside an escape"},
    };
    for (const auto& r : rows) {
        refused(r.text, r.line, r.column, r.words);
    }
    const char* const utf8[] = {
        "\xC0\x80",         "\xC1\xBF",         "\xE0\x80\x80",
        "\xE0\x9F\xBF",     "\xF0\x80\x80\x80", "\xF0\x8F\xBF\xBF",
        "\xED\xA0\x80",     "\xED\xBF\xBF",     "\xF4\x90\x80\x80",
        "\xF5\x80\x80\x80", "\xFF",             "\x80",
        "\xC3",             "\xE2\x82",         "\xF0\x9F\x98",
        "\xC3\x28",
    };
    for (const char* bytes : utf8) {
        refused(std::string("[\"ab") + bytes + "\"]", 1, 5, "invalid UTF-8");
    }
}

TEST(JsonTest, NestingStopsAtTheDepthBound)
{
    const unsigned d = ecuio_json::kMaxDepth;
    ok(std::string(d, '[') + std::string(d, ']'));
    refused(std::string(d + 1, '[') + std::string(d + 1, ']'), 1, d + 1,
            "nested deeper than 32 arrays and objects");
    std::string objects;
    for (unsigned i = 0; i <= d; ++i) {
        objects += "{\"k\":";
    }
    refused(objects + "0" + std::string(d + 1, '}'), 1, 5 * d + 1,
            "nested deeper than 32");

    Limits two;
    two.max_depth = 2;
    ok("[[1], {\"a\": 2}]", two);
    refused("[[[]]]", 1, 3, "nested deeper than 2", two);
    ok("[[], [], [[]]]", Limits());
    refused("[[], [[[]]]]", 1, 7, "nested deeper than 2", two);
}

TEST(JsonTest, TheValuesAParseBuildsAreBoundedInMemory)
{
    const size_t one = sizeof(Value);
    Limits exact;
    exact.max_memory = 5 * one;
    ok("[0,0,0,0]", exact);
    const std::string bytes = " bytes of values: it holds too many";
    refused("[0,0,0,0,0]", 1, 10,
            "the file builds more than " + std::to_string(5 * one) + bytes,
            exact);
    exact.max_memory = 5 * one - 1;
    refused("[0,0,0,0]", 1, 8,
            "the file builds more than " + std::to_string(5 * one - 1) + bytes,
            exact);
    Limits full;
    full.max_memory = 2 * one;
    ok(R"([""])", full);

    size_t spent = 0;
    Limits shared;
    shared.max_memory = 8 * one;
    shared.spent = &spent;
    ok("[0,0,0]", shared);
    EXPECT_EQ(spent, 4 * one);
    ok("[0,0,0]", shared);
    EXPECT_EQ(spent, 8 * one);
    refused("0", 1, 1,
            "the files read together build more than " +
                std::to_string(8 * one) +
                " bytes of values: this one takes them past it",
            shared);

    size_t first = 0;
    Limits alone;
    alone.max_memory = 3 * one;
    alone.spent = &first;
    refused("[0,0,0]", 1, 6,
            "the file builds more than " + std::to_string(3 * one) + bytes,
            alone);

    size_t held = one;
    Limits tipped;
    tipped.max_memory = 3 * one;
    tipped.spent = &held;
    refused("[0,0,0]", 1, 4,
            "the files read together build more than " +
                std::to_string(3 * one) +
                " bytes of values: this one takes them past it",
            tipped);

    Limits keys;
    keys.max_memory = 2 * one + sizeof(Member) - one + 2 * 3 + 64 + 5 - 1;
    refused(R"({"key":"12345"})", 1, 8, "the file builds", keys);
    ++keys.max_memory;
    ok(R"({"key":"12345"})", keys);

    const size_t flood_bytes = size_t{16} << 20;
    std::string flood = "[";
    flood.reserve(flood_bytes);
    while (flood.size() + 3 < flood_bytes) {
        flood += "0,";
    }
    flood += "0]";
    Limits package;
    package.max_bytes = flood_bytes;
    Value v;
    Error e;
    EXPECT_FALSE(
        ecuio_json::parse(flood.data(), flood.size(), &v, &e, package));
    EXPECT_NE(e.words.find("the file builds more than 128 MiB of values: it "
                           "holds too many"),
              std::string::npos)
        << e.words;
    EXPECT_EQ(v.type, Type::null);
    EXPECT_TRUE(v.items.empty());

    std::string many = "[";
    while (many.size() < 100000) {
        many += "0,";
    }
    many += "0]";
    for (const auto& [bound, words] :
         {std::pair<size_t, std::string>{size_t{1} << 20, "more than 1 MiB of "},
          {(size_t{1} << 20) - 1, "more than 1048575 bytes of "}}) {
        Limits small;
        small.max_memory = bound;
        Value w;
        Error we;
        EXPECT_FALSE(
            ecuio_json::parse(many.data(), many.size(), &w, &we, small));
        EXPECT_NE(we.words.find(words), std::string::npos) << we.words;
    }

    std::string biggest = "[";
    while (biggest.size() + 3 < ecuio_json::kMaxBytes) {
        biggest += "0,";
    }
    biggest += "0]";
    ok(biggest);
}

TEST(JsonTest, AWideObjectKeepsItsDuplicateCheck)
{
    std::string text = "{";
    for (int i = 0; i < 2000; ++i) {
        text += "\"k" + std::to_string(i) + "\":" + std::to_string(i) + ",";
    }
    const Value v = ok(text + "\"last\":0}");
    EXPECT_EQ(v.members.size(), 2001u);
    refused(text + "\"k1234\":0}", 1, text.size() + 1, "duplicate key 'k1234'");
    refused(text + "\"last\":0,\"k7\":1}", 1, text.size() + 10,
            "duplicate key 'k7'");
}

TEST(JsonTest, NoInputIsARefusalNotACrash)
{
    Value v;
    Error e;
    EXPECT_FALSE(ecuio_json::parse(nullptr, 1, &v, &e));
    EXPECT_EQ(e.line, 0u);
    EXPECT_EQ(e.words, "no input");
    EXPECT_FALSE(ecuio_json::parse(nullptr, 0, &v, &e));
    EXPECT_EQ(e.line, 1u);
    EXPECT_FALSE(ecuio_json::parse("1", 1, nullptr, &e));
    EXPECT_FALSE(ecuio_json::parse("1", 1, &v, nullptr));
}

TEST(JsonTest, ASecondParseStartsFresh)
{
    Value v;
    Error e;
    const std::string bad = "[1,]";
    const std::string good = "{\"a\": 1}";
    ASSERT_FALSE(ecuio_json::parse(bad.data(), bad.size(), &v, &e));
    ASSERT_TRUE(ecuio_json::parse(good.data(), good.size(), &v, &e));
    EXPECT_EQ(v.members.size(), 1u);
    EXPECT_EQ(e.line, 0u);
    EXPECT_TRUE(e.words.empty());
    ASSERT_TRUE(ecuio_json::parse(good.data(), good.size(), &v, &e));
    EXPECT_EQ(v.members.size(), 1u);
}

namespace {

void expect_same(const Value& a, const Value& b, const std::string& at)
{
    ASSERT_EQ(a.type, b.type) << at;
    EXPECT_EQ(a.boolean, b.boolean) << at;
    EXPECT_EQ(a.integer, b.integer) << at;
    EXPECT_EQ(a.in_int64, b.in_int64) << at;
    EXPECT_EQ(a.whole, b.whole) << at;
    EXPECT_EQ(std::memcmp(&a.number, &b.number, sizeof a.number), 0)
        << at << ": " << a.number << " and " << b.number;
    EXPECT_EQ(a.text, b.text) << at;
    ASSERT_EQ(a.items.size(), b.items.size()) << at;
    for (size_t i = 0; i < a.items.size(); ++i) {
        expect_same(a.items[i], b.items[i], at + "[" + std::to_string(i) + "]");
    }
    ASSERT_EQ(a.members.size(), b.members.size()) << at;
    for (size_t i = 0; i < a.members.size(); ++i) {
        EXPECT_EQ(a.members[i].key, b.members[i].key) << at;
        expect_same(a.members[i].value, b.members[i].value,
                    at + "." + a.members[i].key);
    }
}
} // namespace

TEST(JsonTest, WhatIsWrittenReadsBackTheSame)
{
    const Value v =
        ok("{\"a\": [1, -2, 0.1, 1e-7, 1.5e300, 9007199254740993, 0.392157, "
           "-0.0, 1.0, 2e3, true, false, null, {}, []], \"s\": "
           "\"q\\\"b\\\\n\\n\\t\\u0001\\u0000\\u00e9\\u20ac\", \"k\": {\"x\": "
           "-40, \"y\": {\"z\": [[]]}}}");
    const std::string text = ecuio_json::write(v);
    const Value back = ok(text);
    expect_same(v, back, "the document");
    EXPECT_EQ(ecuio_json::write(back), text) << "and writes the same again";
    EXPECT_NE(text.find("[]"), std::string::npos) << text;
    EXPECT_NE(text.find("\u0000"), std::string::npos)
        << "a NUL kept as its escape";
}

TEST(JsonTest, ANumberIsItsShortestTextThatReadsBack)
{
    EXPECT_EQ(ecuio_json::number_text(0.1), "0.1");
    EXPECT_EQ(ecuio_json::number_text(-40), "-40");
    EXPECT_EQ(ecuio_json::number_text(0.392157), "0.392157");
    EXPECT_EQ(ecuio_json::number_text(1e-7), "1e-07");
    const double third = 1.0 / 3.0;
    const Value v = ok(ecuio_json::number_text(third));
    EXPECT_EQ(v.number, third) << ecuio_json::number_text(third);
    EXPECT_EQ(ecuio_json::write(ok("1.0")), "1.0\n")
        << "a fraction kept, so it reads back as no integer";
    EXPECT_EQ(ecuio_json::write(ok("-0.0")), "-0.0\n");
    EXPECT_EQ(ecuio_json::write(ok("2e3")), "2000.0\n");
    EXPECT_EQ(ecuio_json::write(ok("-0")), "-0\n") << "its sign kept";
    const Value past = ok(ecuio_json::write(ok("100000000000000000000")));
    EXPECT_TRUE(past.integer && !past.in_int64)
        << "a whole number past int64 stays one";
    EXPECT_EQ(past.number, 1e20);
    const Value whole16 = ok("9000000000000000.999");
    const std::string w16 = ecuio_json::write(whole16);
    EXPECT_EQ(w16, "9000000000000001e0\n");
    EXPECT_FALSE(ok(w16).integer);
}

TEST(JsonTest, QuotedTextShowsWhatALineHides)
{
    EXPECT_EQ(ecuio_json::quoted("a\xC2\x85"
                                 "b"),
              "'a?b'");
    EXPECT_EQ(ecuio_json::quoted("a\xE2\x80\xA8"
                                 "b"),
              "'a?b'");
    EXPECT_EQ(ecuio_json::quoted("a\xE2\x80\xAE"
                                 "b\xE2\x81\xA6"
                                 "c"),
              "'a?b?c'");
    EXPECT_EQ(ecuio_json::quoted("a\xE2\x80\x8F"
                                 "b"),
              "'a?b'");
    EXPECT_EQ(ecuio_json::quoted("a\xD8\x9C"
                                 "b\xE2\x80\x8B"
                                 "c\xE2\x81\xA0"
                                 "d\xEF\xBB\xBF"
                                 "e\xC2\xAD"
                                 "f"),
              "'a?b?c?d?e?f'");
    EXPECT_EQ(ecuio_json::quoted("\xE2\x80\x8A\xE2\x81\xA5\xEF\xBB\xBE"),
              "'\xE2\x80\x8A\xE2\x81\xA5\xEF\xBB\xBE'");
    EXPECT_EQ(ecuio_json::quoted("\xC3\xB8l \xE2\x82\xAC \xC2\xB0"
                                 "C"),
              "'\xC3\xB8l \xE2\x82\xAC \xC2\xB0"
              "C'")
        << "other characters past ASCII stay";
}
