
#ifndef ECUIO_TESTS_PLUGIN_CONVERSATION_SUPPORT_H
#define ECUIO_TESTS_PLUGIN_CONVERSATION_SUPPORT_H

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>

#include "wasm_builder.h"

#include "sha256.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace conversation_test {
using wasm_builder::bytes;

inline wasm_builder::module guest()
{
    using namespace wasm_builder;
    module m;
    m.memory_max = 1;
    m.funcs.push_back(plain_func("ecuio_abi", {I32_CONST, 1}));
    m.funcs.push_back(plain_func("ecuio_buffer", {I32_CONST, 0x80, 0x08}));
    func two;
    two.params = {I32, I32};
    two.results = {I32};
    two.body = {I32_CONST, 0};
    two.exported = "begin";
    m.funcs.push_back(two);
    m.funcs.push_back(plain_func("next_request", {I32_CONST, 0}));
    two.exported = "accept";
    m.funcs.push_back(two);
    m.funcs.push_back(plain_func("end", {}, false));
    return m;
}

inline bytes key_module()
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

inline std::string base64(const bytes& in)
{
    static const char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < in.size(); i += 3) {
        const size_t left = in.size() - i;
        const uint32_t group = (uint32_t{in[i]} << 16) |
                               (left > 1 ? uint32_t{in[i + 1]} << 8 : 0u) |
                               (left > 2 ? uint32_t{in[i + 2]} : 0u);
        out += digits[group >> 18];
        out += digits[(group >> 12) & 0x3F];
        out += left > 1 ? digits[(group >> 6) & 0x3F] : '=';
        out += left > 2 ? digits[group & 0x3F] : '=';
    }
    return out;
}

inline std::string sha_of(const bytes& module)
{
    return ecuio_sha256::hex_of(module.data(), module.size());
}

struct Group {
    std::string code;
    std::string budget = "250000";
    std::string ecus = R"(["tcm", "pcm"])";
    std::string services = R"([{"sid": "10", "sub": ["03"]}, {"sid": "22"}, )"
                           R"({"sid": "27", "sub": ["01", "02", "03", "04"]}, )"
                           R"({"sid": "3E", "sub": ["00"]}])";
    std::string security =
        R"([{"ecu": "pcm", "level": "01", "seed_bytes": 4, "key_bytes": 4}, )"
        R"({"ecu": "tcm", "level": "03", "seed_bytes": 16, "key_bytes": 16, )"
        R"("delay_ms": 30000, "key_window_ms": 250}])";
    std::string extra;

    std::string json() const
    {
        std::string out;
        const auto key = [&out](const char* name, const std::string& text) {
            if (!text.empty()) {
                out += std::string(out.empty() ? "{\"" : ", \"") + name +
                       "\": " + text;
            }
        };
        key("code", code);
        key("budget", budget);
        key("ecus", ecus);
        key("services", services);
        key("security", security);
        return (out.empty() ? "{" : out) + extra + "}";
    }
};

inline const char* const kData =
    R"({"havne_signals": 1, "signals": [{"key": "oil", "name": "Oil", )"
    R"("ecu": "pcm", "read": {"service": "22", "number": "F40D"}, )"
    R"("field": {"byte": 0}}]})";

struct Made {
    std::string format = "2";
    std::string tiers = R"(["data", "conversation"])";
    std::string ecus = R"([{"id": "pcm", "rx": "7E8"}, {"id": "tcm", )"
                       R"("rx": "7E9"}, {"id": "abs", "rx": "7EA"}])";
    Group group;
    bool has_group = true;
    bool has_code = true;
    bytes module = guest().build();
    std::string sha;
    std::string binary;
    bool has_binary = true;
    std::string files_extra;
    std::string variant_files = R"(["a.json"])";
    std::string publisher;
    std::string operations;
    std::string memory;
    std::string data = kData;

    std::string conversation() const
    {
        Group g = group;
        if (g.code.empty() && has_code) {
            g.code = R"({"file": "guest.wasm", "sha256": ")" +
                     (sha.empty() ? sha_of(module) : sha) + "\"}";
        }
        return g.json();
    }

    std::string json(bool packed = true) const
    {
        std::string out =
            "{\"havne_plugin\": " + format +
            R"(, "id": "talker", "name": "Talker", "version": "1.2.0", )"
            R"("requires": {"core": "0.1.0"}, "source": {"name": "t"}, )"
            R"("tiers": )" +
            tiers + (publisher.empty() ? "" : ", \"publisher\": " + publisher) +
            ", \"ecus\": " + ecus +
            R"(, "variants": [{"id": "base", "files": )" + variant_files + "}]";
        if (packed) {
            out += ", \"files\": {\"a.json\": " + data;
            if (has_binary) {
                out += ", \"guest.wasm\": " +
                       (binary.empty() ? R"({"kind": "wasm", "base64": ")" +
                                             base64(module) + "\"}"
                                       : binary);
            }
            out += files_extra + "}";
        }
        if (has_group) {
            out += ", \"conversation\": " + conversation();
        }
        if (!operations.empty()) {
            out += ", \"operations\": " + operations;
        }
        if (!memory.empty()) {
            out += ", \"memory\": " + memory;
        }
        return out + "}";
    }
};

struct Folder {
    std::map<std::string, std::string> files;
    std::vector<std::string> asked;

    static int read(void* user, const char* path, const char** bytes,
                    size_t* length)
    {
        auto* self = static_cast<Folder*>(user);
        self->asked.emplace_back(path);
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

inline Plugin load_packed(const std::string& json,
                          ecuio_status_t* status = nullptr)
{
    ecuio_plugin_t* p = reinterpret_cast<ecuio_plugin_t*>(1);
    const ecuio_status_t s =
        ecuio_plugin_load(json.data(), json.size(), nullptr, nullptr, &p);
    if (status != nullptr) {
        *status = s;
    }
    if (s != ECUIO_OK) {
        EXPECT_EQ(p, nullptr) << "out is NULL on a failure";
        return Plugin(nullptr);
    }
    return Plugin(p);
}

inline Folder folder_of(const Made& m)
{
    Folder f;
    f.files["manifest.json"] = m.json(false);
    f.files["a.json"] = m.data;
    f.files["guest.wasm"] = std::string(m.module.begin(), m.module.end());
    return f;
}

inline Plugin load_folder(Folder& f, ecuio_status_t* status = nullptr)
{
    ecuio_plugin_t* p = nullptr;
    const std::string& manifest = f.files["manifest.json"];
    const ecuio_status_t s = ecuio_plugin_load(manifest.data(), manifest.size(),
                                               &Folder::read, &f, &p);
    if (status != nullptr) {
        *status = s;
    }
    return Plugin(s == ECUIO_OK ? p : nullptr);
}

inline std::string refusal_of(const std::string& package)
{
    ecuio_status_t s = ECUIO_OK;
    const Plugin p = load_packed(package, &s);
    EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT);
    return ecuio_last_error_detail();
}

inline std::string packed_refusal(const Made& m)
{
    return refusal_of(m.json());
}

inline std::string fingerprint_of(const ecuio_plugin_t* p)
{
    ecuio_plugin_fingerprint_t f{};
    f.struct_size = sizeof f;
    EXPECT_EQ(ecuio_plugin_fingerprint(p, &f), ECUIO_OK);
    return ecuio_sha256::hex(f.fingerprint);
}

inline std::string swap(std::string text, const std::string& from,
                        const std::string& to)
{
    const size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

inline ecuio_plugin_conversation_t conversation_of(const ecuio_plugin_t* p)
{
    ecuio_plugin_conversation_t c;
    std::memset(&c, 0xA5, sizeof c);
    c.struct_size = sizeof c;
    EXPECT_EQ(ecuio_plugin_conversation(p, &c), ECUIO_OK);
    return c;
}

inline std::string ecu_id(int i)
{
    return i == 0   ? std::string("pcm")
           : i == 1 ? std::string(31, 'x')
                    : "e" + std::to_string(i);
}

inline void all_32_ecus(Made& m)
{
    std::string ecus = "[";
    std::string ids = "[";
    for (int i = 0; i < 32; ++i) {
        char ecu[96];
        std::snprintf(ecu, sizeof ecu,
                      R"({"id": "%s", "rx": "%X", "tx": "%X"})",
                      ecu_id(i).c_str(), 0x700 + i, 0x600 + i);
        ecus += std::string(i > 0 ? ", " : "") + ecu;
        ids += std::string(i > 0 ? ", " : "") + "\"" + ecu_id(i) + "\"";
    }
    m.ecus = ecus + "]";
    m.group.ecus = ids + "]";
}

inline ecuio_plugin_conversation_ecu_t ecu_of(const ecuio_plugin_t* p,
                                              uint32_t index)
{
    ecuio_plugin_conversation_ecu_t e;
    std::memset(&e, 0xA5, sizeof e);
    e.struct_size = sizeof e;
    EXPECT_EQ(ecuio_plugin_conversation_ecu(p, index, &e), ECUIO_OK);
    return e;
}

inline ecuio_plugin_service_t service_of(const ecuio_plugin_t* p,
                                         uint32_t index)
{
    ecuio_plugin_service_t s;
    std::memset(&s, 0xA5, sizeof s);
    s.struct_size = sizeof s;
    EXPECT_EQ(ecuio_plugin_service(p, index, &s), ECUIO_OK);
    return s;
}

inline ecuio_plugin_security_level_t level_of(const ecuio_plugin_t* p,
                                              uint32_t index)
{
    ecuio_plugin_security_level_t l;
    std::memset(&l, 0xA5, sizeof l);
    l.struct_size = sizeof l;
    EXPECT_EQ(ecuio_plugin_security_level(p, index, &l), ECUIO_OK);
    return l;
}

struct Refusal {
    const char* what;
    std::function<void(Made&)> change;
    const char* words;
};

inline void expect_refused(const std::vector<Refusal>& rows)
{
    for (const Refusal& r : rows) {
        Made m;
        r.change(m);
        const std::string why = packed_refusal(m);
        EXPECT_NE(why.find(r.words), std::string::npos)
            << r.what << ": " << why;
        EXPECT_EQ(why.compare(0, 5, "line "), 0) << r.what << ": " << why;
    }
}
} // namespace conversation_test

#endif
