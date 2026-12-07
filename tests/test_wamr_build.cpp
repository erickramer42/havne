
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "wasm_builder.h"
#include "wasm_export.h"

namespace {
using wasm_builder::bytes;

class WamrBuildTest : public ::testing::Test
{
protected:
    static constexpr int kFill = 0xA5;
    static std::vector<unsigned int>& memories()
    {
        static std::vector<unsigned int> sizes;
        return sizes;
    }

    void SetUp() override
    {
        RuntimeInitArgs init;
        std::memset(&init, 0, sizeof init);
        init.mem_alloc_type = Alloc_With_Allocator;
        init.mem_alloc_option.allocator.malloc_func =
            reinterpret_cast<void*>(&take);
        init.mem_alloc_option.allocator.realloc_func =
            reinterpret_cast<void*>(&retake);
        init.mem_alloc_option.allocator.free_func =
            reinterpret_cast<void*>(&give);
        memories().clear();
        ASSERT_TRUE(wasm_runtime_full_init(&init));
    }

    void TearDown() override { wasm_runtime_destroy(); }

private:
    static void* take(mem_alloc_usage_t usage, unsigned int n)
    {
        void* p = std::malloc(n);
        if (usage == Alloc_For_LinearMemory && p != nullptr) {
            memories().push_back(n);
            std::memset(p, kFill, n);
        }
        return p;
    }
    static void* retake(mem_alloc_usage_t, bool, void* p, unsigned int n)
    {
        return std::realloc(p, n);
    }
    static void give(mem_alloc_usage_t, void* p) { std::free(p); }
};

struct Instance {
    bytes code;
    char why[128] = {};
    wasm_module_t module = nullptr;
    wasm_module_inst_t inst = nullptr;
    wasm_exec_env_t env = nullptr;

    explicit Instance(const wasm_builder::module& m) : code(m.build())
    {
        module = wasm_runtime_load(
            code.data(), static_cast<uint32_t>(code.size()), why, sizeof why);
        if (module != nullptr) {
            inst =
                wasm_runtime_instantiate(module, 16 * 1024, 0, why, sizeof why);
        }
        if (inst != nullptr) {
            env = wasm_runtime_create_exec_env(inst, 16 * 1024);
        }
    }

    ~Instance()
    {
        if (env != nullptr) {
            wasm_runtime_destroy_exec_env(env);
        }
        if (inst != nullptr) {
            wasm_runtime_deinstantiate(inst);
        }
        if (module != nullptr) {
            wasm_runtime_unload(module);
        }
    }

    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    bool call(const char* name, int limit, uint32_t* args, uint32_t count)
    {
        wasm_function_inst_t f = wasm_runtime_lookup_function(inst, name);
        if (f == nullptr) {
            std::snprintf(why, sizeof why, "no export %s", name);
            return false;
        }
        wasm_runtime_set_instruction_count_limit(env, limit);
        if (wasm_runtime_call_wasm(env, f, count, args)) {
            return true;
        }
        const char* e = wasm_runtime_get_exception(inst);
        std::snprintf(why, sizeof why, "%s", e != nullptr ? e : "no exception");
        return false;
    }
};

bool counts_down(uint32_t n, int limit)
{
    wasm_builder::module m;
    m.funcs.push_back(wasm_builder::countdown_func("countdown"));
    Instance i(m);
    if (i.env == nullptr) {
        ADD_FAILURE() << i.why;
        return false;
    }
    uint32_t args[1] = {n};
    return i.call("countdown", limit, args, 1);
}

int fewest(uint32_t n)
{
    int low = 0;
    int high = 100000;
    EXPECT_TRUE(counts_down(n, high));
    while (high - low > 1) {
        const int mid = low + (high - low) / 2;
        if (counts_down(n, mid)) {
            high = mid;
        } else {
            low = mid;
        }
    }
    return high;
}

TEST_F(WamrBuildTest, TheLimitCountsEveryInstruction)
{
    {
        SCOPED_TRACE("a function runs and an endless loop stops at the "
                     "instruction limit");
        wasm_builder::module m;
        m.funcs.push_back(wasm_builder::add_func("add"));
        m.funcs.push_back(wasm_builder::spin_func("spin"));
        Instance i(m);
        ASSERT_NE(i.env, nullptr) << i.why;
        uint32_t args[2] = {40, 2};
        ASSERT_TRUE(i.call("add", 1000, args, 2)) << i.why;
        EXPECT_EQ(args[0], 42u);
        EXPECT_FALSE(i.call("spin", 100000, nullptr, 0));
        EXPECT_NE(std::string(i.why).find("instruction limit exceeded"),
                  std::string::npos)
            << i.why;
    }
    TearDown();
    SetUp();
    {
        SCOPED_TRACE("the limit counts every instruction");
        const int ten = fewest(10);
        const int twenty = fewest(20);
        EXPECT_EQ(twenty - ten,
                  static_cast<int>(10 * wasm_builder::COUNTDOWN_TURN));
        EXPECT_FALSE(counts_down(20, twenty - 1));
    }
    TearDown();
    SetUp();
    {
        SCOPED_TRACE(
            "a start function runs at instantiate before any limit is set");
        wasm_builder::module m;
        m.funcs.push_back(wasm_builder::store_func("", 7));
        m.start = 0;
        Instance i(m);
        ASSERT_NE(i.env, nullptr) << i.why;
        uint8_t first = 0;
        const uint8_t* memory = static_cast<const uint8_t*>(
            wasm_runtime_addr_app_to_native(i.inst, 0));
        ASSERT_NE(memory, nullptr);
        first = memory[0];
        EXPECT_EQ(first, 7);
    }
    TearDown();
    SetUp();
    {
        SCOPED_TRACE("a modules memory comes from the allocator as given");
        wasm_builder::module m;
        m.memory_min = 3;
        m.memory_max = 3;
        m.funcs.push_back(wasm_builder::add_func("add"));
        Instance i(m);
        ASSERT_NE(i.env, nullptr) << i.why;
        ASSERT_EQ(memories().size(), 1u);
        EXPECT_EQ(memories()[0], 3u * 65536u);
        const uint8_t* memory = static_cast<const uint8_t*>(
            wasm_runtime_addr_app_to_native(i.inst, 0));
        ASSERT_NE(memory, nullptr);
        EXPECT_EQ(memory[0], kFill);
        EXPECT_EQ(memory[3 * 65536 - 1], kFill);
    }
}
} // namespace
