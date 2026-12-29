
#ifndef ECUIO_TESTS_SIM_GATEWAY_SUPPORT_H
#define ECUIO_TESTS_SIM_GATEWAY_SUPPORT_H

#include "ecuio/profile.h"
#include "ecuio/signals.h"
#include "ecuio/sim.h"
#include "sim/sim_ecu.h"
#include "sim_key.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace sim_gateway_test {
using Bytes = std::vector<uint8_t>;

inline ecuio_sim_config parsed(const std::string& uri)
{
    ecuio_sim_config c;
    char why[256] = {};
    EXPECT_EQ(ecuio_sim_parse_uri(uri.c_str(), &c, why, sizeof why),
              ecuio_sim_uri_result::ok)
        << uri << ": " << why;
    return c;
}

inline std::string refusal(const std::string& uri)
{
    ecuio_sim_config c;
    char why[256] = {};
    if (ecuio_sim_parse_uri(uri.c_str(), &c, why, sizeof why) ==
        ecuio_sim_uri_result::ok) {
        return "";
    }
    return why;
}

inline ecuio_status_t create_status(const std::string& uri, std::string* why)
{
    ecuio_sim_t* sim = nullptr;
    const ecuio_status_t st = ecuio_sim_create_unbound(uri.c_str(), 0, &sim);
    *why = ecuio_last_error_detail();
    EXPECT_EQ(sim == nullptr, st != ECUIO_OK) << uri;
    ecuio_sim_destroy(sim);
    return st;
}

inline std::string refused(const std::string& uri,
                           ecuio_status_t want = ECUIO_ERR_BAD_URI)
{
    std::string why;
    EXPECT_EQ(create_status(uri, &why), want) << uri << ": " << why;
    return why;
}

struct Reply {
    uint32_t id;
    uint32_t flags;
    int64_t delay_us;
    Bytes data;
};

struct Sim {
    ecuio_sim_t* sim = nullptr;
    int64_t now = 0;

    explicit Sim(const std::string& uri)
    {
        EXPECT_EQ(ecuio_sim_create_unbound(uri.c_str(), 0, &sim), ECUIO_OK)
            << uri << ": " << ecuio_last_error_detail();
    }
    ~Sim() { ecuio_sim_destroy(sim); }
    Sim(const Sim&) = delete;
    Sim& operator=(const Sim&) = delete;

    std::vector<Reply> ask(uint32_t id, const Bytes& q)
    {
        std::vector<ecuio_sim_reply_t> out(ECUIO_SIM_MAX_REPLIES);
        uint32_t n = 0;
        EXPECT_EQ(ecuio_sim_ask(
                      sim, id, q.data(), static_cast<uint32_t>(q.size()), now,
                      out.data(), static_cast<uint32_t>(out.size()), &n),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        std::vector<Reply> r;
        for (uint32_t i = 0; i < n && i < out.size(); ++i) {
            r.push_back({out[i].reply_id, out[i].flags, out[i].delay_us,
                         Bytes(out[i].data, out[i].data + out[i].length)});
        }
        return r;
    }

    Bytes one(uint32_t id, const Bytes& q)
    {
        const std::vector<Reply> r = ask(id, q);
        EXPECT_LE(r.size(), 1u);
        return r.empty() ? Bytes{} : r[0].data;
    }

    void unlock()
    {
        EXPECT_EQ(one(0x7E0, {0x10, 0x03}),
                  (Bytes{0x50, 0x03, 0x00, 0x32, 0x01, 0xF4}));
        one(0x7E0, {0x27, 0x01});
        EXPECT_EQ(one(0x7E0, key_for(0x01)), (Bytes{0x67, 0x02}));
    }

    ecuio_sim_stats_t stats() const
    {
        ecuio_sim_stats_t s{};
        EXPECT_EQ(ecuio_sim_get_stats(sim, &s), ECUIO_OK);
        return s;
    }
};

inline ecuio_signal_def_t did_def(uint16_t id, uint32_t rx, uint16_t did)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_length = 3;
    d.mux_key = 0x620000u | did;
    d.kind = ECUIO_VALUE_UINT;
    d.byte_order = ECUIO_BYTE_ORDER_BE;
    d.start_byte = 3;
    d.bit_length = 8;
    d.scale = 1.0;
    std::snprintf(d.name, sizeof d.name, "Module %X", rx);
    return d;
}

struct Profile {
    std::string name;
    std::vector<ecuio_signal_def_t> defs;
    std::vector<ecuio_channel_decl_t> channels;
    ecuio_signal_set_t set{};

    Profile(const char* n,
            const std::vector<std::pair<uint32_t, uint32_t>>& ids,
            size_t declared = SIZE_MAX)
        : name(n)
    {
        for (size_t i = 0; i < ids.size(); ++i) {
            ecuio_channel_decl_t c{};
            c.rx_id = ids[i].first;
            c.tx_id = ids[i].second;
            if (i == declared) {
                c.session = ECUIO_CHANNEL_SESSION_EXTENDED;
            }
            channels.push_back(c);
            defs.push_back(did_def(static_cast<uint16_t>(100 + i), c.rx_id,
                                   static_cast<uint16_t>(0x1000 + i)));
        }
        if (declared < ids.size()) {
            defs.push_back(did_def(99, ids[declared].first, 0xF190));
        }
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = static_cast<uint32_t>(defs.size());
        set.defs = defs.data();
        set.channel_count = static_cast<uint32_t>(channels.size());
        set.channels = channels.data();
        ecuio_validation_t why{};
        EXPECT_EQ(ecuio_profile_register(name.c_str(), &set, &why), ECUIO_OK)
            << why.code << " at " << why.index;
    }
    ~Profile() { EXPECT_EQ(ecuio_profile_unregister(name.c_str()), ECUIO_OK); }
    Profile(const Profile&) = delete;
    Profile& operator=(const Profile&) = delete;
};

inline std::vector<std::pair<uint32_t, uint32_t>> modules(uint32_t n)
{
    std::vector<std::pair<uint32_t, uint32_t>> ids;
    for (uint32_t i = 0; i < n; ++i) {
        ids.emplace_back(0x740u + i, 0x700u + i);
    }
    return ids;
}
} // namespace sim_gateway_test

#endif
