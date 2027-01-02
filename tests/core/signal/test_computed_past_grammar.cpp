
#include <gtest/gtest.h>
#include <ecuio/signals.h>
#include "test_signal_expr_support.h"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {
std::string past_words(int format, const std::string& expr)
{
    File f = load(file_of(format, {computed("e", expr)}));
    return f ? std::string() : std::string(ecuio_last_error_detail());
}

std::vector<uint8_t> steps_of(const std::string& expr)
{
    File f = load(file_of(4, {computed("e", expr)}));
    EXPECT_NE(f, nullptr) << expr << ": " << ecuio_last_error_detail();
    if (!f) {
        return {};
    }
    const ecuio_computed_t& p = program_of(f.get(), "e");
    return std::vector<uint8_t>(p.steps, p.steps + p.step_count);
}

ecuio_eval_result_t evaluated(const std::string& expr, double a)
{
    File f = load(file_of(4, {computed("e", expr)}));
    ecuio_eval_result_t out{};
    out.struct_size = sizeof out;
    EXPECT_NE(f, nullptr) << expr << ": " << ecuio_last_error_detail();
    if (!f) {
        return out;
    }
    ecuio_eval_input_t in{};
    in.value = a;
    in.def_id = ecuio_signal_file_find(f.get(), "a")->id;
    EXPECT_EQ(ecuio_signal_file_evaluate(f.get(), &program_of(f.get(), "e"),
                                         &in, 1, &out),
              ECUIO_OK)
        << expr;
    return out;
}

ecuio_signal_file_t* merged(const std::vector<const ecuio_signal_file_t*>& parts)
{
    ecuio_signal_file_t* out = nullptr;
    EXPECT_EQ(ecuio_signal_file_merge(parts.data(),
                                      static_cast<uint32_t>(parts.size()),
                                      nullptr, &out),
              ECUIO_OK)
        << ecuio_last_error_detail();
    return out;
}

const uint8_t kIn0 = ECUIO_COMPUTED_PUSH_INPUT;
const uint8_t kIn1 = ECUIO_COMPUTED_PUSH_INPUT | 1u;
const uint8_t kConst0 = ECUIO_COMPUTED_PUSH_CONSTANT;
}

TEST(SignalExprTest, EachPastCallCompilesToItsArgumentThenItsStep)
{
    using steps = std::vector<uint8_t>;
    EXPECT_EQ(steps_of("prev(a)"), (steps{kIn0, ECUIO_COMPUTED_PREV}));
    EXPECT_EQ(steps_of("rate(a)"), (steps{kIn0, ECUIO_COMPUTED_RATE}));
    EXPECT_EQ(steps_of("total(a)"), (steps{kIn0, ECUIO_COMPUTED_TOTAL}));
    EXPECT_EQ(steps_of("smooth(a, 0.5)"),
              (steps{kIn0, kConst0, ECUIO_COMPUTED_SMOOTH}));
    EXPECT_EQ(steps_of("a - prev(a)"),
              (steps{kIn0, kIn0, ECUIO_COMPUTED_PREV, ECUIO_COMPUTED_SUBTRACT}));
    EXPECT_EQ(steps_of("smooth(rate(a + b), 2)"),
              (steps{kIn0, kIn1, ECUIO_COMPUTED_ADD, ECUIO_COMPUTED_RATE,
                     kConst0, ECUIO_COMPUTED_SMOOTH}));
    EXPECT_EQ(steps_of("smooth ( a , 600 )").size(), 3u);
    EXPECT_EQ(steps_of("smooth(a, .1)").size(), 3u);
    EXPECT_EQ(steps_of("prev(a) + rate(b) + smooth(c, 1) + total(d)").size(),
              12u);
    File f = load(file_of(4, {computed("e", "smooth(a, 0.5)")}));
    ASSERT_NE(f, nullptr);
    EXPECT_EQ(program_of(f.get(), "e").constants[0], 0.5);
    EXPECT_EQ(ecuio_signal_file_format(f.get()), 4u);
}

TEST(SignalExprTest, AnOlderFormatRefusesAPastCallNamingFormat4)
{
    for (const int format : {1, 2, 3}) {
        for (const char* each : {"prev", "rate", "smooth", "total"}) {
            const std::string name = each;
            const std::string expr =
                "b + " + name + (name == "smooth" ? "(a, 1)" : "(a)");
            const std::string got = past_words(format, expr);
            EXPECT_NE(got.find("uses " + name +
                               "(), which needs \"havne_signals\": 4 (at "
                               "character 5)"),
                      std::string::npos)
                << format << " " << expr << ": " << got;
        }
    }
    EXPECT_NE(past_words(4, "pow(a)").find("not, prev, rate, smooth or total"),
              std::string::npos)
        << past_words(4, "pow(a)");
}

TEST(SignalExprTest, EachPastRefusalSaysWhatIsWrong)
{
    struct Case {
        const char* expr;
        const char* words;
    };
    const Case cases[] = {
        {"prev(1)", "gives prev() no signal's value: what it follows must "
                    "read one (at character 6)"},
        {"total(2 * 3) + a", "gives total() no signal's value"},
        {"rate(a > b)", "gives rate() a comparison where a number should be"},
        {"prev()", "gives prev() no value where it takes 1"},
        {"prev(a, b)", "gives prev() more values where it takes 1"},
        {"smooth(a)", "gives smooth() 1 value where it takes 2: a value and "
                      "its seconds"},
        {"smooth(a, 1, 2)", "gives smooth() more values where it takes 2"},
        {"smooth(a, 0.09)", "gives smooth() 0.09 seconds, where 0.1 to 600 "
                            "should be (at character 11)"},
        {"smooth(a, 600.5)", "gives smooth() 600.5 seconds"},
        {"smooth(a, 0)", "gives smooth() 0 seconds"},
        {"smooth(a, -1)", "its seconds as other than a written number"},
        {"smooth(a, 1 / 2)", "its seconds as other than a written number"},
        {"smooth(a, b)", "its seconds as other than a written number"},
        {"smooth(a, (1))", "its seconds as other than a written number"},
        {"prev(a", "has no ')' to close its prev("},
        {"prev(a b)", "has 'b' where ',' or ')' should be"},
        {"prev(a) + prev(b) + prev(c) + prev(d) + prev(a)",
         "calls more than 4 of prev, rate, smooth and total (at character "
         "41)"},
        {"prev(prev(prev(prev(prev(a)))))",
         "calls more than 4 of prev, rate, smooth and total"},
    };
    for (const Case& c : cases) {
        const std::string got = past_words(4, c.expr);
        EXPECT_NE(got.find(c.words), std::string::npos)
            << c.expr << "\n  got: " << got << "\n  want: " << c.words;
    }
}

TEST(SignalExprTest, ASignalKeyedAsAPastFunctionStillReads)
{
    const std::string leaf =
        R"({"key":"rate","name":"Rate","read":{"service":"22","number":"D110"},)"
        R"("field":{"byte":0}})";
    for (const int format : {1, 4}) {
        File f = load(file_of(format, {leaf, computed("e", "rate * 2")}));
        EXPECT_NE(f, nullptr) << ecuio_last_error_detail();
    }
    File f =
        load(file_of(4, {leaf, computed("e", "rate(rate) + total (rate)")}));
    ASSERT_NE(f, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(program_of(f.get(), "e").input_count, 1u);
}

TEST(SignalExprTest, ACheckAnswersTheLowestFormatThatTakesIt)
{
    File f = load(file_of(3));
    ASSERT_NE(f, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(check(f.get(), nullptr, "a + b").out.format, 1u);
    EXPECT_EQ(check(f.get(), nullptr, "max(a, b)").out.format, 2u);
    EXPECT_EQ(check(f.get(), nullptr, "prev(a)").out.format, 4u);
    EXPECT_EQ(check(f.get(), nullptr, "max(smooth(a, 1), b)").out.format, 4u);
    const Checked refused = check(f.get(), nullptr, "smooth(a, 1000)");
    EXPECT_EQ(refused.status, ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(refused.out.at, 11u);

    std::vector<ecuio_expr_name_t> names(4);
    uint32_t count = 0;
    const std::string expr = "rate(obd2.rpm) + total(boost)";
    ASSERT_EQ(ecuio_expr_names(expr.data(), expr.size(), names.data(), 4,
                               &count),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(count, 2u);
    EXPECT_STREQ(names[0].text, "obd2.rpm");
    EXPECT_STREQ(names[1].text, "boost");
}

TEST(SignalExprTest, AnEvaluationKeepsNothingSoEachCallIsAtItsFirstSample)
{
    const ecuio_eval_result_t smooth = evaluated("smooth(a, 2)", 7.5);
    EXPECT_EQ(smooth.flags, ECUIO_EVAL_VALUE);
    EXPECT_EQ(smooth.value, 7.5);
    const ecuio_eval_result_t total = evaluated("total(a) + 1", 7.5);
    EXPECT_EQ(total.flags, ECUIO_EVAL_VALUE);
    EXPECT_EQ(total.value, 1.0);
    for (const char* expr : {"prev(a)", "rate(a)", "a - prev(a)",
                             "smooth(rate(a), 1)", "max(a, prev(a))"}) {
        const ecuio_eval_result_t r = evaluated(expr, 7.5);
        EXPECT_EQ(r.flags, 0u) << expr;
        EXPECT_EQ(r.why, ECUIO_EVAL_WHY_PAST) << expr;
        EXPECT_EQ(r.leaf, 0u) << expr;
    }
    EXPECT_EQ(evaluated("rate(a) + 1 / (a - a)", 7.5).why,
              ECUIO_EVAL_WHY_NO_NUMBER);
    EXPECT_EQ(evaluated("1 / (a - a)", 7.5).why, ECUIO_EVAL_WHY_NO_NUMBER);
    EXPECT_EQ(evaluated("sqrt(0 - prev(a))", -4.0).why, ECUIO_EVAL_WHY_PAST);
    for (const char* expr : {"sqrt(prev(a))", "1 / (prev(a) + 4)"}) {
        EXPECT_EQ(evaluated(expr, -4.0).why, ECUIO_EVAL_WHY_NO_NUMBER) << expr;
    }
    EXPECT_EQ(
        evaluated("prev(a)", std::numeric_limits<double>::quiet_NaN()).why,
        ECUIO_EVAL_WHY_MISSING);
}

TEST(MergeTest, AMergeIsWrittenAtFormat4OnlyWhenAPartIs)
{
    File old = load(file_of(2, {computed("e", "max(a, b)")}));
    File three = load(file_of(3));
    File past = load(
        "{\"havne_signals\":4,\"name\":\"P\",\"source\":{\"name\":\"p\"},"
        "\"ecus\":[{\"id\":\"pcm\",\"rx\":\"7E8\"}],\"signals\":[{\"key\":"
        "\"z\",\"name\":\"Z\",\"read\":{\"service\":\"22\",\"number\":"
        "\"D1F0\"},\"field\":{\"byte\":0}}," +
        computed("dz", "rate(z)") + "]}");
    ASSERT_TRUE(old && three && past) << ecuio_last_error_detail();
    ecuio_signal_file_t* a = merged({old.get()});
    ecuio_signal_file_t* b = merged({old.get(), past.get()});
    ecuio_signal_file_t* c = merged({three.get()});
    EXPECT_EQ(ecuio_signal_file_format(a), 3u);
    EXPECT_EQ(ecuio_signal_file_format(b), 4u);
    EXPECT_EQ(ecuio_signal_file_format(c), 3u);
    ecuio_signal_file_free(a);
    ecuio_signal_file_free(b);
    ecuio_signal_file_free(c);
}
