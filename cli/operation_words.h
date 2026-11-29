#ifndef HAVNE_CLI_OPERATION_WORDS_H
#define HAVNE_CLI_OPERATION_WORDS_H

#include "ecuio/operation.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace cli {

inline const char* dump_phase_word(uint32_t phase)
{
    static const char* const words[] = {
        "none",    "checking",  "preconditions", "unlocking",
        "reading", "comparing", "saving",        "leaving",
        "done",    "erasing",   "writing",       "verifying"};
    return phase < sizeof words / sizeof words[0] ? words[phase] : "unknown";
}

inline const char* dump_end_word(uint32_t end)
{
    static const char* const words[] = {"none",
                                        "saved",
                                        "canceled",
                                        "refused",
                                        "no_answer",
                                        "differ",
                                        "identity_changed",
                                        "unlock_refused",
                                        "session_lost",
                                        "link_lost",
                                        "file",
                                        "bad_reply",
                                        "engine_running",
                                        "moving",
                                        "voltage_low",
                                        "voltage_high",
                                        "written",
                                        "check_failed",
                                        "recovery_needed",
                                        "recovered"};
    return end < sizeof words / sizeof words[0] ? words[end] : "unknown";
}

struct DumpWarning {
    uint32_t bit;
    const char* word;
};

constexpr DumpWarning kDumpWarnings[] = {
    {ECUIO_OPERATION_CHECK_VOLTS_LOW, "volts_low"},
    {ECUIO_OPERATION_CHECK_VOLTS_HIGH, "volts_high"},
    {ECUIO_OPERATION_CHECK_VOLTS_SAG, "volts_sag"},
    {ECUIO_OPERATION_CHECK_IDENT_UNREAD, "ident_unread"},
    {ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE, "not_held_awake"},
    {ECUIO_OPERATION_CHECK_ON_BATTERY, "on_battery"},
    {ECUIO_OPERATION_CHECK_DFI_CLAIMED, "dfi_claimed"},
};

inline std::string dump_volts(uint32_t mv)
{
    char t[16];
    std::snprintf(t, sizeof t, "%u.%u", mv / 1000u, (mv % 1000u) / 100u);
    return t;
}

inline std::string dump_warning_words(uint32_t bit,
                                      const ecuio_operation_state_t& s,
                                      uint8_t dfi = 0)
{
    const bool read = (s.checks & ECUIO_OPERATION_CHECK_VOLTS) != 0;
    switch (bit) {
    case ECUIO_OPERATION_CHECK_VOLTS_LOW:
        return read ? "the battery is at " + dump_volts(s.volts_mv) +
                          " V: keep a charger on"
                    : "the battery is low: keep a charger on";
    case ECUIO_OPERATION_CHECK_VOLTS_HIGH:
        return read ? "the supply is at " + dump_volts(s.volts_mv) +
                          " V: check the charger"
                    : "the supply is high: check the charger";
    case ECUIO_OPERATION_CHECK_VOLTS_SAG:
        return read ? "the battery is at " + dump_volts(s.volts_min_mv) +
                          " V: the car may not start"
                    : "the battery sagged: the car may not start";
    case ECUIO_OPERATION_CHECK_IDENT_UNREAD:
        return "an identifier went unanswered after the module's session "
               "was left";
    case ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE:
        return "this computer may sleep during the read: keep it awake";
    case ECUIO_OPERATION_CHECK_ON_BATTERY:
        return "this computer is on battery: keep it on mains power";
    case ECUIO_OPERATION_CHECK_DFI_CLAIMED: {
        char t[128];
        std::snprintf(t, sizeof t,
                      "the helper is sent in the data format the plugin "
                      "states (dfi %02X); Havne cannot check its contents",
                      static_cast<unsigned>(dfi));
        return t;
    }
    default:
        return "";
    }
}

inline const char* dump_end_note(const ecuio_operation_state_t& s)
{
    if (s.end == ECUIO_OPERATION_END_FILE &&
        std::strstr(s.words, "exists already") != nullptr) {
        return "a different file already holds this name; nothing was "
               "replaced";
    }
    return nullptr;
}

} // namespace cli

#endif // HAVNE_CLI_OPERATION_WORDS_H
