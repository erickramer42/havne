
#ifndef HAVNE_CLI_SIM_LOG_H
#define HAVNE_CLI_SIM_LOG_H

#include "jsonl.h"

#include "ecuio/sim.h"

#include <cstdint>

namespace cli {

constexpr int64_t kSimLogS3Us = 5000000;

constexpr size_t kSimLogLineMax = 3 * 4095 + 256;

struct SimLogState {
    bool session = false;
    int64_t heard_us = 0;
};

inline int64_t sim_log_stmin_us(uint8_t stmin)
{
    if (stmin <= 0x7F) {
        return stmin * 1000;
    }
    return stmin >= 0xF1 && stmin <= 0xF9 ? (stmin - 0xF0) * 100 : -1;
}

inline const char* sim_log_flow_check(const uint8_t* d, uint32_t n)
{
    if (n < 3) {
        return "flow-short";
    }
    if ((d[0] & 0x0F) > 2) {
        return "flow-status";
    }
    return sim_log_stmin_us(d[2]) < 0 ? "stmin-reserved" : nullptr;
}

inline const char* sim_log_request_check(SimLogState& st, int64_t t_us,
                                         const uint8_t* d, uint32_t n)
{
    const bool lapsed = st.session && t_us - st.heard_us > kSimLogS3Us;
    st.heard_us = t_us;
    if (lapsed) {
        st.session = false;
        return "s3-lapsed";
    }
    if (n > 0 && d[0] == 0x3E && (n != 2 || (d[1] & 0x7F) != 0)) {
        return "tester-present-form";
    }
    return nullptr;
}

inline void sim_log_line(Line& l, SimLogState& st,
                         const ecuio_sim_log_event_t& e, const uint8_t* d)
{
    const char* type = e.kind == ECUIO_SIM_LOG_REQUEST ? "request"
                       : e.kind == ECUIO_SIM_LOG_REPLY ? "reply"
                                                       : "flow";
    l.raw("{\"type\":\"");
    l.raw(type);
    l.ch('"');
    l.key("t_us");
    l.u64(e.t_us > 0 ? static_cast<uint64_t>(e.t_us) : 0);
    l.key("id");
    l.hex_id(e.id);
    l.key("data");
    l.hex_bytes(d, e.length);
    const char* check = nullptr;
    if (e.kind == ECUIO_SIM_LOG_REQUEST) {
        check = sim_log_request_check(st, e.t_us, d, e.length);
    } else if (e.kind == ECUIO_SIM_LOG_REPLY) {
        if (e.length >= 2 && d[0] == 0x50) {
            st.session = (d[1] & 0x7F) != 0x01;
        } else if (e.length >= 1 && d[0] == 0x51) {
            st.session = false;
        }
        static const struct {
            uint32_t bit;
            const char* key;
        } kFlags[] = {{ECUIO_SIM_REPLY_PENDING, "pending"},
                      {ECUIO_SIM_REPLY_LATE, "late"},
                      {ECUIO_SIM_REPLY_BAD_SEQUENCE, "bad_sequence"},
                      {ECUIO_SIM_REPLY_STALLED, "stalled"},
                      {ECUIO_SIM_REPLY_GATEWAY, "gateway"}};
        for (const auto& f : kFlags) {
            if (e.flags & f.bit) {
                l.key(f.key);
                l.raw("true");
            }
        }
    } else {
        check = sim_log_flow_check(d, e.length);
        if (e.length >= 3) {
            l.key("status");
            l.u64(d[0] & 0x0Fu);
            l.key("block_size");
            l.u64(d[1]);
            if (sim_log_stmin_us(d[2]) >= 0) {
                l.key("stmin_us");
                l.u64(static_cast<uint64_t>(sim_log_stmin_us(d[2])));
            }
        }
    }
    if (check != nullptr) {
        l.key("check");
        l.string(check, SIZE_MAX);
    }
    l.ch('}');
}

}

#endif
