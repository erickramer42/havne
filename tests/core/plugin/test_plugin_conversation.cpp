
#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../case_rows.h"
#include "least_core.h"
#include "wasm_check.h"

#include "plugin_conversation_support.h"

namespace {
using conversation_test::conversation_of;
using conversation_test::ecu_of;
using conversation_test::Folder;
using conversation_test::folder_of;
using conversation_test::level_of;
using conversation_test::load_folder;
using conversation_test::load_packed;
using conversation_test::Made;
using conversation_test::packed_refusal;
using conversation_test::Plugin;
using conversation_test::service_of;
using conversation_test::sha_of;

CASE_ROWS(format2_with, case_rows::None);

CASE_ROW(format2_with, the_least_group_takes_its_defaults, no_fixture)
{
    Made m;
    m.group.budget.clear();
    m.group.security.clear();
    m.group.ecus = R"(["abs"])";
    m.group.services = R"([{"sid": "19"}])";
    Plugin p = load_packed(m.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    const ecuio_plugin_conversation_t c = conversation_of(p.get());
    EXPECT_EQ(c.budget, ECUIO_PLUGIN_BUDGET_MAX);
    EXPECT_EQ(c.ecu_count, 1u);
    EXPECT_EQ(c.service_count, 1u);
    EXPECT_EQ(c.level_count, 0u);
    const ecuio_plugin_conversation_ecu_t abs = ecu_of(p.get(), 0);
    EXPECT_STREQ(abs.id, "abs");
    EXPECT_EQ(abs.rx_id, 0x7EAu) << "an ECU no signal reads";
}

CASE_ROW(format2_with, each_bounds_own_value_loads, no_fixture)
{
    Made m;
    conversation_test::all_32_ecus(m);
    m.group.services =
        R"([{"sid": "10", "sub": ["03"]}, {"sid": "19"}, {"sid": "22"}, )"
        R"({"sid": "2A"}, {"sid": "27", "sub": ["01", "02", "03", "04", "05", )"
        R"("06", "07", "08", "09", "0A", "0B", "0C", "0D", "0E"]}, )"
        R"({"sid": "2C", "sub": ["01", "03"]}, {"sid": "3E", "sub": ["00"]}])";
    std::string levels = "[";
    for (int i = 0; i < 32; ++i) {
        char level[224];
        const std::string id = conversation_test::ecu_id(i / 2);
        std::snprintf(
            level, sizeof level,
            R"({"ecu": "%s", "level": "%02X", "seed_bytes": %d, )"
            R"("key_bytes": %d, "delay_ms": %d, "key_window_ms": %d})",
            id.c_str(), 2 * (i % 7) + 1, i == 0 ? 1 : 255, i == 0 ? 1 : 58,
            i == 0 ? 1000 : 3600000, i == 0 ? 50 : 4000);
        levels += std::string(i > 0 ? ", " : "") + level;
    }
    m.group.security = levels + "]";
    m.group.budget = "1";
    Plugin p = load_packed(m.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();

    const ecuio_plugin_conversation_t c = conversation_of(p.get());
    EXPECT_EQ(c.budget, 1u);
    ASSERT_EQ(c.ecu_count, 32u);
    ASSERT_EQ(c.service_count, 7u);
    ASSERT_EQ(c.level_count, 32u);
    const ecuio_plugin_conversation_ecu_t last = ecu_of(p.get(), 31);
    EXPECT_STREQ(last.id, "e31");
    EXPECT_EQ(last.rx_id, 0x71Fu);
    EXPECT_EQ(last.tx_id, 0x61Fu) << "the manifest's own request ID";
    const ecuio_plugin_conversation_ecu_t longest = ecu_of(p.get(), 1);
    EXPECT_EQ(std::string(longest.id, sizeof longest.id),
              std::string(31, 'x') + std::string(1, '\0'))
        << "an id of 31 characters, whole and ended";
    ecuio_plugin_service_t s = service_of(p.get(), 4);
    EXPECT_EQ(s.sid, 0x27);
    ASSERT_EQ(s.sub_count, 14);
    EXPECT_EQ(s.subs[0], 0x01);
    EXPECT_EQ(s.subs[13], 0x0E);
    EXPECT_EQ(s.flags, 0u) << "the last sub-function ends at the flags";
    s = service_of(p.get(), 6);
    EXPECT_EQ(s.sid, 0x3E);

    ecuio_plugin_security_level_t l = level_of(p.get(), 0);
    EXPECT_EQ(l.rx_id, 0x700u);
    EXPECT_EQ(l.level, 0x01);
    EXPECT_EQ(l.seed_bytes, 1);
    EXPECT_EQ(l.key_bytes, 1);
    EXPECT_EQ(l.delay_ms, 1000u);
    EXPECT_EQ(l.key_window_ms, 50u);
    l = level_of(p.get(), 1);
    EXPECT_EQ(l.rx_id, 0x700u) << "a second level of one ECU";
    EXPECT_EQ(l.level, 0x03);
    l = level_of(p.get(), 31);
    EXPECT_EQ(l.rx_id, 0x70Fu);
    EXPECT_EQ(l.level, 0x07) << "a level number other ECUs have too";
    EXPECT_EQ(l.seed_bytes, 255);
    EXPECT_EQ(l.key_bytes, ECUIO_PLUGIN_KEY_MAX);
    EXPECT_EQ(l.delay_ms, 3600000u);
    EXPECT_EQ(l.key_window_ms, 4000u);

    m.group.budget = "1000000";
    Plugin most = load_packed(m.json());
    ASSERT_NE(most, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(conversation_of(most.get()).budget, ECUIO_PLUGIN_BUDGET_MAX);
}

Plugin load_data_only()
{
    Made plain;
    plain.format = "1";
    plain.tiers = R"(["data"])";
    plain.has_group = false;
    plain.has_binary = false;
    return load_packed(plain.json());
}

CASE_ROW(format2_with,
         the_conversation_and_ecu_getters_refuse_what_they_cant_fill,
         no_fixture)
{
    const Made m;
    Plugin p = load_packed(m.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    Plugin data_only = load_data_only();
    ASSERT_NE(data_only, nullptr) << ecuio_last_error_detail();

    ecuio_plugin_conversation_t c;
    ecuio_plugin_conversation_t untouched;
    std::memset(&c, 0xA5, sizeof c);
    c.struct_size = sizeof c;
    untouched = c;
    EXPECT_EQ(ecuio_plugin_conversation(nullptr, &c), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_conversation(p.get(), nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_conversation(data_only.get(), &c),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a plugin without the tier";
    EXPECT_EQ(std::memcmp(&c, &untouched, sizeof c), 0);
    c.struct_size = sizeof c - 1;
    untouched = c;
    EXPECT_EQ(ecuio_plugin_conversation(p.get(), &c),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a struct smaller than this core's";
    EXPECT_EQ(std::memcmp(&c, &untouched, sizeof c), 0);
    c.struct_size = sizeof c + 8;
    EXPECT_EQ(ecuio_plugin_conversation(p.get(), &c), ECUIO_OK);
    EXPECT_EQ(c.struct_size, sizeof c);

    ecuio_plugin_conversation_ecu_t e;
    ecuio_plugin_conversation_ecu_t e_untouched;
    std::memset(&e, 0xA5, sizeof e);
    e.struct_size = sizeof e;
    e_untouched = e;
    EXPECT_EQ(ecuio_plugin_conversation_ecu(nullptr, 0, &e),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_conversation_ecu(p.get(), 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_conversation_ecu(p.get(), 2, &e),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_conversation_ecu(data_only.get(), 0, &e),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&e, &e_untouched, sizeof e), 0);
    e.struct_size = sizeof e - 1;
    e_untouched = e;
    EXPECT_EQ(ecuio_plugin_conversation_ecu(p.get(), 0, &e),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a struct smaller than this core's";
    EXPECT_EQ(std::memcmp(&e, &e_untouched, sizeof e), 0);
    e.struct_size = sizeof e + 8;
    EXPECT_EQ(ecuio_plugin_conversation_ecu(p.get(), 0, &e), ECUIO_OK);
    EXPECT_EQ(e.struct_size, sizeof e);
}

CASE_ROW(format2_with, the_service_and_level_getters_refuse_what_they_cant_fill,
         no_fixture)
{
    const Made m;
    Plugin p = load_packed(m.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    Plugin data_only = load_data_only();
    ASSERT_NE(data_only, nullptr) << ecuio_last_error_detail();

    ecuio_plugin_service_t s;
    ecuio_plugin_service_t s_untouched;
    std::memset(&s, 0xA5, sizeof s);
    s.struct_size = sizeof s;
    s_untouched = s;
    EXPECT_EQ(ecuio_plugin_service(nullptr, 0, &s), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_service(p.get(), 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_service(p.get(), 4, &s), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_service(data_only.get(), 0, &s),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&s, &s_untouched, sizeof s), 0);
    s.struct_size = sizeof s - 1;
    s_untouched = s;
    EXPECT_EQ(ecuio_plugin_service(p.get(), 0, &s), ECUIO_ERR_INVALID_ARGUMENT)
        << "a struct smaller than this core's";
    EXPECT_EQ(std::memcmp(&s, &s_untouched, sizeof s), 0);
    s.struct_size = sizeof s + 8;
    EXPECT_EQ(ecuio_plugin_service(p.get(), 0, &s), ECUIO_OK);
    EXPECT_EQ(s.struct_size, sizeof s);

    ecuio_plugin_security_level_t l;
    ecuio_plugin_security_level_t l_untouched;
    std::memset(&l, 0xA5, sizeof l);
    l.struct_size = sizeof l;
    l_untouched = l;
    EXPECT_EQ(ecuio_plugin_security_level(nullptr, 0, &l),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_security_level(p.get(), 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_security_level(p.get(), 2, &l),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_security_level(data_only.get(), 0, &l),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&l, &l_untouched, sizeof l), 0);
    l.struct_size = sizeof l - 1;
    l_untouched = l;
    EXPECT_EQ(ecuio_plugin_security_level(p.get(), 0, &l),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a struct smaller than this core's";
    EXPECT_EQ(std::memcmp(&l, &l_untouched, sizeof l), 0);
    l.struct_size = sizeof l + 8;
    EXPECT_EQ(ecuio_plugin_security_level(p.get(), 0, &l), ECUIO_OK);
    EXPECT_EQ(l.struct_size, sizeof l);
}

CASE_ROW(format2_with, a_folders_module_is_read_counted_and_judged, no_fixture)
{
    const Made m;
    {
        Folder f = folder_of(m);
        f.files.erase("guest.wasm");
        ecuio_status_t s = ECUIO_OK;
        Plugin p = load_folder(f, &s);
        EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT);
        const std::string why = ecuio_last_error_detail();
        EXPECT_NE(why.find("file 'guest.wasm' couldn't be read"),
                  std::string::npos)
            << why;
        EXPECT_EQ(why.compare(0, 20, "manifest.json, line "), 0) << why;
    }
    {
        Folder f = folder_of(m);
        f.files["guest.wasm"].assign(ecuio_wasm::MODULE_MAX_BYTES + 1, '\0');
        ecuio_status_t s = ECUIO_OK;
        Plugin p = load_folder(f, &s);
        EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("file 'guest.wasm' is over 1 MiB"),
                  std::string::npos)
            << ecuio_last_error_detail();
    }
    {
        Folder f = folder_of(m);
        f.files["guest.wasm"][8] ^= 0x01;
        ecuio_status_t s = ECUIO_OK;
        Plugin p = load_folder(f, &s);
        EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("file 'guest.wasm' has SHA-256 "),
                  std::string::npos)
            << ecuio_last_error_detail();
    }
    {
        Made aux;
        aux.group.code =
            R"({"file": "aux.wasm", "sha256": ")" + sha_of(aux.module) + "\"}";
        Folder f = folder_of(aux);
        f.files["aux.wasm"] = f.files["guest.wasm"];
        ecuio_status_t s = ECUIO_OK;
        Plugin p = load_folder(f, &s);
        EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("file 'aux.wasm' is a Windows device name"),
                  std::string::npos)
            << ecuio_last_error_detail();
        EXPECT_EQ(std::count(f.asked.begin(), f.asked.end(), "aux.wasm"), 0);
    }
    {
        Made binary;
        ASSERT_NE(
            std::string(binary.module.begin(), binary.module.end()).find('\0'),
            std::string::npos);
        Folder f = folder_of(binary);
        Plugin p = load_folder(f);
        EXPECT_NE(p, nullptr) << ecuio_last_error_detail();
    }
}

CASE_ROW(format2_with, a_folders_module_counts_toward_the_package, no_fixture)
{
    const Made m;
    {
        Folder f = folder_of(m);
        std::string names;
        for (int i = 0; i < 16; ++i) {
            names += std::string(i > 0 ? ", " : "") + "\"d" +
                     std::to_string(i) + ".json\"";
        }
        std::string& manifest = f.files["manifest.json"];
        const size_t at = manifest.find("\"a.json\"");
        ASSERT_NE(at, std::string::npos);
        manifest.replace(at, std::strlen("\"a.json\""), names);
        const std::string data = conversation_test::kData;
        const auto padded = [&data](size_t size) {
            return data.substr(0, data.size() - 1) +
                   std::string(size - data.size(), ' ') + "}";
        };
        const size_t file = 1048576;
        for (int i = 0; i < 15; ++i) {
            f.files["d" + std::to_string(i) + ".json"] = padded(file);
        }
        const size_t last = file - manifest.size() - m.module.size();
        f.files["d15.json"] = padded(last);
        ecuio_status_t s = ECUIO_OK;
        Plugin whole = load_folder(f, &s);
        EXPECT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();

        f.files["d15.json"] = padded(last + 1);
        Plugin over = load_folder(f, &s);
        EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("the package is over 16 MiB"),
                  std::string::npos)
            << ecuio_last_error_detail();
    }
}

CASE_ROW(format2_with, a_put_and_a_drop_refuse_a_plugin_with_the_tier,
         no_fixture)
{
    const Made m;
    const std::string packed = m.json();
    const std::string file =
        R"({"havne_signals": 1, "name": "Extra", "source": {"name": "t"}, )"
        R"("ecus": [{"id": "pcm", "rx": "7E8"}], "signals": [{"key": "oil2", )"
        R"("name": "Oil 2", "ecu": "pcm", "read": {"service": "22", )"
        R"("number": "F40E"}, "field": {"byte": 0}}]})";
    const char* const words =
        "the plugin has the conversation tier, which a put or a drop doesn't "
        "carry over: change the variant in the plugin's folder, which Havne "
        "loads as it stands";
    char* out = reinterpret_cast<char*>(1);
    size_t length = 7;
    EXPECT_EQ(ecuio_plugin_put_variant(packed.data(), packed.size(), "extra",
                                       file.data(), file.size(), &out, &length),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(length, 0u);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find(words),
              std::string::npos)
        << ecuio_last_error_detail();
    out = reinterpret_cast<char*>(1);
    length = 7;
    EXPECT_EQ(ecuio_plugin_drop_variant(packed.data(), packed.size(), "base",
                                        &out, &length),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(length, 0u);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find(words),
              std::string::npos)
        << ecuio_last_error_detail();

    Made plain;
    plain.tiers = R"(["data"])";
    plain.has_group = false;
    plain.has_binary = false;
    const std::string data_only = plain.json();
    out = nullptr;
    EXPECT_EQ(ecuio_plugin_put_variant(data_only.data(), data_only.size(),
                                       "extra", file.data(), file.size(), &out,
                                       &length),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_plugin_text_free(out);
}

wasm_builder::bytes key_module_of_abi_2()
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

CASE_ROW(format2_with, a_key_module_in_format_2_or_3_needs_core_0_9_3,
         no_fixture)
{
    const auto least = [](const Made& m) {
        Plugin p = load_packed(m.json());
        return p ? ecuio_least::text(ecuio_least::of_plugin(p.get()))
                 : std::string("refused: ") + ecuio_last_error_detail();
    };
    Made two;
    EXPECT_EQ(least(two), "0.9.0") << "a module with begin, as before";
    Made three;
    three.format = "3";
    three.publisher = R"({"name": "Made-up Tools", "contact": "c", )"
                      R"("license": "MIT", "terms": "t"})";
    EXPECT_EQ(least(three), "0.9.1");

    two.module = key_module_of_abi_2();
    three.module = key_module_of_abi_2();
    EXPECT_EQ(least(two), "0.9.3") << "format 2 with a key module";
    EXPECT_EQ(least(three), "0.9.3") << "format 3 with a key module";
}

TEST(PluginConversationTest, Format2WithTheDataTierAloneIsAPluginAsBefore)
{
    CASE_ROWS_RUN(format2_with);
}
} // namespace
