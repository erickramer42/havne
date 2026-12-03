#include "operation_flash_start.h"

#include "ecuio/dump.h"
#include "conversation_registry.h"
#include "error_detail.h"
#include "operation_session.h"
#include "session.h"
#include "sha256.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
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

/* A recovery's: the hardware ids its bootloader answers, as journaled */
ident_expect journal_expect(const plan& p, const journal_mark& m)
{
    ident_expect x;
    x.on = true;
    x.holder = "its journal";
    for (size_t i = 0; i < p.idents.size(); ++i) {
        for (uint32_t k = 0; k < m.ident_count; ++k) {
            const journal_ident& d = m.idents[k];
            if (p.idents[i].boot &&
                p.idents[i].role == ECUIO_DUMP_ROLE_HARDWARE &&
                d.did == p.idents[i].did &&
                d.role == ECUIO_DUMP_ROLE_HARDWARE) {
                x.size[i] = d.size;
                std::memcpy(x.value[i], d.value, d.size);
                x.compared = true;
            }
        }
    }
    return x;
}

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

ecuio_status_t recovery_pins(const ecuio_session* s, const plan& p,
                             const journal_head& h,
                             const std::vector<std::string>& images)
{
    if (h.fingerprint != ecuio_sha256::hex(s->conversation->fingerprint)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash was begun by another plugin: recover the "
                      "module with the plugin that began it");
    }
    if (h.operation != p.id) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash was begun by another plan: recover the "
                      "module with the plan that began it");
    }
    if (!h.restore.empty() && h.images != images) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the restore was begun with another image: recover the "
                      "module with " +
                          h.restore);
    }
    if (h.images != images) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash was begun with other images: recover the "
                      "module with the images it began with");
    }
    const std::vector<sector>& plan_sectors = p.writes.sectors;
    size_t k = 0;
    for (const sector& c : h.sectors) {
        while (k < plan_sectors.size() &&
               (plan_sectors[k].address != c.address ||
                plan_sectors[k].bytes != c.bytes)) {
            ++k;
        }
        flash_sector f;
        uint64_t flat = 0;
        if (k == plan_sectors.size() || !flash_locate(p, c, &f, &flat)) {
            return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                          "the journal's sectors aren't this plan's");
        }
        ++k;
    }
    return ECUIO_OK;
}

/* A flash's recovery by the copy it pinned: the copy over every sector the
 * journal names, which from then on is the restore's */
ecuio_status_t pinned_copy(const session_run& o, const journal_head& h)
{
    if (!h.own.empty()) {
        return o.src.raw && o.src.name == h.own
                   ? ECUIO_OK
                   : refuse(ECUIO_ERR_INVALID_ARGUMENT,
                            "the flash pinned your restore file " +
                                h.own.substr(0, 12) +
                                "...: recover the module with that file");
    }
    if (h.copy.empty()) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash pinned no copy: recover the module by "
                      "sending its images again");
    }
    if (o.src.raw || o.src.name != h.copy) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the flash pinned the copy " + h.copy +
                          ": recover the module with that copy");
    }
    return ECUIO_OK;
}

ecuio_status_t unmatched_on_car(const std::string& own)
{
    return refuse(ECUIO_ERR_NOT_IMPLEMENTED,
                  !own.empty()
                      ? "your restore file " + own.substr(0, 12) +
                            "... can't be matched to the module, so this "
                            "Havne writes it back only on a bus no car is "
                            "on: recover the module by sending its images "
                            "again"
                      : std::string("the image wasn't matched to the module "
                                    "when it began, so this Havne recovers "
                                    "it only on a bus no car is on"));
}

ecuio_status_t recovery_found(const journal_view& v)
{
    if (v.found == journal_found::failed) {
        return refuse(ECUIO_ERR_IN_USE, v.why);
    }
    if (v.found == journal_found::none && v.another) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the folder's unfinished flash of the module at this "
                      "address is another car's (" +
                          journal_car(v.another_vehicle) +
                          "): this car's module has nothing to recover");
    }
    if (v.found == journal_found::none) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the folder holds no unfinished flash of this module: "
                      "there is nothing to recover");
    }
    return ECUIO_OK;
}

ecuio_status_t recovery_judged(const ecuio_session* s, const session_run& o,
                               const plan& p, const journal_record& j,
                               bool by_copy)
{
    if (!o.restore && !j.head.restore.empty()) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the module was being restored from " + j.head.restore +
                          ": recover it with the restore and that image");
    }
    if (by_copy && pinned_copy(o, j.head) != ECUIO_OK) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (o.restore && !by_copy && !p.writes.restore) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "this plan writes no copy back: its plugin declares no "
                      "\"restore\"");
    }
    std::vector<std::string> images;
    if (by_copy) {
        images = j.head.images;
    } else if (o.restore) {
        images = o.src.images;
    } else {
        for (const step& st : p.steps) {
            images.push_back(ecuio_sha256::hex(st.sha256));
        }
    }
    const ecuio_status_t st = recovery_pins(s, p, j.head, images);
    if (st != ECUIO_OK) {
        return st;
    }
    if (o.restore && !j.mark.matched && car_link(s)) {
        return unmatched_on_car(by_copy ? j.head.own : std::string());
    }
    return ECUIO_OK;
}

} // namespace

ecuio_status_t flash_recovery_journal(const ecuio_session* s, session_run& o,
                                      const plan& p, const std::string& folder,
                                      uint32_t* sectors, uint64_t* bytes)
{
    std::string why;
    journal_view found;
    if (!o.journal.claim(folder, p.rx_id, car_key_of(s), &found, &why)) {
        return refuse(
            o.journal.busy() ? ECUIO_ERR_IN_USE : ECUIO_ERR_LOAD_FAILED, why);
    }
    journal_record& j = found.record;
    const bool by_copy = o.restore && j.head.restore.empty();
    ecuio_status_t st = recovery_found(found);
    st = st == ECUIO_OK ? recovery_judged(s, o, p, j, by_copy) : st;
    if (st != ECUIO_OK) {
        o.journal.close(false);
        return st;
    }
    o.src.checks |= o.restore && !j.mark.matched
                        ? ECUIO_OPERATION_CHECK_IDENT_UNCHECKED
                        : 0u;
    o.verdict = identity::unchecked;
    o.current_expect = journal_expect(p, j.mark);
    const uint32_t from =
        p.writes.overwrite_safe && !by_copy ? j.mark.written : 0;
    o.recover_sectors.assign(j.head.sectors.begin() + from,
                             j.head.sectors.end());
    *bytes = 0;
    for (const sector& c : o.recover_sectors) {
        *bytes += c.bytes;
    }
    *sectors = static_cast<uint32_t>(o.recover_sectors.size());
    o.recover_before = j;
    ++j.head.recoveries;
    if (by_copy) {
        j.head.images = o.src.images;
        j.head.restore = o.src.name;
        j.head.raw = o.src.raw;
        j.mark.written = 0;
    }
    o.journal_base = from;
    o.journal_sectors = static_cast<uint32_t>(j.head.sectors.size());
    o.attempts = j.head.recoveries;
    o.recovery_flags = journal_flags(j.head);
    o.recovery_image = journal_image(j.head);
    if (!o.journal.begin(std::move(j.head), &why, j.mark)) {
        return refuse(ECUIO_ERR_LOAD_FAILED, why);
    }
    o.recover = true;
    return ECUIO_OK;
}

ecuio_status_t flash_source_judged(const plan& p, uint32_t flags,
                                   const char* copy, bool restore)
{
    const bool own = (flags & ECUIO_OPERATION_OWN_RESTORE) != 0;
    if (!p.has_flash) {
        return own ? refuse(ECUIO_ERR_INVALID_ARGUMENT,
                            "only a flash runs on your own restore")
                   : ECUIO_OK;
    }
    if (restore || (flags & ECUIO_OPERATION_RECOVER) != 0) {
        return ECUIO_OK;
    }
    if (own && copy != nullptr && (flags & ECUIO_OPERATION_RAW_IMAGE) == 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "a flash runs on a copy or on your own restore, not "
                      "both");
    }
    if (own && copy == nullptr && (flags & ECUIO_OPERATION_RAW_IMAGE) != 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "a raw image names your restore file, and none was "
                      "given");
    }
    if (!own && copy == nullptr) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "no copy of the module covers this flash: copy its "
                      "memory first, or confirm your own restore and name "
                      "its file");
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

ecuio_status_t flash_copy_judged(const ecuio_session* s, session_run& o,
                                 const plan& p, const std::string& folder,
                                 const char* copy)
{
    ecuio_dump_info_t info{};
    info.struct_size = sizeof info;
    if (o.restore && std::any_of(p.steps.begin(), p.steps.end(),
                                 [](const step& t) { return t.dfi != 0; })) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "a packed plan's restore takes no current copy");
    }
    module_ids ids;
    ecuio_status_t st = flash_current(folder, copy, p, &o.current, &info, &ids);
    st = st == ECUIO_OK ? copy_fits(*s->conversation, p, info, ids.name) : st;
    const int64_t written =
        st == ECUIO_OK ? journal_judge(folder, p.rx_id, car_key_of(s)).flashed
                       : 0;
    if (st == ECUIO_OK && written > 0 &&
        info.utc < static_cast<uint64_t>(written)) {
        st = refuse(ECUIO_ERR_INVALID_ARGUMENT,
                    "the copy " + ids.name +
                        " is older than this module's last flash: copy its "
                        "memory again");
    }
    const car_vin vin = car_vin_of(s);
    if (st == ECUIO_OK && another_car(ids, vin)) {
        st = refuse(ECUIO_ERR_INVALID_ARGUMENT,
                    "the copy " + ids.name +
                        " was read from another car: its VIN isn't this car's");
    }
    if (st != ECUIO_OK) {
        o.current.clear();
        return st;
    }
    o.current_expect = expect_of(p, ids, vin);
    return ECUIO_OK;
}

ecuio_status_t flash_journal(const ecuio_session* s, session_run& o,
                             const plan& p, const std::string& folder,
                             const char* copy, bool own_restore,
                             const std::string& own, uint32_t* sectors,
                             uint64_t* bytes)
{
    std::string why;
    journal_view found;
    const uint64_t vehicle = car_key_of(s);
    if (!o.journal.claim(folder, p.rx_id, vehicle, &found, &why)) {
        return refuse(
            o.journal.busy() ? ECUIO_ERR_IN_USE : ECUIO_ERR_LOAD_FAILED, why);
    }
    if (found.found != journal_found::none || found.outdated) {
        o.journal.close(false);
        return refuse(ECUIO_ERR_IN_USE, found.why);
    }
    flash_sector chosen[ECUIO_PLUGIN_MAX_SECTORS];
    const uint32_t n =
        flash_select(p, o.current.empty() ? nullptr : o.current.data(), chosen,
                     o.restore ? o.src.bytes.data() : nullptr);
    if (o.restore && n == 0) {
        o.journal.close(false);
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the module already holds this image: there is nothing "
                      "to write");
    }
    journal_head h;
    h.operation = p.id;
    h.fingerprint = ecuio_sha256::hex(s->conversation->fingerprint);
    h.rx = p.rx_id;
    h.vehicle = vehicle;
    h.copy = copy != nullptr ? copy : "";
    h.own_restore = own_restore;
    h.own = own;
    if (o.restore) {
        h.images = o.src.images;
        h.restore = o.src.name;
        h.raw = o.src.raw;
    } else {
        for (const step& st : p.steps) {
            h.images.push_back(ecuio_sha256::hex(st.sha256));
        }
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

} // namespace ecuio_operation
