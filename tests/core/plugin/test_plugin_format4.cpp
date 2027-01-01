#include "plugin_kernel_support.h"

#include "conversation_registry.h"
#include "least_core.h"
#include "plugin/plugin_loader.h"

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../../test_paths.h"

namespace {
using conversation_test::base64;
using conversation_test::bytes;
using conversation_test::Folder;
using conversation_test::Plugin;
using conversation_test::sha_of;

const char kSimValue[] = "4841564E4553494D2D53572D30303031";
const char kOtherValue[] = "0102030405060708";
const std::string kZeros(64, '0');

bytes key_module()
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

std::string map_json(const std::string& id, const std::string& value,
                     const std::string& base)
{
    const auto at = [&](unsigned offset) {
        char text[9];
        std::snprintf(text, sizeof text, "%08X",
                      static_cast<unsigned>(std::stoul(base, nullptr, 16)) +
                          offset);
        return std::string(text);
    };
    return R"({"id": ")" + id + R"(", "did": "D221", "values": [")" + value +
           R"("], "erase": ["FF00"], "address_bytes": 4, "size_bytes": 4, )"
           R"("file": {"address": ")" +
           at(0x1000) + R"(", "bytes": 12288}, "marks": [{"address": ")" +
           at(0x1010) +
           R"(", "values": ["4142"]}], "ranges": [)"
           R"({"name": "boot", "kind": "boot", "address": ")" +
           at(0) +
           R"(", "bytes": 4096}, {"name": "cal", "kind": "flash", )"
           R"("address": ")" +
           at(0x1000) +
           R"(", "bytes": 4096, "erase_unit": 256}, {"name": "app", )"
           R"("kind": "flash", "address": ")" +
           at(0x2000) +
           R"(", "bytes": 8192, "erase_unit": 256}, {"name": "ram", )"
           R"("kind": "ram", "address": "00F00000", "bytes": 16384}]})";
}

struct Pack {
    bytes key = key_module();
    bytes helper = kernel_test::helper();
    std::string sha_key;
    std::string sha_helper;
    bool fill = false;
    bool sha_first = false;

    std::string key_sha() const
    {
        return "\"sha256\": \"" + (sha_key.empty() ? sha_of(key) : sha_key) +
               "\"";
    }

    std::string helper_sha() const
    {
        return "\"sha256\": \"" +
               (sha_helper.empty() ? sha_of(helper) : sha_helper) + "\"";
    }

    std::string conversation() const
    {
        const std::string code =
            fill        ? R"("file": "key.wasm")"
            : sha_first ? key_sha() + R"(, "file": "key.wasm")"
                        : R"("file": "key.wasm", )" + key_sha();
        return R"({"code": {)" + code +
               R"(}, "security": [{"level": "01", "seed_bytes": 4, )"
               R"("key_bytes": 4}]})";
    }

    std::string operations() const
    {
        return R"([{"id": "dump-cal", "kind": "dump", "title": "Calibration", )"
               R"("level": "01", "regions": ["cal"], "method": "read", )"
               R"("chunk": 1024}, {"id": "flash-cal", "kind": "flash", )"
               R"("title": "Flash", "level": "01", "ident": [{"did": "D221", )"
               R"("role": "hardware"}], "flash": {"check": "FF01", "pass": "00"}, )"
               R"("regions": ["cal", "app"]}, {"id": "read-app", )"
               R"("kind": "kernel_read", "title": "App", "level": "01", )"
               R"("ident": [{"did": "D221", "role": "hardware"}], "kernel": )"
               R"({"ram": {"address": "00F00000", "bytes": 16384}, )"
               R"("start": ["0201"], "stays": true, "routine": "0201", )" +
               (fill        ? std::string(R"("file": "helper.bin")")
                : sha_first ? helper_sha() + R"(, "file": "helper.bin")"
                            : R"("file": "helper.bin", )" + helper_sha()) +
               R"(}, "regions": ["app"], "method": "upload"}])";
    }

    std::string json(bool packed = true) const
    {
        std::string out =
            R"({"havne_plugin": 4, "id": "fam", "name": "Family", )"
            R"("version": "1.0.0", "requires": {"core": "0.1.0"}, )"
            R"("source": {"name": "t"}, "protocol": "uds", "target": "pcm", )"
            R"("publisher": )" +
            std::string(kernel_test::kPublisher) +
            R"(, "ecus": [{"id": "pcm", "rx": "7E8"}], )"
            R"("variants": [{"id": "base", "files": ["a.json"]}])";
        if (packed) {
            out += R"(, "files": {"a.json": )" +
                   std::string(conversation_test::kData) +
                   R"(, "key.wasm": {"kind": "wasm", "base64": ")" +
                   base64(key) +
                   R"("}, "helper.bin": {"kind": "bin", "base64": ")" +
                   base64(helper) + "\"}}";
        }
        return out + ", \"conversation\": " + conversation() +
               ", \"memory\": [" + map_json("pcm-map", kSimValue, "00070000") +
               ", " + map_json("pcm-map-b", kOtherValue, "00020000") +
               "], \"operations\": " + operations() + "}";
    }
};

std::string swap(std::string text, const std::string& from,
                 const std::string& to)
{
    const size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

std::string refusal_of(const std::string& package)
{
    ecuio_plugin_t* p = nullptr;
    EXPECT_EQ(
        ecuio_plugin_load(package.data(), package.size(), nullptr, nullptr, &p),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(p, nullptr);
    return ecuio_last_error_detail();
}

std::string fingerprint_of(const ecuio_plugin_t* p)
{
    ecuio_plugin_fingerprint_t f{};
    f.struct_size = sizeof f;
    EXPECT_EQ(ecuio_plugin_fingerprint(p, &f), ECUIO_OK);
    return ecuio_sha256::hex(f.fingerprint);
}

std::string read_file(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}
}

TEST(PluginFormat4Test, ALoadedPlanIsLoweredForEachMap)
{
    const Pack pack;
    const Plugin p = conversation_test::load_packed(pack.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    uint32_t format = 0;
    uint32_t protocol = 99;
    ASSERT_EQ(ecuio_plugin_protocol(p.get(), &format, &protocol), ECUIO_OK);
    EXPECT_EQ(format, 4u);
    EXPECT_EQ(ecuio_least::text(ecuio_least::of_plugin(p.get())), "0.9.3");
    EXPECT_EQ(protocol, ECUIO_PLUGIN_PROTOCOL_UDS);
    EXPECT_EQ(p->tiers, ECUIO_PLUGIN_TIER_DATA |
                            ECUIO_PLUGIN_TIER_CONVERSATION |
                            ECUIO_PLUGIN_TIER_OPERATION);
    ASSERT_EQ(p->operations.size(), 1u);
    EXPECT_EQ(p->operations[0].id, "flash-cal");
    EXPECT_TRUE(p->operations[0].by_file);
    EXPECT_FALSE(p->operations[0].has_map);
    EXPECT_TRUE(p->operations[0].steps.empty());
    ASSERT_EQ(p->picks.size(), 2u);
    ASSERT_EQ(p->picks[1].size(), 1u);
    EXPECT_EQ(p->picks[1][0].memory.id, "pcm-map-b");
    EXPECT_EQ(p->picks[1][0].steps.size(), 2u);
    ASSERT_EQ(p->lowered.size(), 2u);
    ASSERT_EQ(p->lowered[0].size(), 3u);

    const auto& dump = p->lowered[0][0];
    ASSERT_EQ(dump.steps.size(), 1u);
    EXPECT_EQ(dump.steps[0].kind, ECUIO_STEP_READ);
    EXPECT_EQ(dump.steps[0].session, ECUIO_STEP_SESSION_EXTENDED);
    EXPECT_EQ(dump.steps[0].address, 0x71000u);
    EXPECT_EQ(dump.steps[0].bytes, 4096u);
    EXPECT_EQ(dump.steps[0].chunk, 1024u);
    EXPECT_EQ(dump.steps[0].address_bytes, 4);
    EXPECT_EQ(dump.steps[0].size_bytes, 4);
    EXPECT_EQ(p->lowered[1][0].steps[0].address, 0x21000u);

    const auto& flash = p->lowered[0][1];
    EXPECT_EQ(flash.writes.erase, 0xFF00);
    EXPECT_EQ(flash.writes.check, 0xFF01);
    EXPECT_EQ(flash.writes.pass, std::vector<uint8_t>{0});
    EXPECT_EQ(flash.leave, ECUIO_OPERATION_LEAVE_RESET);
    ASSERT_EQ(flash.steps.size(), 2u);
    ASSERT_EQ(flash.writes.sectors.size(), 2u);
    for (size_t i = 0; i < 2; ++i) {
        EXPECT_EQ(flash.steps[i].kind, ECUIO_STEP_DOWNLOAD);
        EXPECT_EQ(flash.steps[i].session, ECUIO_STEP_SESSION_PROGRAMMING);
        EXPECT_EQ(flash.steps[i].dfi, 0);
        EXPECT_TRUE(flash.steps[i].file.empty());
        EXPECT_EQ(flash.writes.sectors[i].address, flash.steps[i].address);
        EXPECT_EQ(flash.writes.sectors[i].bytes, flash.steps[i].bytes);
    }
    ASSERT_EQ(flash.writes.boot.size(), 1u);
    EXPECT_EQ(flash.writes.boot[0].address, 0x70000u);
    ASSERT_EQ(flash.idents.size(), 1u);
    EXPECT_EQ(flash.idents[0].values.size(), 1u);
    EXPECT_EQ(p->lowered[1][1].writes.boot[0].address, 0x20000u);
    EXPECT_EQ(p->lowered[1][1].map_index, 1u);

    const auto& read = p->lowered[0][2];
    EXPECT_EQ(read.helper.address, 0xF00000u);
    EXPECT_EQ(read.helper.address_bytes, 4);
    EXPECT_EQ(read.helper.size_bytes, 4);
    EXPECT_EQ(read.helper.blob.size(), pack.helper.size());
    EXPECT_EQ(read.steps[0].kind, ECUIO_STEP_UPLOAD);
    EXPECT_EQ(read.steps[0].session, ECUIO_STEP_SESSION_PROGRAMMING);
    EXPECT_EQ(p->helpers.size(), 1u);
}

TEST(PluginFormat4Test, AListedFlashConfirmsItsPicksNoWayBack)
{
    const Pack pack;
    const std::string kernel =
        R"(, "kernel": {"ram": {"address": "00F00000", "bytes": 16384}, )"
        R"("start": ["0201"], "stays": true, "routine": "0201", "functional": )"
        R"([{"request": "10 82"}], "file": "helper.bin", "sha256": ")" +
        sha_of(pack.helper) + "\"}";
    const struct {
        std::string extra;
        uint32_t confirm;
    } rows[] = {
        {"", 0},
        {kernel, ECUIO_CONFIRM_NO_WAY_BACK},
        {kernel + R"(, "closing": [{"request": "31 01 FF 02"}])",
         ECUIO_CONFIRM_ROUTINE},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.extra);
        const Plugin p = conversation_test::load_packed(
            swap(pack.json(), R"("regions": ["cal", "app"]})",
                 R"("regions": ["cal", "app"])" + row.extra + "}"));
        ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
        ASSERT_EQ(p->operations.size(), 1u);
        EXPECT_FALSE(p->operations[0].has_kernel);
        for (const auto& map : p->picks) {
            EXPECT_EQ(map[0].helper.quiet_session,
                      row.extra.empty() ? 0 : 0x82);
        }
        uint32_t confirm = 0xA5A5A5A5u;
        ASSERT_EQ(ecuio_plugin_operation_confirm(p.get(), 0, &confirm),
                  ECUIO_OK);
        EXPECT_EQ(confirm, row.confirm);
    }
}

TEST(PluginFormat4Test, TheKeyModuleIsGuestAbiTwoOnTheTarget)
{
    const Plugin p = conversation_test::load_packed(Pack().json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    ASSERT_NE(p->conversation, nullptr);
    EXPECT_TRUE(p->conversation->key_module);
    ASSERT_EQ(p->conversation->services.size(), 2u);
    EXPECT_EQ(p->conversation->services[0].sid, 0x27);
    EXPECT_EQ(p->conversation->services[0].sub_count, 2u);
    EXPECT_EQ(p->conversation->services[1].sid, 0x10);
    ASSERT_EQ(p->conversation->levels.size(), 1u);
    EXPECT_EQ(p->conversation->levels[0].rx_id, 0x7E8u);
    EXPECT_EQ(p->conversation->levels[0].level, 1);
}

TEST(PluginFormat4Test, TheRegisteredPartIsAKeyModuleForTheBindsAbiTwoCheck)
{
    const Plugin p = conversation_test::load_packed(Pack().json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(p.get(), 0, name, sizeof name), ECUIO_OK);
    const ecuio_signal_set_t* set = nullptr;
    ASSERT_EQ(ecuio_profile_lookup(name, &set), ECUIO_OK);
    const ecuio_conversation_part_ref part = ecuio_conversation_of(set);
    ASSERT_NE(part, nullptr);
    EXPECT_TRUE(part->key_module);
}

TEST(PluginFormat4Test, AModuleWithoutTheKeyExportIsRefusedAtLoad)
{
    using namespace wasm_builder;
    module m;
    m.memory_max = 1;
    m.funcs.push_back(plain_func("ecuio_abi", {I32_CONST, 2}));
    m.funcs.push_back(plain_func("ecuio_buffer", {I32_CONST, 0x80, 0x08}));
    Pack pack;
    pack.key = m.build();
    const std::string words = refusal_of(pack.json());
    EXPECT_NE(words.find("isn't a module this Havne runs"), std::string::npos)
        << words;
    EXPECT_NE(words.find("key"), std::string::npos) << words;
}

TEST(PluginFormat4Test, EveryFormat4RefusalNamesItsCause)
{
    const Pack pack;
    const std::string good = pack.json();
    struct Case {
        const char* from;
        const char* to;
        const char* words;
    };
    const Case cases[] = {
        {R"("protocol": "uds")", R"("protocol": "kwp2000")",
         "this Havne runs no kwp2000 plan"},
        {R"("protocol": "uds")", R"("protocol": "doip")", "isn't one of"},
        {R"("protocol": "uds", )", "", "needs 'protocol'"},
        {R"("protocol": "uds", )", R"("protocol": "uds", "tiers": ["data"], )",
         "names no \"tiers\""},
        {R"("target": "pcm", )", "", "needs 'target'"},
        {R"("target": "pcm")", R"("target": "tcm")",
         "isn't one \"ecus\" lists"},
        {R"("havne_plugin": 4)", R"("havne_plugin": 5)",
         "reads formats 1 to 4"},
        {R"("havne_plugin": 4)", R"("havne_plugin": 3)", "is format 4's"},
        {R"("regions": ["cal"])", R"("regions": ["nope"])",
         "isn't a range of memory map"},
        {R"("regions": ["cal"])", R"("regions": ["cal", "cal"])", "twice"},
        {R"("regions": ["cal", "app"])", R"("regions": ["cal", "ram"])",
         "isn't a flash range"},
        {R"("regions": ["cal", "app"])", R"("regions": ["app", "cal"])",
         "order of their addresses"},
        {R"("id": "dump-cal", )", R"("id": "dump-cal", "memory": "pcm-map", )",
         "names regions, never a memory map"},
        {R"("level": "01", "regions": ["cal"])",
         R"("level": "03", "regions": ["cal"])", "declares"},
        {R"(, "chunk": 1024)", "", "needs 'chunk'"},
        {R"("method": "read")", R"("method": "stream")", "isn't one of"},
        {R"("ident": [{"did": "D221", "role": "hardware"}], "flash")",
         R"("flash")", "reads no identification of memory map"},
        {R"("flash": {"check": "FF01", "pass": "00"})",
         R"("flash": {"check": "FF01", "pass": "00", "x": 1})", "unknown key"},
        {R"("flash": {"check": "FF01", "pass": "00"})",
         R"("flash": {"pass": "00"})", "has no default"},
        {R"("address_bytes": 4, "size_bytes": 4, "file")",
         R"("size_bytes": 4, "file")", "needs 'address_bytes'"},
        {R"("address": "00071010")", R"("address": "00070010")",
         "outside every flash range"},
        {R"("bytes": 12288})", R"("bytes": 4096})",
         "outside the map's file window"},
        {R"("file": {"address": "00071000")",
         R"("file": {"address": "00071100")",
         "the file mark at 00071010 has a value outside the map's file "
         "window"},
        {R"("values": ["0102030405060708"])",
         R"("values": ["4841564E4553494D2D53572D30303031"])",
         "both list one value"},
        {R"("name": "app", )", R"("name": "cal", )", "twice"},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(std::string(c.from) + " -> " + c.to);
        const std::string words = refusal_of(swap(good, c.from, c.to));
        EXPECT_NE(words.find(c.words), std::string::npos) << words;
    }
}

TEST(PluginFormat4Test, ARegionNeverSharesAHelperStepsName)
{
    for (const char* step : {"helper-download", "helper-routine"}) {
        SCOPED_TRACE(step);
        std::string text = Pack().json();
        const std::string from = R"("app")";
        for (size_t at = text.find(from); at != std::string::npos;
             at = text.find(from, at)) {
            text.replace(at, from.size(), std::string("\"") + step + "\"");
        }
        const std::string words = refusal_of(text);
        EXPECT_NE(words.find("a step is given twice"), std::string::npos)
            << words;
    }
}

TEST(PluginFormat4Test, ASecurityListHoldsAsManyLevelsAsService27Declares)
{
    const auto levels = [](int n) {
        std::string list;
        for (int i = 0; i < n; ++i) {
            char one[80];
            std::snprintf(one, sizeof one,
                          "%s{\"level\": \"%02X\", \"seed_bytes\": 4, "
                          "\"key_bytes\": 4}",
                          i == 0 ? "" : ", ", 2 * i + 1);
            list += one;
        }
        return list;
    };
    const std::string one = R"({"level": "01", "seed_bytes": 4, )"
                            R"("key_bytes": 4})";
    const int most = static_cast<int>(ECUIO_PLUGIN_MAX_SUBS / 2);
    const Plugin p = conversation_test::load_packed(
        swap(Pack().json(), one, levels(most)));
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(p->conversation->levels.size(), static_cast<size_t>(most));
    const std::string words =
        refusal_of(swap(Pack().json(), one, levels(most + 1)));
    EXPECT_NE(words.find("is past the " + std::to_string(most) + " levels"),
              std::string::npos)
        << words;
}

TEST(PluginFormat4Test, AFormat4FingerprintIsPinned)
{
    const Plugin p = conversation_test::load_packed(Pack().json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(fingerprint_of(p.get()),
              "f77ef9d0871727acf5c87e467b5bdfd1acc6bab90296fb4c857ab5f6a857ed2"
              "6");
}

TEST(PluginFormat4Test, ATierWithoutItsPartnerIsRefused)
{
    const Pack pack;
    const std::string good = pack.json();
    const std::string no_conversation =
        swap(good, ", \"conversation\": " + pack.conversation(), "");
    EXPECT_NE(refusal_of(no_conversation).find("needs \"conversation\""),
              std::string::npos);
    const std::string no_operations =
        swap(good, ", \"operations\": " + pack.operations(), "");
    EXPECT_NE(refusal_of(no_operations).find("without \"operations\""),
              std::string::npos);
    const std::string no_memory =
        swap(good,
             ", \"memory\": [" + map_json("pcm-map", kSimValue, "00070000") +
                 ", " + map_json("pcm-map-b", kOtherValue, "00020000") + "]",
             "");
    EXPECT_NE(refusal_of(no_memory).find("needs \"memory\""),
              std::string::npos);
}

TEST(PluginFormat4Test, TheKeyModuleAndTheHelperAreHeldToTheirHashes)
{
    Pack abi_one;
    abi_one.key = conversation_test::guest().build();
    EXPECT_NE(refusal_of(abi_one.json()).find("lacks the export key"),
              std::string::npos);

    Pack wrong_helper;
    wrong_helper.sha_helper = kZeros;
    EXPECT_NE(refusal_of(wrong_helper.json()).find("has SHA-256"),
              std::string::npos);

    Pack wrong_key;
    wrong_key.sha_key = kZeros;
    EXPECT_NE(refusal_of(wrong_key.json()).find("has SHA-256"),
              std::string::npos);

    Pack bare;
    bare.fill = true;
    EXPECT_NE(refusal_of(bare.json()).find("needs \"sha256\""),
              std::string::npos);
}

TEST(PluginFormat4Test, AFolderMayLeaveItsHashesOutAndKeepsOneFingerprint)
{
    const Pack written;
    Pack left_out;
    left_out.fill = true;
    const auto folder_of = [](const Pack& pack) {
        Folder f;
        f.files["manifest.json"] = pack.json(false);
        f.files["a.json"] = conversation_test::kData;
        f.files["key.wasm"] = std::string(pack.key.begin(), pack.key.end());
        f.files["helper.bin"] =
            std::string(pack.helper.begin(), pack.helper.end());
        return f;
    };
    Folder with = folder_of(written);
    Folder without = folder_of(left_out);
    const Plugin a = conversation_test::load_folder(with);
    const Plugin b = conversation_test::load_folder(without);
    ASSERT_NE(a, nullptr) << ecuio_last_error_detail();
    ASSERT_NE(b, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(fingerprint_of(a.get()), fingerprint_of(b.get()));
    const Plugin packed = conversation_test::load_packed(written.json());
    ASSERT_NE(packed, nullptr);
    EXPECT_EQ(fingerprint_of(packed.get()), fingerprint_of(a.get()));

    Pack first;
    first.sha_first = true;
    const Plugin moved = conversation_test::load_packed(first.json());
    ASSERT_NE(moved, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(fingerprint_of(moved.get()), fingerprint_of(b.get()))
        << "a sha256 before its file is the same manifest";

    Pack changed;
    changed.helper[0] ^= 1;
    const Plugin c = conversation_test::load_packed(changed.json());
    ASSERT_NE(c, nullptr) << ecuio_last_error_detail();
    EXPECT_NE(fingerprint_of(c.get()), fingerprint_of(packed.get()));
}

TEST(PluginFormat4Test, TheCommittedFormat1To3PackagesLoadAsBefore)
{
    const char* const packed[] = {"conversation.json", "operation.json",
                                  "operation-download.json", "packed.json",
                                  "talker3.json"};
    for (const char* name : packed) {
        SCOPED_TRACE(name);
        const std::string text =
            read_file(ECUIO_TEST_FIXTURES + "/plugins/" + name);
        const Plugin p = conversation_test::load_packed(text);
        ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
        uint32_t format = 0;
        uint32_t protocol = 99;
        ASSERT_EQ(ecuio_plugin_protocol(p.get(), &format, &protocol), ECUIO_OK);
        EXPECT_LE(format, 3u);
        EXPECT_EQ(protocol, ECUIO_PLUGIN_PROTOCOL_NONE);
        EXPECT_TRUE(p->lowered.empty());
        EXPECT_TRUE(p->helpers.empty());
    }
    EXPECT_EQ(ecuio_plugin_protocol(nullptr, nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
}

namespace {
struct Asked {
    Folder* folder = nullptr;
    size_t calls = 0;
    size_t fail_at = 0;

    static int read(void* user, const char* path, const char** bytes,
                    size_t* length)
    {
        auto* self = static_cast<Asked*>(user);
        ++self->calls;
        if (self->calls == self->fail_at) {
            return 1;
        }
        return Folder::read(self->folder, path, bytes, length);
    }
};

ecuio_status_t pack_folder(Folder& f, std::string* text,
                           ecuio_plugin_read_t read = &Folder::read,
                           void* user = nullptr)
{
    const std::string manifest = f.files["manifest.json"];
    char* out = reinterpret_cast<char*>(1);
    size_t length = 77;
    const ecuio_status_t s = ecuio_plugin_pack(
        manifest.data(), manifest.size(), read, user != nullptr ? user : &f,
        &out, &length);
    if (s == ECUIO_OK) {
        EXPECT_NE(out, nullptr);
        if (out != nullptr) {
            EXPECT_EQ(std::strlen(out), length);
            text->assign(out, length);
        }
    } else {
        EXPECT_EQ(out, nullptr) << "out is NULL on a failure";
        EXPECT_EQ(length, 0u);
    }
    ecuio_plugin_text_free(out);
    return s;
}

Folder format4_folder(const Pack& pack)
{
    Folder f;
    f.files["manifest.json"] = pack.json(false);
    f.files["a.json"] = conversation_test::kData;
    f.files["key.wasm"] = std::string(pack.key.begin(), pack.key.end());
    f.files["helper.bin"] = std::string(pack.helper.begin(), pack.helper.end());
    return f;
}
}

TEST(PluginPackTest, AFolderWithNoHashesPacksWithThemAndItsOwnFingerprint)
{
    Pack left_out;
    left_out.fill = true;
    Folder folder = format4_folder(left_out);
    std::string text;
    ASSERT_EQ(pack_folder(folder, &text), ECUIO_OK)
        << ecuio_last_error_detail();
    const Pack written;
    EXPECT_NE(text.find(sha_of(written.key)), std::string::npos);
    EXPECT_NE(text.find(sha_of(written.helper)), std::string::npos);
    EXPECT_NE(text.find("\"files\""), std::string::npos);
    const Plugin packed = conversation_test::load_packed(text);
    ASSERT_NE(packed, nullptr) << ecuio_last_error_detail();
    const Plugin loaded = conversation_test::load_folder(folder);
    ASSERT_NE(loaded, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(fingerprint_of(packed.get()), fingerprint_of(loaded.get()));

    Folder again = format4_folder(written);
    std::string same;
    ASSERT_EQ(pack_folder(again, &same), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(same, text) << "hashes written or left out, one packed file";
}

TEST(PluginPackTest, AFormat2FolderPacksAsItIsAndRefusesWhatItLacks)
{
    conversation_test::Made made;
    Folder folder = conversation_test::folder_of(made);
    std::string text;
    ASSERT_EQ(pack_folder(folder, &text), ECUIO_OK)
        << ecuio_last_error_detail();
    const Plugin packed = conversation_test::load_packed(text);
    ASSERT_NE(packed, nullptr) << ecuio_last_error_detail();
    const Plugin loaded = conversation_test::load_folder(folder);
    ASSERT_NE(loaded, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(fingerprint_of(packed.get()), fingerprint_of(loaded.get()));

    conversation_test::Made bare;
    bare.group.code = R"({"file": "guest.wasm"})";
    Folder lacking = conversation_test::folder_of(bare);
    EXPECT_EQ(pack_folder(lacking, &text), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("needs \"sha256\""),
              std::string::npos)
        << "an earlier format names the hash it lacks, and pack adds none";
}

TEST(PluginPackTest, AFileThatCannotBeReadOrParsedIsRefused)
{
    Pack left_out;
    left_out.fill = true;
    std::string text;

    Folder whole = format4_folder(left_out);
    Asked counted;
    counted.folder = &whole;
    ecuio_plugin_t* p = nullptr;
    const std::string& manifest = whole.files["manifest.json"];
    ASSERT_EQ(ecuio_plugin_load(manifest.data(), manifest.size(), &Asked::read,
                                &counted, &p),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_plugin_free(p);
    const size_t load_calls = counted.calls;
    ASSERT_GT(load_calls, 0u);

    Asked failing;
    failing.folder = &whole;
    failing.fail_at = load_calls + 1;
    EXPECT_EQ(pack_folder(whole, &text, &Asked::read, &failing),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("couldn't be read"),
              std::string::npos)
        << "a file that read once for the load and not for the pack";

    Folder bad = format4_folder(left_out);
    bad.files["a.json"] = "{";
    EXPECT_EQ(pack_folder(bad, &text), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()), "");

    Folder missing = format4_folder(left_out);
    missing.files.erase("helper.bin");
    EXPECT_EQ(pack_folder(missing, &text), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()), "");
}

TEST(PluginPackTest, ANullArgumentIsRefusedAndOutIsCleared)
{
    Pack left_out;
    left_out.fill = true;
    Folder folder = format4_folder(left_out);
    const std::string manifest = folder.files["manifest.json"];
    char* out = reinterpret_cast<char*>(1);
    size_t length = 77;
    EXPECT_EQ(ecuio_plugin_pack(manifest.data(), manifest.size(), &Folder::read,
                                &folder, nullptr, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(length, 0u);
    EXPECT_EQ(ecuio_plugin_pack(manifest.data(), manifest.size(), nullptr,
                                &folder, &out, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    out = reinterpret_cast<char*>(1);
    EXPECT_EQ(ecuio_plugin_pack(nullptr, 5, &Folder::read, &folder, &out,
                                &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(ecuio_plugin_pack(manifest.data(), manifest.size(), &Folder::read,
                                &folder, &out, nullptr),
              ECUIO_OK);
    ecuio_plugin_text_free(out);
}
