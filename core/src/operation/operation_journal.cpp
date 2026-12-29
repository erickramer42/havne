#include "operation_journal.h"

#include "folder_files.h"
#include "json.h"
#include "plugin/plugin_rules.h"
#include "sha256.h"
#include "store_file.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>

namespace ecuio_operation {

namespace {

const char* state_word(journal_state s)
{
    switch (s) {
    case journal_state::writing:
        return "writing";
    case journal_state::done:
        return "done";
    default:
        return "ready";
    }
}

std::string text(const std::string& s)
{
    std::string out;
    ecuio_json::write_string(out, s);
    return out;
}

std::string hex_of(uint64_t v, int digits)
{
    char text[24];
    std::snprintf(text, sizeof text, "%0*llX", digits,
                  static_cast<unsigned long long>(v));
    return text;
}

const char* const kRoles[] = {"hardware", "software", "base"};
constexpr char kSuffix[] = ".havnejournal";

constexpr size_t kKeyDigits = 16;

std::string name_of(uint32_t rx, const std::string& key)
{
    return hex_of(rx, 8) + (key.empty() ? "" : "." + key) + kSuffix;
}

std::string idents_text(const journal_mark& m)
{
    std::string t = ",\n  \"ident\": [";
    for (uint32_t i = 0; i < m.ident_count; ++i) {
        const journal_ident& d = m.idents[i];
        t += i == 0 ? "\n" : ",\n";
        t += "    {\"did\": \"" + hex_of(d.did, 4) + "\", \"role\": \"" +
             kRoles[d.role - ECUIO_DUMP_ROLE_HARDWARE] + "\", \"hex\": \"";
        for (uint8_t k = 0; k < d.size; ++k) {
            t += hex_of(d.value[k], 2);
        }
        t += "\"}";
    }
    return t + "\n  ]";
}

bool holds_all(const journal_head& a, const journal_head& b)
{
    for (const sector& t : b.sectors) {
        bool in = false;
        for (const sector& s : a.sectors) {
            in = in || (s.address <= t.address && t.bytes <= s.bytes &&
                        t.address - s.address <= s.bytes - t.bytes);
        }
        if (!in) {
            return false;
        }
    }
    return true;
}

enum class record_got { absent, unread, read };

record_got read_record(const std::string& folder, uint32_t rx,
                       const std::string& key, journal_record* j)
{
    std::string bytes;
    std::string why;
    const ecuio_store_file::file_read r = ecuio_store_file::read_file(
        journal_path(folder, rx, key), kJournalMax, 0, &bytes, &why);
    if (r == ecuio_store_file::file_read::none) {
        return record_got::absent;
    }
    return r == ecuio_store_file::file_read::read &&
                   journal_read_any(bytes, rx, key, j)
               ? record_got::read
               : record_got::unread;
}

} // namespace

std::string journal_key(const std::string& vin)
{
    return vin.empty() ? std::string()
                       : ecuio_sha256::hex_of(vin.data(), vin.size())
                             .substr(0, kKeyDigits);
}

std::string journal_path(const std::string& folder, uint32_t rx,
                         const std::string& key)
{
    return folder + "/" + name_of(rx, key);
}

std::vector<std::string> journal_keys(const std::string& folder, uint32_t rx)
{
    std::vector<std::string> names;
    std::vector<std::string> keys;
    if (!ecuio_files::list_folder(folder, &names)) {
        return keys;
    }
    const std::string head = hex_of(rx, 8) + ".";
    const size_t suffix = sizeof kSuffix - 1;
    for (const std::string& n : names) {
        if (n.size() != head.size() + kKeyDigits + suffix ||
            n.compare(0, head.size(), head) != 0 ||
            n.compare(n.size() - suffix, suffix, kSuffix) != 0) {
            continue;
        }
        std::string key = n.substr(head.size(), kKeyDigits);
        if (key.find_first_not_of("0123456789abcdef") == std::string::npos) {
            keys.push_back(std::move(key));
        }
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

std::string journal_name(uint32_t rx, const std::string& key)
{
    return name_of(rx, key);
}

bool journal_fingerprint(const std::string& hex, uint8_t out[32])
{
    std::memset(out, 0, 32);
    if (hex.size() != 64 ||
        hex.find_first_not_of("0123456789abcdef") != std::string::npos) {
        return false;
    }
    for (size_t i = 0; i < 64; ++i) {
        const char c = hex[i];
        const auto d = static_cast<uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10);
        out[i / 2] =
            static_cast<uint8_t>(out[i / 2] | (i % 2 == 0 ? d << 4 : d));
    }
    return true;
}

bool journal_name_read(const std::string& name, uint32_t* rx, std::string* key)
{
    const size_t suffix = sizeof kSuffix - 1;
    const size_t bare = 8 + suffix;
    if ((name.size() != bare && name.size() != bare + 1 + kKeyDigits) ||
        name.find_first_not_of("0123456789ABCDEF") != 8) {
        return false;
    }
    uint32_t at = 0;
    for (size_t i = 0; i < 8; ++i) {
        const char c = name[i];
        at = (at << 4) |
             static_cast<uint32_t>(c <= '9' ? c - '0' : c - 'A' + 10);
    }
    const std::string k =
        name.size() == bare ? std::string() : name.substr(9, kKeyDigits);
    if (k.find_first_not_of("0123456789abcdef") != std::string::npos ||
        name_of(at, k) != name) {
        return false;
    }
    *rx = at;
    *key = k;
    return true;
}

std::string journal_text(const journal_head& h, const journal_mark& m)
{
    std::string t = "{\n  \"havne_journal\": 1,\n  \"state\": \"";
    t += state_word(m.state);
    t += "\",\n  \"operation\": " + text(h.operation);
    t += ",\n  \"plugin\": " + text(h.fingerprint);
    if (!h.map.empty()) {
        t += ",\n  \"map\": " + text(h.map);
    }
    t += ",\n  \"rx\": \"" + hex_of(h.rx, 3) + "\"";
    if (!h.vin.empty()) {
        t += ",\n  \"vin\": " + text(h.vin);
    }
    if (!h.part.empty() || !h.hardware.empty() || !h.ecu_name.empty()) {
        t += ",\n  \"module\": {\"part\": " + text(h.part) +
             ", \"hardware\": " + text(h.hardware) +
             ", \"name\": " + text(h.ecu_name) + "}";
    }
    t += ",\n  \"copy\": null";
    if (!h.restore.empty()) {
        t += ",\n  \"restore\": {\"";
        t += h.raw ? "raw" : "copy";
        t += "\": " + text(h.restore) + "}";
    }
    if (h.own_restore) {
        t += h.own.empty() ? std::string(",\n  \"own\": {}")
                           : ",\n  \"own\": {\"sha256\": " + text(h.own) + "}";
    }
    if (!h.path.empty()) {
        t += ",\n  \"path\": " + text(h.path);
    }
    if (h.file_bytes > 0) {
        t += ",\n  \"file\": {\"bytes\": " + std::to_string(h.file_bytes) +
             ", \"modified_us\": " + std::to_string(h.file_modified) + "}";
    }
    t += ",\n  \"utc\": " + std::to_string(h.utc);
    if (m.state == journal_state::done && m.ended > 0) {
        t += ",\n  \"ended\": " + std::to_string(m.ended);
    }
    t += ",\n  \"erased\": " + std::to_string(m.erased);
    if (m.ident_count > 0) {
        t += idents_text(m);
    }
    if (m.matched) {
        t += ",\n  \"identity\": \"match\"";
    }
    if (h.recoveries > 0) {
        t += ",\n  \"recoveries\": " + std::to_string(h.recoveries);
    }
    t += ",\n  \"images\": [";
    for (size_t i = 0; i < h.images.size(); ++i) {
        t += (i == 0 ? "" : ", ") + text(h.images[i]);
    }
    t += "],\n  \"sectors\": [";
    for (size_t i = 0; i < h.sectors.size(); ++i) {
        t += i == 0 ? "\n" : ",\n";
        t += "    {\"address\": \"" + hex_of(h.sectors[i].address, 8) +
             "\", \"bytes\": " + std::to_string(h.sectors[i].bytes) +
             ", \"written\": " + (i < m.written ? "true" : "false") + "}";
    }
    t += h.sectors.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return t;
}

namespace {

using ecuio_json::Type;
using ecuio_json::Value;

bool hex_value(const Value* v, size_t most, uint64_t* out)
{
    if (v == nullptr || v->type != Type::string || v->text.empty() ||
        v->text.size() > most) {
        return false;
    }
    uint64_t n = 0;
    for (const char c : v->text) {
        const int d = c >= '0' && c <= '9'   ? c - '0'
                      : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                             : -1;
        if (d < 0) {
            return false;
        }
        n = (n << 4) | static_cast<uint64_t>(d);
    }
    *out = n;
    return true;
}

bool whole(const Value* v, uint64_t most, uint64_t* out)
{
    if (v == nullptr || v->type != Type::number || !(v->number >= 0) ||
        v->number > static_cast<double>(most) ||
        static_cast<uint64_t>(v->number) > most ||
        v->number != static_cast<double>(static_cast<uint64_t>(v->number))) {
        return false;
    }
    *out = static_cast<uint64_t>(v->number);
    return true;
}

/* written sectors come first: a mark counts them from the start */
bool sectors_of(const Value* list, journal_record* out)
{
    if (list == nullptr || list->type != Type::array ||
        list->items.size() > ECUIO_PLUGIN_MAX_SECTORS) {
        return false;
    }
    bool gap = false;
    for (const Value& v : list->items) {
        sector c;
        uint64_t bytes = 0;
        const Value* written =
            v.type == Type::object ? v.find("written") : nullptr;
        if (written == nullptr || written->type != Type::boolean ||
            !hex_value(v.find("address"), 8, &c.address) ||
            !whole(v.find("bytes"), UINT32_MAX, &bytes) || bytes == 0 ||
            (written->boolean && gap)) {
            return false;
        }
        c.bytes = bytes;
        gap = gap || !written->boolean;
        out->mark.written += written->boolean ? 1u : 0u;
        out->head.sectors.push_back(c);
    }
    return true;
}

bool ident_of(const Value& v, journal_ident* d)
{
    uint64_t did = 0;
    const Value* role = v.type == Type::object ? v.find("role") : nullptr;
    const Value* hex = v.type == Type::object ? v.find("hex") : nullptr;
    if (v.type != Type::object || !hex_value(v.find("did"), 4, &did) ||
        role == nullptr || role->type != Type::string || hex == nullptr ||
        hex->type != Type::string || hex->text.empty() ||
        hex->text.size() % 2 != 0 ||
        hex->text.size() > 2 * ECUIO_DUMP_IDENT_MAX) {
        return false;
    }
    d->did = static_cast<uint32_t>(did);
    d->role = 0;
    for (uint32_t k = 0; k < 3; ++k) {
        if (role->text == kRoles[k]) {
            d->role = ECUIO_DUMP_ROLE_HARDWARE + k;
        }
    }
    Value pair;
    pair.type = Type::string;
    for (size_t k = 0; k < hex->text.size(); k += 2) {
        pair.text = hex->text.substr(k, 2);
        uint64_t b = 0;
        if (!hex_value(&pair, 2, &b)) {
            return false;
        }
        d->value[k / 2] = static_cast<uint8_t>(b);
    }
    d->size = static_cast<uint8_t>(hex->text.size() / 2);
    return d->role != 0;
}

bool idents_of(const Value* list, journal_mark* m)
{
    if (list == nullptr) {
        return true;
    }
    if (list->type != Type::array ||
        list->items.size() > ECUIO_PLUGIN_MAX_IDENTS) {
        return false;
    }
    for (const Value& v : list->items) {
        if (!ident_of(v, &m->idents[m->ident_count++])) {
            return false;
        }
    }
    return true;
}

bool images_of(const Value* list, journal_head* h)
{
    if (list == nullptr || list->type != Type::array ||
        list->items.size() > ECUIO_PLUGIN_MAX_STEPS) {
        return false;
    }
    for (const Value& i : list->items) {
        if (i.type != Type::string || i.text.size() != 64) {
            return false;
        }
        h->images.push_back(i.text);
    }
    return true;
}

bool restore_of(const Value* v, journal_head* h)
{
    if (v == nullptr) {
        return true;
    }
    if (v->type != Type::object || v->members.size() != 1) {
        return false;
    }
    const Value* copy = v->find("copy");
    const Value* raw = v->find("raw");
    const Value* name = copy != nullptr ? copy : raw;
    if (name == nullptr || name->type != Type::string || name->text.empty()) {
        return false;
    }
    h->restore = name->text;
    h->raw = raw != nullptr;
    return true;
}

bool file_of(const Value* v, journal_head* h)
{
    if (v == nullptr) {
        return true;
    }
    uint64_t bytes = 0;
    uint64_t at = 0;
    if (v->type != Type::object || v->members.size() != 2 ||
        !whole(v->find("bytes"), INT64_MAX, &bytes) || bytes == 0 ||
        !whole(v->find("modified_us"), INT64_MAX, &at)) {
        return false;
    }
    h->file_bytes = bytes;
    h->file_modified = static_cast<int64_t>(at);
    return true;
}

bool own_of(const Value* v, journal_head* h)
{
    if (v == nullptr) {
        return true;
    }
    if (v->type != Type::object || v->members.size() > 1) {
        return false;
    }
    h->own_restore = true;
    if (v->members.empty()) {
        return true;
    }
    const Value* sha = v->find("sha256");
    if (sha == nullptr || sha->type != Type::string || sha->text.size() != 64 ||
        sha->text.find_first_not_of("0123456789abcdef") != std::string::npos) {
        return false;
    }
    h->own = sha->text;
    return true;
}

bool map_of(const Value* v, journal_head* h)
{
    if (v == nullptr) {
        return true;
    }
    if (v->type != Type::string || !ecuio_plugin_rules::id_ok(v->text, 31)) {
        return false;
    }
    h->map = v->text;
    return true;
}

bool vin_of(const Value* v, journal_head* h)
{
    if (v == nullptr) {
        return true;
    }
    if (v->type != Type::string || v->text.size() != 17 ||
        v->text.find_first_not_of("0123456789ABCDEFGHJKLMNPRSTUVWXYZ") !=
            std::string::npos) {
        return false;
    }
    h->vin = v->text;
    return true;
}

bool module_of(const Value* v, journal_head* h)
{
    if (v == nullptr) {
        return true;
    }
    if (v->type != Type::object || v->members.size() != 3) {
        return false;
    }
    std::string* const fields[] = {&h->part, &h->hardware, &h->ecu_name};
    const char* const names[] = {"part", "hardware", "name"};
    for (size_t i = 0; i < 3; ++i) {
        const Value* f = v->find(names[i]);
        if (f == nullptr || f->type != Type::string ||
            f->text.size() >= ECUIO_IDENTITY_TEXT_LEN) {
            return false;
        }
        *fields[i] = f->text;
    }
    return true;
}

bool head_of(const Value& root, uint32_t rx, journal_record* out)
{
    const Value* operation = root.find("operation");
    const Value* plugin = root.find("plugin");
    const Value* copy = root.find("copy");
    const Value* recoveries = root.find("recoveries");
    const Value* path = root.find("path");
    uint64_t at_rx = 0;
    uint64_t utc = 0;
    uint64_t n = 0;
    if (operation == nullptr || operation->type != Type::string ||
        plugin == nullptr || plugin->type != Type::string ||
        plugin->text.size() != 64 || !hex_value(root.find("rx"), 8, &at_rx) ||
        at_rx != rx || copy == nullptr ||
        (copy->type != Type::string && copy->type != Type::null) ||
        !whole(root.find("utc"), INT64_MAX, &utc) ||
        (recoveries != nullptr && !whole(recoveries, UINT32_MAX, &n)) ||
        (path != nullptr &&
         (path->type != Type::string || path->text.empty()))) {
        return false;
    }
    journal_head& h = out->head;
    h.operation = operation->text;
    h.fingerprint = plugin->text;
    h.rx = rx;
    h.utc = static_cast<int64_t>(utc);
    h.recoveries = static_cast<uint32_t>(n);
    h.path = path != nullptr ? path->text : "";
    if (!vin_of(root.find("vin"), &h) || !map_of(root.find("map"), &h) ||
        !module_of(root.find("module"), &h) ||
        !restore_of(root.find("restore"), &h) ||
        !file_of(root.find("file"), &h) || !own_of(root.find("own"), &h) ||
        !images_of(root.find("images"), &h) ||
        !sectors_of(root.find("sectors"), out) ||
        !idents_of(root.find("ident"), &out->mark)) {
        return false;
    }
    const Value* identity = root.find("identity");
    if (identity != nullptr &&
        (identity->type != Type::string || identity->text != "match")) {
        return false;
    }
    out->mark.matched = identity != nullptr;
    const uint64_t all = h.sectors.size();
    uint64_t erased = all;
    const Value* e = root.find("erased");
    if (e != nullptr &&
        (!whole(e, all, &erased) || erased < out->mark.written)) {
        return false;
    }
    out->mark.erased = static_cast<uint32_t>(erased);
    return true;
}

void failed(journal_view* v, std::string why)
{
    v->found = journal_found::failed;
    v->record = journal_record{};
    v->why = std::move(why);
}

const Value* state_of(const std::string& bytes, Value* root)
{
    ecuio_json::Error error;
    ecuio_json::Limits limits;
    limits.max_bytes = kJournalMax;
    limits.max_depth = 4;
    if (!ecuio_json::parse(bytes.data(), bytes.size(), root, &error, limits) ||
        root->type != Type::object) {
        return nullptr;
    }
    const Value* state = root->find("state");
    const Value* format = root->find("havne_journal");
    return format == nullptr || state == nullptr ||
                   format->type != Type::number || format->number != 1 ||
                   state->type != Type::string
               ? nullptr
               : state;
}

} // namespace

journal_view journal_judge(const std::string& folder, uint32_t rx,
                           const std::string& key)
{
    journal_view v;
    std::string bytes;
    std::string read_why;
    const ecuio_store_file::file_read r = ecuio_store_file::read_file(
        journal_path(folder, rx, key), kJournalMax, 0, &bytes, &read_why);
    if (r == ecuio_store_file::file_read::none) {
        return v;
    }
    const std::string name = name_of(rx, key);
    if (r == ecuio_store_file::file_read::failed) {
        failed(&v, "the flash journal " + name + " " + read_why);
        return v;
    }
    const std::string unread =
        "the flash journal " + name +
        " isn't one this Havne reads: the module may be mid-flash";
    Value root;
    const Value* state = state_of(bytes, &root);
    if (state == nullptr) {
        failed(&v, unread);
        return v;
    }
    if (state->text == "writing") {
        if (!head_of(root, rx, &v.record)) {
            failed(&v, unread);
            return v;
        }
        v.record.mark.state = journal_state::writing;
        v.found = journal_found::unfinished;
        v.why = "the flash journal " + name +
                " says a flash of this module didn't finish: the module may "
                "be mid-flash";
        return v;
    }
    if (state->text != "ready" && state->text != "done") {
        failed(&v, unread);
    }
    return v;
}

bool journal_since(const std::string& folder, uint32_t rx,
                   const std::string& key, int64_t utc)
{
    journal_record r;
    const record_got got = read_record(folder, rx, key, &r);
    return got == record_got::unread ||
           (got == record_got::read &&
            (r.mark.state == journal_state::writing ||
             (r.mark.state == journal_state::done &&
              (r.mark.ended == 0 || r.mark.ended >= utc))));
}

bool journal_read_any(const std::string& bytes, uint32_t rx,
                      const std::string& key, journal_record* out)
{
    *out = journal_record{};
    Value root;
    const Value* state = state_of(bytes, &root);
    const journal_state states[] = {
        journal_state::ready, journal_state::writing, journal_state::done};
    size_t at = 0;
    while (state != nullptr && at < 3 &&
           state->text != state_word(states[at])) {
        ++at;
    }
    if (state == nullptr || at == 3 || !head_of(root, rx, out) ||
        (!key.empty() && journal_key(out->head.vin) != key)) {
        *out = journal_record{};
        return false;
    }
    out->mark.state = states[at];
    const Value* ended =
        states[at] == journal_state::done ? root.find("ended") : nullptr;
    uint64_t end = 0;
    if (ended != nullptr && (!whole(ended, INT64_MAX, &end) || end == 0)) {
        *out = journal_record{};
        return false;
    }
    out->mark.ended = static_cast<int64_t>(end);
    return true;
}

journal_writer::journal_writer() = default;

journal_writer::~journal_writer()
{
    try {
        close(false);
        // NOLINTNEXTLINE(bugprone-empty-catch): the join fails only on a bad thread
    } catch (const std::exception&) {
    }
}

bool journal_writer::write(const journal_mark& m, std::string* why)
{
    bool renamed = false;
    const int fail = journal_test_fail_at.exchange(0);
    journal_mark stamped = m;
    if (m.state == journal_state::done) {
        stamped.ended = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    }
    try {
        const journal_head& h = at_before_ ? before_.head : head_;
        if (!ecuio_store_file::replace_whole(path_, journal_text(h, stamped),
                                             fail, nullptr, &renamed, why)) {
            return false;
        }
        return true;
    } catch (const std::bad_alloc&) {
        *why = "out of memory";
        return false;
    }
}

void journal_writer::release()
{
    path_.clear();
    folder_.clear();
    key_.clear();
    wrote_ = false;
    unfinished_ = false;
    has_before_ = false;
    at_before_ = false;
    if (claim_ != nullptr) {
        claim_->release();
    }
}

bool journal_writer::claim(const std::string& folder, uint32_t rx,
                           const std::string& key, journal_view* view,
                           std::string* why)
{
    close(false);
    try {
        refused_ = ECUIO_ERR_LOAD_FAILED;
        if (claim_ == nullptr) {
            claim_ = std::make_unique<ecuio_files::file_lock>();
        }
        const ecuio_files::lock_got got = ecuio_files::lock_file(
            journal_path(folder, rx, key) + ".lock", 0, claim_.get(), why);
        if (got != ecuio_files::lock_got::locked) {
            const bool busy = got == ecuio_files::lock_got::busy;
            refused_ = busy ? ECUIO_ERR_IN_USE : ECUIO_ERR_LOAD_FAILED;
            *why = busy ? "another session is flashing or recovering this "
                          "module from this folder"
                        : "the flash journal can't be claimed: " + *why;
            return false;
        }
        if (void (*hook)() = journal_test_claimed.load()) {
            hook();
        }
        *view = journal_judge(folder, rx, key);
        folder_ = folder;
        key_ = key;
        unfinished_ = view->found != journal_found::none;
        return true;
    } catch (const std::bad_alloc&) {
        release();
        refused_ = ECUIO_ERR_OUT_OF_MEMORY;
        *why = "out of memory";
        return false;
    } catch (const std::exception&) {
        release();
        *why = "the flash journal can't be claimed";
        return false;
    }
}

bool journal_writer::begin(journal_head head, std::string* why,
                           const journal_mark& first,
                           const journal_record* before)
{
    if (folder_.empty() || thread_.joinable()) {
        *why = "the flash journal isn't claimed";
        return false;
    }
    if (unfinished_ && first.state == journal_state::ready) {
        release();
        *why = "the module's journal isn't one a new flash writes over";
        return false;
    }
    try {
        path_ = journal_path(folder_, head.rx, key_);
        head_ = std::move(head);
        has_before_ = before != nullptr;
        at_before_ = has_before_;
        pending_before_ = false;
        if (has_before_) {
            before_ = *before;
        }
        posted_.store(0);
        flushed_.store(0);
        failed_.store(false);
        stop_ = false;
        thread_ = std::thread(&journal_writer::loop, this);
    } catch (const std::exception&) {
        release();
        *why = "the flash journal's writer can't start";
        return false;
    }
    if (!write(has_before_ ? before_.mark : first, why)) {
        join();
        release();
        *why = "the flash journal can't be written: " + *why;
        return false;
    }
    wrote_ = true;
    return true;
}

void journal_writer::post(const journal_mark& m)
{
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        pending_ = m;
        pending_before_ = false;
        posted_.store(posted_.load(std::memory_order_relaxed) + 1,
                      std::memory_order_release);
    }
    wake_.notify_one();
}

void journal_writer::post_before()
{
    if (!has_before_ || posted() == 0) {
        return;
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        pending_ = before_.mark;
        pending_before_ = true;
        posted_.store(posted_.load(std::memory_order_relaxed) + 1,
                      std::memory_order_release);
    }
    wake_.notify_one();
}

void journal_writer::loop()
{
    for (;;) {
        journal_mark m;
        bool before = false;
        uint32_t target = 0;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [&] {
                return stop_ || posted_.load(std::memory_order_relaxed) !=
                                    flushed_.load(std::memory_order_relaxed);
            });
            if (posted_.load(std::memory_order_relaxed) ==
                flushed_.load(std::memory_order_relaxed)) {
                return;
            }
            m = pending_;
            before = pending_before_;
            target = posted_.load(std::memory_order_relaxed);
        }
        while (journal_test_hold.load(std::memory_order_acquire)) {
        }
        at_before_ = before;
        std::string why;
        if (!write(m, &why)) {
            std::snprintf(words_, sizeof words_,
                          "the flash journal can't be written: %s",
                          why.c_str());
            failed_.store(true, std::memory_order_release);
            return;
        }
        flushed_.store(target, std::memory_order_release);
    }
}

void journal_writer::join()
{
    if (thread_.joinable()) {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_one();
        thread_.join();
    }
}

void journal_writer::settle()
{
    join();
    const bool last = pending_.state == journal_state::ready ||
                      pending_.state == journal_state::done;
    if (!failed() || pending_before_ || !last || path_.empty()) {
        return;
    }
    try {
        at_before_ = false;
        std::string why;
        if (write(pending_, &why)) {
            flushed_.store(posted_.load());
            failed_.store(false);
        }
        // NOLINTNEXTLINE(bugprone-empty-catch): the mark stays as it failed
    } catch (const std::exception&) {
    }
}

void journal_writer::close(bool remove)
{
    join();
    const bool clean = remove && !unfinished_;
    if (clean && wrote_) {
        ecuio_files::remove_file(path_);
    }
    release();
}

void journal_writer::close_as(const journal_record& r)
{
    join();
    try {
        if (wrote_) {
            std::string why;
            at_before_ = false;
            head_ = r.head;
            (void)write(r.mark, &why);
        }
    } catch (const std::bad_alloc&) {
        release();
        throw;
    }
    release();
}

journal_placed journal_place(const std::string& folder, uint32_t rx,
                             const std::string& vin, const journal_began& began,
                             uint32_t latest)
{
    const std::string key = journal_key(vin);
    ecuio_files::file_lock from;
    ecuio_files::file_lock to;
    std::string why;
    if (key.empty() ||
        ecuio_files::lock_file(journal_path(folder, rx) + ".lock", 0, &from,
                               &why) != ecuio_files::lock_got::locked ||
        ecuio_files::lock_file(journal_path(folder, rx, key) + ".lock", 0, &to,
                               &why) != ecuio_files::lock_got::locked) {
        return journal_placed::kept;
    }
    journal_record moving;
    const record_got got = read_record(folder, rx, {}, &moving);
    if (got != record_got::read) {
        return got == record_got::absent ? journal_placed::none
                                         : journal_placed::kept;
    }
    journal_record own;
    const record_got mine = read_record(folder, rx, key, &own);
    const bool own_read = mine == record_got::read;
    const bool own_open = own_read && own.mark.state == journal_state::writing;
    if (moving.head.utc != began.utc ||
        moving.head.recoveries < began.recoveries ||
        moving.head.recoveries > latest || !moving.head.vin.empty() ||
        mine == record_got::unread ||
        (own_read && own.head.utc > moving.head.utc) ||
        (own_open && (moving.mark.state != journal_state::done ||
                      !holds_all(moving.head, own.head)))) {
        return journal_placed::kept;
    }
    moving.head.vin = vin;
    bool renamed = false;
    if (!ecuio_store_file::replace_whole(journal_path(folder, rx, key),
                                         journal_text(moving.head, moving.mark),
                                         0, nullptr, &renamed, &why) &&
        !renamed) {
        return journal_placed::kept;
    }
    ecuio_files::remove_file(journal_path(folder, rx));
    return journal_placed::moved;
}

} // namespace ecuio_operation
