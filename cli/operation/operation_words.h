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
        "none",      "checking",  "preconditions", "unlocking", "reading",
        "comparing", "saving",    "leaving",       "done",      "erasing",
        "writing",   "verifying", "ignition_off"};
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
                                        "recovered",
                                        "identity_unmatched",
                                        "outside_plan"};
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
    {ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION, "copy_other_version"},
    {ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, "ident_unchecked"},
    {ECUIO_OPERATION_CHECK_IDENT_MATCHED, "ident_matched"},
    {ECUIO_OPERATION_CHECK_OWN_RESTORE, "own_restore"},
    {ECUIO_OPERATION_CHECK_CODES_CAUSED, "codes_caused"},
    {ECUIO_OPERATION_CHECK_CODES_LEFT, "codes_left"},
    {ECUIO_OPERATION_CHECK_CODES_UNREAD, "codes_unread"},
    {ECUIO_OPERATION_CHECK_NOT_RESTARTED, "not_restarted"},
    {ECUIO_OPERATION_CHECK_NOT_PARKED, "not_parked"},
    {ECUIO_OPERATION_CHECK_MOVING, "moving"},
    {ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT, "no_battery_support"},
    {ECUIO_OPERATION_CHECK_READ_BACK, "read_back"},
    {ECUIO_OPERATION_CHECK_ERASED, "erased"},
    {ECUIO_OPERATION_CHECK_WROTE, "wrote"},
    {ECUIO_OPERATION_CHECK_PAST_FLOOR, "past_floor"},
    {ECUIO_OPERATION_CHECK_ENGINE_UNCONFIRMED, "engine_unconfirmed"},
};

constexpr bool dump_bit_is_phase(uint32_t bit)
{
    return bit == ECUIO_OPERATION_CHECK_ERASED ||
           bit == ECUIO_OPERATION_CHECK_WROTE ||
           bit == ECUIO_OPERATION_CHECK_PAST_FLOOR;
}

constexpr char kIgnitionOffWords[] =
    "turn the ignition off now: the codes are cleared once the module stops "
    "answering; Ctrl+C here asks to stop without that clear, and the next "
    "line says whether it stopped; waiting quietly until then";

constexpr char kRunStartWords[] =
    "this takes a while: keep this window and the link to the car open until "
    "it ends; Ctrl+C stops the run until the module's erase begins, and a "
    "line here says when it does";

constexpr char kNoInterruptWords[] =
    "the erase begins: don't interrupt from here; keep this window and the "
    "link to the car open until the run ends";

constexpr char kIgnitionOffStopWords[] =
    "stopping at the ignition-off question: the write is whole and "
    "journaled, and the plan's clear of trouble codes isn't sent";

constexpr char kIgnitionOffStopUnwrittenWords[] =
    "stopping at the ignition-off question: nothing was written, and the "
    "plan's clear of trouble codes isn't sent";

constexpr char kIgnitionOffHeldUnwrittenWords[] =
    "nothing was written, but the ignition-off question can't be stopped "
    "here: turn the ignition off to send the plan's clear of trouble codes, "
    "or close this window to leave the codes as they are";

constexpr char kIgnitionOffStopReadWords[] =
    "stopping at the ignition-off question: a read writes nothing, and the "
    "module's session is left without the plan's clear of trouble codes";

constexpr char kIgnitionOffHeldReadWords[] =
    "a read writes nothing, but the ignition-off question can't be stopped "
    "here: turn the ignition off to send the plan's clear of trouble codes, "
    "or close this window to leave the codes as they are";

constexpr char kIgnitionOffHeldWords[] =
    "the write is whole and journaled, but the ignition-off question can't "
    "be stopped here: turn the ignition off to send the plan's clear of "
    "trouble codes, or close this window to leave the codes as they are";

constexpr char kPastFloorWords[] =
    "past the point of no return: the write runs to its end; recover the "
    "module if it fails";

constexpr char kEndHoldTitle[] = "Havne";

constexpr char kEndHoldWords[] =
    "Havne is writing to a module. Stopping now would leave it half written.";

inline bool write_past_floor(const ecuio_operation_state_t& s)
{
    return (s.checks &
            (ECUIO_OPERATION_CHECK_PAST_FLOOR | ECUIO_OPERATION_CHECK_ERASED |
             ECUIO_OPERATION_CHECK_WROTE)) != 0;
}

inline std::string dump_volts(uint32_t mv)
{
    char t[16];
    std::snprintf(t, sizeof t, "%u.%u", mv / 1000u, (mv % 1000u) / 100u);
    return t;
}

inline std::string dump_warning_words(uint32_t bit,
                                      const ecuio_operation_state_t& s,
                                      uint8_t dfi = 0, bool write = false)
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
        return "this computer may sleep during the run: keep it awake";
    case ECUIO_OPERATION_CHECK_ON_BATTERY:
        return "this computer is on battery: keep it on mains power";
    case ECUIO_OPERATION_CHECK_DFI_CLAIMED: {
        char t[128];
        std::snprintf(t, sizeof t,
                      write ? "the image is sent packed as the plugin states "
                              "(dfi %02X); Havne can't check it"
                            : "the helper is sent in the data format the "
                              "plugin states (dfi %02X); Havne cannot check "
                              "its contents",
                      static_cast<unsigned>(dfi));
        return t;
    }
    case ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION:
        return "the copy was made by another version of the plugin: check "
               "that its plan still fits";
    case ECUIO_OPERATION_CHECK_IDENT_UNCHECKED:
        return "Havne couldn't check that this image belongs to this module";
    case ECUIO_OPERATION_CHECK_IDENT_MATCHED:
        return "the module's identification matches the image's";
    case ECUIO_OPERATION_CHECK_OWN_RESTORE:
        return "you hold your own restore: every sector is written";
    case ECUIO_OPERATION_CHECK_CODES_CAUSED:
        return "the run set new trouble codes: the end names them";
    case ECUIO_OPERATION_CHECK_CODES_LEFT:
        return "a trouble code the run set is still stored: clear it, or "
               "turn the ignition off and on and read the codes again";
    case ECUIO_OPERATION_CHECK_CODES_UNREAD:
        return "a module's codes couldn't be read after the run";
    case ECUIO_OPERATION_CHECK_NOT_RESTARTED:
        return "the module didn't restart after its closing routine: turn "
               "the ignition off and on, then read the codes";
    case ECUIO_OPERATION_CHECK_NOT_PARKED:
        return "the vehicle was not said to be parked: park it, ignition on, "
               "engine off by the key";
    case ECUIO_OPERATION_CHECK_MOVING:
        return "the vehicle is moving (" + std::to_string(s.kmh) + " km/h)" +
               (write ? "" : ": a dump belongs on a parked vehicle");
    case ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT:
        return "no battery support was confirmed: connect a charger in its "
               "power-supply mode";
    case ECUIO_OPERATION_CHECK_ERASED:
        return "a sector was erased";
    case ECUIO_OPERATION_CHECK_WROTE:
        return "the image was written";
    case ECUIO_OPERATION_CHECK_PAST_FLOOR:
        return "the first erase has gone: the write runs to its end";
    case ECUIO_OPERATION_CHECK_READ_BACK:
        return "every byte written was read back and equals the image";
    case ECUIO_OPERATION_CHECK_ENGINE_UNCONFIRMED:
        return "engine-off not confirmed: no engine module answered";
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

inline const char* recovery_state_word(uint32_t state)
{
    static const char* const words[] = {"none", "needed", "unreadable",
                                        "recovered"};
    return state < sizeof words / sizeof words[0] ? words[state] : "unknown";
}

inline bool recovery_holds(uint32_t state)
{
    return state == ECUIO_RECOVERY_NEEDED || state == ECUIO_RECOVERY_UNREADABLE;
}

struct RecoveryFlag {
    uint32_t bit;
    const char* word;
};

constexpr RecoveryFlag kRecoveryFlags[] = {
    {ECUIO_RECOVERY_NOTHING_ERASED, "nothing_erased"},
    {ECUIO_RECOVERY_RESTORE, "restore"},
    {ECUIO_RECOVERY_RESTORE_RAW, "restore_raw"},
    {ECUIO_RECOVERY_OWN_RESTORE, "own_restore"},
    {ECUIO_RECOVERY_FILE_AT_HAND, "file_at_hand"},
    {ECUIO_RECOVERY_SAME_CAR, "same_car"},
};

enum class WriteKind { flash, restore, restore_raw, recover, flash_file };

inline const char* write_kind_word(WriteKind k)
{
    switch (k) {
    case WriteKind::flash:
        return "flash";
    case WriteKind::flash_file:
        return "flash_file";
    case WriteKind::restore:
        return "restore";
    case WriteKind::restore_raw:
        return "restore_raw";
    default:
        return "recover";
    }
}

inline bool write_ended_whole(WriteKind k, uint32_t end)
{
    return end == ECUIO_OPERATION_END_RECOVERED ||
           (k != WriteKind::recover && end == ECUIO_OPERATION_END_WRITTEN);
}

inline std::string write_whole_words(uint32_t end, uint32_t checks)
{
    if (end != ECUIO_OPERATION_END_WRITTEN &&
        end != ECUIO_OPERATION_END_RECOVERED) {
        return {};
    }
    return std::string(end == ECUIO_OPERATION_END_RECOVERED ? "recovered"
                                                            : "written") +
           ((checks & ECUIO_OPERATION_CHECK_READ_BACK) != 0
                ? ": every sector written and the module's check passed"
                : ": every sector written; the image wasn't read back");
}

} // namespace cli

#endif // HAVNE_CLI_OPERATION_WORDS_H
