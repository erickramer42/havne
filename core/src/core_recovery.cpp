#include "ecuio/operation.h"
#include "recovery_open.h"

#include "conversation_registry.h"
#include "error_detail.h"
#include "operation/operation_flash_start.h"
#include "operation/operation_identity.h"
#include "session.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <exception>
#include <mutex>
#include <new>
#include <string>
#include <utility>

namespace {

constexpr char kNothingErasedWords[] =
    "the flash stopped before anything was erased; the module is likely "
    "intact: recovering it is still offered";

uint32_t plan_index(const ecuio_session* s, const std::string& id, uint32_t rx)
{
    const ecuio_conversation_part* part = s->conversation.get();
    for (uint32_t i = 0; part != nullptr && i < part->operations.size(); ++i) {
        if (part->operations[i].id == id && part->operations[i].rx_id == rx) {
            return i;
        }
    }
    return UINT32_MAX;
}

void unreadable(ecuio_session* s, uint32_t c, const std::string& key,
                const char* why)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    ecuio_module_recovery_t& r = ecuio_recovery_made(s, c, key);
    r = ecuio_module_recovery_t{};
    r.state = ECUIO_RECOVERY_UNREADABLE;
    r.operation = UINT32_MAX;
    std::snprintf(r.words, sizeof r.words, "%s", why);
}

uint32_t at_hand(const ecuio_session* s,
                 const ecuio_operation::journal_head& h) noexcept
{
    try {
        return ecuio_operation::flash_file_at_hand(s, s->journal_folder, h)
                   ? ECUIO_RECOVERY_FILE_AT_HAND
                   : 0u;
    } catch (const std::exception&) {
        return 0;
    }
}

template <typename Session>
auto slot_of(Session* s, uint32_t c, const std::string& key) noexcept
    -> decltype(&s->recovery[c][0].r)
{
    for (auto& slot : s->recovery[c]) {
        if (slot.key == key) {
            return &slot.r;
        }
    }
    return nullptr;
}

size_t slot_index(const ecuio_session* s, uint32_t c, const std::string& key)
{
    size_t i = 0;
    while (i < s->recovery[c].size() && s->recovery[c][i].key != key) {
        ++i;
    }
    return i;
}

void journal_open(ecuio_session* s, uint32_t c, const std::string& key)
{
    ecuio_operation::journal_record j;
    std::string why;
    const ecuio_operation::journal_found found = ecuio_operation::journal_load(
        s->journal_folder, s->module_rx[c], &j, &why, key);
    if (found == ecuio_operation::journal_found::none) {
        return;
    }
    if (found == ecuio_operation::journal_found::failed) {
        unreadable(s, c, key, why.c_str());
        return;
    }
    const uint32_t file = at_hand(s, j.head);
    const uint32_t at = plan_index(s, j.head.operation, j.head.rx);
    const ecuio_operation::plan* began =
        at == UINT32_MAX ? nullptr
                         : ecuio_part_plan_in(*s->conversation, at, j.head.map);
    const uint32_t pins = began == nullptr
                              ? 0u
                              : ecuio_operation::pin_count(
                                    ecuio_operation::pins_of(*began, j.mark));
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    ecuio_module_recovery_t& r = ecuio_recovery_made(s, c, key);
    ecuio_recovery_fill(r, j);
    r.operation = at;
    r.flags |= file;
    ecuio_recovery_slot& slot = s->recovery[c][slot_index(s, c, key)];
    slot.utc = j.head.utc;
    slot.vin = j.head.vin;
    slot.fingerprint = j.head.fingerprint;
    slot.part = j.head.part;
    slot.hardware = j.head.hardware;
    slot.ecu_name = j.head.ecu_name;
    /* trap: what the recovery writes, not a plan-image flash's own restore */
    const std::string& named =
        j.head.raw && !j.head.path.empty() ? j.head.path : j.head.restore;
    slot.file = named.substr(named.find_last_of("/\\") + 1);
    slot.pins = pins;
}

struct placing {
    std::string folder;
    uint32_t rx = 0;
    ecuio_operation::journal_began began;
    uint32_t latest = 0;
};

bool placings_under_lock(ecuio_session* s, char* car, size_t cap,
                         std::vector<placing>& out)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    if (ecuio_operation::car_vin_held(s, car, cap) !=
        ecuio_operation::vin_state::in) {
        return false;
    }
    for (size_t c = 0; c < ECUIO_MAX_CHANNELS && c < s->module_rx.size(); ++c) {
        try {
            for (const ecuio_recovery_slot& slot : s->recovery[c]) {
                if (slot.key.empty() && slot.past_floor.utc != 0 &&
                    !slot.run_folder.empty()) {
                    out.push_back(placing{
                        slot.run_folder, s->module_rx[c], slot.past_floor,
                        slot.claimed.utc == slot.past_floor.utc
                            ? slot.claimed.recoveries
                            : slot.past_floor.recoveries});
                }
            }
            // NOLINTNEXTLINE(bugprone-empty-catch): the channel stays unplaced
        } catch (const std::exception&) {
        }
    }
    return true;
}

} // namespace

const ecuio_recovery_slot* ecuio_recovery_candidate(const ecuio_session* s,
                                                    uint32_t c, uint32_t index)
{
    uint32_t n = 0;
    for (const ecuio_recovery_slot& slot : s->recovery[c]) {
        if (slot.r.state != ECUIO_RECOVERY_NONE && n++ == index) {
            return &slot;
        }
    }
    return nullptr;
}

void ecuio_recovery_fill(ecuio_module_recovery_t& r,
                         const ecuio_operation::journal_record& j) noexcept
{
    r = ecuio_module_recovery_t{};
    r.state = ECUIO_RECOVERY_NEEDED;
    r.attempts = j.head.recoveries;
    r.sectors = static_cast<uint16_t>(j.head.sectors.size());
    r.sectors_written = static_cast<uint16_t>(j.mark.written);
    const bool nothing = j.mark.erased == 0;
    r.flags = ecuio_operation::journal_flags(j.head) |
              (nothing ? ECUIO_RECOVERY_NOTHING_ERASED : 0u);
    std::snprintf(r.image, sizeof r.image, "%s",
                  ecuio_operation::journal_image(j.head).c_str());
    std::snprintf(r.words, sizeof r.words,
                  nothing ? "%s" : "a flash of this module didn't finish: %s",
                  nothing ? kNothingErasedWords : kEcuioHeldWords);
}

ecuio_module_recovery_t* ecuio_recovery_of(ecuio_session* s, uint32_t c,
                                           const std::string& key) noexcept
{
    return c < ECUIO_MAX_CHANNELS ? slot_of(s, c, key) : nullptr;
}

ecuio_module_recovery_t& ecuio_recovery_made(ecuio_session* s, uint32_t c,
                                             const std::string& key)
{
    if (ecuio_module_recovery_t* r = slot_of(s, c, key)) {
        return *r;
    }
    ecuio_recovery_slot slot;
    slot.key = key;
    s->recovery[c].push_back(std::move(slot));
    return s->recovery[c].back().r;
}

void ecuio_recovery_began(ecuio_session* s, uint32_t c, const std::string& key,
                          const char* folder,
                          const ecuio_operation::journal_began& began)
{
    (void)ecuio_recovery_made(s, c, key);
    ecuio_recovery_slot& slot = s->recovery[c][slot_index(s, c, key)];
    if (!key.empty() || folder == nullptr) {
        return;
    }
    slot.run_folder = folder;
    slot.claimed = began;
}

void ecuio_recovery_ran(ecuio_session* s, uint32_t c, const std::string& key,
                        const ecuio_operation::journal_began& began) noexcept
{
    if (began.utc == 0) {
        return;
    }
    for (ecuio_recovery_slot& slot : s->recovery[c]) {
        if (slot.key.empty()) {
            slot.past_floor =
                key.empty() ? began : ecuio_operation::journal_began{};
        }
    }
}

void ecuio_recovery_place(ecuio_session* s) noexcept
{
    char car[ECUIO_VIN_TEXT_LEN] = "";
    std::vector<placing> all;
    if (!placings_under_lock(s, car, sizeof car, all)) {
        return;
    }
    for (const placing& p : all) {
        try {
            (void)ecuio_operation::journal_place(p.folder, p.rx, car, p.began,
                                                 p.latest);
            // NOLINTNEXTLINE(bugprone-empty-catch): it stays the unread VIN's
        } catch (const std::exception&) {
        }
    }
}

ecuio_module_recovery_t ecuio_recovery_shown(const ecuio_session* s, uint32_t c,
                                             const std::string& car_key)
{
    const ecuio_module_recovery_t* own = slot_of(s, c, car_key);
    const ecuio_module_recovery_t* unknown = slot_of(s, c, std::string());
    const auto open = [](const ecuio_module_recovery_t* r) {
        return r != nullptr && (r->state == ECUIO_RECOVERY_NEEDED ||
                                r->state == ECUIO_RECOVERY_UNREADABLE);
    };
    if (!open(own) && (open(unknown) || own == nullptr ||
                       own->state == ECUIO_RECOVERY_NONE)) {
        own = unknown != nullptr ? unknown : own;
    }
    ecuio_module_recovery_t out =
        own != nullptr ? *own : ecuio_module_recovery_t{};
    const size_t at = slot_index(s, c, std::string());
    const bool ran_past =
        at < s->recovery[c].size() && s->recovery[c][at].past_floor.utc != 0;
    if (!car_key.empty() && own == unknown &&
        out.state == ECUIO_RECOVERY_NEEDED && !ran_past) {
        out.flags |= ECUIO_RECOVERY_SAME_CAR;
    }
    return out;
}

void ecuio_recovery_open(ecuio_session* s) noexcept
{
    if (s->journal_folder.empty()) {
        return;
    }
    const size_t n = s->module_rx.size() < ECUIO_MAX_CHANNELS
                         ? s->module_rx.size()
                         : size_t{ECUIO_MAX_CHANNELS};
    for (uint32_t c = 0; c < n; ++c) {
        try {
            journal_open(s, c, std::string());
            for (const std::string& key : ecuio_operation::journal_keys(
                     s->journal_folder, s->module_rx[c])) {
                journal_open(s, c, key);
            }
        } catch (const std::bad_alloc&) {
            try {
                unreadable(s, c, std::string(),
                           "the flash journal couldn't be read: out of memory");
                // NOLINTNEXTLINE(bugprone-empty-catch): no room to say it in
            } catch (const std::bad_alloc&) {
            }
        }
    }
}

extern "C" {

ecuio_status_t ecuio_session_journal_folder(ecuio_session_t* session,
                                            const char* folder_utf8)
{
    ecuio_detail_clear();
    if (session == nullptr || folder_utf8 == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->started) {
        ecuio_detail_set("the journal folder is named before start");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    try {
        session->journal_folder = folder_utf8;
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_module_recovery(const ecuio_session_t* session,
                                                 uint32_t channel,
                                                 ecuio_module_recovery_t* out)
{
    ecuio_detail_clear();
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out->struct_size < sizeof *out) {
        ecuio_detail_set("the recovery's struct_size is smaller than the "
                         "struct");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::lock_guard<std::mutex> lock(session->support_mutex);
    if (channel >= ECUIO_MAX_CHANNELS || channel >= session->module_rx.size()) {
        ecuio_detail_set("the session has no module %u", channel);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    char car[ECUIO_VIN_TEXT_LEN] = "";
    try {
        const bool known =
            ecuio_operation::car_vin_held(session, car, sizeof car) ==
            ecuio_operation::vin_state::in;
        *out = ecuio_recovery_shown(session, channel,
                                    known ? ecuio_operation::journal_key(car)
                                          : std::string());
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    out->struct_size = sizeof *out;
    return ECUIO_OK;
}

ecuio_status_t
ecuio_session_get_recovery_candidate(const ecuio_session_t* session,
                                     uint32_t channel, uint32_t index,
                                     ecuio_recovery_candidate_t* out)
{
    ecuio_detail_clear();
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const uint32_t caller = out->struct_size;
    if (caller < offsetof(ecuio_recovery_candidate_t, part)) {
        ecuio_detail_set("the candidate's struct_size is smaller than the "
                         "struct");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::lock_guard<std::mutex> lock(session->support_mutex);
    if (channel >= ECUIO_MAX_CHANNELS || channel >= session->module_rx.size()) {
        ecuio_detail_set("the session has no module %u", channel);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    char car[ECUIO_VIN_TEXT_LEN] = "";
    if (ecuio_operation::car_vin_held(session, car, sizeof car) ==
        ecuio_operation::vin_state::in) {
        ecuio_detail_set("the car's VIN is read: its own journal is the one "
                         "shown");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_recovery_slot* slot =
        ecuio_recovery_candidate(session, channel, index);
    if (slot == nullptr) {
        ecuio_detail_set("the module has no candidate %u", index);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_recovery_candidate_t k{};
    k.struct_size = caller < sizeof k ? caller : sizeof k;
    k.pins = slot->pins;
    k.utc = slot->utc;
    std::snprintf(k.vin, sizeof k.vin, "%s", slot->vin.c_str());
    k.recovery = slot->r;
    k.recovery.struct_size = sizeof k.recovery;
    (void)ecuio_operation::journal_fingerprint(slot->fingerprint,
                                               k.fingerprint);
    std::snprintf(k.part, sizeof k.part, "%s", slot->part.c_str());
    std::snprintf(k.hardware, sizeof k.hardware, "%s", slot->hardware.c_str());
    std::snprintf(k.ecu_name, sizeof k.ecu_name, "%s", slot->ecu_name.c_str());
    std::snprintf(k.file, sizeof k.file, "%s", slot->file.c_str());
    try {
        std::snprintf(k.journal, sizeof k.journal, "%s",
                      ecuio_operation::journal_name(session->module_rx[channel],
                                                    slot->key)
                          .c_str());
    } catch (const std::bad_alloc&) {
        std::memset(out, 0, k.struct_size);
        out->struct_size = caller;
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    std::memcpy(out, &k, k.struct_size);
    return ECUIO_OK;
}

} // extern "C"
