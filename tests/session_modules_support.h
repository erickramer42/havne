#ifndef ECUIO_TESTS_SESSION_MODULES_SUPPORT_H
#define ECUIO_TESTS_SESSION_MODULES_SUPPORT_H

#include "plugin_kernel_support.h"
#include "session_operation_support.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

namespace session_modules {

using engine_talk_test::Bytes;
using session_operation::Beside;
using session_operation::sim_kernel;

inline const Bytes kClear = {0x14, 0xFF, 0xFF, 0xFF};
inline const Bytes kObdClear = {0x04};
inline const Bytes kWake = {0x10, 0x01};
inline const Bytes kRead = {0x19, 0x02, 0xAF};
inline const Bytes kRoutine = {0x31, 0x01, 0x02, 0x00};
inline const Bytes kQuiet = {0x10, 0x82};
inline const Bytes kKeep = {0x3E, 0x80};
inline constexpr uint32_t kMayClear = ECUIO_OPERATION_MAY_UNLOCK |
                                      ECUIO_OPERATION_MAY_CLEAR |
                                      ECUIO_OPERATION_MAY_CLEAR_CAUSED;
inline constexpr int64_t kMs = engine_talk_test::kMs;

inline std::string rx_text(uint32_t i, uint32_t less = 0)
{
    char t[8];
    std::snprintf(t, sizeof t, "%X", 0x608u + 0x10u * i - less);
    return t;
}

inline conversation_test::Made
made_of(uint32_t n, bool no_reads, const std::string& closing,
        uint32_t settle_ms, const char* functional = nullptr,
        uint32_t hold_ms = 0, const char* more = "")
{
    kernel_test::Kernel k = sim_kernel();
    if (functional != nullptr) {
        k.functional = functional;
    }
    k.plan_extra =
        more + (closing.empty()
                    ? std::string()
                    : R"(, "closing_settle_ms": )" + std::to_string(settle_ms) +
                          R"(, "closing": )" + closing +
                          (hold_ms == 0 ? std::string()
                                        : R"(, "closing_hold_ms": )" +
                                              std::to_string(hold_ms)));
    conversation_test::Made m = session_operation::kernel_made(k);
    m.ecus = R"([{"id": "pcm", "rx": "7E8"})";
    for (uint32_t i = 0; i < n; ++i) {
        m.ecus += R"(, {"id": "m)" + std::to_string(i) + R"(", "rx": ")" +
                  rx_text(i) + R"(", "tx": ")" + rx_text(i, 8) + "\"" +
                  (no_reads ? R"(, "reads": false)" : "") + "}";
    }
    m.ecus += "]";
    return m;
}

inline size_t count_of(const Beside& m, const Bytes& q)
{
    return static_cast<size_t>(std::count(m.heard.begin(), m.heard.end(), q));
}

inline std::string heard_of(const Beside& m)
{
    std::string out;
    for (const Bytes& q : m.heard) {
        out += q == kRead ? 'R' : q == kClear ? 'C' : q == kWake ? 'W' : '?';
    }
    return out;
}

} // namespace session_modules

#endif
