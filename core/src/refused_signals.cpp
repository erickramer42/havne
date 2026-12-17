#include "ecuio/profile.h"
#include "pid_support.h"

#include <algorithm>
#include <cstdint>

namespace {

bool asks_for(const ecuio_signal_def_t& def, uint32_t rx_id,
                     const ecuio_dropped_request_t& d)
{
    if (def.message_id != rx_id || def.mux_offset != 0 || d.length < 1 ||
        d.length > sizeof d.request || def.mux_length != d.length) {
        return false;
    }
    uint32_t key = static_cast<uint8_t>(d.request[0] + 0x40);
    for (uint8_t k = 1; k < d.length; ++k) {
        key = (key << 8) | d.request[k];
    }
    return def.mux_key == key;
}

uint32_t bitmap_drops(const ecuio_signal_set_t& set,
                      const ecuio_channel_support_t& s)
{
    bool seen[256] = {};
    uint32_t bitmap = 0;
    for (uint32_t i = 0; i < set.count; ++i) {
        const ecuio_signal_def_t& d = set.defs[i];
        const uint8_t pid = static_cast<uint8_t>(d.mux_key & 0xFFu);
        if (d.message_id == s.rx_id && ecuio_service01_keyed(d) &&
            !seen[pid] && ecuio_pid_marked_unsupported(s, pid)) {
            seen[pid] = true;
            ++bitmap;
        }
    }
    return bitmap;
}

const ecuio_dropped_request_t* refusal_of(const ecuio_signal_def_t& def,
                                          const ecuio_channel_support_t* reports,
                                          uint32_t report_count)
{
    for (uint32_t c = 0; c < report_count; ++c) {
        const ecuio_channel_support_t& s = reports[c];
        if (s.generation == 0) {
            continue;
        }
        const uint32_t listed =
            std::min<uint32_t>(s.dropped, ECUIO_SUPPORT_MAX_DROPPED);
        for (uint32_t k = 0; k < listed; ++k) {
            const ecuio_dropped_request_t& d = s.dropped_list[k];
            if (ecuio_drop_refused(d.reason) && asks_for(def, s.rx_id, d)) {
                return &d;
            }
        }
    }
    return nullptr;
}

}

const char* ecuio_nrc_name(uint8_t nrc)
{
    static const struct {
        uint8_t code;
        const char* name;
    } kNames[] = {
        {0x10, "generalReject"},
        {0x11, "serviceNotSupported"},
        {0x12, "subFunctionNotSupported"},
        {0x13, "incorrectMessageLengthOrInvalidFormat"},
        {0x14, "responseTooLong"},
        {0x21, "busyRepeatRequest"},
        {0x22, "conditionsNotCorrect"},
        {0x24, "requestSequenceError"},
        {0x25, "noResponseFromSubnetComponent"},
        {0x26, "failurePreventsExecutionOfRequestedAction"},
        {0x31, "requestOutOfRange"},
        {0x33, "securityAccessDenied"},
        {0x35, "invalidKey"},
        {0x36, "exceedNumberOfAttempts"},
        {0x37, "requiredTimeDelayNotExpired"},
        {0x78, "requestCorrectlyReceivedResponsePending"},
        {0x7E, "subFunctionNotSupportedInActiveSession"},
        {0x7F, "serviceNotSupportedInActiveSession"},
    };
    for (const auto& n : kNames) {
        if (n.code == nrc) {
            return n.name;
        }
    }
    return "";
}

int ecuio_drop_refused(uint8_t reason)
{
    return reason == ECUIO_DROP_NOT_SUPPORTED || reason == ECUIO_DROP_SERVICE ||
           reason == ECUIO_DROP_ACCESS;
}

ecuio_status_t ecuio_refused_signals(const ecuio_signal_set_t* set,
                                     const ecuio_channel_support_t* reports,
                                     uint32_t report_count,
                                     ecuio_refused_signal_t* out,
                                     uint32_t capacity, uint32_t* count)
{
    if (count == nullptr || (out == nullptr && capacity > 0) ||
        (reports == nullptr && report_count > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = 0;
    if (set == nullptr || set->defs == nullptr || reports == nullptr) {
        return ECUIO_OK;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_dropped_request_t* d =
            refusal_of(set->defs[i], reports, report_count);
        if (d == nullptr) {
            continue;
        }
        if (*count < capacity) {
            ecuio_refused_signal_t& r = out[*count];
            r = ecuio_refused_signal_t{};
            r.id = set->defs[i].id;
            std::copy(d->request, d->request + sizeof d->request, r.request);
            r.length = d->length;
            r.nrc = d->nrc;
        }
        ++*count;
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_refused_unlisted(const ecuio_signal_set_t* set,
                                      const ecuio_channel_support_t* reports,
                                      uint32_t report_count,
                                      ecuio_refused_more_t* out,
                                      uint32_t capacity, uint32_t* count)
{
    if (count == nullptr || (out == nullptr && capacity > 0) ||
        (reports == nullptr && report_count > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = 0;
    if (set == nullptr || set->defs == nullptr || reports == nullptr) {
        return ECUIO_OK;
    }
    for (uint32_t c = 0; c < report_count; ++c) {
        const ecuio_channel_support_t& s = reports[c];
        if (s.generation == 0 || s.dropped <= ECUIO_SUPPORT_MAX_DROPPED ||
            !ecuio_drop_refused(
                s.dropped_list[ECUIO_SUPPORT_MAX_DROPPED - 1].reason)) {
            continue;
        }
        const uint32_t past = s.dropped - ECUIO_SUPPORT_MAX_DROPPED;
        const uint32_t bitmap = bitmap_drops(*set, s);
        if (past <= bitmap) {
            continue;
        }
        if (*count < capacity) {
            out[*count] = ecuio_refused_more_t{s.rx_id, past - bitmap, {}};
        }
        ++*count;
    }
    return ECUIO_OK;
}
