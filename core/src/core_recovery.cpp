#include "ecuio/operation.h"
#include "recovery_open.h"

#include "conversation_registry.h"
#include "error_detail.h"
#include "operation_identity.h"
#include "session.h"

#include <cstdio>
#include <cstring>
#include <mutex>
#include <new>
#include <string>

namespace {

constexpr char kNeededWords[] =
    "a flash of this module didn't finish: recover it before it runs";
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

static_assert(sizeof(ecuio_session::journal_holding::vehicle) /
                      sizeof(uint64_t) ==
                  ecuio_operation::kJournalHolders,
              "a session keeps every holder a judgment names");

ecuio_module_recovery_t unreadable_report(const std::string& why)
{
    ecuio_module_recovery_t r{};
    r.state = ECUIO_RECOVERY_UNREADABLE;
    r.operation = UINT32_MAX;
    std::snprintf(r.words, sizeof r.words, "%s", why.c_str());
    return r;
}

void unreadable(ecuio_session* s, uint32_t c, const std::string& why)
{
    const ecuio_module_recovery_t r = unreadable_report(why);
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    s->recovery[c] = r;
}

ecuio_module_recovery_t needed_report(const ecuio_session* s,
                                      const ecuio_operation::journal_record& j)
{
    ecuio_module_recovery_t r{};
    r.state = ECUIO_RECOVERY_NEEDED;
    r.attempts = j.head.recoveries;
    r.operation = plan_index(s, j.head.operation, j.head.rx);
    r.sectors = static_cast<uint16_t>(j.head.sectors.size());
    r.sectors_written = static_cast<uint16_t>(j.mark.written);
    const bool nothing = j.mark.erased == 0;
    r.flags = ecuio_operation::journal_flags(j.head) |
              (nothing ? ECUIO_RECOVERY_NOTHING_ERASED : 0u);
    std::snprintf(r.image, sizeof r.image, "%s",
                  ecuio_operation::journal_image(j.head).c_str());
    std::memcpy(r.words, nothing ? kNothingErasedWords : kNeededWords,
                nothing ? sizeof kNothingErasedWords : sizeof kNeededWords);
    return r;
}

void reports_by_car(ecuio_session* s, uint32_t c)
{
    ecuio_session::journal_holding& h = s->journal_holders[c];
    h.reports.resize(h.count);
    for (uint32_t k = 0; k < h.count; ++k) {
        const ecuio_operation::journal_view v =
            ecuio_operation::journal_judge(s->journal_folder, s->module_rx[c],
                                           h.vehicle[k], h.vehicle[k] == 0);
        h.reports[k] = v.found == ecuio_operation::journal_found::unfinished
                           ? needed_report(s, v.record)
                       : v.found == ecuio_operation::journal_found::failed
                           ? unreadable_report(v.why)
                           : ecuio_module_recovery_t{};
    }
}

uint32_t holder_of(const ecuio_session::journal_holding& h, uint64_t car)
{
    uint32_t k = 0;
    while (k < h.count && h.vehicle[k] != car) {
        ++k;
    }
    return k;
}

} // namespace

void ecuio_recovery_needed(ecuio_session* s, uint32_t c,
                           const ecuio_operation::journal_record& j) noexcept
{
    s->recovery[c] = needed_report(s, j);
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
            const ecuio_operation::journal_view v =
                ecuio_operation::journal_judge(s->journal_folder,
                                               s->module_rx[c], 0);
            if (v.found == ecuio_operation::journal_found::none) {
                continue;
            }
            ecuio_session::journal_holding& h = s->journal_holders[c];
            h.count = v.holder_count;
            h.sticky = v.sticky;
            std::memcpy(h.vehicle, v.holders, sizeof h.vehicle);
            reports_by_car(s, c);
            if (v.found == ecuio_operation::journal_found::failed) {
                unreadable(s, c, v.why);
            } else {
                const std::lock_guard<std::mutex> lock(s->support_mutex);
                ecuio_recovery_needed(s, c, v.record);
            }
        } catch (const std::bad_alloc&) {
            s->journal_holders[c].sticky = true;
            s->journal_holders[c].reports.clear();
            unreadable(s, c,
                       "the flash journal couldn't be read: out of memory");
        }
        s->part_written.fetch_or(1u << c);
        s->journal_held.fetch_or(1u << c);
    }
}

uint32_t ecuio_recovery_identified(ecuio_session* s) noexcept
{
    const uint32_t held = s->journal_held.load();
    const uint64_t car = held != 0 ? ecuio_operation::car_key_of(s) : 0;
    uint32_t freed = 0;
    for (uint32_t c = 0; car != 0 && c < ECUIO_MAX_CHANNELS; ++c) {
        const uint32_t bit = 1u << c;
        if ((held & bit) == 0 || (s->journal_held.fetch_and(~bit) & bit) == 0) {
            continue;
        }
        const ecuio_session::journal_holding& h = s->journal_holders[c];
        const uint32_t k = holder_of(h, car);
        const uint32_t judged = k < h.count ? k : holder_of(h, 0);
        if (judged < h.reports.size() &&
            h.reports[judged].state != ECUIO_RECOVERY_NONE) {
            const std::lock_guard<std::mutex> lock(s->support_mutex);
            s->recovery[c] = h.reports[judged];
        }
        if (k < h.count || h.sticky || h.count == 0) {
            continue;
        }
        freed |= bit;
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        ecuio_module_recovery_t& r = s->recovery[c];
        r = ecuio_module_recovery_t{};
        r.operation = UINT32_MAX;
        std::snprintf(r.words, sizeof r.words,
                      "the folder's unfinished flash of the module at this "
                      "address is another car's (car %08X): this car's module "
                      "isn't held",
                      static_cast<unsigned>(h.vehicle[0] >> 32));
    }
    s->part_written.fetch_and(~freed);
    return freed;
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
    *out = session->recovery[channel];
    out->struct_size = sizeof *out;
    return ECUIO_OK;
}

} // extern "C"
