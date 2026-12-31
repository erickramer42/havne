
#include "plugin_conversation_support.h"

#include "json.h"

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "../../test_paths.h"

namespace {
using conversation_test::Folder;
using conversation_test::Made;
using conversation_test::Plugin;

std::string read_file(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

struct DiskFolder {
    std::string root;
    std::map<std::string, std::string> files;
    std::vector<std::string> asked;

    static int read(void* user, const char* path, const char** bytes,
                    size_t* length)
    {
        auto* self = static_cast<DiskFolder*>(user);
        std::ifstream in(self->root + "/" + path, std::ios::binary);
        if (!in.good()) {
            return 1;
        }
        std::ostringstream s;
        s << in.rdbuf();
        if (self->files.count(path) == 0) {
            self->asked.emplace_back(path);
        }
        std::string& kept = self->files[path];
        kept = s.str();
        *bytes = kept.data();
        *length = kept.size();
        return 0;
    }

    Plugin load()
    {
        const std::string m = read_file(root + "/manifest.json");
        files["manifest.json"] = m;
        ecuio_plugin_t* p = nullptr;
        EXPECT_EQ(
            ecuio_plugin_load(m.data(), m.size(), &DiskFolder::read, this, &p),
            ECUIO_OK)
            << root << ": " << ecuio_last_error_detail();
        return Plugin(p);
    }
};

std::string hex_of(const ecuio_plugin_t* plugin)
{
    ecuio_plugin_fingerprint_t f;
    std::memset(&f, 0xA5, sizeof f);
    f.struct_size = sizeof f;
    EXPECT_EQ(ecuio_plugin_fingerprint(plugin, &f), ECUIO_OK);
    EXPECT_EQ(f.struct_size, sizeof f);
    EXPECT_EQ(f.flags, 0u);
    for (const uint32_t r : f.reserved) {
        EXPECT_EQ(r, 0u);
    }
    return ecuio_sha256::hex(f.fingerprint);
}

std::string hex_of(const Plugin& p)
{
    return p == nullptr ? std::string("(not loaded)") : hex_of(p.get());
}

std::string packed_hex(const std::string& text)
{
    return hex_of(conversation_test::load_packed(text));
}

} // namespace

TEST(PluginFingerprintTest, EveryCommittedFormat3PackageKeepsItsFingerprint)
{
    const std::map<std::string, std::string> folders = {
        {ECUIO_PLUGINS_DIR + "/example-conversation",
         "7014dbbb0ffd8af7a5da6469440688987f2a0a771e22fd3311d697783b0b89d6"},
    };
    for (const auto& [root, want] : folders) {
        DiskFolder folder{root, {}, {}};
        EXPECT_EQ(hex_of(folder.load()), want) << root;
    }
    const std::map<std::string, std::string> packed = {
        {"operation.json",
         "0fb859be5255eff5c50292bac3fd726c6b127a86d7eedfd586247ea8a930f1f8"},
        {"operation-download.json",
         "d94f723f81b6c31e75870952a6eccfb5821b1a26deece67f4bfd28cd69190bf5"},
        {"talker3.json",
         "db4d12bbe83a964b459ad80c43f8f190c586ed452b55c004028a49c6ef97b1f5"},
    };
    for (const auto& [name, want] : packed) {
        EXPECT_EQ(packed_hex(read_file(ECUIO_TEST_FIXTURES + "/plugins/" + name)),
                  want)
            << name;
    }
}

TEST(PluginFingerprintTest, ThePinnedValuesAreWorkedOutApartFromCore)
{
    {
        SCOPED_TRACE("the pinned values are worked out apart from core");
        const std::map<std::string, std::string> pinned = {
            {ECUIO_PLUGINS_DIR + "/example-sim",
             "9ec09651c19a68286e0deb6b643fe89942bc90eff1b90b39ddacd68d5766e4c"
             "a"},
            {ECUIO_PLUGINS_DIR + "/example-car",
             "4c7c1b37288f46e98e9812ad9bac8853c759f624c6e3c754fa0a6e943dff478"
             "b"},
            {ECUIO_TEST_FIXTURES + "/plugins/pages",
             "a1f52730702a0955c3c9cbf1b25a94c373667cd4f2e43cb4e0ab3980b6ad88b"
             "f"},
        };
        for (const auto& [root, want] : pinned) {
            DiskFolder folder{root, {}, {}};
            EXPECT_EQ(hex_of(folder.load()), want) << root;
        }
        EXPECT_EQ(
            packed_hex(
                read_file(ECUIO_TEST_FIXTURES + "/plugins/conversation.json")),
            "23cac2cf723f2eecd98bc783aa3de88373590d076b2b5e4679d0f442aab60e3a");
    }
    {
        SCOPED_TRACE("the getter refuses what it cant fill");
        const Made made;
        const Plugin p = conversation_test::load_packed(made.json());
        ASSERT_NE(p, nullptr);
        ecuio_plugin_fingerprint_t f;
        std::memset(&f, 0xA5, sizeof f);
        f.struct_size = sizeof f;
        EXPECT_EQ(ecuio_plugin_fingerprint(nullptr, &f),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_plugin_fingerprint(p.get(), nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
        f.struct_size = sizeof f - 1;
        EXPECT_EQ(ecuio_plugin_fingerprint(p.get(), &f),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(f.struct_size, sizeof f - 1);
        EXPECT_EQ(f.fingerprint[0], 0xA5);
    }
}
