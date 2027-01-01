#include "ecuio/plugin.h"
#include "base64.h"
#include "error_detail.h"
#include "json.h"
#include "json_build.h"
#include "sha256.h"
#include "status_guard.h"

#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

using ecuio_json::Member;
using ecuio_json::Type;
using ecuio_json::Value;
using ecuio_json::add;
using ecuio_json::empty_of;
using ecuio_json::text_value;

struct refusal {
    std::string words;
};

enum class Kind { data, wasm, bin };

struct Ref {
    std::string path;
    Kind kind = Kind::data;
    std::vector<Value*> holders;
};

Value* member(Value& object, const char* key)
{
    for (Member& m : object.members) {
        if (m.key == key) {
            return &m.value;
        }
    }
    return nullptr;
}

void note(std::vector<Ref>& refs, Value& at, const char* key, Kind kind,
          Value* holder)
{
    Value* file = member(at, key);
    if (file == nullptr || file->type != Type::string) {
        return;
    }
    for (Ref& r : refs) {
        if (r.path == file->text) {
            r.holders.push_back(holder);
            return;
        }
    }
    Ref r;
    r.path = file->text;
    r.kind = kind;
    r.holders.push_back(holder);
    refs.push_back(std::move(r));
}

std::vector<Ref> named_files(Value& root)
{
    std::vector<Ref> refs;
    const auto note_data = [&refs](const Value& f) {
        if (f.type != Type::string) {
            return;
        }
        for (const Ref& r : refs) {
            if (r.path == f.text) {
                return;
            }
        }
        Ref r;
        r.path = f.text;
        refs.push_back(std::move(r));
    };
    if (Value* variants = member(root, "variants")) {
        for (Value& v : variants->items) {
            if (Value* list = member(v, "files")) {
                for (const Value& f : list->items) {
                    note_data(f);
                }
            }
        }
    }
    if (Value* pages = member(root, "pages")) {
        for (const Value& f : pages->items) {
            note_data(f);
        }
    }
    if (Value* conversation = member(root, "conversation")) {
        if (Value* code = member(*conversation, "code")) {
            note(refs, *code, "file", Kind::wasm, code);
        }
    }
    if (Value* operations = member(root, "operations")) {
        for (Value& op : operations->items) {
            if (Value* kernel = member(op, "kernel")) {
                note(refs, *kernel, "file", Kind::bin, kernel);
            }
            if (Value* steps = member(op, "steps")) {
                for (Value& s : steps->items) {
                    note(refs, s, "file", Kind::bin, &s);
                }
            }
        }
    }
    return refs;
}

void fill_sha256(const Ref& r, const std::string& hex)
{
    for (Value* holder : r.holders) {
        if (member(*holder, "sha256") == nullptr) {
            add(*holder, "sha256", text_value(hex));
        }
    }
}

std::string packed_text(const char* manifest, size_t length,
                        ecuio_plugin_read_t read, void* user)
{
    ecuio_plugin_t* folder = nullptr;
    const ecuio_status_t st =
        ecuio_plugin_load(manifest, length, read, user, &folder);
    if (st != ECUIO_OK) {
        throw ecuio_status_t{st};
    }
    ecuio_plugin_fingerprint_t before{};
    before.struct_size = sizeof before;
    ecuio_plugin_fingerprint(folder, &before);
    ecuio_plugin_free(folder);

    Value root;
    ecuio_json::Error error;
    ecuio_json::Limits limits;
    limits.max_bytes = ECUIO_PLUGIN_MANIFEST_MAX;
    if (!ecuio_json::parse(manifest, length, &root, &error, limits)) {
        throw refusal{error.to_string()};
    }
    std::vector<Ref> refs = named_files(root);
    Value files = empty_of(Type::object);
    for (const Ref& r : refs) {
        const char* bytes = nullptr;
        size_t size = 0;
        if (read(user, r.path.c_str(), &bytes, &size) != 0 ||
            (bytes == nullptr && size > 0)) {
            throw refusal{"file \"" + r.path + "\" couldn't be read"};
        }
        if (r.kind == Kind::data) {
            Value parsed;
            ecuio_json::Limits fl;
            fl.max_bytes = ECUIO_PLUGIN_PACKAGE_MAX;
            if (!ecuio_json::parse(bytes != nullptr ? bytes : "", size, &parsed,
                                   &error, fl)) {
                throw refusal{r.path + ", " + error.to_string()};
            }
            add(files, r.path, std::move(parsed));
            continue;
        }
        const std::string hex = ecuio_sha256::hex_of(bytes, size);
        fill_sha256(r, hex);
        Value entry = empty_of(Type::object);
        add(entry, "kind", text_value(r.kind == Kind::wasm ? "wasm" : "bin"));
        add(entry, "base64",
            text_value(ecuio_base64_encode(
                reinterpret_cast<const uint8_t*>(bytes), size)));
        add(files, r.path, std::move(entry));
    }
    for (size_t i = 0; i < root.members.size(); ++i) {
        if (root.members[i].key == "fixtures") {
            root.members.erase(root.members.begin() +
                               static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
    add(root, "files", std::move(files));
    std::string text = ecuio_json::write(root);

    ecuio_plugin_t* packed = nullptr;
    const ecuio_status_t again =
        ecuio_plugin_load(text.data(), text.size(), nullptr, nullptr, &packed);
    if (again != ECUIO_OK) {
        throw refusal{"the packed plugin isn't taken: " +
                      std::string(ecuio_last_error_detail())};
    }
    ecuio_plugin_fingerprint_t after{};
    after.struct_size = sizeof after;
    ecuio_plugin_fingerprint(packed, &after);
    ecuio_plugin_free(packed);
    if (std::memcmp(before.fingerprint, after.fingerprint, 32) != 0) {
        throw refusal{"the packed plugin has another fingerprint than its "
                      "folder"};
    }
    return text;
}

}

extern "C" {

ecuio_status_t ecuio_plugin_pack(const char* manifest, size_t length,
                                 ecuio_plugin_read_t read, void* user,
                                 char** out, size_t* out_length)
{
    ecuio_detail_clear();
    if (out_length != nullptr) {
        *out_length = 0;
    }
    if (out != nullptr) {
        *out = nullptr;
    }
    if (out == nullptr || read == nullptr ||
        (manifest == nullptr && length > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    try {
        const std::string text = packed_text(manifest, length, read, user);
        char* copy = static_cast<char*>(std::malloc(text.size() + 1));
        if (copy == nullptr) {
            throw std::bad_alloc();
        }
        std::memcpy(copy, text.c_str(), text.size() + 1);
        *out = copy;
        if (out_length != nullptr) {
            *out_length = text.size();
        }
        return ECUIO_OK;
    } catch (const ecuio_status_t& s) {
        return s;
    } catch (const refusal& r) {
        ecuio_detail_set("%s", r.words.c_str());
        return ECUIO_ERR_INVALID_ARGUMENT;
    } catch (...) {
        return ecuio_status_of_throw(ECUIO_ERR_INVALID_ARGUMENT,
                                     "the plugin couldn't be packed");
    }
}

}
