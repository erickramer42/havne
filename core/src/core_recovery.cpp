#include "ecuio/operation.h"
#include "recovery_open.h"

#include "conversation_registry.h"
#include "error_detail.h"
#include "operation_flash_start.h"
#include "operation_identity.h"
#include "session.h"

#include <cstdio>
#include <cstring>
#include <exception>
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

void unreadable(ecuio_session* s, uint32_t c, const char* why) noexcept
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    ecuio_module_recovery_t& r = s->recovery[c];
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

} // namespace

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
    std::memcpy(r.words, nothing ? kNothingErasedWords : kNeededWords,
                nothing ? sizeof kNothingErasedWords : sizeof kNeededWords);
}

void ecuio_recovery_needed(ecuio_session* s, uint32_t c,
                           const ecuio_operation::journal_record& j) noexcept
{
    ecuio_module_recovery_t& r = s->recovery[c];
    ecuio_recovery_fill(r, j);
    r.operation = plan_index(s, j.head.operation, j.head.rx);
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
            ecuio_operation::journal_record j;
            std::string why;
            const ecuio_operation::journal_found found =
                ecuio_operation::journal_load(s->journal_folder,
                                              s->module_rx[c], &j, &why);
            if (found == ecuio_operation::journal_found::none) {
                continue;
            }
            if (found == ecuio_operation::journal_found::failed) {
                unreadable(s, c, why.c_str());
            } else {
                const uint32_t file = at_hand(s, j.head);
                const std::lock_guard<std::mutex> lock(s->support_mutex);
                ecuio_recovery_needed(s, c, j);
                s->recovery[c].flags |= file;
                s->journal_car[c] = {j.head.vin, j.head.serial,
                                     !j.head.vin.empty()};
            }
        } catch (const std::bad_alloc&) {
            unreadable(s, c,
                       "the flash journal couldn't be read: out of memory");
        }
        s->part_written.fetch_or(1u << c);
    }
}

bool ecuio_recovery_judge(ecuio_session* s, uint32_t c) noexcept
{
    try {
        if (c >= ECUIO_MAX_CHANNELS || c >= s->module_rx.size()) {
            return false;
        }
        ecuio_journal_car car;
        {
            const std::lock_guard<std::mutex> lock(s->support_mutex);
            car = s->journal_car[c];
        }
        if (!car.pending) {
            return false;
        }
        const ecuio_operation::car_is is = ecuio_operation::journal_car_is(
            s, s->module_rx[c], car.vin, car.serial);
        if (is == ecuio_operation::car_is::unsettled ||
            is == ecuio_operation::car_is::unchecked) {
            return false;
        }
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        s->journal_car[c].pending = false;
        if (is == ecuio_operation::car_is::same) {
            return false;
        }
        s->recovery[c] = ecuio_module_recovery_t{};
        s->part_written.fetch_and(~(1u << c));
        return true;
    } catch (const std::exception&) {
        return false;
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
    *out = session->recovery[channel];
    out->struct_size = sizeof *out;
    return ECUIO_OK;
}

} // extern "C"
