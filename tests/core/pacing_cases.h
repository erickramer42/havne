#ifndef ECUIO_TESTS_PACING_CASES_H
#define ECUIO_TESTS_PACING_CASES_H

#include "../bench/pacing_bench.h"
#include "uds_generic.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace pacing_cases {
inline pacing::bench_result run(const pacing::bench_config& cfg)
{
    pacing::bench b(cfg);
    std::string why;
    EXPECT_TRUE(b.open(&why)) << why;
    return b.run();
}

inline ecuio_signal_def_t did_word(uint16_t id, uint32_t rx, uint16_t did,
                                   const char* name = nullptr,
                                   uint16_t text = 0)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_length = 3;
    d.mux_key = 0x620000u | did;
    d.byte_order = ECUIO_BYTE_ORDER_BE;
    d.start_byte = 3;
    d.scale = 1.0;
    d.byte_length = text;
    if (text > 0) {
        d.kind = ECUIO_VALUE_TEXT;
    } else {
        d.kind = ECUIO_VALUE_UINT;
        d.bit_length = 16;
    }
    if (name != nullptr) {
        std::snprintf(d.name, sizeof d.name, "%s", name);
    } else {
        std::snprintf(d.name, sizeof d.name, "%03X %04X", rx, did);
    }
    return d;
}

class Registered
{
public:
    Registered(std::string name, std::vector<ecuio_signal_def_t> defs,
               const std::vector<uint32_t>& rx)
        : m_name(std::move(name)), m_defs(std::move(defs))
    {
        for (uint32_t id : rx) {
            m_channels.push_back(ecuio_channel_decl_t{id, id - 8, 0, 0, {}});
        }
        m_set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        m_set.count = static_cast<uint32_t>(m_defs.size());
        m_set.defs = m_defs.data();
        m_set.channel_count = static_cast<uint32_t>(m_channels.size());
        m_set.channels = m_channels.data();
        ecuio_validation_t why{};
        EXPECT_EQ(ecuio_profile_register(m_name.c_str(), &m_set, &why),
                  ECUIO_OK)
            << m_name << ": code " << why.code << " at " << why.index;
    }
    ~Registered()
    {
        EXPECT_EQ(ecuio_profile_unregister(m_name.c_str()), ECUIO_OK);
    }
    Registered(const Registered&) = delete;
    Registered& operator=(const Registered&) = delete;
    const std::string& name() const { return m_name; }
    const std::vector<ecuio_signal_def_t>& defs() const { return m_defs; }

private:
    std::string m_name;
    std::vector<ecuio_signal_def_t> m_defs;
    std::vector<ecuio_channel_decl_t> m_channels;
    ecuio_signal_set_t m_set{};
};

inline std::vector<uint16_t> uds_ids(uint32_t count)
{
    std::vector<uint16_t> out;
    for (uint32_t i = 0; i < count; ++i) {
        out.push_back(static_cast<uint16_t>(ECUIO_UDS_GENERIC_SIG_ID_BASE + i));
    }
    return out;
}

struct seen {
    uint32_t answered = 0;
    double low_p50 = 1e12;
    double high_p50 = 0.0;
    double worst = 0.0;
};

inline seen seen_of(const pacing::bench_result& r,
                    const std::vector<uint16_t>& of)
{
    seen s;
    for (uint16_t id : of) {
        const cli::SignalTally* t = r.tally.tally_of(id);
        if (t == nullptr || t->intervals == 0) {
            continue;
        }
        const double p50 =
            static_cast<double>(cli::interval_at(*t, 0.5)) / 1000.0;
        ++s.answered;
        s.low_p50 = std::min(s.low_p50, p50);
        s.high_p50 = std::max(s.high_p50, p50);
        s.worst = std::max(s.worst, static_cast<double>(t->max_us) / 1000.0);
    }
    return s;
}
} // namespace pacing_cases

#endif
