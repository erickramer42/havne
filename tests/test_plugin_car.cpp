// File/layer: tests/test_plugin_car.cpp | C++17, Qt-free, every platform
// Testing: UNIT: PluginTest (test_signals)
//
// The made-up whole car, plugins/example-car (ADR-0065 section 10): 18
// modules on made-up addresses, read whole with no car. Its package as it
// is on disk, its set, its gauges and its written copy, and the simulated
// ECU answering every module of it at once.

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>
#include <ecuio/profile.h>
#include <ecuio/signals.h>
#include <ecuio/sim.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifndef ECUIO_PLUGINS_DIR
#error                                                                         \
    "tests/CMakeLists.txt defines ECUIO_PLUGINS_DIR, the repository's plugins/"
#endif

namespace {

constexpr uint32_t kModules = 18;
const char* const kIds[kModules] = {
    "pcm",  "tcm",  "abs", "eps", "bcm",  "ipc",  "hvac", "srs",   "gw",
    "tpms", "sccm", "ddm", "pdm", "seat", "park", "cam",  "radar", "audio"};

/* The package's files as they are on disk, LF or CRLF */
struct Car {
    std::map<std::string, std::string> files;

    static std::string slurp(const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        EXPECT_TRUE(in.good()) << path;
        std::ostringstream s;
        s << in.rdbuf();
        return s.str();
    }

    Car()
    {
        const std::string root =
            std::string(ECUIO_PLUGINS_DIR) + "/example-car/";
        files["manifest.json"] = slurp(root + "manifest.json");
        files["fixtures/values.json"] = slurp(root + "fixtures/values.json");
        for (const char* id : kIds) {
            const std::string p = std::string("data/") + id + ".json";
            files[p] = slurp(root + p);
        }
    }

    static int read(void* user, const char* path, const char** bytes,
                    size_t* length)
    {
        auto* self = static_cast<Car*>(user);
        auto it = self->files.find(path);
        if (it == self->files.end()) {
            return 1;
        }
        *bytes = it->second.data();
        *length = it->second.size();
        return 0;
    }
};

struct PluginFree {
    void operator()(ecuio_plugin_t* p) const
    {
        EXPECT_EQ(ecuio_plugin_free(p), ECUIO_OK);
    }
};
using Plugin = std::unique_ptr<ecuio_plugin_t, PluginFree>;

Plugin load(Car& car)
{
    ecuio_plugin_t* p = nullptr;
    const std::string& m = car.files["manifest.json"];
    EXPECT_EQ(ecuio_plugin_load(m.data(), m.size(), &Car::read, &car, &p),
              ECUIO_OK)
        << ecuio_last_error_detail();
    return Plugin(p);
}

} // namespace

// A format 3 file that needs one of the car's keys, merged after the car,
// leaves the 18 modules named by the car (the earliest part that names one)
TEST(PluginTest, TheMadeUpCarKeepsItsNamesThroughAMerge)
{
    static const char kNeeding[] =
        R"({"havne_signals":3,"name":"A trip file","source":{"name":"made up"},)"
        R"("needs":["abs_wheel_fl"],"signals":[{"key":"trip_wheel",)"
        R"("name":"Trip wheel","kind":"computed","expr":"abs_wheel_fl * 2"}]})";
    Car car;
    Plugin p = load(car);
    ASSERT_NE(p, nullptr);
    const ecuio_signal_file_t* base = ecuio_plugin_variant_file(p.get(), 0);
    ASSERT_NE(base, nullptr);
    ecuio_signal_file_t* needing = nullptr;
    ASSERT_EQ(ecuio_signal_file_load_with(kNeeding, sizeof kNeeding - 1, 0,
                                          &needing),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_signal_file_t* parts[2] = {base, needing};
    ecuio_signal_file_t* merged = nullptr;
    ASSERT_EQ(ecuio_signal_file_merge(parts, 2, nullptr, &merged), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_NE(ecuio_signal_file_find(merged, "trip_wheel"), nullptr);
    ASSERT_EQ(ecuio_signal_file_set(merged)->channel_count, kModules);
    for (uint32_t i = 0; i < kModules; ++i) {
        SCOPED_TRACE(kIds[i]);
        ecuio_signal_module_t m{};
        m.struct_size = sizeof m;
        ASSERT_EQ(ecuio_signal_file_module(merged, i, &m), ECUIO_OK);
        ecuio_signal_module_t own{};
        own.struct_size = sizeof own;
        ASSERT_EQ(ecuio_signal_file_module(base, i, &own), ECUIO_OK);
        EXPECT_STRNE(m.name, "");
        EXPECT_STREQ(m.name, own.name);
        EXPECT_EQ(m.part, 0u);
    }
    ecuio_signal_file_free(merged);
    ecuio_signal_file_free(needing);
}
