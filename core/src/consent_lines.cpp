#include "ecuio/plugin.h"

#include "consent_set.h"
#include "error_detail.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

namespace {

constexpr uint32_t kConv = ECUIO_CONSENT_SET_CONVERSATION;
constexpr uint32_t kRead = ECUIO_CONSENT_SET_READ;
constexpr uint32_t kWrite = ECUIO_CONSENT_SET_WRITE;
constexpr uint32_t kAll = kConv | kRead | kWrite;
constexpr uint32_t kAction = ECUIO_CONSENT_LINE_ACTION;

struct line_row {
    uint32_t id;
    uint32_t sets;
    uint32_t flags;
    const char* key;
    const char* heading;
    const char* text;
};

constexpr line_row kLines[] = {
    {ECUIO_CONSENT_LINE_HAVNE_1, kAll, 0, "asks", "",
     "{name} {version} asks to send requests to your car's modules, beyond "
     "the reads Havne makes on its own."},
    {ECUIO_CONSENT_LINE_BLURB_PLUGIN, kAll, 0, "blurb-plugin", "",
     "Havne checks each request against the plugin's declared services and "
     "its own limits, but can't tell whether the plugin is correct. Its "
     "publisher, not Havne, answers for it; you use it at your own risk."},
    {ECUIO_CONSENT_LINE_WRITE_ON_ASK, 0, 0, "write-on-ask", "",
     "A plugin can't send a write on its own: writing, if the plugin offers "
     "it, asks again at the time."},
    {ECUIO_CONSENT_LINE_HAVNE_5, kAll, 0, "this-version", "",
     "Allowing is for this version only. If the plugin changes in any way, "
     "Havne asks again."},
    {ECUIO_CONSENT_LINE_NOT_A_CONFIRMATION, kAll, 0, "not-a-confirmation", "",
     "Consent lets this plugin bind to a session and run its operations. It "
     "is not a confirmation of any write: each write asks again."},
    {ECUIO_CONSENT_LINE_ENGINE_STATE, 0, kAction, "engine-state", "",
     "Park the vehicle, engine off, ignition on: the module may stop its "
     "normal work until the run ends."},
    {ECUIO_CONSENT_LINE_LOCKOUT, 0, kAction, "lockout", "",
     "A wrong key counts toward a lockout, and some modules lock for good. "
     "Havne never retries an unlock by itself."},
    {ECUIO_CONSENT_LINE_LOCKOUT_COUNT, 0, kAction, "lockout-count", "",
     "This run will make [K] unlock [Ks], one for each session it reads "
     "or writes in. This module has [N] failed [Ns] on record."},
    {ECUIO_CONSENT_LINE_POWER_READ, 0, kAction, "power-read", "",
     "Keep the vehicle's power steady while Havne reads."},
    {ECUIO_CONSENT_LINE_POWER, 0, kAction, "power", "",
     "Connect a battery charger or power supply in its power-supply mode, "
     "and a cable that can't come loose. Havne won't start on a battery "
     "reading that is too low, too high or missing. 24 V vehicles aren't "
     "supported."},
    {ECUIO_CONSENT_LINE_NO_UNDO, 0, kAction, "no-undo", "",
     "Cancel is safe until the first erase. After it, let the write finish: "
     "stopping can leave the module unusable."},
    {ECUIO_CONSENT_LINE_DRY_RUN_LIMITS, 0, kAction, "dry-run-limits", "",
     "A run on Havne's simulated ECU proves a plan's sequence and Havne's "
     "checks on a made-up module, not on your vehicle. It doesn't prove that "
     "this vehicle takes the image, that the key is right, or that the write "
     "lands."},
    {ECUIO_CONSENT_LINE_OWN_RESTORE, 0, kAction, "own-restore", "",
     "Havne keeps no restore of a flash. A copy of your own is optional."},
    {ECUIO_CONSENT_LINE_OWN_FILE, 0, kAction, "own-file", "",
     "The image is your own file, not one the plugin ships or a copy Havne "
     "read. Havne checks that it fits the plan's ranges and that this "
     "module's hardware is one the plan lists, not what the file holds."},
    {ECUIO_CONSENT_LINE_RECOVERY, 0, kAction, "recovery", "",
     "The last write to this module didn't finish. Until this one does, the "
     "vehicle may not start."},
    {ECUIO_CONSENT_LINE_CLOSING_ROUTINE, 0, kAction, "closing-routine", "",
     "This run ends by starting a routine the plan names; Havne can't check "
     "what it does."},
    {ECUIO_CONSENT_LINE_NO_WAY_BACK, 0, kAction, "no-way-back", "",
     "This plan holds the vehicle's modules in a special session and has "
     "no closing step to bring them back. If a run of it stops early, a "
     "module may stay silent, with warning lamps lit, until the engine is "
     "started."},
    {ECUIO_CONSENT_LINE_BLURB_READ, 0, 0, "blurb-read", "",
     "Copying a module is at your own risk. The copy can hold the VIN and "
     "immobilizer data: keep it private."},
    {ECUIO_CONSENT_LINE_BLURB_WRITE, 0, 0, "blurb-write", "",
     "Writing a module is at your own risk. A failed write can leave the "
     "vehicle unable to run, and a changed calibration can affect "
     "emissions, warranty and safety systems. Check the warning lights at "
     "key-on before you drive."},
    {ECUIO_CONSENT_LINE_TITLE_CONVERSATION, 0, 0, "title-conversation", "",
     "Allow this plugin to talk to your car?"},
    {ECUIO_CONSENT_LINE_TITLE_READ, 0, 0, "title-read", "",
     "Allow this plugin to unlock and read your car's modules?"},
    {ECUIO_CONSENT_LINE_TITLE_WRITE, 0, 0, "title-write", "",
     "Allow this plugin to unlock and write to your car's modules?"},
    {ECUIO_CONSENT_LINE_ALLOW_CONVERSATION, 0, 0, "allow-conversation", "",
     "Allow {name} {version} to talk to your car's modules."},
    {ECUIO_CONSENT_LINE_ALLOW_READ, 0, 0, "allow-read", "",
     "Allow {name} {version} to unlock and read your car's modules."},
    {ECUIO_CONSENT_LINE_ALLOW_WRITE, 0, 0, "allow-write", "",
     "Allow {name} {version} to unlock and write to your car's modules."},
    {ECUIO_CONSENT_LINE_AGAIN_TEXT, 0, 0, "again-text", "",
     "Havne's consent text changed since this plugin was allowed."},
    {ECUIO_CONSENT_LINE_AGAIN_TALKS, 0, 0, "again-talks", "",
     "This plugin now talks to your car's modules."},
    {ECUIO_CONSENT_LINE_AGAIN_READS, 0, 0, "again-reads", "",
     "This plugin now reads your car's modules."},
    {ECUIO_CONSENT_LINE_AGAIN_WRITES, 0, 0, "again-writes", "",
     "This plugin now writes to your car's modules."},
};

constexpr uint32_t at(uint32_t confirm)
{
    return 1u << confirm;
}

constexpr uint32_t kDump = at(ECUIO_CONFIRM_DUMP);
constexpr uint32_t kUnlock = at(ECUIO_CONFIRM_UNLOCK);
constexpr uint32_t kWrites =
    at(ECUIO_CONFIRM_FLASH) | at(ECUIO_CONFIRM_RESTORE_COPY) |
    at(ECUIO_CONFIRM_RESTORE_FILE) | at(ECUIO_CONFIRM_RECOVERY);

struct confirm_row {
    uint32_t id;
    uint32_t at;
    uint32_t needs = 0;
};

constexpr confirm_row kConfirm[] = {
    {ECUIO_CONSENT_LINE_ENGINE_STATE, kUnlock | kDump},
    {ECUIO_CONSENT_LINE_LOCKOUT, kUnlock},
    {ECUIO_CONSENT_LINE_LOCKOUT_COUNT, kUnlock | kDump | kWrites},
    {ECUIO_CONSENT_LINE_POWER_READ, kDump},
    {ECUIO_CONSENT_LINE_POWER, kWrites},
    {ECUIO_CONSENT_LINE_NO_UNDO, kWrites},
    {ECUIO_CONSENT_LINE_OWN_RESTORE, at(ECUIO_CONFIRM_FLASH)},
    {ECUIO_CONSENT_LINE_OWN_FILE, at(ECUIO_CONFIRM_RESTORE_FILE)},
    {ECUIO_CONSENT_LINE_RECOVERY, at(ECUIO_CONFIRM_RECOVERY)},
    {ECUIO_CONSENT_LINE_CLOSING_ROUTINE, kDump | kWrites,
     ECUIO_CONFIRM_ROUTINE},
    {ECUIO_CONSENT_LINE_NO_WAY_BACK, kDump | kWrites,
     ECUIO_CONFIRM_NO_WAY_BACK},
    {ECUIO_CONSENT_LINE_BLURB_READ, kDump},
    {ECUIO_CONSENT_LINE_BLURB_WRITE, kWrites},
};

const line_row* find_row(uint32_t id)
{
    for (const line_row& row : kLines) {
        if (row.id == id) {
            return &row;
        }
    }
    return nullptr;
}

const line_row& row_of(uint32_t id)
{
    const line_row* row = find_row(id);
    return row != nullptr ? *row : kLines[0];
}

void put(const line_row& row, ecuio_consent_line_t* out)
{
    ecuio_consent_line_t l{};
    l.struct_size = sizeof l;
    l.id = row.id;
    l.flags = row.flags;
    l.key = row.key;
    l.text = row.text;
    l.heading = row.heading;
    *out = l;
}

bool shows(const confirm_row& c, uint32_t confirm, uint32_t kind, bool repeat)
{
    return (c.at & at(kind)) != 0 &&
           (!repeat || (row_of(c.id).flags & kAction) != 0) &&
           (c.needs == 0 || (confirm & c.needs) != 0);
}

struct fill_values {
    const char* name;
    const char* version;
    char attempts[11];
    char failed[11];
    const char* attempts_noun;
    const char* failed_noun;
};

void decimal(uint32_t v, char (&out)[11])
{
    char digits[10];
    size_t n = 0;
    do {
        digits[n++] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v != 0);
    for (size_t i = 0; i < n; ++i) {
        out[i] = digits[n - 1 - i];
    }
    out[n] = '\0';
}

template <class Emit>
void each_piece(const char* text, const fill_values& v, Emit emit)
{
    const std::pair<const char*, const char*> fields[] = {
        {"{name}", v.name}, {"{version}", v.version},  {"[K]", v.attempts},
        {"[N]", v.failed},  {"[Ks]", v.attempts_noun}, {"[Ns]", v.failed_noun}};
    while (*text != '\0') {
        bool filled = false;
        for (const auto& [field, value] : fields) {
            const size_t n = std::strlen(field);
            if (std::strncmp(text, field, n) == 0) {
                emit(value, std::strlen(value));
                text += n;
                filled = true;
                break;
            }
        }
        if (!filled) {
            emit(text, 1);
            ++text;
        }
    }
}

} // namespace

extern "C" {

ecuio_status_t ecuio_consent_line(uint32_t set, uint32_t index,
                                  ecuio_consent_line_t* out)
{
    if (out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (set == 0 || (set & ~kAll) != 0 ||
        out->struct_size < sizeof(ecuio_consent_line_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    uint32_t seen = 0;
    for (const line_row& row : kLines) {
        if ((row.sets & set) != 0 && seen++ == index) {
            put(row, out);
            return ECUIO_OK;
        }
    }
    return ECUIO_ERR_INVALID_ARGUMENT;
}

ecuio_status_t ecuio_consent_line_of(uint32_t id, ecuio_consent_line_t* out)
{
    if (out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const line_row* row = find_row(id);
    if (row == nullptr || out->struct_size < sizeof(ecuio_consent_line_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    put(*row, out);
    return ECUIO_OK;
}

ecuio_status_t ecuio_consent_again(const ecuio_consent_record_t* record,
                                   uint32_t set, uint32_t* out)
{
    if (record == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (record->struct_size < sizeof(ecuio_consent_record_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const uint32_t missing = set & ~record->set;
    *out = record->text_version == 0 ? ECUIO_CONSENT_LINE_AGAIN_TEXT
           : (missing & kWrite) != 0 ? ECUIO_CONSENT_LINE_AGAIN_WRITES
           : (missing & kRead) != 0  ? ECUIO_CONSENT_LINE_AGAIN_READS
           : (missing & kConv) != 0  ? ECUIO_CONSENT_LINE_AGAIN_TALKS
           : record->text_version < ECUIO_CONSENT_TEXT_VERSION
               ? ECUIO_CONSENT_LINE_AGAIN_TEXT
               : 0u;
    return ECUIO_OK;
}

ecuio_status_t ecuio_consent_title(uint32_t set, uint32_t part,
                                   ecuio_consent_line_t* out)
{
    if (out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (set == 0 || (set & ~kAll) != 0 ||
        (part != ECUIO_CONSENT_PART_TITLE &&
         part != ECUIO_CONSENT_PART_ALLOW) ||
        out->struct_size < sizeof(ecuio_consent_line_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const uint32_t widest = (set & kWrite) != 0  ? 2
                            : (set & kRead) != 0 ? 1
                                                 : 0;
    const uint32_t first = part == ECUIO_CONSENT_PART_TITLE
                               ? ECUIO_CONSENT_LINE_TITLE_CONVERSATION
                               : ECUIO_CONSENT_LINE_ALLOW_CONVERSATION;
    put(row_of(first + widest), out);
    return ECUIO_OK;
}

ecuio_status_t ecuio_confirm_line(uint32_t confirm, uint32_t index,
                                  ecuio_consent_line_t* out)
{
    if (out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const uint32_t clear =
        confirm & (ECUIO_CONFIRM_CLEAR | ECUIO_CONFIRM_CLEAR_EVERY |
                   ECUIO_CONFIRM_CLEAR_MODULES);
    const uint32_t routine =
        confirm & (ECUIO_CONFIRM_ROUTINE | ECUIO_CONFIRM_CLEAR_CAUSED |
                   ECUIO_CONFIRM_NO_WAY_BACK);
    const uint32_t kind = confirm & ~(ECUIO_CONFIRM_REPEAT | clear | routine);
    const bool repeat = (confirm & ECUIO_CONFIRM_REPEAT) != 0;
    if (kind < ECUIO_CONFIRM_UNLOCK || kind > ECUIO_CONFIRM_RECOVERY ||
        (repeat && kind != ECUIO_CONFIRM_FLASH) ||
        ((clear | routine) != 0 && kind == ECUIO_CONFIRM_UNLOCK) ||
        out->struct_size < sizeof(ecuio_consent_line_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    uint32_t seen = 0;
    for (const confirm_row& c : kConfirm) {
        if (shows(c, confirm, kind, repeat) && seen++ == index) {
            put(row_of(c.id), out);
            return ECUIO_OK;
        }
    }
    return ECUIO_ERR_INVALID_ARGUMENT;
}

ecuio_status_t ecuio_plugin_consent_set(const ecuio_plugin_t* plugin,
                                        uint32_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    ecuio_plugin_info_t info{};
    info.struct_size = sizeof info;
    const ecuio_status_t s = ecuio_plugin_info(plugin, &info);
    if (s != ECUIO_OK) {
        return s;
    }
    uint32_t count = 0;
    const ecuio_status_t counted = ecuio_plugin_operation_count(plugin, &count);
    if (counted != ECUIO_OK) {
        return counted;
    }
    uint32_t set =
        (info.tiers & ECUIO_PLUGIN_TIER_CONVERSATION) != 0 ? kConv : 0;
    for (uint32_t i = 0; i < count; ++i) {
        ecuio_plugin_operation_t op{};
        op.struct_size = sizeof op;
        const ecuio_status_t got = ecuio_plugin_operation(plugin, i, &op);
        if (got != ECUIO_OK) {
            return got;
        }
        const uint32_t bit = ecuio_consent::set_of_class(op.op_class);
        if (bit == 0) {
            ecuio_detail_set("plan %s is of a class this Havne has no consent "
                             "lines for",
                             op.id);
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
        set |= bit;
    }
    *out = set;
    return ECUIO_OK;
}

ecuio_status_t ecuio_consent_fill(const char* text, const char* name,
                                  const char* version, uint32_t attempts,
                                  uint32_t failed, char* buf, size_t cap,
                                  size_t* length)
{
    if (text == nullptr || length == nullptr || (buf == nullptr && cap > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    fill_values v{name != nullptr ? name : "",
                  version != nullptr ? version : "",
                  {},
                  {},
                  attempts == 1 ? "attempt" : "attempts",
                  failed == 1 ? "attempt" : "attempts"};
    decimal(attempts, v.attempts);
    decimal(failed, v.failed);
    size_t n = 0;
    each_piece(text, v, [&n](const char*, size_t len) { n += len; });
    *length = n;
    if (buf == nullptr) {
        return ECUIO_OK;
    }
    if (cap <= n) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    size_t at = 0;
    each_piece(text, v, [buf, &at](const char* piece, size_t len) {
        std::memcpy(buf + at, piece, len);
        at += len;
    });
    buf[at] = '\0';
    return ECUIO_OK;
}

} // extern "C"
