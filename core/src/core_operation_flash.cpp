#include "operation_flash_start.h"

#include "ecuio/dump.h"
#include "conversation_registry.h"
#include "error_detail.h"
#include "operation_session.h"
#include "session.h"
#include "sha256.h"

#include <chrono>
#include <cstring>
#include <memory>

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

bool ranges_are_images(const ecuio_dump_t* d, const plan& p)
{
    ecuio_dump_info_t info{};
    info.struct_size = sizeof info;
    if (ecuio_dump_get_info(d, &info) != ECUIO_OK ||
        info.range_count != p.steps.size() ||
        info.image_bytes != image_bytes(p) || info.rx_id != p.rx_id) {
        return false;
    }
    for (uint32_t i = 0; i < info.range_count; ++i) {
        ecuio_dump_range_t r{};
        r.struct_size = sizeof r;
        if (ecuio_dump_get_range(d, i, &r) != ECUIO_OK ||
            r.address != p.steps[i].address || r.bytes != p.steps[i].bytes) {
            return false;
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

} // namespace

ecuio_status_t flash_recovery_journal(const ecuio_session* s, session_run& o,
                                      const plan& p, const std::string& folder,
                                      uint32_t* sectors, uint64_t* bytes)
{
    journal_record j;
    std::string why;
    const journal_found found = journal_load(folder, p.rx_id, &j, &why);
    if (found == journal_found::failed) {
        return refuse(ECUIO_ERR_IN_USE, why);
    }
    if (found == journal_found::none) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the folder holds no unfinished flash of this module: "
                      "there is nothing to recover");
    }
    if (!o.restore && !j.head.restore.empty()) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the module was being restored from " + j.head.restore +
                          ": recover it with the restore and that image");
    }
    const bool by_copy = o.restore && j.head.restore.empty();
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
        return refuse(ECUIO_ERR_NOT_IMPLEMENTED,
                      "the image wasn't matched to the module when it began, "
                      "so this Havne recovers it only on a bus no car is on");
    }
    o.src.checks |= o.restore && !j.mark.matched
                        ? ECUIO_OPERATION_CHECK_IDENT_UNCHECKED
                        : 0u;
    o.verdict = j.mark.matched ? identity::match : identity::unchecked;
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
        j.mark.written = 0;
    }
    o.journal_base = from;
    o.journal_sectors = static_cast<uint32_t>(j.head.sectors.size());
    o.attempts = j.head.recoveries;
    o.recovery_flags = journal_flags(j.head);
    o.journal.close(false);
    if (!o.journal.open(folder, std::move(j.head), &why, j.mark)) {
        return refuse(
            o.journal.busy() ? ECUIO_ERR_IN_USE : ECUIO_ERR_LOAD_FAILED, why);
    }
    o.recover = true;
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
    if (!ranges_are_images(d.get(), p)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n +
                          "'s ranges aren't this flash's images: its "
                          "sectors can't be judged by it");
    }
    if (ecuio_dump_verify(d.get(), nullptr, nullptr, nullptr, 0) != ECUIO_OK) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n +
                          " doesn't verify: " + ecuio_last_error_detail());
    }
    out->resize(static_cast<size_t>(image_bytes(p)));
    size_t got = 0;
    if (ecuio_dump_read(d.get(), 0, out->data(), out->size(), &got) !=
            ECUIO_OK ||
        got != out->size()) {
        out->clear();
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n + " can't be read whole");
    }
    ecuio_dump_info_t own{};
    own.struct_size = sizeof own;
    ecuio_dump_info_t* at = info != nullptr ? info : &own;
    if (ecuio_dump_get_info(d.get(), at) != ECUIO_OK ||
        (ids != nullptr && !ids_of(d.get(), *at, n, ids))) {
        out->clear();
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the copy " + n + "'s record can't be read");
    }
    return ECUIO_OK;
}

ecuio_status_t flash_journal(const ecuio_session* s, session_run& o,
                             const plan& p, const std::string& folder,
                             const char* copy, uint32_t* sectors,
                             uint64_t* bytes)
{
    std::string why;
    const journal_found found = journal_find(folder, p.rx_id, &why);
    if (found != journal_found::none) {
        return refuse(ECUIO_ERR_IN_USE, why);
    }
    flash_sector chosen[ECUIO_PLUGIN_MAX_SECTORS];
    const uint32_t n =
        flash_select(p, o.current.empty() ? nullptr : o.current.data(), chosen,
                     o.restore ? o.src.bytes.data() : nullptr);
    if (o.restore && n == 0) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the module already holds this image: there is nothing "
                      "to write");
    }
    journal_head h;
    h.operation = p.id;
    h.fingerprint = ecuio_sha256::hex(s->conversation->fingerprint);
    h.rx = p.rx_id;
    h.copy = copy != nullptr ? copy : "";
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
    o.journal.close(false);
    if (!o.journal.open(folder, std::move(h), &why)) {
        return refuse(
            o.journal.busy() ? ECUIO_ERR_IN_USE : ECUIO_ERR_LOAD_FAILED, why);
    }
    return ECUIO_OK;
}

} // namespace ecuio_operation
