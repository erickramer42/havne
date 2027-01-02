
#include "test_cli_support.h"
#include "signals/expr_lines.h"

#include <gtest/gtest.h>

#include <ecuio/signal_sets.h>

#include <cstring>
#include <string>
#include <vector>

namespace {

const char kFile[] =
    "{\"havne_signals\":2,\"name\":\"Expr\",\"extends\":\"obd2\","
    "\"source\":{\"name\":\"t\"},\"ecus\":[{\"id\":\"pcm\",\"rx\":\"7E8\"}],"
    "\"signals\":["
    "{\"key\":\"oil\",\"name\":\"Oil\",\"read\":{\"service\":\"22\","
    "\"number\":\"F40D\"},\"field\":{\"byte\":0},\"unit\":\"kPa\"},"
    "{\"key\":\"label\",\"name\":\"Label\",\"kind\":\"text\",\"read\":"
    "{\"service\":\"22\",\"number\":\"F40E\"},\"field\":{\"byte\":0}},"
    "{\"key\":\"ratio\",\"name\":\"Ratio\",\"kind\":\"computed\","
    "\"expr\":\"oil / obd2.rpm\",\"max_age\":{\"oil\":1}},"
    "{\"key\":\"high\",\"name\":\"High\",\"kind\":\"computed\","
    "\"expr\":\"if(ratio > 1, 1, 0)\"}]}";

struct Loaded {
    ecuio_signal_file_t* file = nullptr;
    explicit Loaded(const char* json = kFile)
    {
        EXPECT_EQ(ecuio_signal_file_load(json, std::strlen(json), &file),
                  ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~Loaded() { ecuio_signal_file_free(file); }
    Loaded(const Loaded&) = delete;
    Loaded& operator=(const Loaded&) = delete;

    const ecuio_signal_set_t& set() const
    {
        return *ecuio_signal_file_set(file);
    }
    std::string id(const char* name) const
    {
        for (uint32_t i = 0; i < set().count; ++i) {
            if (std::strcmp(set().defs[i].name, name) == 0) {
                return std::to_string(set().defs[i].id);
            }
        }
        ADD_FAILURE() << "no def is named " << name;
        return "?";
    }
};

std::string value_line_of(const Loaded& f, const char* expr,
                          std::vector<cli::ExprValue> values)
{
    ecuio_expr_check_t out{};
    out.struct_size = sizeof out;
    EXPECT_EQ(ecuio_signal_file_check_expr(f.file, nullptr, expr,
                                           std::strlen(expr), &out),
              ECUIO_OK)
        << ecuio_last_error_detail();
    std::string why;
    EXPECT_TRUE(cli::resolve_expr_values(f.file, &values, &why)) << why;
    std::vector<ecuio_eval_input_t> inputs(values.size());
    for (size_t i = 0; i < values.size(); ++i) {
        inputs[i].value = values[i].value;
        inputs[i].age_us = values[i].age_us;
        inputs[i].def_id = values[i].def_id;
    }
    ecuio_eval_result_t r{};
    r.struct_size = sizeof r;
    EXPECT_EQ(ecuio_signal_file_evaluate(f.file, &out.program, inputs.data(),
                                         static_cast<uint32_t>(inputs.size()),
                                         &r),
              ECUIO_OK);
    char buf[cli::kValueLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::value_line(l, f.file, r);
    EXPECT_FALSE(l.full());
    return std::string(l.data(), l.size());
}

cli::ExprValue value(const char* text)
{
    cli::ExprValue v;
    EXPECT_TRUE(cli::parse_expr_value(text, &v)) << text;
    return v;
}

} // namespace

TEST(CliExprTest, AnExpressionInParenthesesAndAKeyOf31AreTaken)
{
    Args a({"--signals", "f.json", "(--a)", "--key", std::string(31, 'k')});
    cli::ExprArgs taken;
    std::string why;
    EXPECT_TRUE(cli::parse_signals_expr(a.argc(), a.argv.data(), &taken, &why))
        << why;
    EXPECT_STREQ(taken.expr, "(--a)");
}

TEST(CliExprTest, TheInputLinesAreWhatAnExpressionCanRead)
{
    const Loaded f;
    std::vector<std::string> lines;
    for (uint32_t i = 0; i < f.set().count; ++i) {
        const ecuio_signal_def_t& d = f.set().defs[i];
        if (!cli::expr_reads(f.file, d)) {
            EXPECT_TRUE(std::strcmp(d.name, "Label") == 0 ||
                        d.id == ECUIO_OBD2_SIG_BOOST_ID)
                << d.name;
            continue;
        }
        char buf[cli::kExprDefBytes + 64];
        cli::Line l(buf, sizeof buf);
        cli::input_line(l, f.file, d);
        EXPECT_FALSE(l.full());
        lines.emplace_back(l.data(), l.size());
    }
    const auto has = [&](const std::string& line) {
        for (const std::string& one : lines) {
            if (one == line) {
                return true;
            }
        }
        return false;
    };
    EXPECT_EQ(lines.size(), size_t{f.set().count} - 2);
    EXPECT_TRUE(has("{\"type\":\"input\",\"ref\":\"obd2.rpm\",\"id\":7003,"
                    "\"name\":\"RPM\",\"unit\":\"RPM\",\"kind\":\"number\","
                    "\"own\":false}"));
    EXPECT_TRUE(
        has("{\"type\":\"input\",\"ref\":\"oil\",\"id\":" + f.id("Oil") +
            ",\"name\":\"Oil\",\"unit\":\"kPa\",\"kind\":\"number\","
            "\"own\":true}"));
    EXPECT_TRUE(
        has("{\"type\":\"input\",\"ref\":\"ratio\",\"id\":" + f.id("Ratio") +
            ",\"name\":\"Ratio\",\"unit\":\"\",\"kind\":\"computed\","
            "\"own\":true}"));
}

TEST(CliExprTest, TheValueLineSaysTheValueOrWhyThereIsNone)
{
    const Loaded f;
    EXPECT_EQ(
        value_line_of(f, "ratio * 4", {value("oil=3"), value("obd2.rpm=1.5")}),
        "{\"type\":\"value\",\"value\":8,\"why\":null,\"leaf\":null,"
        "\"bound_us\":null}");
    EXPECT_EQ(value_line_of(f, "ratio * 4", {value("oil=3")}),
              "{\"type\":\"value\",\"value\":null,\"why\":\"missing\","
              "\"leaf\":\"obd2.rpm\",\"bound_us\":null}");
    EXPECT_EQ(value_line_of(f, "ratio * 4",
                            {value("oil=3@1.5"), value("obd2.rpm=1.5")}),
              "{\"type\":\"value\",\"value\":null,\"why\":\"stale\","
              "\"leaf\":\"oil\",\"bound_us\":1000000}");
    EXPECT_EQ(
        value_line_of(f, "ratio * 4", {value("oil=3"), value("obd2.rpm=0")}),
        "{\"type\":\"value\",\"value\":null,\"why\":\"no_number\","
        "\"leaf\":null,\"bound_us\":null}");
    EXPECT_EQ(value_line_of(f, "oil - prev(oil)", {value("oil=3")}),
              "{\"type\":\"value\",\"value\":null,\"why\":\"past\","
              "\"leaf\":null,\"bound_us\":null}");
    EXPECT_EQ(value_line_of(f, "smooth(oil, 2)", {value("oil=3")}),
              "{\"type\":\"value\",\"value\":3,\"why\":null,\"leaf\":null,"
              "\"bound_us\":null}");
    ecuio_eval_result_t later{};
    later.why = 9;
    later.leaf = 7003;
    later.bound_us = 5;
    char buf[cli::kValueLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::value_line(l, f.file, later);
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"value\",\"value\":null,\"why\":\"unknown\","
              "\"leaf\":null,\"bound_us\":null}");
}
