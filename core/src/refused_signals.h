#ifndef ECUIO_REFUSED_SIGNALS_H
#define ECUIO_REFUSED_SIGNALS_H

#include "ecuio/core.h"
#include "ecuio/signals.h"

#include <algorithm>
#include <cstdint>
#include <vector>

inline const char* nrc_name(uint8_t nrc)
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

struct RefusedSignal {
    uint16_t id = 0;
    uint8_t request[3] = {};
    uint8_t length = 0;
    uint8_t nrc = 0;
};

inline bool refused_by_reply(const ecuio_dropped_request_t& d)
{
    return d.reason == ECUIO_DROP_NOT_SUPPORTED ||
           d.reason == ECUIO_DROP_SERVICE || d.reason == ECUIO_DROP_ACCESS;
}

inline bool asks_for(const ecuio_signal_def_t& def, uint32_t rx_id,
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

inline std::vector<RefusedSignal>
refused_signals(const ecuio_signal_set_t* set,
                const ecuio_channel_support_t* reports, uint32_t count)
{
    std::vector<RefusedSignal> out;
    if (set == nullptr || set->defs == nullptr || reports == nullptr) {
        return out;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t& def = set->defs[i];
        bool found = false;
        for (uint32_t c = 0; c < count && !found; ++c) {
            const ecuio_channel_support_t& s = reports[c];
            if (s.generation == 0) {
                continue;
            }
            const uint32_t listed =
                std::min<uint32_t>(s.dropped, ECUIO_SUPPORT_MAX_DROPPED);
            for (uint32_t k = 0; k < listed && !found; ++k) {
                const ecuio_dropped_request_t& d = s.dropped_list[k];
                if (refused_by_reply(d) && asks_for(def, s.rx_id, d)) {
                    RefusedSignal r;
                    r.id = def.id;
                    std::copy(d.request, d.request + sizeof d.request,
                              r.request);
                    r.length = d.length;
                    r.nrc = d.nrc;
                    out.push_back(r);
                    found = true;
                }
            }
        }
    }
    return out;
}

struct RefusedMore {
    uint32_t rx_id = 0;
    uint32_t count = 0;
};

inline bool left_out_by_bitmap(const ecuio_channel_support_t& s, uint8_t pid)
{
    if (pid == 0) {
        return false;
    }
    const unsigned range = (pid - 1u) / 0x20u;
    return (s.ranges & (1u << range)) != 0 &&
           (s.pid_bitmap[(pid - 1u) / 8u] & (0x80u >> ((pid - 1u) % 8u))) == 0;
}

inline std::vector<RefusedMore>
refused_unlisted(const ecuio_signal_set_t* set,
                 const ecuio_channel_support_t* reports, uint32_t count)
{
    std::vector<RefusedMore> out;
    if (set == nullptr || set->defs == nullptr || reports == nullptr) {
        return out;
    }
    for (uint32_t c = 0; c < count; ++c) {
        const ecuio_channel_support_t& s = reports[c];
        if (s.generation == 0 || s.dropped <= ECUIO_SUPPORT_MAX_DROPPED ||
            !refused_by_reply(s.dropped_list[ECUIO_SUPPORT_MAX_DROPPED - 1])) {
            continue;
        }
        bool seen[256] = {};
        uint32_t bitmap = 0;
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            const uint8_t pid = static_cast<uint8_t>(d.mux_key & 0xFFu);
            if (d.message_id == s.rx_id && d.mux_offset == 0 &&
                d.mux_length == 2 && (d.mux_key >> 8) == 0x41u && !seen[pid] &&
                left_out_by_bitmap(s, pid)) {
                seen[pid] = true;
                ++bitmap;
            }
        }
        const uint32_t past = s.dropped - ECUIO_SUPPORT_MAX_DROPPED;
        if (past > bitmap) {
            RefusedMore m;
            m.rx_id = s.rx_id;
            m.count = past - bitmap;
            out.push_back(m);
        }
    }
    return out;
}

#endif
