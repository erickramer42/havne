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

bool left_out_by_bitmap(const ecuio_channel_support_t& s, uint8_t pid)
{
    return pid != 0 && (s.ranges & (1u << ((pid - 1u) / 0x20u))) != 0 &&
           !ecuio_pid_bit_set(s, pid);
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
            !seen[pid] && left_out_by_bitmap(s, pid)) {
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
    switch (nrc) {
    case 0x10:
        return "generalReject";
    case 0x11:
        return "serviceNotSupported";
    case 0x12:
        return "subFunctionNotSupported";
    case 0x13:
        return "incorrectMessageLengthOrInvalidFormat";
    case 0x14:
        return "responseTooLong";
    case 0x21:
        return "busyRepeatRequest";
    case 0x22:
        return "conditionsNotCorrect";
    case 0x24:
        return "requestSequenceError";
    case 0x25:
        return "noResponseFromSubnetComponent";
    case 0x26:
        return "failurePreventsExecutionOfRequestedAction";
    case 0x31:
        return "requestOutOfRange";
    case 0x33:
        return "securityAccessDenied";
    case 0x35:
        return "invalidKey";
    case 0x36:
        return "exceedNumberOfAttempts";
    case 0x37:
        return "requiredTimeDelayNotExpired";
    case 0x78:
        return "requestCorrectlyReceivedResponsePending";
    case 0x7E:
        return "subFunctionNotSupportedInActiveSession";
    case 0x7F:
        return "serviceNotSupportedInActiveSession";
    default:
        return "";
    }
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
    if (count == nullptr || (out == nullptr && capacity > 0)) {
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
    if (count == nullptr || (out == nullptr && capacity > 0)) {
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
