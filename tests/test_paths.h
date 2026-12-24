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

#define TEST_SOURCE(rel) test_paths::source(rel)
#define ECUIO_REPLAY_FIXTURES TEST_SOURCE("tests/fixtures/replay")
#define ECUIO_SIGNAL_FIXTURES TEST_SOURCE("tests/fixtures/signals")
#define ECUIO_PLUGINS_DIR TEST_SOURCE("plugins")
#define ECUIO_GOLDEN_RECORDING TEST_SOURCE("tests/golden/recording/replay-obd2")
#define ECUIO_IMPORT_FIXTURES TEST_SOURCE("tests/fixtures/import")
#define ECUIO_TEST_FIXTURES TEST_SOURCE("tests/fixtures")
#define ECUIO_OBD2_TABLE TEST_SOURCE("tests/fixtures/obd2/service01.csv")
#define ECUIO_OBD2_MONITORS TEST_SOURCE("tests/fixtures/obd2/monitors.csv")
#define ECUIO_OBD2_SCALING                                                     \
    TEST_SOURCE("tests/fixtures/obd2/service06_scaling.csv")
#define ECUIO_LAYOUT_CORPUS TEST_SOURCE("tests/data/layouts")
#define ECUIO_PLUGIN_FIXTURES TEST_SOURCE("tests/fixtures/plugins")
#define ECUIO_RECORDING_FIXTURES TEST_SOURCE("tests/fixtures/recording")
#define ECUIO_OBDB_FIXTURE TEST_SOURCE("tests/fixtures/obdb/example-car.json")
#define ECUIO_VEHICLEBOOK_CORPUS TEST_SOURCE("tests/data/vehiclebook")
#define ECUIO_QML_TESTS TEST_SOURCE("tests/qml")
#define FAKE_J2534_DLL_PATH test_paths::env("FAKE_J2534_DLL_PATH")
#define HAVNE_CLI_PATH test_paths::env("HAVNE_CLI_PATH")

#endif
