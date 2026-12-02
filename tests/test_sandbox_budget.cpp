// File/layer: tests/test_sandbox_budget.cpp | UNIT: core/src/wasm_sandbox.h
// Testing: SandboxTest, Qt-free, every tree (build-win32's x86 core too)

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>

#include "sandbox_cases.h"
#include "wasm_builder.h"
#include "wasm_check.h"
#include "wasm_sandbox.h"

namespace {

using namespace wasm_builder;
using namespace sandbox_cases;
using ecuio_wasm::call_end;
using ecuio_wasm::wanted_export;

/* ---- What a budget counts ----
 *
 * One unit for each instruction, and for the work an instruction does
 * beyond itself (third_party/wamr-patches/0001): each byte the runtime
 * scans to find a block's end, each record it walks for a br_table, each
 * 16 stack cells it zeroes or copies. Each case compares the least budget
 * a module's call returns under with that of the same module less the
 * work, so the numbers hold on every machine. */

const wanted_export kRun[] = {{"run", ":"}};

/* A module whose one export, run, is this code */
module running(bytes body)
{
    module m;
    m.memory_min = 1;
    m.memory_max = 1;
    m.funcs.push_back(plain_func("run", std::move(body), false));
    return m;
}

void append(bytes& to, uint32_t times, std::initializer_list<uint8_t> code)
{
    for (uint32_t k = 0; k < times; ++k) {
        to.insert(to.end(), code);
    }
}

/* The least budget under which m's run returns, 0 when none up to 2^24
 * does. Each try is a new instance: a call that runs out ends its own. */
uint32_t least_budget(const module& m)
{
    uint32_t low = 1;
    uint32_t high = 1u << 24;
    {
        Made most(m, kRun, 1);
        if (most.status != ECUIO_OK ||
            most.call(0, {}, high).end != call_end::returned) {
            return 0;
        }
    }
    while (low < high) {
        const uint32_t mid = low + (high - low) / 2;
        Made made(m, kRun, 1);
        if (made.call(0, {}, mid).end == call_end::returned) {
            high = mid;
        } else {
            low = mid + 1;
        }
    }
    return low;
}

TEST(SandboxTest, ABranchToABlockAlreadyFoundCostsNothing)
{
    {
        SCOPED_TRACE("a branch to a block already found costs nothing");
        auto nested = [](uint32_t skipped, uint32_t lead, bool second) {
            const uint8_t depth = 10;
            module m = running({I32_CONST, depth, CALL, 1});
            func again;
            again.params = {I32};
            again.body.assign(lead, NOP);
            if (second) {
                again.body.insert(again.body.end(),
                                  {BLOCK, VOID_BLOCK, BR, 0, END});
                again.body.insert(again.body.end(), 59, NOP);
            }
            again.body.insert(again.body.end(),
                              {BLOCK, VOID_BLOCK, LOCAL_GET, 0, IF, VOID_BLOCK,
                               LOCAL_GET, 0, I32_CONST, 1, I32_SUB, CALL, 1,
                               END, BR, 0});
            again.body.insert(again.body.end(), skipped, NOP);
            again.body.push_back(END);
            m.funcs.push_back(again);
            return m;
        };
        for (bool second : {false, true}) {
            for (uint32_t lead : {0u, 1u}) {
                const uint32_t plain = least_budget(nested(0, lead, second));
                ASSERT_NE(plain, 0u);
                EXPECT_EQ(least_budget(nested(1000, lead, second)),
                          plain + 1000)
                    << "one scan, not one for each level: lead " << lead
                    << ", second " << second;
            }
        }
    }
    {
        SCOPED_TRACE("an instruction the budget cant count is refused");
        const struct {
            const char* what;
            bytes body;
        } uncounted[] = {
            {"memory.fill",
             {I32_CONST, 0, I32_CONST, 0, I32_CONST, 0, 0xFC, 0x0B, 0x00}},
            {"memory.copy",
             {I32_CONST, 0, I32_CONST, 0, I32_CONST, 0, 0xFC, 0x0A, 0x00,
              0x00}},
            {"ref.null", {0xD0, 0x70, DROP}},
            {"return_call", {0x12, 0x00}},
        };
        for (const auto& u : uncounted) {
            const module m = running(u.body);
            ASSERT_EQ(refusal(m.build(), kRun, 1), "")
                << u.what << ": the check judges no instruction";
            Made made(m, kRun, 1);
            EXPECT_EQ(made.status, ECUIO_ERR_LOAD_FAILED) << u.what;
            EXPECT_EQ(made.i, nullptr) << u.what;
            EXPECT_EQ(std::string(made.why).rfind(
                          "the runtime refused the module: ", 0),
                      0u)
                << u.what << ": " << made.why;
        }
    }
    {
        SCOPED_TRACE("a br table costs the records walked to find it");
        auto tabled = [](uint32_t tables) {
            bytes body;
            append(body, 256, {BLOCK, VOID_BLOCK});
            append(body, tables,
                   {BLOCK, VOID_BLOCK, I32_CONST, 1, BR_TABLE, 0x01, 0x80, 0x02,
                    0x00, END});
            append(body, 256, {END});
            return running(body);
        };
        const uint32_t one = least_budget(tabled(1));
        const uint32_t two = least_budget(tabled(2));
        ASSERT_NE(one, 0u);
        ASSERT_GT(two, one + 2);
        const uint32_t each = two - one - 2;
        EXPECT_EQ(least_budget(tabled(40)),
                  one + 39 * each + (40 * 41 / 2 - 1));
    }
}

} // namespace
