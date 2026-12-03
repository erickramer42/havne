#include "operation_journal.h"

#include "folder_files.h"
#include "json.h"
#include "sha256.h"
#include "store_file.h"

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
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char u[8];
            std::snprintf(u, sizeof u, "\\u%04X",
                          static_cast<unsigned>(static_cast<unsigned char>(c)));
            out += u;
        } else {
            out += c;
        }
    }
    return out + "\"";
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

std::string name_of(uint32_t rx, uint64_t vehicle)
{
    return hex_of(rx, 8) + "-" + hex_of(vehicle, 16) + kSuffix;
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

} // namespace

uint64_t journal_vehicle_of(const char* vin)
{
    if (vin == nullptr || vin[0] == '\0') {
        return 0;
    }
    ecuio_sha256::hasher h;
    h.add("vin:", 4);
    h.add(vin, std::strlen(vin));
    uint8_t digest[32];
    h.finish(digest);
    uint64_t vehicle = 0;
    for (int i = 0; i < 8; ++i) {
        vehicle = (vehicle << 8) | digest[i];
    }
    return vehicle != 0 ? vehicle : 1;
}

std::string journal_car(uint64_t vehicle)
{
    return "car " + hex_of(vehicle >> 32, 8);
}

std::string journal_path(const std::string& folder, uint32_t rx,
                         uint64_t vehicle)
{
    return folder + "/" + name_of(rx, vehicle);
}

std::string journal_text(const journal_head& h, const journal_mark& m)
{
    std::string t = "{\n  \"havne_journal\": 2,\n  \"state\": \"";
    t += state_word(m.state);
    t += "\",\n  \"operation\": " + text(h.operation);
    t += ",\n  \"plugin\": " + text(h.fingerprint);
    t += ",\n  \"rx\": \"" + hex_of(h.rx, 3) + "\"";
    t += ",\n  \"vehicle\": ";
    t += h.vehicle != 0 ? "\"" + hex_of(h.vehicle, 16) + "\"" : "null";
    t += ",\n  \"copy\": ";
    t += h.copy.empty() ? std::string("null") : text(h.copy);
    if (!h.restore.empty()) {
        t += ",\n  \"restore\": {\"";
        t += h.raw ? "raw" : "copy";
        t += "\": " + text(h.restore) + "}";
    }
    if (h.own_restore) {
        t += h.own.empty() ? std::string(",\n  \"own\": {}")
                           : ",\n  \"own\": {\"sha256\": " + text(h.own) + "}";
    }
    t += ",\n  \"utc\": " + std::to_string(h.utc);
    if (m.state == journal_state::done && m.ended > 0) {
        t += ",\n  \"ended\": " + std::to_string(m.ended);
    }
    if (h.flashed > 0) {
        t += ",\n  \"flashed\": " + std::to_string(h.flashed);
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

bool head_of(const Value& root, uint32_t rx, journal_record* out)
{
    const Value* operation = root.find("operation");
    const Value* plugin = root.find("plugin");
    const Value* copy = root.find("copy");
    const Value* recoveries = root.find("recoveries");
    const Value* flashed = root.find("flashed");
    uint64_t at_rx = 0;
    uint64_t utc = 0;
    uint64_t n = 0;
    uint64_t last = 0;
    if (operation == nullptr || operation->type != Type::string ||
        plugin == nullptr || plugin->type != Type::string ||
        plugin->text.size() != 64 || !hex_value(root.find("rx"), 8, &at_rx) ||
        at_rx != rx || copy == nullptr ||
        (copy->type != Type::string && copy->type != Type::null) ||
        !whole(root.find("utc"), INT64_MAX, &utc) ||
        (recoveries != nullptr && !whole(recoveries, UINT32_MAX, &n)) ||
        (flashed != nullptr && !whole(flashed, INT64_MAX, &last))) {
        return false;
    }
    journal_head& h = out->head;
    h.operation = operation->text;
    h.fingerprint = plugin->text;
    h.rx = rx;
    h.copy = copy->type == Type::string ? copy->text : "";
    h.utc = static_cast<int64_t>(utc);
    h.recoveries = static_cast<uint32_t>(n);
    h.flashed = static_cast<int64_t>(last);
    if (!restore_of(root.find("restore"), &h) ||
        !own_of(root.find("own"), &h) || !images_of(root.find("images"), &h) ||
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

struct entry {
    std::string name;
    uint64_t vehicle = 0;
    bool old = false;
    bool outdated = false;
    journal_found found = journal_found::none;
    int64_t flashed = 0;
    journal_record record;
    std::string why;
};

bool name_hex(const std::string& name, size_t from, size_t digits,
              uint64_t* out)
{
    uint64_t n = 0;
    for (size_t i = from; i < from + digits; ++i) {
        const char c = name[i];
        const int d = c >= '0' && c <= '9'   ? c - '0'
                      : c >= 'A' && c <= 'F' ? c - 'A' + 10
                      : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                             : -1;
        if (d < 0) {
            return false;
        }
        n = (n << 4) | static_cast<uint64_t>(d);
    }
    *out = n;
    return true;
}

bool named(const std::string& name, uint32_t rx, entry* out)
{
    const size_t suffix = sizeof kSuffix - 1;
    const bool old = name.size() == 8 + suffix;
    uint64_t at = 0;
    if ((!old && name.size() != 8 + 1 + 16 + suffix) ||
        name.compare(name.size() - suffix, suffix, kSuffix) != 0 ||
        !name_hex(name, 0, 8, &at) || at != rx ||
        (!old && (name[8] != '-' || !name_hex(name, 9, 16, &out->vehicle)))) {
        return false;
    }
    out->old = old;
    out->name = name;
    return true;
}

bool vehicle_is(const Value& root, uint64_t vehicle)
{
    const Value* v = root.find("vehicle");
    uint64_t in = 0;
    if (v != nullptr && v->type == Type::null) {
        return vehicle == 0;
    }
    return hex_value(v, 16, &in) && v->text.size() == 16 && in != 0 &&
           in == vehicle;
}

void failed_entry(entry* e, std::string why)
{
    e->found = journal_found::failed;
    e->record = journal_record{};
    e->why = std::move(why);
}

void old_entry(const std::string& state, entry* e)
{
    const std::string head = "the flash journal " + e->name +
                             " is an older Havne's and names no car: ";
    if (state == "ready" || state == "done") {
        e->outdated = true;
        e->why = head + "remove it, then copy the module's memory again";
        return;
    }
    failed_entry(e, head + "recover the module with the Havne that wrote it");
}

void rest_entry(const Value& root, bool done, const std::string& unread,
                entry* e)
{
    const Value* flashed = root.find("flashed");
    uint64_t utc = 0;
    if (flashed != nullptr && !whole(flashed, INT64_MAX, &utc)) {
        failed_entry(e, unread);
        return;
    }
    if (done && !whole(root.find("ended"), INT64_MAX, &utc)) {
        (void)whole(root.find("utc"), INT64_MAX, &utc);
    }
    e->flashed = static_cast<int64_t>(utc);
}

void read_entry(const std::string& folder, uint32_t rx, entry* e)
{
    std::string bytes;
    std::string read_why;
    const ecuio_store_file::file_read r = ecuio_store_file::read_file(
        folder + "/" + e->name, kJournalMax, 0, &bytes, &read_why);
    if (r == ecuio_store_file::file_read::none) {
        return;
    }
    if (r == ecuio_store_file::file_read::failed) {
        failed_entry(e, "the flash journal " + e->name + " " + read_why);
        return;
    }
    const std::string unread =
        "the flash journal " + e->name +
        " isn't one this Havne reads: the module may be mid-flash";
    Value root;
    ecuio_json::Error error;
    ecuio_json::Limits limits;
    limits.max_bytes = kJournalMax;
    limits.max_depth = 4;
    const Value* state = nullptr;
    const Value* format = nullptr;
    if (ecuio_json::parse(bytes.data(), bytes.size(), &root, &error, limits) &&
        root.type == Type::object) {
        state = root.find("state");
        format = root.find("havne_journal");
    }
    if (format == nullptr || state == nullptr || format->type != Type::number ||
        state->type != Type::string || format->number != (e->old ? 1 : 2)) {
        failed_entry(e, unread);
        return;
    }
    if (e->old) {
        old_entry(state->text, e);
        return;
    }
    const bool writing = state->text == "writing";
    if (!vehicle_is(root, e->vehicle) ||
        (!writing && state->text != "ready" && state->text != "done") ||
        (writing && !head_of(root, rx, &e->record))) {
        failed_entry(e, unread);
        return;
    }
    if (!writing) {
        rest_entry(root, state->text == "done", unread, e);
        return;
    }
    e->record.head.vehicle = e->vehicle;
    e->record.mark.state = journal_state::writing;
    e->found = journal_found::unfinished;
    e->why = "the flash journal " + e->name +
             " says a flash of this module didn't finish: the module may be "
             "mid-flash";
}

struct judging {
    uint64_t vehicle = 0;
    bool unnamed = false;
    bool mine = false;
    bool several = false;
    std::string outdated;
};

void hold(uint64_t vehicle, journal_view* v)
{
    if (v->holder_count < kJournalHolders) {
        v->holders[v->holder_count++] = vehicle;
    }
    v->sticky = v->sticky || vehicle == 0 || v->holder_count == kJournalHolders;
}

void take(entry& e, judging* j, journal_view* v)
{
    if ((j->vehicle != 0 || j->unnamed) && e.vehicle != 0 &&
        e.vehicle != j->vehicle) {
        if (e.found == journal_found::unfinished && !v->another) {
            v->another = true;
            v->another_vehicle = e.vehicle;
        }
        return;
    }
    v->flashed = e.flashed > v->flashed ? e.flashed : v->flashed;
    if (e.vehicle == j->vehicle || e.vehicle == 0) {
        v->carried = e.flashed > v->carried ? e.flashed : v->carried;
    }
    if (e.vehicle == 0) {
        v->unnamed = e.flashed > v->unnamed ? e.flashed : v->unnamed;
    }
    if (e.outdated) {
        v->outdated = true;
        j->outdated = e.why;
    }
    if (e.found == journal_found::failed) {
        v->found = journal_found::failed;
        hold(e.vehicle, v);
        v->record = journal_record{};
        v->why = e.why;
        return;
    }
    if (e.found != journal_found::unfinished) {
        return;
    }
    hold(e.vehicle, v);
    if (v->found == journal_found::failed) {
        return;
    }
    const bool exact = j->vehicle != 0 && e.vehicle == j->vehicle;
    if (v->found == journal_found::none || (exact && !j->mine)) {
        v->found = journal_found::unfinished;
        v->record = std::move(e.record);
        v->why = e.why;
        j->mine = exact;
        j->several = false;
    } else if (!j->mine) {
        j->several = true;
    }
}

} // namespace

journal_view journal_judge(const std::string& folder, uint32_t rx,
                           uint64_t vehicle, bool unnamed)
{
    journal_view v;
    std::vector<std::string> names;
    if (!ecuio_files::list_folder(folder, &names)) {
        if (ecuio_files::exists(folder)) {
            v.found = journal_found::failed;
            v.sticky = true;
            v.why = "the flash journals' folder can't be read: a module may "
                    "be mid-flash";
        }
        return v;
    }
    judging j;
    j.vehicle = vehicle;
    j.unnamed = unnamed;
    for (const std::string& name : names) {
        entry e;
        if (named(name, rx, &e)) {
            read_entry(folder, rx, &e);
            take(e, &j, &v);
        }
    }
    if (v.found == journal_found::unfinished && j.several) {
        v.found = journal_found::failed;
        v.record = journal_record{};
        v.why = "the folder holds unfinished flashes of the module at this "
                "address from more than one car: this car's VIN tells which "
                "is its own";
    }
    if (v.found == journal_found::none && v.outdated) {
        v.why = j.outdated;
    }
    return v;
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
        if (!ecuio_store_file::replace_whole(path_,
                                             journal_text(head_, stamped), fail,
                                             nullptr, &renamed, why)) {
            return false;
        }
        on_disk_ = m.state;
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
    wrote_ = false;
    made_ = false;
    unfinished_ = false;
    flashed_ = 0;
    unnamed_ = 0;
    if (claim_ != nullptr) {
        claim_->release();
    }
}

bool journal_writer::claim(const std::string& folder, uint32_t rx,
                           uint64_t vehicle, journal_view* view,
                           std::string* why)
{
    close(false);
    try {
        busy_ = false;
        if (claim_ == nullptr) {
            claim_ = std::make_unique<ecuio_files::file_lock>();
        }
        const ecuio_files::lock_got got = ecuio_files::lock_file(
            folder + "/" + hex_of(rx, 8) + kSuffix + ".lock", 0, claim_.get(),
            why);
        if (got != ecuio_files::lock_got::locked) {
            busy_ = got == ecuio_files::lock_got::busy;
            *why = busy_ ? "another session is flashing or recovering this "
                           "module from this folder"
                         : "the flash journal can't be claimed: " + *why;
            return false;
        }
        if (void (*hook)() = journal_test_claimed.load()) {
            hook();
        }
        *view = journal_judge(folder, rx, vehicle);
        folder_ = folder;
        flashed_ = view->carried;
        unnamed_ = view->unnamed;
        unfinished_ = view->found != journal_found::none;
        return true;
    } catch (const std::exception&) {
        release();
        *why = "the flash journal can't be claimed";
        return false;
    }
}

bool journal_writer::begin(journal_head head, std::string* why,
                           const journal_mark& first)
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
        const int64_t carry = head.vehicle == 0 ? unnamed_ : flashed_;
        head.flashed = carry > head.flashed ? carry : head.flashed;
        path_ = journal_path(folder_, head.rx, head.vehicle);
        made_ = !ecuio_files::exists(path_);
        head_ = std::move(head);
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
    if (!write(first, why)) {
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
        posted_.store(posted_.load(std::memory_order_relaxed) + 1,
                      std::memory_order_release);
    }
    wake_.notify_one();
}

void journal_writer::loop()
{
    for (;;) {
        journal_mark m;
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
            target = posted_.load(std::memory_order_relaxed);
        }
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

void journal_writer::close(bool remove)
{
    join();
    if (remove && removable()) {
        ecuio_files::remove_file(path_);
    } else if (remove && wrote_ && on_disk_ != journal_state::ready) {
        std::string why;
        (void)write(journal_mark{}, &why);
    }
    release();
}

void journal_writer::close_as(const journal_record& r)
{
    join();
    try {
        if (wrote_) {
            std::string why;
            head_ = r.head;
            (void)write(r.mark, &why);
        }
    } catch (const std::bad_alloc&) {
        release();
        throw;
    }
    release();
}

} // namespace ecuio_operation
