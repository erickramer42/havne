#include "ecuio/plugin.h"

#include "bounded_text.h"
#include "conversation_registry.h"
#include "error_detail.h"
#include "session.h"

#include <cstdio>
#include <mutex>

namespace {

bool on_the_bus(uint8_t outcome)
{
    return outcome == ECUIO_DIAG_ANSWERED || outcome == ECUIO_DIAG_REFUSED;
}

uint8_t judge(const ecuio_session_t* s, uint32_t channel)
{
    ecuio_channel_identity_t id{};
    ecuio_channel_diagnostics_t d{};
    ecuio_channel_support_t sup{};
    (void)ecuio_session_get_channel_identity(s, channel, &id);
    (void)ecuio_session_get_channel_diagnostics(s, channel, &d);
    (void)ecuio_session_get_channel_support(s, channel, &sup);
    bool answered = sup.ranges != 0 || on_the_bus(d.readiness);
    bool ran_out = d.readiness == ECUIO_DIAG_UNANSWERED;
    for (const ecuio_dtc_list_t& list : d.lists) {
        answered = answered || on_the_bus(list.outcome);
        ran_out = ran_out || list.outcome == ECUIO_DIAG_UNANSWERED;
    }
    const uint32_t items = id.items < ECUIO_IDENTITY_MAX_ITEMS
                               ? id.items
                               : ECUIO_IDENTITY_MAX_ITEMS;
    for (uint32_t i = 0; i < items; ++i) {
        const uint8_t o = id.list[i].outcome;
        answered = answered || o == ECUIO_IDENTITY_ANSWERED ||
                   o == ECUIO_IDENTITY_REFUSED;
        ran_out = ran_out || o == ECUIO_IDENTITY_UNANSWERED;
    }
    if (answered) {
        return ECUIO_EXPECTED_ANSWERED;
    }
    if ((d.flags & ECUIO_DIAG_ASKED) == 0 && id.items == 0) {
        return ECUIO_EXPECTED_NOT_ASKED;
    }
    const bool out =
        (id.items != 0 && (id.flags & ECUIO_IDENTITY_COMPLETE) == 0) ||
        ((d.flags & ECUIO_DIAG_ASKED) != 0 &&
         (d.flags & ECUIO_DIAG_COMPLETE) == 0);
    return ran_out && !out ? ECUIO_EXPECTED_SILENT : ECUIO_EXPECTED_WAITING;
}

}

extern "C" {

ecuio_status_t ecuio_session_expected_count(const ecuio_session_t* session,
                                            uint32_t* count)
{
    ecuio_detail_clear();
    if (session == nullptr || count == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = session->expected_part == nullptr
                 ? 0
                 : static_cast<uint32_t>(session->expected_part->expected.size());
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_expected(const ecuio_session_t* session,
                                          uint32_t index,
                                          ecuio_session_expected_t* out)
{
    ecuio_detail_clear();
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out->struct_size < sizeof *out) {
        ecuio_detail_set("the expected module's struct_size is smaller than "
                         "the struct");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (session->expected_part == nullptr ||
        index >= session->expected_part->expected.size()) {
        ecuio_detail_set("the session expects no module %u", index);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_conversation_part_ecu& e = session->expected_part->expected[index];
    uint32_t channel = UINT32_MAX;
    {
        const std::lock_guard<std::mutex> lock(session->support_mutex);
        for (uint32_t c = 0; c < session->module_rx.size(); ++c) {
            if (session->module_rx[c] == e.rx) {
                channel = c;
            }
        }
    }
    ecuio_session_expected_t r{};
    r.struct_size = sizeof r;
    r.rx_id = e.rx;
    r.tx_id = e.tx;
    r.state = channel == UINT32_MAX ? ECUIO_EXPECTED_NOT_ASKED
                                    : judge(session, channel);
    ecuio_copy_text(r.id, sizeof r.id, e.id.c_str());
    if (r.state == ECUIO_EXPECTED_SILENT ||
        r.state == ECUIO_EXPECTED_NOT_ASKED) {
        std::snprintf(r.words, sizeof r.words, "expected at 0x%X, %s",
                      static_cast<unsigned>(e.rx),
                      r.state == ECUIO_EXPECTED_SILENT ? "silent"
                                                       : "not asked");
    }
    *out = r;
    return ECUIO_OK;
}
}
