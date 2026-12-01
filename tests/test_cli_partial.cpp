// File/layer: tests/test_cli_partial.cpp | test_cli, Qt-free, C++17
// Testing: UNIT: CliPartialTest (test_cli)
//
// cli/partial_file.h: a partial of the call's own, created exclusively,
// that leaves another writer's partial alone, and the refusal once every
// name is taken. Each case works in a folder of its own under TEMP/TMPDIR,
// removed at the end.

#include "partial_file.h"

#include "temp_name.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

namespace {

struct Folder {
    fs::path root;
    Folder() : root(fs::temp_directory_path() / temp_name("havne-cli-partial"))
    {
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~Folder()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    std::string path(const char* name) const
    {
        return (root / name).generic_u8string();
    }
};

void put(const std::string& name, const std::string& text)
{
    std::ofstream(fs::u8path(name), std::ios::binary) << text;
}

std::string read(const std::string& name)
{
    std::ifstream in(fs::u8path(name), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// Every name taken: refused with EEXIST, nothing made, nothing touched
TEST(CliPartialTest, EveryNameTakenIsRefused)
{
    Folder f;
    const std::string out = f.path("car.json");
    for (unsigned n = 0; n < cli::kPartialTries; ++n) {
        put(cli::partial_name(out, 77, n), std::to_string(n));
    }
    std::string name;
    int e = 0;
    EXPECT_EQ(cli::create_partial(out, 77, &name, &e), nullptr);
    EXPECT_EQ(e, EEXIST);
    for (unsigned n = 0; n < cli::kPartialTries; ++n) {
        EXPECT_EQ(read(cli::partial_name(out, 77, n)), std::to_string(n));
    }
    EXPECT_FALSE(
        fs::exists(fs::u8path(cli::partial_name(out, 77, cli::kPartialTries))));
}

} // namespace
