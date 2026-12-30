#include "operation/operation_flash_start.h"

#include "ecuio/dump.h"
#include "conversation_registry.h"
#include "error_detail.h"
#include "folder_files.h"
#include "operation/operation_session.h"
#include "part_written.h"
#include "recovery_open.h"
#include "session.h"
#include "sha256.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace ecuio_operation {

namespace {

ecuio_status_t refuse(ecuio_status_t status, const std::string& words)
{
    ecuio_detail_set("%s", words.c_str());
    return status;
}

struct dump_closer {
    void operator()(ecuio_dump_t* d) const { ecuio_dump_close(d); }
};

bool ids_of(const ecuio_dump_t* d, const ecuio_dump_info_t& info,
            const std::string& name, module_ids* out)
{
    out->name = name;
    out->vin = (info.flags & ECUIO_DUMP_HAS_OBD) != 0 ? info.vin : "";
    out->idents.clear();
    for (uint32_t i = 0; i < info.ident_count; ++i) {
        ecuio_dump_ident_t v{};
        v.struct_size = sizeof v;
        if (ecuio_dump_get_ident(d, i, &v) != ECUIO_OK) {
            return false;
        }
        out->idents.push_back(v);
    }
    return true;
}

struct piece {
    uint64_t from = 0;
    uint64_t bytes = 0;
};

/* false: *gap is the first address no range holds */
bool copy_covers(const ecuio_dump_t* d, const ecuio_dump_info_t& info,
                 const plan& p, std::vector<piece>* out, uint64_t* gap)
{
    std::vector<ecuio_dump_range_t> ranges(info.range_count);
    for (uint32_t i = 0; i < info.range_count; ++i) {
        ranges[i].struct_size = sizeof ranges[i];
        if (ecuio_dump_get_range(d, i, &ranges[i]) != ECUIO_OK) {
            *gap = p.steps.front().address;
            return false;
        }
    }
    for (const step& s : p.steps) {
        uint64_t at = s.address;
        const uint64_t end = uint64_t{s.address} + s.bytes;
        while (at < end) {
            uint64_t from = 0;
            const ecuio_dump_range_t* held = nullptr;
            for (const ecuio_dump_range_t& r : ranges) {
                if (r.address <= at && at < uint64_t{r.address} + r.bytes) {
                    held = &r;
                    break;
                }
                from += r.bytes;
            }
            if (held == nullptr) {
                *gap = at;
                return false;
            }
            const uint64_t stop = uint64_t{held->address} + held->bytes;
            const uint64_t n = (stop < end ? stop : end) - at;
            out->push_back({from + (at - held->address), n});
            at += n;
        }
    }
    return true;
}

std::vector<std::string> plan_images(const plan& p)
{
    std::vector<std::string> images;
    images.reserve(p.steps.size());
    for (const step& st : p.steps) {
        images.push_back(ecuio_sha256::hex(st.sha256));
    }
    return images;
}

std::vector<sector> plan_sectors(const plan& p)
{
    std::vector<sector> all;
    for (const sector& c : p.writes.sectors) {
        flash_sector f;
        uint64_t flat = 0;
        if (flash_locate(p, c, &f, &flat)) {
            all.push_back(c);
        }
    }
    return all;
}

bool plan_began(const ecuio_session* s, const plan& p, const journal_head& h)
{
    return h.fingerprint == ecuio_sha256::hex(s->conversation->fingerprint) &&
           h.operation == p.id && h.map == map_named(p);
}

ecuio_status_t recovery_pins(const ecuio_session* s, const plan& p,
                             const journal_head& h, bool reflash)
{
    if (!reflash &&
        h.fingerprint != ecuio_sha256::hex(s->conversation->fingerprint)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash was begun by another plugin: recover the "
                      "module with the plugin that began it");
    }
    if (!reflash && h.operation != p.id) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash was begun by another plan: recover the "
                      "module with the plan that began it");
    }
    if (!reflash && h.map != map_named(p)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash was begun on another memory map: recover "
                      "the module on the map that began it");
    }
    const std::vector<sector>& of_plan = p.writes.sectors;
    size_t k = 0;
    for (const sector& c : h.sectors) {
        while (k < of_plan.size() && (of_plan[k].address != c.address ||
                                      of_plan[k].bytes != c.bytes)) {
            ++k;
        }
        flash_sector f;
        uint64_t flat = 0;
        if (k == of_plan.size() || !flash_locate(p, c, &f, &flat)) {
            return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                          reflash ? "the plan doesn't write every sector the "
                                    "unfinished flash's journal names: flash "
                                    "a plan that writes them, or recover the "
                                    "module"
                                  : "the journal's sectors aren't this plan's");
        }
        ++k;
    }
    return ECUIO_OK;
}

enum class recovery_by : uint8_t { same, pinned, other };

recovery_by recovery_choice(const session_run& o, const journal_head& h,
                            const std::vector<std::string>& images)
{
    if (h.images == images && (o.restore || h.restore.empty())) {
        return recovery_by::same;
    }
    if (!h.restore.empty() || !o.restore) {
        return recovery_by::other;
    }
    const bool pinned = o.src.raw && !h.own.empty() && o.src.name == h.own;
    return pinned ? recovery_by::pinned : recovery_by::other;
}

ecuio_status_t copy_is_the_modules(const module_ids& ids, const journal_mark& m,
                                   bool* matched)
{
    for (const ecuio_dump_ident_t& c : ids.idents) {
        for (uint32_t k = 0; k < m.ident_count; ++k) {
            const journal_ident& d = m.idents[k];
            if (c.role != ECUIO_DUMP_ROLE_HARDWARE ||
                d.role != ECUIO_DUMP_ROLE_HARDWARE || c.did != d.did) {
                continue;
            }
            if (c.length != d.size ||
                std::memcmp(c.value, d.value, d.size) != 0) {
                return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                              "the copy " + ids.name +
                                  " was read from a module with another "
                                  "hardware id: it isn't this module's");
            }
            *matched = true;
        }
    }
    return ECUIO_OK;
}

ecuio_status_t recovery_image_judged(const session_run& o,
                                     const journal_mark& m, recovery_by by,
                                     bool* matched)
{
    *matched = m.matched;
    if (by != recovery_by::other) {
        return ECUIO_OK;
    }
    *matched = false;
    return o.restore && !o.src.raw ? copy_is_the_modules(o.src.ids, m, matched)
                                   : ECUIO_OK;
}

void journal_names_source(const session_run& o, journal_head& h)
{
    h.restore = o.restore ? o.src.name : std::string();
    h.raw = o.restore && o.src.raw;
    h.path = h.raw ? o.src.path : std::string();
    h.file_bytes = o.restore ? o.src.file_bytes : 0;
    h.file_modified = o.restore ? o.src.file_modified : 0;
}

void recovery_retarget(const session_run& o, const plan& p, recovery_by by,
                       std::vector<std::string> images, bool matched,
                       journal_record* j)
{
    journal_head& h = j->head;
    if (by == recovery_by::other) {
        h.sectors = plan_sectors(p);
        j->mark.matched = matched;
    }
    h.images = std::move(images);
    h.own.clear();
    h.own_restore = false;
    journal_names_source(o, h);
    j->mark.written = 0;
}

ecuio_status_t journal_file_open(const ecuio_session* s, const plan& p,
                                 const std::string& folder,
                                 const journal_head& h, restore_source* src)
{
    if (h.path.empty()) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the journal names no file by its path: name the file "
                      "to recover the module with");
    }
    ecuio_status_t st = restore_open(*s->conversation, p, folder,
                                     h.path.c_str(), true, true, src);
    src->journal_file = true;
    st = st == ECUIO_OK ? restore_identity(s, p, true, src) : st;
    if (st == ECUIO_OK &&
        src->name != (h.restore.empty() ? h.own : h.restore)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the file the journal names has changed since the "
                      "flash: name the file to recover the module with");
    }
    return st;
}

void module_read(const ecuio_session* s, uint32_t rx, journal_head* h)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    for (uint32_t c = 0; c < s->support_count && c < s->module_rx.size(); ++c) {
        const ecuio_channel_identity_t& id = s->identity[c];
        for (uint32_t i = 0; s->module_rx[c] == rx && i < id.items &&
                             i < ECUIO_IDENTITY_MAX_ITEMS;
             ++i) {
            const ecuio_identity_item_t& it = id.list[i];
            const uint32_t q = (uint32_t{it.request[0]} << 16) |
                               (uint32_t{it.request[1]} << 8) | it.request[2];
            std::string* to = q == 0x22F187u   ? &h->part
                              : q == 0x22F191u ? &h->hardware
                              : q == 0x090A00u ? &h->ecu_name
                                               : nullptr;
            if (to != nullptr && it.outcome == ECUIO_IDENTITY_ANSWERED) {
                *to = std::string(it.text, it.text_length);
            }
        }
    }
}

std::string car_key(const ecuio_session* s)
{
    const car_vin car = car_vin_of(s);
    return car.state == vin_state::in ? journal_key(car.text) : std::string();
}

ecuio_status_t candidate_key(const ecuio_session* s, uint32_t channel,
                             uint32_t candidate, std::string* key)
{
    char vin[ECUIO_VIN_TEXT_LEN] = "";
    if (car_vin_held(s, vin, sizeof vin) == vin_state::in) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the car's VIN is read, so its own journal is the one "
                      "recovered, not a candidate");
    }
    const ecuio_recovery_slot* slot =
        channel < ECUIO_MAX_CHANNELS
            ? ecuio_recovery_candidate(s, channel, candidate)
            : nullptr;
    if (slot == nullptr) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the module has no such candidate journal");
    }
    *key = slot->key;
    return ECUIO_OK;
}

ecuio_status_t recovery_keys(const ecuio_session* s, uint32_t channel,
                             uint32_t candidate, std::vector<std::string>* keys)
{
    *keys = {car_key(s), std::string()};
    if (candidate == UINT32_MAX) {
        return ECUIO_OK;
    }
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    keys->resize(1);
    return candidate_key(s, channel, candidate, &(*keys)[0]);
}

bool slots_ran_past(const std::vector<ecuio_recovery_slot>& slots,
                    const std::string& folder, const journal_head& h)
{
    for (const ecuio_recovery_slot& slot : slots) {
        const uint32_t latest = slot.claimed.utc == slot.past_floor.utc
                                    ? slot.claimed.recoveries
                                    : slot.past_floor.recoveries;
        if (slot.key.empty() && slot.past_floor.utc != 0 &&
            slot.past_floor.utc == h.utc &&
            h.recoveries >= slot.past_floor.recoveries &&
            h.recoveries <= latest && slot.run_folder == folder) {
            return true;
        }
    }
    return false;
}

bool session_ran_past(const ecuio_session* s, uint32_t c,
                      const std::string& folder, const journal_head& h)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    return c < ECUIO_MAX_CHANNELS && slots_ran_past(s->recovery[c], folder, h);
}

bool asked_any(const ecuio_session* s)
{
    bool asked = false;
    for (uint32_t c = 0; c < s->support_count; ++c) {
        asked = asked || s->identity[c].items > 0;
    }
    return asked;
}

bool vin_may_yet_come(const ecuio_session* s)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    return vin_may_come(s) || (s->identifies.load() && !asked_any(s));
}

ecuio_status_t vin_wait(const char* verb)
{
    return refuse(ECUIO_ERR_TOO_SOON,
                  std::string("the car's VIN isn't read yet, so its flash "
                              "journal isn't known: ") +
                      verb + " once the car's identification is in");
}

// trap: bound before the VIN can't come, it may be another car's
bool unread_held(const ecuio_session* s, uint32_t channel,
                 const std::string& folder, const journal_view& v)
{
    return v.found == journal_found::unfinished && vin_may_yet_come(s) &&
           !session_ran_past(s, channel, folder, v.record.head);
}

ecuio_status_t unplaced_refusal(const ecuio_session* s)
{
    bool may_come = false;
    {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        may_come = !asked_any(s) || vin_may_come(s);
    }
    return may_come ? vin_wait("recover")
                    : refuse(ECUIO_ERR_INVALID_ARGUMENT,
                             "no module answered the car's VIN, so its flash "
                             "journal can't be told from another car's: pick "
                             "it among the module's candidates and confirm "
                             "it is this car's");
}

ecuio_status_t recovery_claim(const ecuio_session* s, session_run& o,
                              const plan& p, const std::string& folder,
                              journal_view* found)
{
    std::string why;
    std::vector<std::string> keys;
    const ecuio_status_t made =
        recovery_keys(s, o.candidate_channel, o.candidate, &keys);
    if (made != ECUIO_OK) {
        return made;
    }
    for (const std::string& k : keys) {
        if (!o.journal.claim(folder, p.rx_id, k, found, &why)) {
            return refuse(o.journal.refused(), why);
        }
        o.journal_key = k;
        if (found->found != journal_found::none || k.empty()) {
            break;
        }
    }
    o.unplaced = o.candidate != UINT32_MAX;
    if (!o.unplaced && keys[0].empty() &&
        unread_held(s, o.candidate_channel, folder, *found)) {
        o.journal.close(false);
        return vin_wait("recover");
    }
    if (found->found == journal_found::none && !o.unplaced && keys[0].empty() &&
        car_vin_of(s).state != vin_state::in &&
        !journal_keys(folder, p.rx_id).empty()) {
        o.journal.close(false);
        return unplaced_refusal(s);
    }
    return ECUIO_OK;
}

ecuio_status_t unplaced_image(const session_run& o, recovery_by by,
                              const ident_expect& pins)
{
    if (!o.unplaced) {
        return ECUIO_OK;
    }
    if (pin_count(pins) == 0 && o.candidate == UINT32_MAX) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash began with the car's VIN unread, and the "
                      "journal holds no id the bootloader answers: recovering "
                      "by its ids assumes this is the car it began on, so "
                      "confirm that, else the bench package is left; nothing "
                      "was sent");
    }
    if (pin_count(pins) == 0 && !o.same_car) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the journal holds none of the ids the plan says the "
                      "bootloader answers: compare its car, part and hardware "
                      "numbers with the module's label and confirm this is "
                      "its car; nothing was sent");
    }
    return by == recovery_by::other && o.candidate != UINT32_MAX
               ? refuse(ECUIO_ERR_INVALID_ARGUMENT,
                        "a journal the car's VIN can't place is recovered "
                        "only with its own image or the restore file it "
                        "names")
               : ECUIO_OK;
}

ecuio_status_t recovery_found(const journal_view& v)
{
    if (v.found == journal_found::failed) {
        return refuse(ECUIO_ERR_IN_USE, v.why);
    }
    if (v.found == journal_found::none) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the folder holds no unfinished flash of this module: "
                      "there is nothing to recover");
    }
    return ECUIO_OK;
}

bool journal_since_under(const session_run& o, const plan& p,
                         const std::string& folder, const std::string& key,
                         int64_t utc)
{
    return key != o.journal_key && journal_since(folder, p.rx_id, key, utc);
}

bool other_journal_since(const session_run& o, const plan& p,
                         const std::string& folder, int64_t utc)
{
    for (const std::string& k : journal_keys(folder, p.rx_id)) {
        if (journal_since_under(o, p, folder, k, utc)) {
            return true;
        }
    }
    return journal_since_under(o, p, folder, std::string(), utc);
}

/* trap: every sector written yet writing: the check after them failed */
uint32_t resume_from(const session_run& o, const plan& p,
                     const std::string& folder, const journal_record& j,
                     bool placed)
{
    const bool on = p.writes.overwrite_safe && placed &&
                    j.mark.written < j.head.sectors.size() &&
                    !other_journal_since(o, p, folder, j.head.utc);
    return on ? j.mark.written : 0;
}

} // namespace

static void reflash_names(const ecuio_session* s, const plan& p,
                          const own_file& own, journal_head& h)
{
    h.operation = p.id;
    h.map = map_named(p);
    h.fingerprint = ecuio_sha256::hex(s->conversation->fingerprint);
    h.own_restore = own.confirmed;
    h.own = own.sha256;
    h.path = h.raw ? h.path : own.path;
}

static uint32_t plan_of(const ecuio_session* s, const journal_head& h)
{
    const ecuio_conversation_part* part = s->conversation.get();
    for (uint32_t i = 0; i < part->operations.size(); ++i) {
        const plan& at = part->operations[i];
        if (at.id == h.operation && at.rx_id == h.rx &&
            h.fingerprint == ecuio_sha256::hex(part->fingerprint)) {
            return i;
        }
    }
    return UINT32_MAX;
}

static ecuio_status_t recovery_begin(const ecuio_session* s, session_run& o,
                                     const plan& p, const std::string& folder,
                                     journal_view& found,
                                     const own_file* reflash, uint32_t* sectors,
                                     uint64_t* bytes)
{
    journal_record& j = found.record;
    ecuio_status_t st = recovery_found(found);
    st = st == ECUIO_OK ? recovery_pins(s, p, j.head, reflash != nullptr) : st;
    st = st == ECUIO_OK && o.src.journal_file
             ? journal_file_open(s, p, folder, j.head, &o.src)
             : st;
    std::vector<std::string> images = o.restore ? o.src.images : plan_images(p);
    const bool placed = !o.unplaced && (!o.journal_key.empty() ||
                                        session_ran_past(s, o.candidate_channel,
                                                         folder, j.head));
    const bool unread_vins =
        !placed && !o.same_car && car_vin_of(s).state == vin_state::in;
    o.unplaced = o.unplaced || (reflash == nullptr && unread_vins);
    o.reflash_other = reflash != nullptr && !plan_began(s, p, j.head);
    o.bind_answered = reflash != nullptr && unread_vins;
    o.before_operation = plan_of(s, j.head);
    const bool named_none = reflash != nullptr && j.head.sectors.empty();
    const recovery_by by = o.reflash_other || named_none
                               ? recovery_by::other
                               : recovery_choice(o, j.head, images);
    bool matched = false;
    const ident_expect pins = pins_of(p, j.mark);
    st = st == ECUIO_OK ? unplaced_image(o, by, pins) : st;
    st = st == ECUIO_OK ? recovery_image_judged(o, j.mark, by, &matched) : st;
    if (st != ECUIO_OK) {
        o.journal.close(false);
        return st;
    }
    o.src.checks |=
        o.restore && !o.src.raw && !matched
            ? ECUIO_OPERATION_CHECK_IDENT_UNCHECKED
            : 0u;
    o.raw_file = o.src.raw;
    o.verdict = identity::unchecked;
    o.current_expect = pins;
    o.recover_before = j;
    journal_record before = j;
    ++before.head.recoveries;
    ++j.head.recoveries;
    uint32_t from = 0;
    if (by == recovery_by::same) {
        from = resume_from(o, p, folder, j, placed);
        if (o.restore) {
            journal_names_source(o, j.head);
        }
    } else {
        recovery_retarget(o, p, by, std::move(images), matched, &j);
    }
    if (reflash != nullptr) {
        reflash_names(s, p, *reflash, j.head);
    }
    o.recover_matched = j.mark.matched;
    o.recover_sectors.assign(j.head.sectors.begin() + from,
                             j.head.sectors.end());
    *bytes = 0;
    for (const sector& c : o.recover_sectors) {
        *bytes += c.bytes;
    }
    *sectors = static_cast<uint32_t>(o.recover_sectors.size());
    o.journal_base = from;
    o.journal_sectors = static_cast<uint32_t>(j.head.sectors.size());
    o.attempts = j.head.recoveries;
    o.recovery_flags = journal_flags(j.head);
    o.recovery_image = journal_image(j.head);
    std::string why;
    if (!o.journal.begin(std::move(j.head), &why, j.mark, &before)) {
        return refuse(ECUIO_ERR_LOAD_FAILED, why);
    }
    o.recover = true;
    return ECUIO_OK;
}

ecuio_status_t flash_recovery_journal(const ecuio_session* s, session_run& o,
                                      const plan& p, const std::string& folder,
                                      uint32_t* sectors, uint64_t* bytes)
{
    journal_view found;
    const ecuio_status_t st = recovery_claim(s, o, p, folder, &found);
    if (st != ECUIO_OK) {
        return st;
    }
    return recovery_begin(s, o, p, folder, found, nullptr, sectors, bytes);
}

bool flash_file_at_hand(const ecuio_session* s, const std::string& folder,
                        const journal_head& h)
{
    const ecuio_conversation_part* part = s->conversation.get();
    const plan* p = nullptr;
    for (size_t i = 0; part != nullptr && i < part->operations.size(); ++i) {
        const plan& at = part->operations[i];
        p = at.id == h.operation && at.rx_id == h.rx ? &at : p;
    }
    if (p == nullptr || !p->has_flash ||
        h.fingerprint != ecuio_sha256::hex(part->fingerprint)) {
        return false;
    }
    if (h.restore.empty()) {
        return h.images == plan_images(*p);
    }
    if (h.raw || h.file_bytes == 0 ||
        h.restore.find_first_of("/\\:") != std::string::npos) {
        return false;
    }
    uint64_t bytes = 0;
    int64_t modified = 0;
    return ecuio_files::stamp_of(folder + "/" + h.restore, &bytes, &modified) &&
           bytes == h.file_bytes && modified == h.file_modified;
}

ecuio_status_t same_car_judged(const plan& p, uint32_t flags, bool restore,
                               bool file)
{
    const bool takes = (flags & ECUIO_OPERATION_RECOVER) != 0 ||
                       (p.has_flash && (!restore || file));
    if ((flags & ECUIO_OPERATION_SAME_CAR) != 0 && !takes) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the car is confirmed only for a flash or a recovery: "
                      "a dump or a copy's restore takes no journal");
    }
    return ECUIO_OK;
}

ecuio_status_t flash_source_judged(const plan& p, uint32_t flags,
                                   const char* copy, bool restore)
{
    const bool own = (flags & ECUIO_OPERATION_OWN_RESTORE) != 0;
    const bool raw = (flags & ECUIO_OPERATION_RAW_IMAGE) != 0;
    if (!p.has_flash) {
        return own ? refuse(ECUIO_ERR_INVALID_ARGUMENT,
                            "only a flash runs on your own restore")
                   : ECUIO_OK;
    }
    if (restore || (flags & ECUIO_OPERATION_RECOVER) != 0) {
        return ECUIO_OK;
    }
    if (copy != nullptr && !(own && raw)) {
        return refuse(ECUIO_ERR_NOT_IMPLEMENTED,
                      "a flash writes every sector of its plan and takes no "
                      "copy: only your own restore file may be named");
    }
    if (raw && copy == nullptr) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "a raw image names your restore file, and none was "
                      "given");
    }
    return ECUIO_OK;
}

ecuio_status_t flash_fits(const plan& p, uint32_t write_bound)
{
    uint32_t need = 3;
    for (const step& s : p.steps) {
        const uint32_t erase = 5u + s.address_bytes + s.size_bytes;
        need = erase > need ? erase : need;
    }
    if (write_bound < need) {
        ecuio_detail_set("the flash's erase is asked in %u bytes: this "
                         "adapter carries no write that long",
                         need);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return ECUIO_OK;
}

ecuio_status_t flash_current(const std::string& folder, const char* name,
                             const plan& p, std::vector<uint8_t>* out,
                             ecuio_dump_info_t* info, module_ids* ids)
{
    const std::string n = name;
    if (n.empty() || n.find_first_of("/\\:") != std::string::npos) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy is named as the folder lists it, not by a "
                      "path");
    }
    ecuio_dump_t* opened = nullptr;
    if (ecuio_dump_open((folder + "/" + n).c_str(), &opened) != ECUIO_OK) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n +
                          " can't be read: " + ecuio_last_error_detail());
    }
    const std::unique_ptr<ecuio_dump_t, dump_closer> d(opened);
    ecuio_dump_info_t own{};
    own.struct_size = sizeof own;
    ecuio_dump_info_t* at = info != nullptr ? info : &own;
    if (ecuio_dump_get_info(d.get(), at) != ECUIO_OK ||
        (ids != nullptr && !ids_of(d.get(), *at, n, ids))) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n + "'s record can't be read");
    }
    if (at->rx_id != p.rx_id) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n + " was read from another module");
    }
    std::vector<piece> pieces;
    uint64_t gap = 0;
    if (!copy_covers(d.get(), *at, p, &pieces, &gap)) {
        char where[24];
        std::snprintf(where, sizeof where, "%08llX",
                      static_cast<unsigned long long>(gap));
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n +
                          " doesn't cover the flash: it holds no bytes at " +
                          where);
    }
    if (ecuio_dump_verify(d.get(), nullptr, nullptr, nullptr, 0) != ECUIO_OK) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n +
                          " doesn't verify: " + ecuio_last_error_detail());
    }
    if (out == nullptr) {
        return ECUIO_OK;
    }
    out->resize(static_cast<size_t>(image_bytes(p)));
    size_t put = 0;
    for (const piece& c : pieces) {
        size_t got = 0;
        if (ecuio_dump_read(d.get(), c.from, out->data() + put,
                            static_cast<size_t>(c.bytes), &got) != ECUIO_OK ||
            got != c.bytes) {
            out->clear();
            return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                          "the copy " + n + " can't be read whole");
        }
        put += got;
    }
    return ECUIO_OK;
}

static bool keyed_unfinished(const std::string& folder, uint32_t rx)
{
    for (const std::string& k : journal_keys(folder, rx)) {
        if (journal_judge(folder, rx, k).found == journal_found::unfinished) {
            return true;
        }
    }
    return false;
}

static ecuio_status_t flash_claim(const ecuio_session* s, session_run& o,
                                  const plan& p, const std::string& folder,
                                  const std::string& car, uint32_t channel,
                                  journal_view* found)
{
    std::string why;
    o.journal_key = car;
    if (!o.journal.claim(folder, p.rx_id, car, found, &why)) {
        return refuse(o.journal.refused(), why);
    }
    if (car.empty() && (!o.restore || o.src.flash) &&
        (unread_held(s, channel, folder, *found) ||
         (found->found == journal_found::none &&
          keyed_unfinished(folder, p.rx_id) && vin_may_yet_come(s)))) {
        o.journal.close(false);
        return vin_wait("flash");
    }
    if ((o.restore && !o.src.flash) || car.empty() ||
        found->found != journal_found::none) {
        return ECUIO_OK;
    }
    journal_view unread;
    if (!o.journal.claim(folder, p.rx_id, std::string(), &unread, &why)) {
        return refuse(o.journal.refused(), why);
    }
    if (unread.found != journal_found::none) {
        o.journal_key.clear();
        *found = std::move(unread);
        return ECUIO_OK;
    }
    if (!o.journal.claim(folder, p.rx_id, car, found, &why)) {
        return refuse(o.journal.refused(), why);
    }
    return ECUIO_OK;
}

ecuio_status_t flash_journal(const ecuio_session* s, session_run& o,
                             const plan& p, const std::string& folder,
                             const own_file& own, uint32_t channel,
                             uint32_t* sectors, uint64_t* bytes)
{
    std::string why;
    journal_view found;
    const car_vin car = car_vin_of(s);
    const ecuio_status_t st =
        flash_claim(s, o, p, folder, journal_key(car.text), channel, &found);
    if (st != ECUIO_OK) {
        return st;
    }
    if (found.found == journal_found::unfinished &&
        (!o.restore || o.src.flash)) {
        return recovery_begin(s, o, p, folder, found, &own, sectors, bytes);
    }
    const bool held = ecuio_module_part_written(s, channel);
    if (found.found != journal_found::none || held) {
        o.journal.close(false);
        return found.found != journal_found::none
                   ? refuse(ECUIO_ERR_IN_USE, found.why)
                   : ecuio_refuse_part_written_held(s, channel);
    }
    flash_sector chosen[ECUIO_PLUGIN_MAX_SECTORS];
    const uint32_t n = flash_select(p, chosen);
    journal_head h;
    h.operation = p.id;
    h.map = map_named(p);
    h.fingerprint = ecuio_sha256::hex(s->conversation->fingerprint);
    h.rx = p.rx_id;
    h.vin = car.text;
    module_read(s, p.rx_id, &h);
    h.own_restore = own.confirmed;
    h.own = own.sha256;
    h.path = own.path;
    if (o.restore) {
        h.images = o.src.images;
        journal_names_source(o, h);
    } else {
        h.images = plan_images(p);
    }
    *bytes = 0;
    for (uint32_t i = 0; i < n; ++i) {
        h.sectors.push_back({chosen[i].address, chosen[i].bytes});
        *bytes += chosen[i].bytes;
    }
    h.utc = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
    *sectors = n;
    o.journal_base = 0;
    o.journal_sectors = n;
    o.attempts = 0;
    o.recovery_flags = journal_flags(h);
    o.recovery_image = journal_image(h);
    if (!o.journal.begin(std::move(h), &why)) {
        return refuse(ECUIO_ERR_LOAD_FAILED, why);
    }
    return ECUIO_OK;
}

ecuio_status_t flash_journal_map(const ecuio_session* s, uint32_t rx,
                                 const std::string& folder, uint32_t channel,
                                 uint32_t candidate, std::string* map)
{
    std::vector<std::string> keys;
    const ecuio_status_t made = recovery_keys(s, channel, candidate, &keys);
    if (made != ECUIO_OK) {
        return made;
    }
    journal_view v;
    for (const std::string& k : keys) {
        v = journal_judge(folder, rx, k);
        if (v.found != journal_found::none) {
            break;
        }
    }
    if (candidate == UINT32_MAX && keys[0].empty() &&
        unread_held(s, channel, folder, v)) {
        return vin_wait("recover");
    }
    if (v.found == journal_found::unfinished) {
        *map = v.record.head.map;
        return ECUIO_OK;
    }
    if (v.found == journal_found::none && candidate == UINT32_MAX &&
        keys[0].empty() && car_vin_of(s).state != vin_state::in &&
        !journal_keys(folder, rx).empty()) {
        return unplaced_refusal(s);
    }
    return recovery_found(v);
}

} // namespace ecuio_operation
