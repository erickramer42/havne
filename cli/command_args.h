#ifndef HAVNE_CLI_COMMAND_ARGS_H
#define HAVNE_CLI_COMMAND_ARGS_H

#include "commands.h"
#include "common.h"
#include "session_lines.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <thread>

namespace cmd {

constexpr uint64_t kMaxTimeoutS = 3600;

inline int refused_usage(const char* why)
{
    std::fprintf(stderr, "havne-cli: %s\n", why);
    usage(stderr);
    return kExitUsage;
}

inline int unexpected_word(const char* word)
{
    std::fprintf(stderr, "havne-cli: unexpected '%s'\n", word);
    usage(stderr);
    return kExitUsage;
}

inline int refused_value(const char* rule, const char* value)
{
    std::fprintf(stderr, "havne-cli: %s, not '%s'\n", rule, value);
    return kExitUsage;
}

inline bool parse_ecu(const char* value, uint32_t& ecu)
{
    if (parse_hex(value, 0x1FFFFFFF, ecu)) {
        return true;
    }
    refused_value("--ecu takes a CAN ID in hex", value);
    return false;
}

inline bool parse_timeout(const char* value, uint64_t& seconds)
{
    uint64_t s = 0;
    if (parse_count(value, s) && s <= kMaxTimeoutS) {
        seconds = s;
        return true;
    }
    refused_value("--timeout takes seconds (1 to 3600)", value);
    return false;
}

inline void say_no_module(uint32_t ecu)
{
    std::fprintf(stderr, "havne-cli: no module answers at 0x%X\n",
                 static_cast<unsigned>(ecu));
}

inline bool module_channel(const ecuio_session_info_t& info, uint32_t ecu,
                           uint32_t& channel)
{
    for (uint32_t c = 0; c < module_count(info); ++c) {
        if (info.rx_ids[c] == ecu) {
            channel = c;
            return true;
        }
    }
    say_no_module(ecu);
    return false;
}

inline bool wait_until(std::chrono::steady_clock::time_point deadline,
                       std::chrono::milliseconds every,
                       const std::function<bool()>& done)
{
    while (!done()) {
        if (g_interrupted.load() ||
            std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(every);
    }
    return true;
}
}

#endif
