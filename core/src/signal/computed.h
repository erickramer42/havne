// File/layer: core/src/signal/computed.h | C++17, Qt-free, every platform, pure
// Testing: UNIT: ComputedTest, SignalTablesTest (test_signals); CoreTest
//          (test_core); FUZZ: fuzz_computed
//
// A computed def's program (ADR-0051, ecuio_computed_t in
// signals.h): the checker the validator runs once, and the stack
// machine the worker runs per frame, which allocates nothing. Every
// step is exact or correctly rounded under IEEE 754, so a program gives
// the same bits on every platform; min and max are comparisons here,
// never fmin and fmax, whose answer for -0 against +0 is the library's.
// And the walk from a computed def to the number defs under it, and the
// age a number input is read within, which the decoder and
// ecuio_signal_file_evaluate share.

#ifndef ECUIO_COMPUTED_H
#define ECUIO_COMPUTED_H

#include <ecuio/signals.h>

#include <math.h>

/* Whether a step is a push of an input or a constant, and its index */
inline bool ecuio_computed_is_push(uint8_t step, uint8_t kind)
{
    return (step & 0xF0u) == kind;
}

/* The bound a number input's age is held to: its own, or the default */
inline uint64_t ecuio_computed_bound_us(uint32_t max_age_us)
{
    return max_age_us != 0 ? max_age_us : ECUIO_VALUE_STALE_US;
}

/* Whether a value that old still counts: one at its bound does */
inline bool ecuio_computed_fresh(uint64_t age_us, uint64_t bound_us)
{
    return age_us <= bound_us;
}

/* What an operation takes and gives: takes values off the top, bit k of
 * truths set when the k-th of them from the deepest is a truth */
struct ecuio_computed_shape {
    uint8_t takes;
    uint8_t truths;
    bool gives_truth;
};

/* An operation's shape; false for a push or a step value not listed */
inline bool ecuio_computed_shape_of(uint8_t step, ecuio_computed_shape* out)
{
    if (step >= ECUIO_COMPUTED_ADD && step <= ECUIO_COMPUTED_MAX) {
        *out = {2, 0x0u, false};
    } else if (step >= ECUIO_COMPUTED_ABS && step <= ECUIO_COMPUTED_CEIL) {
        *out = {1, 0x0u, false};
    } else if (step >= ECUIO_COMPUTED_LESS &&
               step <= ECUIO_COMPUTED_NOT_EQUAL) {
        *out = {2, 0x0u, true};
    } else if (step == ECUIO_COMPUTED_ALL || step == ECUIO_COMPUTED_ANY) {
        *out = {2, 0x3u, true};
    } else if (step == ECUIO_COMPUTED_NOT) {
        *out = {1, 0x1u, true};
    } else if (step == ECUIO_COMPUTED_IF) {
        *out = {3, 0x1u, false};
    } else if (step == ECUIO_COMPUTED_SMOOTH) {
        *out = {2, 0x0u, false};
    } else if (step >= ECUIO_COMPUTED_PREV && step <= ECUIO_COMPUTED_TOTAL) {
        *out = {1, 0x0u, false};
    } else {
        return false;
    }
    return true;
}

inline uint32_t ecuio_computed_past_reads(
    const ecuio_computed_t& program, uint16_t reads[ECUIO_COMPUTED_MAX_PAST])
{
    uint16_t stack[ECUIO_COMPUTED_MAX_STEPS];
    uint32_t depth = 0;
    uint32_t calls = 0;
    const uint32_t steps = program.step_count <= ECUIO_COMPUTED_MAX_STEPS
                               ? program.step_count
                               : ECUIO_COMPUTED_MAX_STEPS;
    for (uint32_t i = 0; i < steps; ++i) {
        const uint8_t s = program.steps[i];
        if (ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_INPUT)) {
            stack[depth++] = static_cast<uint16_t>(1u << (s & 0x0Fu));
            continue;
        }
        if (ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_CONSTANT)) {
            stack[depth++] = 0;
            continue;
        }
        ecuio_computed_shape shape{};
        if (!ecuio_computed_shape_of(s, &shape) || depth < shape.takes) {
            break;
        }
        depth -= shape.takes;
        uint16_t read = 0;
        for (uint32_t k = 0; k < shape.takes; ++k) {
            read = static_cast<uint16_t>(read | stack[depth + k]);
        }
        if (s >= ECUIO_COMPUTED_PREV && s <= ECUIO_COMPUTED_TOTAL &&
            calls++ < ECUIO_COMPUTED_MAX_PAST) {
            reads[calls - 1] = stack[depth];
        }
        stack[depth++] = read;
    }
    return calls;
}

inline bool ecuio_computed_past_ok(const ecuio_computed_t& program)
{
    uint16_t reads[ECUIO_COMPUTED_MAX_PAST] = {};
    const uint32_t calls = ecuio_computed_past_reads(program, reads);
    bool ok = calls <= ECUIO_COMPUTED_MAX_PAST;
    for (uint32_t j = 0; ok && j < calls; ++j) {
        ok = reads[j] != 0;
    }
    for (uint32_t i = 1; ok && i < program.step_count &&
                         i < ECUIO_COMPUTED_MAX_STEPS;
         ++i) {
        const uint8_t seconds = program.steps[i - 1];
        if (program.steps[i] == ECUIO_COMPUTED_SMOOTH) {
            const double c = program.constants[seconds & 0x0Fu];
            ok = ecuio_computed_is_push(seconds, ECUIO_COMPUTED_PUSH_CONSTANT) &&
                 c >= ECUIO_COMPUTED_SMOOTH_MIN_S &&
                 c <= ECUIO_COMPUTED_SMOOTH_MAX_S;
        }
    }
    return ok;
}

/* Whether program runs to one number: its counts in range, every step
 * listed, every index within its count, each operation given the
 * values and types it takes, one number at the end, its constants
 * finite, its age bounds in range, and every byte past a count, and the
 * reserved ones, zero. The inputs' ids are the set's to check. */
inline bool ecuio_computed_check(const ecuio_computed_t& program)
{
    const uint32_t inputs = program.input_count;
    const uint32_t steps = program.step_count;
    const uint32_t constants = program.constant_count;
    if (inputs < 1 || inputs > ECUIO_COMPUTED_MAX_INPUTS || steps < 1 ||
        steps > ECUIO_COMPUTED_MAX_STEPS ||
        constants > ECUIO_COMPUTED_MAX_CONSTANTS || program.reserved0 != 0) {
        return false;
    }
    for (uint32_t i = 0; i < 4; ++i) {
        if (program.reserved[i] != 0) {
            return false;
        }
    }
    for (uint32_t i = 0; i < ECUIO_COMPUTED_MAX_INPUTS; ++i) {
        const uint32_t age = program.max_age_us[i];
        if (i >= inputs) {
            if (program.input_ids[i] != 0 || age != 0) {
                return false;
            }
        } else if (age != 0 && (age < ECUIO_COMPUTED_MIN_AGE_US ||
                                age > ECUIO_COMPUTED_MAX_AGE_US)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < ECUIO_COMPUTED_MAX_CONSTANTS; ++i) {
        const double c = program.constants[i];
        /* Zero after the count is +0.0: -0.0's sign bit is a byte that
         * isn't zero */
        if (i >= constants ? (c != 0.0 || signbit(c)) : !isfinite(c)) {
            return false;
        }
    }
    for (uint32_t i = steps; i < sizeof program.steps; ++i) {
        if (program.steps[i] != 0) {
            return false;
        }
    }
    /* Bit d set: the value at depth d is a truth. At most one value per
     * step, so 33 bits. */
    uint64_t truths = 0;
    uint32_t depth = 0;
    for (uint32_t i = 0; i < steps; ++i) {
        const uint8_t s = program.steps[i];
        if (ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_INPUT) ||
            ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_CONSTANT)) {
            const bool input =
                ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_INPUT);
            if ((s & 0x0Fu) >= (input ? inputs : constants)) {
                return false;
            }
            truths &= ~(uint64_t{1} << depth);
            ++depth;
            continue;
        }
        ecuio_computed_shape shape{};
        if (!ecuio_computed_shape_of(s, &shape) || depth < shape.takes) {
            return false;
        }
        depth -= shape.takes;
        for (uint32_t k = 0; k < shape.takes; ++k) {
            const bool truth = ((truths >> (depth + k)) & 1u) != 0;
            if (truth != (((shape.truths >> k) & 1u) != 0)) {
                return false;
            }
        }
        truths &= ~(uint64_t{1} << depth);
        truths |= uint64_t{shape.gives_truth} << depth;
        ++depth;
    }
    return depth == 1 && (truths & 1u) == 0 && ecuio_computed_past_ok(program);
}

inline double ecuio_computed_number(uint8_t s, double a, double b)
{
    double v = 0.0;
    switch (s) {
    case ECUIO_COMPUTED_ADD:
        v = a + b;
        break;
    case ECUIO_COMPUTED_SUBTRACT:
        v = a - b;
        break;
    case ECUIO_COMPUTED_MULTIPLY:
        v = a * b;
        break;
    case ECUIO_COMPUTED_DIVIDE:
        v = a / b;
        break;
    case ECUIO_COMPUTED_MIN:
        v = b < a ? b : a;
        break;
    case ECUIO_COMPUTED_MAX:
        v = b > a ? b : a;
        break;
    case ECUIO_COMPUTED_ABS:
        v = fabs(a);
        break;
    case ECUIO_COMPUTED_SQRT:
        /* NaN below zero, so no value; sqrt(-0) is -0 */
        v = a < 0.0 ? NAN : sqrt(a);
        break;
    case ECUIO_COMPUTED_ROUND:
        /* Half away from zero, whatever the rounding mode */
        v = round(a);
        break;
    case ECUIO_COMPUTED_FLOOR:
        v = floor(a);
        break;
    case ECUIO_COMPUTED_CEIL:
        v = ceil(a);
        break;
    case ECUIO_COMPUTED_LESS:
        v = a < b ? 1.0 : 0.0;
        break;
    case ECUIO_COMPUTED_LESS_EQUAL:
        v = a <= b ? 1.0 : 0.0;
        break;
    case ECUIO_COMPUTED_GREATER:
        v = a > b ? 1.0 : 0.0;
        break;
    case ECUIO_COMPUTED_GREATER_EQUAL:
        v = a >= b ? 1.0 : 0.0;
        break;
    case ECUIO_COMPUTED_EQUAL:
        v = a == b ? 1.0 : 0.0;
        break;
    case ECUIO_COMPUTED_NOT_EQUAL:
        v = a != b ? 1.0 : 0.0;
        break;
    default: /* ECUIO_COMPUTED_NOT */
        v = a == 0.0 ? 1.0 : 0.0;
        break;
    }
    return v;
}

inline bool ecuio_computed_is_past(uint8_t step)
{
    return step >= ECUIO_COMPUTED_PREV && step <= ECUIO_COMPUTED_TOTAL;
}

struct ecuio_computed_slot {
    double value;
    bool has;
    bool fed;
};

struct ecuio_computed_past {
    double last;
    uint64_t last_us;
    double out;
    uint32_t sampled;
    uint32_t has_out;
};
static_assert(sizeof(ecuio_computed_past) == 32,
              "a past call's 32 bytes, the reader's memory bound");

struct ecuio_computed_now {
    uint64_t time_us;
    uint8_t fed;
    const uint64_t* join_us;
    ecuio_computed_past* past;
};

inline ecuio_computed_slot ecuio_computed_apply(uint8_t s, uint32_t takes,
                                                const ecuio_computed_slot* x)
{
    ecuio_computed_slot r{0.0, false, false};
    if (s == ECUIO_COMPUTED_IF) {
        if (x[0].has) {
            r = x[0].value != 0.0 ? x[1] : x[2];
        }
    } else if (s == ECUIO_COMPUTED_ALL || s == ECUIO_COMPUTED_ANY) {
        /* A part that settles it wins over a part with no value */
        const double settles = s == ECUIO_COMPUTED_ALL ? 0.0 : 1.0;
        if ((x[0].has && x[0].value == settles) ||
            (x[1].has && x[1].value == settles)) {
            r = {settles, true, false};
        } else if (x[0].has && x[1].has) {
            r = {1.0 - settles, true, false};
        }
    } else if (x[0].has && (takes < 2 || x[1].has)) {
        const double a = x[0].value;
        const double b = takes < 2 ? 0.0 : x[1].value;
        const double v = ecuio_computed_number(s, a, b);
        /* A step that isn't finite has no value even if a later one
         * would make it finite again: 1 / (1 / 0) is no value */
        r = {v, isfinite(v), false};
    }
    return r;
}

inline ecuio_computed_slot ecuio_computed_past_step(
    uint8_t s, const ecuio_computed_slot* x, const ecuio_computed_now* now,
    uint32_t call)
{
    ecuio_computed_past first{};
    ecuio_computed_past& p = now != nullptr ? now->past[call] : first;
    const uint64_t t = now != nullptr ? now->time_us : 0;
    const uint64_t join = now != nullptr ? now->join_us[call] : 0;
    const bool sample = x[0].has && x[0].fed;
    if (sample && !isfinite(x[0].value)) {
        return {0.0, false, false};
    }
    const bool after = p.sampled == 0 || t > p.last_us;
    if (!sample || !after) {
        const bool held =
            p.has_out != 0 && (s == ECUIO_COMPUTED_TOTAL || !after ||
                               ecuio_computed_fresh(t - p.last_us, join));
        if (sample) {
            p.last = x[0].value;
        }
        return {p.out, held, false};
    }
    const double v = x[0].value;
    const bool joined =
        p.sampled != 0 && ecuio_computed_fresh(t - p.last_us, join);
    const double dt = static_cast<double>(t - p.last_us) / 1e6;
    ecuio_computed_past next{v, t, v, 1u, 1u};
    if (s == ECUIO_COMPUTED_PREV || s == ECUIO_COMPUTED_RATE) {
        next.has_out = joined ? 1u : 0u;
        next.out = !joined                  ? 0.0
                   : s == ECUIO_COMPUTED_PREV ? p.last
                                              : (v - p.last) / dt;
    } else if (s == ECUIO_COMPUTED_SMOOTH && joined && p.has_out != 0) {
        next.out = p.out + (v - p.out) * (dt / (x[1].value + dt));
    } else if (s == ECUIO_COMPUTED_TOTAL) {
        const double sum = p.has_out != 0 ? p.out : 0.0;
        next.out = joined ? sum + (p.last + v) / 2.0 * dt : sum;
    }
    if (next.has_out != 0 && !isfinite(next.out)) {
        return {0.0, false, false};
    }
    p = next;
    return {p.out, p.has_out != 0, false};
}

/* Runs a checked program: true with *out written, false for no value.
 * A NaN input has no value (the decoder passes NaN for one past its age
 * bound or never seen); an infinite one is a value, as in format 1,
 * where 1 / inf is 0. A number step whose result isn't finite has no
 * value, and so has a program that ends with one. Stack bounds are
 * checked again, so an unchecked program can't reach past it. */
inline bool ecuio_computed_run(const ecuio_computed_t& program,
                               const double inputs[ECUIO_COMPUTED_MAX_INPUTS],
                               double* out,
                               const ecuio_computed_now* now = nullptr)
{
    /* A step pushes one value at most, so the stack can't outgrow the
     * steps; a checked program reaches half of them, rounded up */
    ecuio_computed_slot stack[ECUIO_COMPUTED_MAX_STEPS];
    uint32_t depth = 0;
    uint32_t calls = 0;
    const uint32_t steps = program.step_count <= ECUIO_COMPUTED_MAX_STEPS
                               ? program.step_count
                               : ECUIO_COMPUTED_MAX_STEPS;
    for (uint32_t i = 0; i < steps; ++i) {
        const uint8_t s = program.steps[i];
        const uint32_t index = s & 0x0Fu;
        if (ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_INPUT)) {
            if (index >= ECUIO_COMPUTED_MAX_INPUTS) {
                return false;
            }
            const bool fed =
                now == nullptr || ((now->fed >> index) & 1u) != 0;
            stack[depth++] = {inputs[index], !isnan(inputs[index]), fed};
            continue;
        }
        if (ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_CONSTANT)) {
            const double c = program.constants[index];
            stack[depth++] = {c, isfinite(c), false};
            continue;
        }
        ecuio_computed_shape shape{};
        const bool past = ecuio_computed_is_past(s);
        if (!ecuio_computed_shape_of(s, &shape) || depth < shape.takes ||
            (past && calls >= ECUIO_COMPUTED_MAX_PAST)) {
            return false;
        }
        depth -= shape.takes;
        const ecuio_computed_slot* x = &stack[depth];
        bool fed = false;
        for (uint32_t k = 0; k < shape.takes; ++k) {
            fed = fed || x[k].fed;
        }
        ecuio_computed_slot r =
            past ? ecuio_computed_past_step(s, x, now, calls++)
                 : ecuio_computed_apply(s, shape.takes, x);
        r.fed = fed;
        stack[depth++] = r;
    }
    if (depth != 1 || !stack[0].has || !isfinite(stack[0].value)) {
        return false;
    }
    *out = stack[0].value;
    return true;
}

/* Whether program has no value whatever its other inputs are while the
 * inputs in gone (bit k for input k) have none (ADR-0062): a
 * push is its input's lack, a constant never lacks, if lacks with its
 * predicate or both branches, all and any with both parts, any other step
 * with either part. Each step's parts are judged apart, so a predicate
 * that is constant or tied to a branch's input can leave a program
 * without a value that this doesn't see. A program whose steps don't run
 * to one value lacks one with any input gone, so one read wrong never
 * hides an input. */
inline bool ecuio_computed_lacks(const ecuio_computed_t& program, uint8_t gone)
{
    const uint32_t inputs = program.input_count < ECUIO_COMPUTED_MAX_INPUTS
                                ? program.input_count
                                : ECUIO_COMPUTED_MAX_INPUTS;
    const bool any_gone = (gone & ((1u << inputs) - 1u)) != 0;
    bool stack[ECUIO_COMPUTED_MAX_STEPS];
    uint32_t depth = 0;
    const uint32_t steps = program.step_count;
    if (steps < 1 || steps > ECUIO_COMPUTED_MAX_STEPS) {
        return any_gone;
    }
    for (uint32_t i = 0; i < steps; ++i) {
        const uint8_t s = program.steps[i];
        if (ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_INPUT)) {
            if ((s & 0x0Fu) >= inputs) {
                return any_gone;
            }
            stack[depth++] = ((gone >> (s & 0x0Fu)) & 1u) != 0;
            continue;
        }
        if (ecuio_computed_is_push(s, ECUIO_COMPUTED_PUSH_CONSTANT)) {
            stack[depth++] = false;
            continue;
        }
        ecuio_computed_shape shape{};
        if (!ecuio_computed_shape_of(s, &shape) || depth < shape.takes) {
            return any_gone;
        }
        depth -= shape.takes;
        const bool* x = &stack[depth];
        bool lacks = false;
        if (s == ECUIO_COMPUTED_IF) {
            lacks = x[0] || (x[1] && x[2]);
        } else if (s == ECUIO_COMPUTED_ALL || s == ECUIO_COMPUTED_ANY) {
            lacks = x[0] && x[1];
        } else {
            lacks = x[0] || (shape.takes > 1 && x[1]);
        }
        stack[depth++] = lacks;
    }
    return depth == 1 ? stack[0] : any_gone;
}

/* Marks in place (a byte per def of set) the defs each marked computed
 * def reads, and theirs in turn, down to the number defs under it
 * (ADR-0062): what a focus on a computed signal keeps asked. A marked
 * def stays marked. At most ECUIO_COMPUTED_MAX_DEPTH passes, no
 * recursion and no allocation; a set the validator passed is walked
 * whole. */
inline void ecuio_computed_mark_leaves(const ecuio_signal_set_t* set,
                                       uint8_t* marks)
{
    if (set == nullptr || set->defs == nullptr || marks == nullptr) {
        return;
    }
    for (uint32_t pass = 0; pass < ECUIO_COMPUTED_MAX_DEPTH; ++pass) {
        bool more = false;
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            if (marks[i] == 0 || (d.flags & ECUIO_DEF_FLAG_COMPUTED) == 0 ||
                d.table_first >= set->computed_count) {
                continue;
            }
            const ecuio_computed_t& c = set->computed[d.table_first];
            for (uint32_t k = 0; k < c.input_count; ++k) {
                for (uint32_t j = 0; j < set->count; ++j) {
                    if (set->defs[j].id == c.input_ids[k] && marks[j] == 0) {
                        marks[j] = 1;
                        more = true;
                    }
                }
            }
        }
        if (!more) {
            break;
        }
    }
}

#endif /* ECUIO_COMPUTED_H */
