
#include <gtest/gtest.h>
#include <ecuio/signals.h>
#include "signal/computed.h"

#include <cfenv>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

namespace {
constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

constexpr uint8_t in(unsigned k)
{
    return static_cast<uint8_t>(ECUIO_COMPUTED_PUSH_INPUT | k);
}

constexpr uint8_t k(unsigned c)
{
    return static_cast<uint8_t>(ECUIO_COMPUTED_PUSH_CONSTANT | c);
}

constexpr uint8_t op(unsigned step)
{
    return static_cast<uint8_t>(step);
}

ecuio_computed_t program(std::initializer_list<uint8_t> steps,
                         std::initializer_list<double> constants = {})
{
    ecuio_computed_t p{};
    p.input_count = ECUIO_COMPUTED_MAX_INPUTS;
    for (uint16_t i = 0; i < ECUIO_COMPUTED_MAX_INPUTS; ++i) {
        p.input_ids[i] = static_cast<uint16_t>(i + 1);
    }
    p.step_count = static_cast<uint8_t>(steps.size());
    size_t n = 0;
    for (const uint8_t s : steps) {
        p.steps[n++] = s;
    }
    p.constant_count = static_cast<uint8_t>(constants.size());
    n = 0;
    for (const double c : constants) {
        p.constants[n++] = c;
    }
    return p;
}

const uint8_t kOne = k(1);
const uint8_t kZero = k(0);

TEST(ComputedTest, AProgramLacksAValueWithTheInputsItCantDoWithout)
{
    const auto is_pos = [](unsigned i, std::initializer_list<uint8_t> rest) {
        std::vector<uint8_t> v = {in(i), kZero, op(ECUIO_COMPUTED_GREATER)};
        v.insert(v.end(), rest.begin(), rest.end());
        return v;
    };
    struct Row {
        const char* what;
        std::vector<uint8_t> steps;
        uint8_t alone;
        uint8_t together;
    };
    const uint8_t IF = op(ECUIO_COMPUTED_IF);
    const uint8_t DIV = op(ECUIO_COMPUTED_DIVIDE);
    const std::vector<Row> rows = {
        {"a", {in(0)}, 0x1, 0},
        {"a constant", {kOne}, 0x0, 0},
        {"a + b", {in(0), in(1), op(ECUIO_COMPUTED_ADD)}, 0x3, 0},
        {"abs(c)", {in(2), op(ECUIO_COMPUTED_ABS)}, 0x4, 0},
        {"if(a > 0, b, c)", is_pos(0, {in(1), in(2), IF}), 0x1, 0x6},
        {"if(a > 0, b, b)", is_pos(0, {in(1), in(1), IF}), 0x3, 0},
        {"if(a > 0, b + c, b)",
         is_pos(0, {in(1), in(2), op(ECUIO_COMPUTED_ADD), in(1), IF}), 0x3, 0},
        {"if(not(a > 0), b, b * c)",
         is_pos(0, {op(ECUIO_COMPUTED_NOT), in(1), in(1), in(2),
                    op(ECUIO_COMPUTED_MULTIPLY), IF}),
         0x3, 0},
        {"if(all(a > 0, b > 0), 1, 0)",
         is_pos(0, {in(1), kZero, op(ECUIO_COMPUTED_GREATER),
                    op(ECUIO_COMPUTED_ALL), kOne, kZero, IF}),
         0x0, 0x3},
        {"if(s > 0, a / s, b / s)",
         is_pos(0, {in(1), in(0), DIV, in(2), in(0), DIV, IF}), 0x1, 0x6},
        {"if(a > b, c, 0) + d",
         {in(0), in(1), op(ECUIO_COMPUTED_GREATER), in(2), kZero, IF, in(3),
          op(ECUIO_COMPUTED_ADD)},
         0xB,
         0},
    };
    const double grid[] = {-1.0, 0.0, 2.0};
    for (const Row& r : rows) {
        SCOPED_TRACE(r.what);
        ecuio_computed_t p = program({}, {0.0, 1.0});
        for (const uint8_t s : r.steps) {
            p.steps[p.step_count++] = s;
        }
        ASSERT_TRUE(ecuio_computed_check(p));
        EXPECT_FALSE(ecuio_computed_lacks(p, 0));
        for (unsigned k = 0; k < ECUIO_COMPUTED_MAX_INPUTS; ++k) {
            EXPECT_EQ(ecuio_computed_lacks(p, static_cast<uint8_t>(1u << k)),
                      ((r.alone >> k) & 1u) != 0)
                << "input " << k << " alone";
        }
        if (r.together != 0) {
            EXPECT_TRUE(ecuio_computed_lacks(p, r.together)) << "together";
        }
        for (unsigned gone = 1; gone < 16; ++gone) {
            bool some_value = false;
            for (unsigned c = 0; c < 81; ++c) {
                double inputs[4] = {grid[c % 3], grid[c / 3 % 3],
                                    grid[c / 9 % 3], grid[c / 27 % 3]};
                for (unsigned k = 0; k < 4; ++k) {
                    if (((gone >> k) & 1u) != 0) {
                        inputs[k] = kNone;
                    }
                }
                double out = 0.0;
                some_value = ecuio_computed_run(p, inputs, &out) || some_value;
            }
            if (ecuio_computed_lacks(p, static_cast<uint8_t>(gone))) {
                EXPECT_FALSE(some_value) << "gone " << gone;
            } else if ((gone & (gone - 1)) == 0) {
                EXPECT_TRUE(some_value) << "gone " << gone << " alone";
            }
        }
    }

    ecuio_computed_t none = program({});
    EXPECT_TRUE(ecuio_computed_lacks(none, 0x8)) << "no steps";
    EXPECT_FALSE(ecuio_computed_lacks(none, 0)) << "no steps, none gone";
    ecuio_computed_t two = program({in(0), in(1)});
    EXPECT_TRUE(ecuio_computed_lacks(two, 0x4)) << "two values left";
    ecuio_computed_t under = program({in(0), op(ECUIO_COMPUTED_ADD)});
    EXPECT_TRUE(ecuio_computed_lacks(under, 0x2)) << "too few values";
    ecuio_computed_t unlisted = program({in(0), 0x2F});
    EXPECT_TRUE(ecuio_computed_lacks(unlisted, 0x2)) << "a step unlisted";
    ecuio_computed_t past = program({in(0)});
    past.input_count = 1;
    past.steps[0] = in(1);
    EXPECT_TRUE(ecuio_computed_lacks(past, 0x1))
        << "an index past the count, its one input gone";
    EXPECT_FALSE(ecuio_computed_lacks(past, 0x2))
        << "an index past the count, a bit past the inputs";
}

TEST(ComputedTest, TheCheckerRefusesEachWrongType)
{
    const uint8_t gt = op(ECUIO_COMPUTED_GREATER);
    const uint8_t IF = op(ECUIO_COMPUTED_IF);
    const uint8_t truth[] = {in(0), kZero, gt};
    struct Case {
        const char* what;
        ecuio_computed_t wrong;
        ecuio_computed_t right;
    };
    const Case cases[] = {
        {"+ given a truth below",
         program({truth[0], truth[1], truth[2], in(1), op(ECUIO_COMPUTED_ADD)},
                 {0.0, 1.0}),
         program({in(0), kZero, op(ECUIO_COMPUTED_SUBTRACT), in(1),
                  op(ECUIO_COMPUTED_ADD)},
                 {0.0, 1.0})},
        {"max given a truth on top",
         program({in(1), truth[0], truth[1], truth[2], op(ECUIO_COMPUTED_MAX)},
                 {0.0, 1.0}),
         program({in(1), in(0), kZero, op(ECUIO_COMPUTED_MIN),
                  op(ECUIO_COMPUTED_MAX)},
                 {0.0, 1.0})},
        {"abs given a truth",
         program({truth[0], truth[1], truth[2], op(ECUIO_COMPUTED_ABS)},
                 {0.0, 1.0}),
         program({in(0), op(ECUIO_COMPUTED_ABS)}, {0.0, 1.0})},
        {"< given a truth",
         program({truth[0], truth[1], truth[2], in(1), op(ECUIO_COMPUTED_LESS),
                  kOne, kZero, IF},
                 {0.0, 1.0}),
         program({in(0), in(1), op(ECUIO_COMPUTED_LESS), kOne, kZero, IF},
                 {0.0, 1.0})},
        {"all given a number first",
         program({in(1), truth[0], truth[1], truth[2], op(ECUIO_COMPUTED_ALL),
                  kOne, kZero, IF},
                 {0.0, 1.0}),
         program({in(1), kZero, gt, truth[0], truth[1], truth[2],
                  op(ECUIO_COMPUTED_ALL), kOne, kZero, IF},
                 {0.0, 1.0})},
        {"not given a number",
         program({in(0), op(ECUIO_COMPUTED_NOT), kOne, kZero, IF}, {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], op(ECUIO_COMPUTED_NOT), kOne,
                  kZero, IF},
                 {0.0, 1.0})},
        {"if given a number where a truth should be",
         program({in(0), kOne, kZero, IF}, {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], kOne, kZero, IF}, {0.0, 1.0})},
        {"if given a truth as its first branch",
         program({truth[0], truth[1], truth[2], truth[0], truth[1], truth[2],
                  kZero, IF},
                 {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], in(0), kZero, IF}, {0.0, 1.0})},
        {"if given a truth as its second branch",
         program({truth[0], truth[1], truth[2], kZero, truth[0], truth[1],
                  truth[2], IF},
                 {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], kZero, in(0), IF}, {0.0, 1.0})},
        {"a truth at the end",
         program({in(0), in(1), op(ECUIO_COMPUTED_LESS)}, {0.0, 1.0}),
         program({in(0), in(1), op(ECUIO_COMPUTED_MIN)}, {0.0, 1.0})},
        {"a truth left below the result",
         program({truth[0], truth[1], truth[2], in(0)}, {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], in(0), in(1), IF}, {0.0, 1.0})},
        {"if given two values",
         program({truth[0], truth[1], truth[2], in(0), IF}, {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], in(0), in(0), IF}, {0.0, 1.0})},
        {"abs given none", program({op(ECUIO_COMPUTED_ABS), in(0)}, {0.0, 1.0}),
         program({in(0), op(ECUIO_COMPUTED_ABS)}, {0.0, 1.0})},
    };
    for (const Case& c : cases) {
        EXPECT_FALSE(ecuio_computed_check(c.wrong)) << c.what;
        EXPECT_TRUE(ecuio_computed_check(c.right)) << c.what << ", made right";
    }
}

} // namespace

TEST(ComputedTest, TheCheckerRefusesEveryStepValueNotListed)
{
    const auto listed = [](unsigned s) {
        return (s >= ECUIO_COMPUTED_ADD && s <= ECUIO_COMPUTED_CEIL) ||
               (s >= ECUIO_COMPUTED_LESS && s <= ECUIO_COMPUTED_NOT_EQUAL) ||
               (s >= ECUIO_COMPUTED_ALL && s <= ECUIO_COMPUTED_IF) ||
               (s >= ECUIO_COMPUTED_PREV && s <= ECUIO_COMPUTED_TOTAL);
    };
    int unlisted = 0;
    for (unsigned s = 0x20; s <= 0xFF; ++s) {
        ecuio_computed_shape shape{};
        EXPECT_EQ(ecuio_computed_shape_of(op(s), &shape), listed(s)) << s;
        if (listed(s)) {
            continue;
        }
        ++unlisted;
        EXPECT_FALSE(ecuio_computed_check(program({in(0), op(s)}))) << s;
        EXPECT_FALSE(ecuio_computed_check(program({in(0), in(1), op(s)}))) << s;
        EXPECT_FALSE(ecuio_computed_check(program(
            {in(0), kZero, op(ECUIO_COMPUTED_GREATER), in(0), in(1), op(s)},
            {0.0})))
            << s;
        double out = 0.0;
        const double inputs[4] = {1, 2, 3, 4};
        EXPECT_FALSE(
            ecuio_computed_run(program({in(0), in(1), op(s)}), inputs, &out))
            << s << ": the machine refuses it too";
    }
    EXPECT_EQ(unlisted, 0xE0 - 25) << "25 listed operations";
    {
        const double inputs[4] = {1, 2, 3, 4};
        double out = 7.0;
        ecuio_computed_t p{};
        p.step_count = 255;
        std::memset(p.steps, k(15), sizeof p.steps);
        EXPECT_FALSE(ecuio_computed_run(p, inputs, &out))
            << "36 pushes, 33 run";
        std::memset(p.steps, in(15), sizeof p.steps);
        EXPECT_FALSE(ecuio_computed_run(p, inputs, &out))
            << "an input past the four";
        std::memset(p.steps, op(ECUIO_COMPUTED_IF), sizeof p.steps);
        EXPECT_FALSE(ecuio_computed_run(p, inputs, &out))
            << "pops from nothing";
        p = program({in(0), in(1), op(ECUIO_COMPUTED_IF)});
        EXPECT_FALSE(ecuio_computed_run(p, inputs, &out)) << "if over two";
        p = program({in(0), in(1)});
        EXPECT_FALSE(ecuio_computed_run(p, inputs, &out)) << "two left";
        EXPECT_EQ(out, 7.0) << "untouched";
    }
}

namespace {

struct PastRun {
    ecuio_computed_t p;
    ecuio_computed_past state[ECUIO_COMPUTED_MAX_PAST] = {};
    uint64_t join[ECUIO_COMPUTED_MAX_PAST] = {1000000, 1000000, 1000000,
                                              1000000};

    double at(uint64_t t_us, double x, uint8_t fed = 0x1, double y = kNone)
    {
        const double in[4] = {x, y, kNone, kNone};
        const ecuio_computed_now now{t_us, fed, join, state};
        double out = 0.0;
        return ecuio_computed_run(p, in, &out, &now) ? out : kNone;
    }
};

void expect_same(double want, double got, const std::string& what)
{
    if (std::isnan(want)) {
        EXPECT_TRUE(std::isnan(got)) << what << ": " << got;
    } else {
        EXPECT_EQ(want, got) << what;
    }
}

uint64_t bits(double v)
{
    uint64_t b = 0;
    std::memcpy(&b, &v, sizeof b);
    return b;
}

const uint8_t PREV = op(ECUIO_COMPUTED_PREV);
const uint8_t RATE = op(ECUIO_COMPUTED_RATE);
const uint8_t SMOOTH = op(ECUIO_COMPUTED_SMOOTH);
const uint8_t TOTAL = op(ECUIO_COMPUTED_TOTAL);

}

TEST(ComputedTest, EachPastFunctionFollowsItsTableRowByRow)
{
    PastRun runs[4] = {{program({in(0), PREV})},
                       {program({in(0), RATE})},
                       {program({in(0), kZero, SMOOTH}, {0.5})},
                       {program({in(0), TOTAL})}};
    for (PastRun& r : runs) {
        ASSERT_TRUE(ecuio_computed_check(r.p));
    }
    const double inf = std::numeric_limits<double>::infinity();
    const double y1 = 10.0 + (12.0 - 10.0) * (0.5 / (0.5 + 0.5));
    const double y2 = 20.0 + (30.0 - 20.0) * (1.0 / (0.5 + 1.0));
    const double y3 = y2 + (60.0 - y2) * (0.5 / (0.5 + 0.5));
    const double y4 = y3 + (61.0 - y3) * (0.7 / (0.5 + 0.7));
    const double s3 = 30.5 + (50.0 + 60.0) / 2.0 * 0.5;
    const double s4 = s3 + (60.0 + 61.0) / 2.0 * 0.7;
    struct Row {
        const char* what;
        uint64_t t_us;
        double x;
        uint8_t fed;
        double want[4];
    };
    const Row rows[] = {
        {"first sample", 1000000, 10.0, 1, {kNone, kNone, 10.0, 0.0}},
        {"joined", 1500000, 12.0, 1, {10.0, 4.0, y1, 5.5}},
        {"no sample, within", 2000000, 12.0, 0, {10.0, 4.0, y1, 5.5}},
        {"no sample, at the bound", 2500000, 12.0, 0, {10.0, 4.0, y1, 5.5}},
        {"no sample, past it", 2500001, 12.0, 0, {kNone, kNone, kNone, 5.5}},
        {"a gap", 4000000, 20.0, 1, {kNone, kNone, 20.0, 5.5}},
        {"joined at the bound", 5000000, 30.0, 1, {20.0, 10.0, y2, 30.5}},
        {"dt of 0", 5000000, 99.0, 1, {20.0, 10.0, y2, 30.5}},
        {"a time going back", 4900000, 50.0, 1, {20.0, 10.0, y2, 30.5}},
        {"joined to the value replaced", 5500000, 60.0, 1,
         {50.0, 20.0, y3, s3}},
        {"fed with no value", 5600000, kNone, 1, {50.0, 20.0, y3, s3}},
        {"not finite", 6000000, inf, 1, {kNone, kNone, kNone, kNone}},
        {"not finite, dt of 0", 5500000, inf, 1, {kNone, kNone, kNone, kNone}},
        {"the state as it was", 6200000, 61.0, 1,
         {60.0, (61.0 - 60.0) / 0.7, y4, s4}},
        {"past the bound by 1 us", 7200001, 62.0, 1, {kNone, kNone, 62.0, s4}},
    };
    const char* names[4] = {"prev", "rate", "smooth", "total"};
    for (const Row& row : rows) {
        for (unsigned f = 0; f < 4; ++f) {
            expect_same(row.want[f], runs[f].at(row.t_us, row.x, row.fed),
                        std::string(row.what) + ", " + names[f]);
        }
    }
}

TEST(ComputedTest, APastFunctionSamplesInAnIfBranchNotTaken)
{
    PastRun r{program(
        {in(1), kZero, op(ECUIO_COMPUTED_GREATER), in(0), TOTAL, kZero,
         op(ECUIO_COMPUTED_IF)},
        {0.0})};
    ASSERT_TRUE(ecuio_computed_check(r.p));
    EXPECT_EQ(r.at(1000000, 10.0, 0x3, -1.0), 0.0);
    EXPECT_EQ(r.at(2000000, 20.0, 0x3, -1.0), 0.0);
    EXPECT_EQ(r.at(3000000, 30.0, 0x3, 1.0), 15.0 + 25.0);
    EXPECT_EQ(r.at(3500000, 30.0, 0x2, 1.0), 40.0)
        << "only the predicate's input fed: no sample";
}

TEST(ComputedTest, APastFunctionSamplesTheOneInsideIt)
{
    PastRun r{program({in(0), RATE, kZero, SMOOTH}, {0.5})};
    ASSERT_TRUE(ecuio_computed_check(r.p));
    EXPECT_TRUE(std::isnan(r.at(1000000, 0.0)));
    EXPECT_EQ(r.at(2000000, 2.0), 2.0);
    EXPECT_EQ(r.at(3000000, 6.0), 2.0 + (4.0 - 2.0) * (1.0 / (0.5 + 1.0)));
    EXPECT_EQ(r.state[0].out, 4.0);
}

TEST(ComputedTest, PastStepsGiveTheBitsAFusedMultiplyAddWouldChange)
{
    PastRun smooth{program({in(0), kZero, SMOOTH}, {0.5})};
    smooth.at(1000000, 10.0);
    EXPECT_EQ(bits(smooth.at(1100000, 61.07)), 0x403282FC962FC964u);
    PastRun total{program({in(0), TOTAL})};
    total.at(1000000, 10.0);
    total.at(1123457, 11.0);
    EXPECT_EQ(bits(total.at(1246914, 12.5)), 0x4005F9B0468448D0u);
}

TEST(ComputedTest, WithNoPastAPastFunctionGivesItsFirstSample)
{
    const double inputs[4] = {7.0, 1.0, 1.0, 1.0};
    double out = -1.0;
    EXPECT_FALSE(ecuio_computed_run(program({in(0), PREV}), inputs, &out));
    EXPECT_FALSE(ecuio_computed_run(program({in(0), RATE}), inputs, &out));
    ASSERT_TRUE(ecuio_computed_run(program({in(0), kZero, SMOOTH}, {0.5}),
                                   inputs, &out));
    EXPECT_EQ(out, 7.0);
    ASSERT_TRUE(ecuio_computed_run(program({in(0), TOTAL}), inputs, &out));
    EXPECT_EQ(out, 0.0);
    const double none[4] = {kNone, 1.0, 1.0, 1.0};
    EXPECT_FALSE(ecuio_computed_run(program({in(0), TOTAL}), none, &out));
}

TEST(ComputedTest, TheCheckerHoldsPastStepsToTheirRules)
{
    const uint8_t ADD = op(ECUIO_COMPUTED_ADD);
    struct Case {
        const char* what;
        ecuio_computed_t p;
        bool ok;
    };
    const Case cases[] = {
        {"four past steps",
         program({in(0), PREV, in(1), RATE, ADD, in(2), TOTAL, ADD, in(3),
                  kZero, SMOOTH, ADD},
                 {0.5}),
         true},
        {"a fifth",
         program({in(0), PREV, in(1), RATE, ADD, in(2), TOTAL, ADD, in(3),
                  kZero, SMOOTH, ADD, in(0), PREV, ADD},
                 {0.5}),
         false},
        {"seconds an input", program({in(0), in(1), SMOOTH}), false},
        {"seconds worked out", program({in(0), kZero, kOne, ADD, SMOOTH},
                                       {0.25, 0.25}),
         false},
        {"seconds 0.1", program({in(0), kZero, SMOOTH}, {0.1}), true},
        {"seconds under 0.1", program({in(0), kZero, SMOOTH}, {0.0999}),
         false},
        {"seconds 600", program({in(0), kZero, SMOOTH}, {600.0}), true},
        {"seconds over 600", program({in(0), kZero, SMOOTH}, {600.5}), false},
        {"prev of a constant", program({kZero, PREV}, {1.0}), false},
        {"total of constants", program({kZero, kOne, ADD, TOTAL}, {1.0, 2.0}),
         false},
        {"smooth of a constant", program({kOne, kZero, SMOOTH}, {0.5, 3.0}),
         false},
        {"rate of a truth",
         program({in(0), kZero, op(ECUIO_COMPUTED_GREATER), RATE}, {0.0}),
         false},
        {"rate of a constant and an input",
         program({kZero, in(2), ADD, RATE}, {1.0}), true},
    };
    for (const Case& c : cases) {
        EXPECT_EQ(ecuio_computed_check(c.p), c.ok) << c.what;
    }
}

TEST(ComputedTest, APastFunctionLacksAValueWhenItsArgumentDoes)
{
    const ecuio_computed_t programs[] = {
        program({in(0), PREV}),
        program({in(0), RATE}),
        program({in(0), kZero, SMOOTH}, {0.5}),
        program({in(0), TOTAL}),
    };
    for (const ecuio_computed_t& p : programs) {
        ASSERT_TRUE(ecuio_computed_check(p));
        EXPECT_TRUE(ecuio_computed_lacks(p, 0x1)) << int{p.steps[p.step_count - 1]};
        EXPECT_FALSE(ecuio_computed_lacks(p, 0x2)) << int{p.steps[p.step_count - 1]};
    }
}

TEST(ComputedTest, APastStepPastTheFourRunsToNoValue)
{
    const double inputs[4] = {1.0, 2.0, 3.0, 4.0};
    ecuio_computed_past state[ECUIO_COMPUTED_MAX_PAST] = {};
    const uint64_t join[ECUIO_COMPUTED_MAX_PAST] = {1, 1, 1, 1};
    const ecuio_computed_now now{1, 0xF, join, state};
    double out = 0.0;
    ecuio_computed_t p = program({in(0), TOTAL, TOTAL, TOTAL, TOTAL});
    EXPECT_TRUE(ecuio_computed_run(p, inputs, &out, &now));
    p.steps[p.step_count++] = TOTAL;
    EXPECT_FALSE(ecuio_computed_run(p, inputs, &out, &now));
}
