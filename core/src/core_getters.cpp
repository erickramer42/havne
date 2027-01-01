// File/layer: core/src/core_getters.cpp | C++17, Qt-free, CI-validated headless build
// Testing: UNIT: CoreTest, DiagnosticsTest, InspectionTest (test_core, test_obd2); c_abi

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "clear_busy.h"
#include "module_pair.h"
#include "part_written.h"
#include "session.h"
#include "conversation_bind.h"
#include "request/request_engine.h"   /* ECUIO_IDENT_REQUESTS, the names and the VIN */
#include "diagnostics.h"      /* the trouble codes' and monitors' words */
#include "error_detail.h"
#include "pid_support.h"     /* the signals their ECU doesn't support */
#include "request/request_engine_table.h"
#include "signal/signal_labels.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" {

ecuio_status_t ecuio_session_get_error_state(
    ecuio_session_t* session,
    int32_t* out_last_error,
    uint32_t* out_error_count)
{
    if (session == nullptr || out_last_error == nullptr ||
        out_error_count == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_last_error = session->last_error.load();
    *out_error_count = session->error_count.load();
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_info(
    const ecuio_session_t* session,
    ecuio_session_info_t* out_info)
{
    if (session == nullptr || out_info == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_info = session->info;
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_replay_faults(const ecuio_session_t* session,
                                               ecuio_replay_faults_t* out)
{
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out = ecuio_replay_faults_t{};
    const auto get = [](const std::atomic<uint64_t>& a) {
        return a.load(std::memory_order_relaxed);
    };
    out->frames = get(session->replay_frames_read);
    out->dropped = get(session->replay_dropped);
    out->overflowed = get(session->replay_overflowed);
    out->corrupted = get(session->replay_corrupted);
    out->truncated = get(session->replay_truncated);
    out->stalled = get(session->replay_stalled);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_channel_support(
    const ecuio_session_t* session,
    uint32_t channel,
    ecuio_channel_support_t* out_support)
{
    if (session == nullptr || out_support == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_support = ecuio_channel_support_t{};
    bool bound = false;
    {
        const std::lock_guard<std::mutex> calls(session->conversation_mutex);
        bound = ecuio_bound_channel_of(const_cast<ecuio_session_t*>(session),
                                       channel) != nullptr;
    }
    std::lock_guard<std::mutex> lock(session->support_mutex);
    if (channel >= session->support_count) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *out_support = session->support[channel];
    if (bound) {
        out_support->flags |= ECUIO_SUPPORT_CONVERSATION;
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_absent_signals(
    const ecuio_session_t* session,
    uint16_t* ids,
    uint32_t capacity,
    uint32_t* count)
{
    if (session == nullptr || count == nullptr ||
        (ids == nullptr && capacity > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = 0;
    const ecuio_signal_set_t* set = session->active_signal_set;
    if (set == nullptr || set->defs == nullptr || !session->decoder.carried) {
        return ECUIO_OK;
    }
    const uint32_t defs = static_cast<uint32_t>(session->decoder.values.size());
    const auto absent = [&](uint32_t i) {
        return i < defs &&
               session->decoder.carried[i].load(std::memory_order_relaxed) ==
                   0 &&
               session->decoder.short_frames[i].load(
                   std::memory_order_relaxed) >= ECUIO_ABSENT_AFTER_FRAMES;
    };
    for (uint32_t i = 0; i < defs; ++i) {
        /* A computed def with an absent input never has a value either */
        if (absent(i) ||
            ecuio_computed_input_gone(*set, set->defs[i], absent)) {
            if (*count < capacity) {
                ids[*count] = set->defs[i].id;
            }
            ++*count;
        }
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_unsupported_signals(
    const ecuio_session_t* session,
    uint16_t* ids,
    uint32_t capacity,
    uint32_t* count)
{
    if (session == nullptr || count == nullptr ||
        (ids == nullptr && capacity > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = 0;
    const ecuio_signal_set_t* set = session->active_signal_set;
    if (set == nullptr) {
        return ECUIO_OK;
    }
    std::lock_guard<std::mutex> lock(session->support_mutex);
    const auto pid_1d_lists_no_sensor_of_the_trims_bank =[session](const ecuio_signal_def_t& d) {
        const uint8_t bits = ecuio_trim_bank_bits(d);
        if (bits == 0) {
            return false;
        }
        const uint32_t c = ecuio_engine_channel_for(
            &d, session->module_rx.data(),
            static_cast<uint32_t>(session->module_rx.size()));
        return c < ECUIO_MAX_CHANNELS &&
               session->labels[c].layout == ECUIO_LABEL_PID1D &&
               (session->labels[c].mask & bits) == 0;
    };
    *count = ecuio_unsupported_signals(*set, session->support.data(),
                                       session->support_count, ids, capacity,
                                       pid_1d_lists_no_sensor_of_the_trims_bank);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_signal_label(const ecuio_session_t* session,
                                              uint16_t id, char* buf,
                                              uint32_t cap, uint32_t* length)
{
    if (session == nullptr || length == nullptr ||
        (buf == nullptr && cap > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *length = 0;
    const ecuio_signal_set_t* set = session->active_signal_set;
    const ecuio_signal_def_t* def = nullptr;
    for (uint32_t i = 0; set != nullptr && set->defs != nullptr &&
                         i < set->count && def == nullptr;
         ++i) {
        def = set->defs[i].id == id ? &set->defs[i] : nullptr;
    }
    if (def == nullptr) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    char text[ECUIO_LABEL_MAX] = "";
    std::snprintf(text, sizeof text, "%s", def->name);
    {
        std::lock_guard<std::mutex> lock(session->support_mutex);
        for (uint32_t c = 0; c < ECUIO_MAX_CHANNELS; ++c) {
            const ecuio_session::label_state& s = session->labels[c];
            char label[ECUIO_LABEL_MAX];
            if (s.layout != ECUIO_LABEL_NONE &&
                ecuio_engine_channel_for(def, session->module_rx.data(),
                                         static_cast<uint32_t>(
                                             session->module_rx.size())) == c &&
                ecuio_label_of(*def, s.layout, s.mask, label)) {
                std::memcpy(text, label, sizeof text);
                break;
            }
        }
        const auto replayed = session->replay_labels.find(id);
        if (replayed != session->replay_labels.end() &&
            !replayed->second.empty() && std::strcmp(text, def->name) == 0) {
            std::snprintf(text, sizeof text, "%s", replayed->second.c_str());
        }
    }
    const uint32_t n = static_cast<uint32_t>(std::strlen(text));
    if (buf != nullptr && cap > 0) {
        if (cap < n + 1) {
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
        std::memcpy(buf, text, n + 1);
    }
    *length = n;
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_unasked_signals(const ecuio_session_t* session,
                                                 uint16_t* ids,
                                                 uint32_t capacity,
                                                 uint32_t* count)
{
    if (session == nullptr || count == nullptr ||
        (ids == nullptr && capacity > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = 0;
    const ecuio_signal_set_t* set = session->active_signal_set;
    if (set == nullptr || set->defs == nullptr) {
        return ECUIO_OK;
    }
    *count = session->focus.unasked_ids(set, ids, capacity);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_unsplit_replies(const ecuio_session_t* session,
                                                uint64_t* count)
{
    if (session == nullptr || count == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = session->decoder.unsplit_replies.load(std::memory_order_relaxed);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_timing(const ecuio_session_t* session,
                                        ecuio_session_timing_t* timing,
                                        ecuio_request_timing_t* rows,
                                        uint32_t capacity, uint32_t* count)
{
    if (session == nullptr || timing == nullptr || count == nullptr ||
        (rows == nullptr && capacity > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(session->timing_mutex);
    *timing = session->timing;
    *count = session->timing.rows;
    for (uint32_t i = 0; i < capacity && i < session->timing.rows; ++i) {
        rows[i] = session->timing_rows[i];
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_module(const ecuio_session_t* session,
                                        uint32_t index,
                                        ecuio_channel_decl_t* out)
{
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out = ecuio_channel_decl_t{};
    if (index >= session->info.module_count) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    out->rx_id = session->module_rx[index];
    out->tx_id = session->module_tx[index];
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_channel_identity(
    const ecuio_session_t* session,
    uint32_t channel,
    ecuio_channel_identity_t* out_identity)
{
    if (session == nullptr || out_identity == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_identity = ecuio_channel_identity_t{};
    std::lock_guard<std::mutex> lock(session->support_mutex);
    if (channel >= session->support_count) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *out_identity = session->identity[channel];
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_channel_diagnostics(
    const ecuio_session_t* session, uint32_t channel,
    ecuio_channel_diagnostics_t* out_diagnostics)
{
    if (session == nullptr || out_diagnostics == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_diagnostics = ecuio_channel_diagnostics_t{};
    std::lock_guard<std::mutex> lock(session->support_mutex);
    if (channel >= session->support_count) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *out_diagnostics = session->diagnostics[channel];
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_read_diagnostics(ecuio_session_t* session)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    session->diag_requests.fetch_add(1);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_module_codes(const ecuio_session_t* session,
                                              uint32_t channel,
                                              ecuio_module_codes_t* out_codes)
{
    if (session == nullptr || out_codes == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_codes = ecuio_module_codes_t{};
    std::lock_guard<std::mutex> lock(session->support_mutex);
    if (channel >= session->support_count ||
        channel >= session->codes.reports.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *out_codes = session->codes.reports[channel];
    if (session->codes.askable) {
        out_codes->flags |= ECUIO_MODULE_CODES_ASKABLE;
    }
    return ECUIO_OK;
}

static ecuio_status_t readable_channel(ecuio_session_t* session,
                                       uint32_t channel)
{
    uint32_t count = 0;
    {
        std::lock_guard<std::mutex> lock(session->support_mutex);
        count = session->support_count;
    }
    if (channel >= count || channel >= ECUIO_MAX_CHANNELS) {
        ecuio_detail_set("channel %u: the session has %u modules",
                         static_cast<unsigned>(channel),
                         static_cast<unsigned>(count));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (ecuio_module_part_written(session, channel)) {
        return ecuio_refuse_part_written(session, channel);
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_read_module_codes(ecuio_session_t* session,
                                               uint32_t channel,
                                               uint8_t status_mask,
                                               uint32_t* out_read_id)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if (!session->codes.askable) {
        ecuio_detail_set("this session sends no requests: it can't read a "
                         "module's codes");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (const ecuio_status_t st = readable_channel(session, channel);
        st != ECUIO_OK) {
        return st;
    }
    std::lock_guard<std::mutex> lock(session->codes.mutex);
    const uint32_t id = ++session->codes.asked[channel];
    session->codes.mask[channel] = status_mask;
    if (out_read_id != nullptr) {
        *out_read_id = id;
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_read_diagnostics_channel(ecuio_session_t* session,
                                                      uint32_t channel)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if (const ecuio_status_t st = readable_channel(session, channel);
        st != ECUIO_OK) {
        return st;
    }
    session->codes.diag_channels.fetch_or(1u << channel);
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_clear_diagnostics(ecuio_session_t* session,
                                               uint32_t channel,
                                               uint32_t generation)
{
    return ecuio_session_clear_diagnostics_with(session, channel, generation,
                                                0);
}

ecuio_status_t ecuio_session_clear_diagnostics_with(ecuio_session_t* session,
                                                    uint32_t channel,
                                                    uint32_t generation,
                                                    uint32_t flags)
{
    const ecuio_clear_target_t target = {channel, generation, {0, 0}};
    return ecuio_session_clear_diagnostics_set(session, &target, 1, flags);
}

namespace {

ecuio_status_t clear_request_status(const ecuio_session_t* session,
                                    const void* targets, uint32_t count,
                                    uint32_t flags)
{
    if (session == nullptr || targets == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if ((flags & ~(ECUIO_CLEAR_ALLOW_RUNNING | ECUIO_CLEAR_ALLOW_MOVING)) !=
            0 ||
        count == 0 || count > ECUIO_MAX_CHANNELS) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return ECUIO_OK;
}

/* A clear request's targets as the call's rules take them: each channel
 * in the table, once, its reserved room zero */
bool clear_targets_valid(const ecuio_session_t* session,
                         const ecuio_clear_target_t* targets, uint32_t count)
{
    uint32_t named = 0;
    for (uint32_t k = 0; k < count; ++k) {
        const ecuio_clear_target_t& t = targets[k];
        if (t.channel >= session->support_count ||
            t.channel >= ECUIO_MAX_CHANNELS || t.reserved[0] != 0 ||
            t.reserved[1] != 0 || ((named >> t.channel) & 1u) != 0) {
            return false;
        }
        named |= 1u << t.channel;
    }
    return true;
}

ecuio_status_t refuse_part_of_bus(const ecuio_session_t* session,
                                  const ecuio_clear_target_t* targets,
                                  uint32_t count)
{
    uint32_t named = 0;
    for (uint32_t k = 0; k < count; ++k) {
        named |= 1u << targets[k].channel;
    }
    const uint32_t left = session->heard & ~named;
    if (!session->clear_reaches_bus || left == 0) {
        return ECUIO_OK;
    }
    char ids[ECUIO_MAX_CHANNELS * 12 + 1] = "";
    size_t n = 0;
    uint32_t out = 0;
    for (uint32_t c = 0; c < session->module_rx.size() && c < 32; ++c) {
        if (((left >> c) & 1u) != 0 && n < sizeof ids) {
            n += static_cast<size_t>(
                std::snprintf(ids + n, sizeof ids - n, "%s0x%X",
                              out++ == 0 ? "" : ", ",
                              static_cast<unsigned>(session->module_rx[c])));
        }
    }
    ecuio_detail_set("a clear on this bus reaches every module, and %s "
                     "answered but %s left out: nothing was sent; clear "
                     "every module that answered, each report read to "
                     "the end",
                     ids, out == 1 ? "is" : "are");
    return ECUIO_ERR_INVALID_ARGUMENT;
}

} // namespace

ecuio_status_t
ecuio_session_clear_diagnostics_set(ecuio_session_t* session,
                                    const ecuio_clear_target_t* targets,
                                    uint32_t count, uint32_t flags)
{
    if (const ecuio_status_t bad =
            clear_request_status(session, targets, count, flags);
        bad != ECUIO_OK) {
        return bad;
    }
    std::lock_guard<std::mutex> clear(session->clear_mutex);
    if (const ecuio_status_t busy = ecuio_clear_run_busy(session);
        busy != ECUIO_OK) {
        return busy;
    }
    {
        std::lock_guard<std::mutex> lock(session->support_mutex);
        if (!clear_targets_valid(session, targets, count)) {
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
        for (uint32_t k = 0; k < count; ++k) {
            if (ecuio_module_part_written(session, targets[k].channel)) {
                return ecuio_refuse_part_written_held(session,
                                                      targets[k].channel);
            }
            if (const ecuio_status_t one =
                    ecuio_refuse_unpaired(session, targets[k].channel);
                one != ECUIO_OK) {
                return one;
            }
        }
        for (uint32_t k = 0; k < count; ++k) {
            const ecuio_channel_diagnostics_t& d =
                session->diagnostics[targets[k].channel];
            if ((d.flags & ECUIO_DIAG_COMPLETE) == 0 ||
                (d.flags & ECUIO_DIAG_CLEARING) != 0 ||
                d.generation != targets[k].generation) {
                return ECUIO_ERR_REPORT_CHANGED;
            }
        }
        if (const ecuio_status_t bus =
                refuse_part_of_bus(session, targets, count);
            bus != ECUIO_OK) {
            return bus;
        }
    }
    if (const ecuio_status_t busy = ecuio_clear_pending(session);
        busy != ECUIO_OK) {
        return busy;
    }
    for (uint32_t k = 0; k < count; ++k) {
        session->clear_targets[k] = targets[k];
    }
    session->clear_count = count;
    session->clear_flags = flags;
    session->clear_service = ECUIO_CLEAR_SERVICE;
    ++session->clear_requests;
    return ECUIO_OK;
}

namespace {

/* support_mutex held */
ecuio_status_t module_clear_gate(const ecuio_session_t* session,
                                 const ecuio_module_clear_t* targets,
                                 uint32_t count)
{
    uint32_t named = 0;
    for (uint32_t k = 0; k < count; ++k) {
        const ecuio_module_clear_t& t = targets[k];
        if (t.channel >= session->support_count ||
            t.channel >= ECUIO_MAX_CHANNELS || t.reserved != 0 ||
            t.group > ECUIO_MODULE_CLEAR_ALL ||
            ((named >> t.channel) & 1u) != 0 ||
            t.channel >= session->codes.reports.size()) {
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
        named |= 1u << t.channel;
        if (const ecuio_status_t one =
                ecuio_refuse_unpaired(session, t.channel);
            one != ECUIO_OK) {
            return one;
        }
    }
    for (uint32_t k = 0; k < count; ++k) {
        if (ecuio_module_part_written(session, targets[k].channel)) {
            return ecuio_refuse_part_written_held(session, targets[k].channel);
        }
    }
    for (uint32_t k = 0; k < count; ++k) {
        const ecuio_module_codes_t& r =
            session->codes.reports[targets[k].channel];
        if ((r.flags & ECUIO_MODULE_CODES_COMPLETE) == 0 ||
            (r.flags & ECUIO_MODULE_CODES_CLEARING) != 0 ||
            r.generation != targets[k].generation) {
            return ECUIO_ERR_REPORT_CHANGED;
        }
    }
    return ECUIO_OK;
}

} // namespace

ecuio_status_t
ecuio_session_clear_module_codes(ecuio_session_t* session,
                                 const ecuio_module_clear_t* targets,
                                 uint32_t count, uint32_t flags)
{
    if (const ecuio_status_t bad =
            clear_request_status(session, targets, count, flags);
        bad != ECUIO_OK) {
        return bad;
    }
    if (!session->codes.askable) {
        ecuio_detail_set("this session sends no requests: it can't clear a "
                         "module's codes");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> clear(session->clear_mutex);
    if (const ecuio_status_t busy = ecuio_clear_run_busy(session);
        busy != ECUIO_OK) {
        return busy;
    }
    {
        std::lock_guard<std::mutex> lock(session->support_mutex);
        const ecuio_status_t st = module_clear_gate(session, targets, count);
        if (st != ECUIO_OK) {
            return st;
        }
    }
    if (const ecuio_status_t busy = ecuio_clear_pending(session);
        busy != ECUIO_OK) {
        return busy;
    }
    for (uint32_t k = 0; k < count; ++k) {
        session->clear_targets[k] = {
            targets[k].channel, targets[k].generation, {0, 0}};
        session->clear_groups[k] = targets[k].group;
    }
    session->clear_count = count;
    session->clear_flags = flags;
    session->clear_service = ECUIO_CLEAR_UDS_SERVICE;
    ++session->clear_requests;
    return ECUIO_OK;
}

const char* ecuio_identity_request_name(const uint8_t* request, uint8_t length)
{
    if (request == nullptr) {
        return "";
    }
    for (const ecuio_ident_request& q : ECUIO_IDENT_REQUESTS) {
        if (q.len == length && q.bytes[0] == request[0] &&
            q.bytes[1] == request[1] &&
            (length < 3 || q.bytes[2] == request[2])) {
            return q.name;
        }
    }
    return "";
}

ecuio_status_t ecuio_identity_vin(const ecuio_channel_identity_t* identity,
                                  char* out, uint32_t out_cap)
{
    if (identity == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out_cap < ECUIO_VIN_TEXT_LEN) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_ident_vin vin = ecuio_identity_vin_of(*identity);
    std::memcpy(out, vin.text, ECUIO_VIN_TEXT_LEN);
    return ECUIO_OK;
}

ecuio_status_t ecuio_dtc_format(uint16_t code, char* out, uint32_t out_cap)
{
    if (out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out_cap < 6) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_dtc_text(code, out);
    return ECUIO_OK;
}

const char* ecuio_monitor_name(uint8_t id, uint32_t diag_flags)
{
    const ecuio_monitor_def* m = ecuio_monitor_find(id, diag_flags);
    return (m != nullptr) ? m->name : "";
}

const char* ecuio_monitor_short_name(uint8_t id, uint32_t diag_flags)
{
    const ecuio_monitor_def* m = ecuio_monitor_find(id, diag_flags);
    return (m != nullptr) ? m->short_name : "";
}

/* 40 CFR 85.2222(c)(2) and (d)(1) over the car's reports (ADR-0045) */
ecuio_status_t ecuio_diag_inspect(const ecuio_channel_diagnostics_t* reports,
                                  uint32_t count, uint32_t model_year,
                                  ecuio_inspection_t* out)
{
    if (out == nullptr || (reports == nullptr && count > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out = ecuio_inspection_t{};
    bool reading = false;
    bool mil = false;
    for (uint32_t r = 0; r < count; ++r) {
        const ecuio_channel_diagnostics_t& d = reports[r];
        if ((d.flags & ECUIO_DIAG_ASKED) != 0 &&
            (d.flags & ECUIO_DIAG_COMPLETE) == 0) {
            reading = true;
        }
        if ((d.flags & ECUIO_DIAG_READINESS) == 0) {
            continue;
        }
        ++out->reports;
        mil = mil || (d.flags & ECUIO_DIAG_MIL_ON) != 0;
        out->diag_flags |= d.flags & ECUIO_DIAG_COMPRESSION;
        const uint32_t n =
            std::min<uint32_t>(d.monitor_count, ECUIO_DIAG_MAX_MONITORS);
        for (uint32_t i = 0; i < n; ++i) {
            const ecuio_monitor_t& m = d.monitors[i];
            if (m.id < 16 && (m.flags & ECUIO_MONITOR_COMPLETE) == 0) {
                out->incomplete_ids =
                    static_cast<uint16_t>(out->incomplete_ids | (1u << m.id));
            }
        }
    }
    for (uint32_t id = 0; id < 16; ++id) {
        out->incomplete = static_cast<uint8_t>(
            out->incomplete + ((out->incomplete_ids >> id) & 1u));
    }
    if (model_year >= 2001) {
        out->allowed = 1;
    } else if (model_year >= 1996) {
        out->allowed = 2;
    }
    if (reading) {
        out->verdict = ECUIO_INSPECTION_READING;
    } else if (out->reports == 0) {
        out->verdict = ECUIO_INSPECTION_UNKNOWN;
    } else if (model_year != 0 && model_year < 1996) {
        out->verdict = ECUIO_INSPECTION_NOT_COVERED;
    } else if (mil) {
        out->verdict = ECUIO_INSPECTION_MIL_ON;
    } else if (model_year == 0) {
        /* one incomplete passes either rule, three fail both */
        out->verdict = out->incomplete <= 1   ? ECUIO_INSPECTION_READY
                       : out->incomplete == 2 ? ECUIO_INSPECTION_YEAR_NEEDED
                                              : ECUIO_INSPECTION_NOT_READY;
    } else {
        out->verdict = out->incomplete <= out->allowed
                           ? ECUIO_INSPECTION_READY
                           : ECUIO_INSPECTION_NOT_READY;
    }
    return ECUIO_OK;
}

} // extern "C"
