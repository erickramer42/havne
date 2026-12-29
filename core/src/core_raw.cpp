#include "ecuio/core.h"
#include "clear_busy.h"
#include "error_detail.h"
#include "isotp.h"
#include "part_written.h"
#include "raw_ceiling.h"
#include "request/request_raw.h"
#include "session.h"

#include <mutex>

namespace {

constexpr uint32_t kPassThruCan29BitId = 0x100;

bool extended_session(const ecuio_session_t* s)
{
    return (s->info.connect_flags & kPassThruCan29BitId) != 0;
}

ecuio_status_t pair_channel(const ecuio_session_t* s, uint32_t tx, uint32_t rx,
                            uint32_t flags, uint32_t* out)
{
    if ((flags & ~ECUIO_RAW_REQUEST_EXTENDED) != 0) {
        ecuio_detail_set("a raw request's flags are 0 or "
                         "ECUIO_RAW_REQUEST_EXTENDED: 0x%X is neither",
                         static_cast<unsigned>(flags));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const bool extended = (flags & ECUIO_RAW_REQUEST_EXTENDED) != 0;
    const uint32_t most = extended ? 0x1FFFFFFFu : 0x7FFu;
    if (tx > most || rx > most) {
        ecuio_detail_set("0x%X/0x%X: past a %s ID", static_cast<unsigned>(tx),
                         static_cast<unsigned>(rx),
                         extended ? "29-bit" : "11-bit");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (extended != extended_session(s)) {
        ecuio_detail_set("the session runs %s IDs: a %s pair is none of its "
                         "modules",
                         extended_session(s) ? "29-bit" : "11-bit",
                         extended ? "29-bit" : "11-bit");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    uint32_t n = s->info.module_count < ECUIO_MAX_CHANNELS
                     ? s->info.module_count
                     : ECUIO_MAX_CHANNELS;
    n = n < s->module_tx.size() ? n : static_cast<uint32_t>(s->module_tx.size());
    n = n < s->module_rx.size() ? n : static_cast<uint32_t>(s->module_rx.size());
    for (uint32_t c = 0; c < n; ++c) {
        if (s->module_tx[c] == tx && s->module_rx[c] == rx) {
            if (!isotp_physical_pair(rx, tx)) {
                ecuio_detail_set("0x%X/0x%X is no physical pair: a raw "
                                 "request goes to one module alone",
                                 static_cast<unsigned>(tx),
                                 static_cast<unsigned>(rx));
                return ECUIO_ERR_INVALID_ARGUMENT;
            }
            *out = c;
            return ECUIO_OK;
        }
    }
    ecuio_detail_set("0x%X/0x%X is none of the session's %u modules: a "
                     "module joins at create alone",
                     static_cast<unsigned>(tx), static_cast<unsigned>(rx),
                     static_cast<unsigned>(n));
    return ECUIO_ERR_INVALID_ARGUMENT;
}

ecuio_status_t refuse_request(const ecuio_raw_request_t& q)
{
    if (q.length == 0 || q.length > ECUIO_RAW_REQUEST_MAX) {
        ecuio_detail_set("a raw request carries 1 to %u bytes: %u is "
                         "neither",
                         static_cast<unsigned>(ECUIO_RAW_REQUEST_MAX),
                         static_cast<unsigned>(q.length));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (q.timeout_ms > ECUIO_RAW_TIMEOUT_MOST_MS) {
        ecuio_detail_set("a raw request waits at most %u ms: %u is past it",
                         static_cast<unsigned>(ECUIO_RAW_TIMEOUT_MOST_MS),
                         static_cast<unsigned>(q.timeout_ms));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (q.reserved[0] != 0 || q.reserved[1] != 0 || q.reserved[2] != 0) {
        ecuio_detail_set("a raw request's reserved words are zero");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return ECUIO_OK;
}

}

extern "C" {

ecuio_status_t ecuio_session_request(ecuio_session_t* session,
                                     const ecuio_raw_request_t* request,
                                     uint32_t* out_id)
{
    if (session == nullptr || request == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if (!session->codes.askable) {
        ecuio_detail_set("this session sends no requests: it can't send a "
                         "raw one");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (!session->started) {
        ecuio_detail_set("a raw request goes on a started session: start "
                         "this one first");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    {
        const std::lock_guard<std::mutex> lock(session->clear_mutex);
        const ecuio_status_t busy = ecuio_clear_run_busy(session);
        if (busy != ECUIO_OK) {
            return busy;
        }
    }
    ecuio_status_t refused = refuse_request(*request);
    uint32_t channel = 0;
    if (refused == ECUIO_OK) {
        refused = pair_channel(session, request->tx_id, request->rx_id,
                               request->flags, &channel);
    }
    if (refused != ECUIO_OK) {
        return refused;
    }
    if (ecuio_module_part_written(session, channel)) {
        return ecuio_refuse_part_written(session, channel);
    }
    const bool allowed =
        ecuio_raw_allowed(request->payload, request->length);
    ecuio_raw_slot& r = session->raw;
    std::lock_guard<std::mutex> lock(r.mutex);
    if (r.answer.state == ECUIO_RAW_WAITING) {
        ecuio_detail_set("raw request %u still waits for its answer",
                         static_cast<unsigned>(r.answer.id));
        return ECUIO_ERR_IN_USE;
    }
    const uint32_t id = r.answer.id == UINT32_MAX ? 1u : r.answer.id + 1;
    r.answer = ecuio_raw_answer_t{};
    r.answer.id = id;
    if (allowed) {
        r.request = *request;
        r.channel = channel;
        r.answer.state = ECUIO_RAW_WAITING;
        ++r.asked;
    } else {
        r.answer.state = ECUIO_RAW_NOT_ALLOWED;
        if (channel < ECUIO_MAX_CHANNELS) {
            ecuio_raw_stamp(r.answer, r.stats[channel]);
        }
    }
    if (out_id != nullptr) {
        *out_id = id;
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_raw_answer(const ecuio_session_t* session,
                                            uint32_t id,
                                            ecuio_raw_answer_t* out_answer)
{
    if (session == nullptr || out_answer == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    ecuio_raw_slot& r = session->raw;
    std::lock_guard<std::mutex> lock(r.mutex);
    if (id == 0 || id != r.answer.id) {
        ecuio_detail_set("raw request %u is not the session's last (%u)",
                         static_cast<unsigned>(id),
                         static_cast<unsigned>(r.answer.id));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *out_answer = r.answer;
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_pair_stats(const ecuio_session_t* session,
                                            uint32_t tx_id, uint32_t rx_id,
                                            uint32_t flags,
                                            ecuio_pair_stats_t* out_stats)
{
    if (session == nullptr || out_stats == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out_stats = ecuio_pair_stats_t{};
    uint32_t channel = 0;
    const ecuio_status_t refused =
        pair_channel(session, tx_id, rx_id, flags, &channel);
    if (refused != ECUIO_OK) {
        return refused;
    }
    ecuio_raw_slot& r = session->raw;
    std::lock_guard<std::mutex> lock(r.mutex);
    *out_stats = r.stats[channel];
    return ECUIO_OK;
}
}
