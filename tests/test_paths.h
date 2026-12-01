#ifndef ECUIO_TESTS_TEST_PATHS_H
#define ECUIO_TESTS_TEST_PATHS_H

#include <cstdio>
#include <cstdlib>
#include <string>

namespace test_paths {

inline const char* env(const char* name)
{
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] == '\0') {
        std::fprintf(stderr, "%s is not set: run this test through ctest\n",
                     name);
        std::abort();
    }
    return value;
}

inline std::string source(const char* relative)
{
    return std::string(env("HAVNE_TEST_SOURCE_DIR")) + "/" + relative;
}

}  // namespace test_paths

#define ECUIO_REPLAY_FIXTURES test_paths::source("tests/fixtures/replay")
#define ECUIO_SIGNAL_FIXTURES test_paths::source("tests/fixtures/signals")
#define ECUIO_PLUGINS_DIR test_paths::source("plugins")
#define ECUIO_GOLDEN_RECORDING \
    test_paths::source("tests/golden/recording/replay-obd2")
#define ECUIO_IMPORT_FIXTURES test_paths::source("tests/fixtures/import")
#define ECUIO_TEST_FIXTURES test_paths::source("tests/fixtures")
#define ECUIO_OBD2_TABLE test_paths::source("tests/fixtures/obd2/service01.csv")
#define ECUIO_OBD2_MONITORS \
    test_paths::source("tests/fixtures/obd2/monitors.csv")
#define ECUIO_LAYOUT_CORPUS test_paths::source("tests/data/layouts")
#define ECUIO_PLUGIN_FIXTURES test_paths::source("tests/fixtures/plugins")
#define ECUIO_RECORDING_FIXTURES test_paths::source("tests/fixtures/recording")
#define ECUIO_OBDB_FIXTURE \
    test_paths::source("tests/fixtures/obdb/example-car.json")
#define ECUIO_VEHICLEBOOK_CORPUS test_paths::source("tests/data/vehiclebook")
#define ECUIO_QML_TESTS test_paths::source("tests/qml")
#define FAKE_J2534_DLL_PATH test_paths::env("FAKE_J2534_DLL_PATH")
#define HAVNE_CLI_PATH test_paths::env("HAVNE_CLI_PATH")

#endif
