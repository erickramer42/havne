#include "ecuio/core.h"
#include "did_split.h"
#include "error_detail.h"
#include "part_written.h"
#include "request/request_talk.h"
#include "run_holds.h"
#include "session.h"

#include <cstring>
#include <mutex>

namespace {

ecuio_status_t refuse_channel(const ecuio_did_read_t& r, uint32_t modules)
{
    if (r.channel >= modules || r.channel >= ECUIO_MAX_CHANNELS) {
        ecuio_detail_set("channel %u: the session has %u modules",
                         static_cast<unsigned>(r.channel),
                         static_cast<unsigned>(modules));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return ECUIO_OK;
}

ecuio_status_t refuse_read(const ecuio_did_read_t& r, uint32_t modules)
{
    if (r.request[0] != 0x22) {
        ecuio_detail_set("a DID read is service 22 alone: 0x%02X is refused",
                         static_cast<unsigned>(r.request[0]));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (r.length < 3 || r.length > ECUIO_TALK_DIDS_MAX_LEN ||
        (r.length & 1u) == 0) {
        ecuio_detail_set("a DID read carries 1 to %u DIDs, 22 then two bytes "
                         "each: %u bytes is none of them",
                         static_cast<unsigned>(ECUIO_DID_READ_MAX),
                         static_cast<unsigned>(r.length));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (r.flags != 0 || r.reserved != 0) {
        ecuio_detail_set("a DID read's flags and reserved are zero");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    return refuse_channel(r, modules);
}

ecuio_status_t offer_read(ecuio_session_t* session, const ecuio_did_read_t* read,
                          bool probe, uint32_t* out_read_id)
{
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if (!session->codes.askable) {
        ecuio_detail_set("this session sends no requests: it can't read a "
                         "module's DIDs");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    uint32_t modules = 0;
    {
        std::lock_guard<std::mutex> lock(session->support_mutex);
        modules = session->support_count;
    }
    const ecuio_status_t refused = probe ? refuse_channel(*read, modules)
                                         : refuse_read(*read, modules);
    if (refused != ECUIO_OK) {
        return refused;
    }
    if (ecuio_module_part_written(session, read->channel)) {
        return ecuio_refuse_part_written(session, read->channel);
    }
    if (const ecuio_status_t run = ecuio_refuse_run_holds(session);
        run != ECUIO_OK) {
        return run;
    }
    ecuio_did_read_slot& d = session->did_read;
    std::lock_guard<std::mutex> lock(d.mutex);
    if (d.answer.state == ECUIO_DID_READ_WAITING) {
        ecuio_detail_set("a DID read is still waiting for its answer");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    d.request = *read;
    d.answer = ecuio_did_answer_t{};
    d.answer.read_id = ++d.asked;
    d.answer.state = ECUIO_DID_READ_WAITING;
    d.answer.channel = read->channel;
    d.answer.asked_count = probe ? 0u : (read->length - 1) / 2;
    for (uint32_t k = 0; k < d.answer.asked_count; ++k) {
        d.answer.asked[k] =
            static_cast<uint16_t>((uint32_t{read->request[1 + 2 * k]} << 8u) |
                                  uint32_t{read->request[2 + 2 * k]});
    }
    if (out_read_id != nullptr) {
        *out_read_id = d.answer.read_id;
    }
    return ECUIO_OK;
}

}

extern "C" {

ecuio_status_t ecuio_session_read_dids(ecuio_session_t* session,
                                       const ecuio_did_read_t* read,
                                       uint32_t* out_read_id)
{
    if (session == nullptr || read == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    return offer_read(session, read, false, out_read_id);
}

ecuio_status_t ecuio_session_probe_module(ecuio_session_t* session,
                                          uint32_t channel,
                                          uint32_t* out_read_id)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    ecuio_did_read_t probe{};
    probe.channel = channel;
    probe.length = 2;
    probe.request[0] = 0x3E;
    return offer_read(session, &probe, true, out_read_id);
}

ecuio_status_t ecuio_session_get_did_answer(const ecuio_session_t* session,
                                            ecuio_did_answer_t* out_answer)
{
    if (session == nullptr || out_answer == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    {
        ecuio_did_read_slot& d = session->did_read;
        std::lock_guard<std::mutex> lock(d.mutex);
        *out_answer = d.answer;
    }
    if (out_answer->state == ECUIO_DID_READ_ANSWERED &&
        out_answer->asked_count > 0) {
        ecuio_did::table t;
        ecuio_did::split(out_answer, t);
    }
    return ECUIO_OK;
}
}
