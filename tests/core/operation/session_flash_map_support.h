#ifndef ECUIO_TESTS_SESSION_FLASH_MAP_SUPPORT_H
#define ECUIO_TESTS_SESSION_FLASH_MAP_SUPPORT_H

#include "session_flash_support.h"

#include "plugin/plugin_loader.h"

#include <ecuio/plugin.h>

#include <cstdio>
#include <string>
#include <vector>

namespace flash_map {
using namespace session_flash;

constexpr uint32_t kWindow = 0x4000;
constexpr uint32_t kMarkAt = 0x10;
constexpr uint32_t kOtherMarkAt = 0x20;

inline const char kHardware[] = "4841564E4553494D2D48572D30303031";
inline const char kOtherHardware[] = "4841564E4553494D2D48572D30303032";

inline conversation_test::bytes key_module()
{
    using namespace wasm_builder;
    module m;
    m.memory_max = 1;
    m.funcs.push_back(plain_func("ecuio_abi", {I32_CONST, 2}));
    m.funcs.push_back(plain_func("ecuio_buffer", {I32_CONST, 0x80, 0x08}));
    func key;
    key.params = {I32, I32};
    key.results = {I32};
    key.body = {I32_CONST, 4};
    key.exported = "key";
    m.funcs.push_back(key);
    return m.build();
}

struct Map {
    std::string id = "map-a";
    std::string hardware = kHardware;
    std::string mark = "4142";
    std::string mark_at = "00080010";
    std::string marks;
    std::string window = R"("file": {"address": "00080000", "bytes": 16384}, )";

    std::string json() const
    {
        const std::string held =
            marks.empty() ? R"("marks": [{"address": ")" + mark_at +
                                R"(", "values": [")" + mark + R"("]}], )"
                          : marks;
        return R"({"id": ")" + id + R"(", "did": "D220", "values": [")" +
               hardware +
               R"("], "erase": ["FF00"], "address_bytes": 4, )"
               R"("size_bytes": 4, )" +
               window + held +
               R"("ranges": [{"name": "boot", "kind": "boot", )"
               R"("address": "0007F000", "bytes": 4096}, {"name": "cal", )"
               R"("kind": "flash", "address": "00080000", "bytes": 4096, )"
               R"("erase_unit": 4096}, {"name": "app", "kind": "flash", )"
               R"("address": "00081000", "bytes": 4096, "erase_unit": 4096}, )"
               R"({"name": "ram", "kind": "ram", "address": "00F00000", )"
               R"("bytes": 16384}]})";
    }
};

struct Package {
    std::vector<Map> maps = {Map{},
                             Map{"map-b", kOtherHardware, "4344", "00080020"}};
    std::string regions = R"(["cal", "app"])";

    std::string json() const
    {
        const conversation_test::bytes key = key_module();
        std::string memory;
        for (const Map& m : maps) {
            memory += (memory.empty() ? "" : ", ") + m.json();
        }
        return R"({"havne_plugin": 4, "id": "fam", "name": "Family", )"
               R"("version": "1.0.0", "requires": {"core": "0.1.0"}, )"
               R"("source": {"name": "t"}, "protocol": "uds", "target": )"
               R"("pcm", "publisher": )" +
               std::string(kernel_test::kPublisher) +
               R"(, "ecus": [{"id": "pcm", "rx": "7E8"}], "variants": )"
               R"([{"id": "base", "files": ["a.json"]}], "files": )"
               R"({"a.json": )" +
               std::string(conversation_test::kData) +
               R"(, "key.wasm": {"kind": "wasm", "base64": ")" +
               conversation_test::base64(key) +
               R"("}}, "conversation": {"code": {"file": "key.wasm", )"
               R"("sha256": ")" +
               conversation_test::sha_of(key) +
               R"("}, "security": [{"level": "01", "seed_bytes": 4, )"
               R"("key_bytes": 4}]}, "memory": [)" +
               memory +
               R"(], "operations": [{"id": "flash-all", "kind": "flash", )"
               R"("title": "Flash", "level": "01", "ident": [{"did": )"
               R"("D220", "role": "hardware"}], "flash": {"check": "FF01", "pass": "00"}, )"
               R"("regions": )" +
               regions +
               R"(}, {"id": "read-all", "kind": "dump", "title": "Read", )"
               R"("level": "01", "session": "programming", "regions": )" +
               regions + R"(, "method": "upload"}]})";
    }
};

inline Bytes window_file(const char* mark_a = "AB",
                         const char* mark_b = nullptr)
{
    Bytes b(kWindow);
    for (uint32_t i = 0; i < kWindow; ++i) {
        b[i] = static_cast<uint8_t>(i * 29 + 11);
    }
    b[kMarkAt] = static_cast<uint8_t>(mark_a[0]);
    b[kMarkAt + 1] = static_cast<uint8_t>(mark_a[1]);
    if (mark_b != nullptr) {
        b[kOtherMarkAt] = static_cast<uint8_t>(mark_b[0]);
        b[kOtherMarkAt + 1] = static_cast<uint8_t>(mark_b[1]);
    }
    return b;
}

inline conversation_test::Plugin load(const Package& p)
{
    conversation_test::Plugin plugin = conversation_test::load_packed(p.json());
    EXPECT_NE(plugin, nullptr) << ecuio_last_error_detail();
    return plugin;
}

inline void bind_format4(Bench& b, const conversation_test::Plugin& plugin,
                         bool read_back = true)
{
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(plugin.get(), 0, name, sizeof name),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_NE(plugin->conversation_part, nullptr);
    auto part =
        std::make_shared<ecuio_conversation_part>(*plugin->conversation_part);
    ASSERT_EQ(plugin->lowered[0].size(), 2u);
    if (read_back) {
        part->operations.push_back(plugin->lowered[0][1]);
    }
    b.s->conversation = part;
}
}

#endif
