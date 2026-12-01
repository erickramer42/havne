// File/layer: tests/test_computed.cpp | C++17, Qt-free, every platform
// Testing: UNIT: ComputedTest (test_signals)
//
// The computed program's machine (core/src/computed.h): each step's
// result, the no-value rule, the typed checker, and a table of results
// as bytes that every compiler and the x86 build must give alike.

#include <gtest/gtest.h>
#include <ecuio/signals.h>
#include "computed.h"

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

/* A program over four inputs (ids 1 to 4) with these steps and constants */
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

/* if(p, 1, 0) over a program's truth, with 0 and 1 as constants 0 and 1 */
const uint8_t kOne = k(1);
const uint8_t kZero = k(0);

/* Whether a program lacks a value with some inputs gone (ADR-0062
 * section 3): each row's inputs gone one at a time as the rules give it,
 * and the ones gone only together; then held to the machine: whatever the
 * set of inputs gone, a program said to lack a value gives none for every
 * value of the others, and one input gone alone that isn't gives a value
 * for some. A program the steps can't run to one value lacks one with any
 * input gone. */
TEST(ComputedTest, AProgramLacksAValueWithTheInputsItCantDoWithout)
{
    /* in(i) > 0, then the rest */
    const auto is_pos = [](unsigned i, std::initializer_list<uint8_t> rest) {
        std::vector<uint8_t> v = {in(i), kZero, op(ECUIO_COMPUTED_GREATER)};
        v.insert(v.end(), rest.begin(), rest.end());
        return v;
    };
    struct Row {
        const char* what;
        std::vector<uint8_t> steps;
        uint8_t alone;    /* bit k: input k gone alone leaves no value */
        uint8_t together; /* a set gone together that does, or 0 */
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
        {"if(any(a > 0, b > 0), 1, 0)",
         is_pos(0, {in(1), kZero, op(ECUIO_COMPUTED_GREATER),
                    op(ECUIO_COMPUTED_ANY), kOne, kZero, IF}),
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

// Each refusal beside the program it was made from, which passes, so the
// refusal is the type's alone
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
        {"any given a number on top",
         program({truth[0], truth[1], truth[2], in(1), op(ECUIO_COMPUTED_ANY),
                  kOne, kZero, IF},
                 {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], in(1), kZero, gt,
                  op(ECUIO_COMPUTED_ANY), kOne, kZero, IF},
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
        {"a truth at the end, after not",
         program({truth[0], truth[1], truth[2], op(ECUIO_COMPUTED_NOT)},
                 {0.0, 1.0}),
         program({truth[0], truth[1], truth[2], op(ECUIO_COMPUTED_NOT), in(0),
                  in(1), IF},
                 {0.0, 1.0})},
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

// The step values are a list: anything else past the pushes is refused,
// whatever its place would allow
TEST(ComputedTest, TheCheckerRefusesEveryStepValueNotListed)
{
    const auto listed = [](unsigned s) {
        return (s >= ECUIO_COMPUTED_ADD && s <= ECUIO_COMPUTED_CEIL) ||
               (s >= ECUIO_COMPUTED_LESS && s <= ECUIO_COMPUTED_NOT_EQUAL) ||
               (s >= ECUIO_COMPUTED_ALL && s <= ECUIO_COMPUTED_IF);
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
    EXPECT_EQ(unlisted, 0xE0 - 21) << "21 listed operations";
}

// The machine checks its own bounds, so a program the checker would
// refuse returns no value and reads and writes nothing past its stack
TEST(ComputedTest, AnUncheckedProgramStaysWithinItsStack)
{
    const double inputs[4] = {1, 2, 3, 4};
    double out = 7.0;
    ecuio_computed_t p{};
    p.step_count = 255;
    std::memset(p.steps, k(15), sizeof p.steps);
    EXPECT_FALSE(ecuio_computed_run(p, inputs, &out)) << "36 pushes, 33 run";
    std::memset(p.steps, in(15), sizeof p.steps);
    EXPECT_FALSE(ecuio_computed_run(p, inputs, &out))
        << "an input past the four";
    std::memset(p.steps, op(ECUIO_COMPUTED_IF), sizeof p.steps);
    EXPECT_FALSE(ecuio_computed_run(p, inputs, &out)) << "pops from nothing";
    p = program({in(0), in(1), op(ECUIO_COMPUTED_IF)});
    EXPECT_FALSE(ecuio_computed_run(p, inputs, &out)) << "if over two";
    p = program({in(0), in(1)});
    EXPECT_FALSE(ecuio_computed_run(p, inputs, &out)) << "two left";
    EXPECT_EQ(out, 7.0) << "untouched";
}

} // namespace
