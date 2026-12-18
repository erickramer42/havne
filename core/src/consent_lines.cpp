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
    {ECUIO_CONSENT_LINE_HAVNE_2, kAll, 0, "checked", "",
     "Havne checks each request against the services the plugin declares "
     "and against its own limits."},
    {ECUIO_CONSENT_LINE_WRITE_ON_ASK, 0, 0, "write-on-ask", "",
     "A plugin can't send a write on its own: writing, if the plugin offers "
     "it, asks again at the time."},
    {ECUIO_CONSENT_LINE_HAVNE_3, kAll, 0, "can-lock", "",
     "Some requests can lock a module for a while or for good if they go "
     "wrong. Havne can't tell whether this plugin's content is correct."},
    {ECUIO_CONSENT_LINE_HAVNE_4, kAll, 0, "publisher-answers", "",
     "The publisher below, not the Havne project, answers for what this "
     "plugin contains and what it causes to be sent."},
    {ECUIO_CONSENT_LINE_HAVNE_5, kAll, 0, "this-version", "",
     "Allowing is for this version only. If the plugin changes in any way, "
     "Havne asks again."},
    {ECUIO_CONSENT_LINE_NOT_A_CONFIRMATION, kAll, 0, "not-a-confirmation", "",
     "Consent lets this plugin bind to a session and run its operations. It "
     "is not a confirmation of any write: each write asks again."},
    {ECUIO_CONSENT_LINE_EMISSIONS_READ, kRead, 0, "emissions-read",
     "Emissions law: reading changes nothing.",
     "Reading a calibration changes nothing in the vehicle. Changing it "
     "later may be restricted by emissions law, and this copy is the way "
     "back to the original."},
    {ECUIO_CONSENT_LINE_WARRANTY_READ, kRead, 0, "warranty-read",
     "A read may leave a record in the module.",
     "Some modules record a diagnostic session or a programming-session "
     "entry. A read can leave such a record."},
    {ECUIO_CONSENT_LINE_EMISSIONS, kWrite, 0, "emissions",
     "Emissions rules: a change may break them.",
     "Changing an engine or transmission calibration can take the vehicle "
     "outside the emissions rules it was approved under, and those rules "
     "differ from place to place. Havne can't tell whether a change keeps "
     "the vehicle compliant. The legal consequences of changing a vehicle's "
     "software are yours, not Havne's."},
    {ECUIO_CONSENT_LINE_STABILITY, kWrite, 0, "stability",
     "ABS, traction and stability control may degrade.",
     "The module you write may carry or affect ABS, traction control (TCS) "
     "or stability control, directly or by the torque requests it sends and "
     "answers. A wrong or interrupted write can disable or degrade them "
     "without a warning light. Havne doesn't know which systems this module "
     "touches."},
    {ECUIO_CONSENT_LINE_RESTRAINTS, kWrite, 0, "restraints",
     "Airbags may be left off.",
     "If this module is part of the airbag or restraint system, or "
     "exchanges data with it, a wrong or interrupted write can leave those "
     "systems off. Check the airbag light comes on and goes out at key-on, "
     "and read the airbag module's codes before you drive."},
    {ECUIO_CONSENT_LINE_BRICKED, kWrite, kAction, "bricked", "",
     "A write that fails or is interrupted can leave the module unable to "
     "start, communicate or be recovered. The vehicle may not run, and the "
     "module may need to be removed and repaired or replaced by a "
     "specialist."},
    {ECUIO_CONSENT_LINE_WARRANTY, kWrite, 0, "warranty",
     "The warranty may be void or limited.",
     "Changing a module's software can void or limit a warranty on the "
     "powertrain or other systems, and a manufacturer may refuse a claim for "
     "damage it traces to the change. Many modules keep a record that their "
     "software was written, and writing the original copy back may not "
     "erase that record."},
    {ECUIO_CONSENT_LINE_ENGINE_STATE, kAll, kAction, "engine-state", "",
     "A diagnostic session, and above all the programming session, can stop "
     "the module's normal work: an engine or transmission module may stop "
     "controlling the vehicle until the session ends or the vehicle is "
     "reset. Do this only with the vehicle parked, and never while it is "
     "moving."},
    {ECUIO_CONSENT_LINE_LOCKOUT, kAll, kAction, "lockout", "",
     "The unlock sends a key a plugin computed. A wrong key counts toward a "
     "lockout, and some modules lock for a long time, or for good, after a "
     "few wrong keys. Havne never retries an unlock by itself."},
    {ECUIO_CONSENT_LINE_LOCKOUT_COUNT, 0, kAction, "lockout-count", "",
     "This run will make [K] unlock [Ks], one for each session it reads "
     "or writes in. This module has [N] failed [Ns] on record."},
    {ECUIO_CONSENT_LINE_POWER_READ, 0, kAction, "power-read", "",
     "Keep the vehicle's power steady while Havne reads. A read draws "
     "little, but a power loss mid-read can leave a module in a session it "
     "doesn't leave by itself."},
    {ECUIO_CONSENT_LINE_POWER, 0, kAction, "power", "",
     "Keep the vehicle's power steady for the whole write: a battery charger "
     "or power supply connected and set to its power-supply mode, a charged "
     "laptop or phone, and a cable that can't come loose. A power or "
     "connection loss during a write is the most common way to ruin a "
     "module. Havne reads the battery before it starts and through the "
     "write, and won't start on a reading that is too low, too high or "
     "missing, but it can't hold the power up. Writing a 24 V vehicle isn't "
     "supported."},
    {ECUIO_CONSENT_LINE_NO_UNDO, 0, kAction, "no-undo", "",
     "From the point of no return you can't stop the write safely: stopping "
     "can leave the module unusable, and the only ways forward are finishing "
     "the write or writing it again. The point of no return is the first "
     "erase or download request Havne sends. Before it you can stop at any "
     "time, and nothing is written."},
    {ECUIO_CONSENT_LINE_DRY_RUN_LIMITS, 0, kAction, "dry-run-limits", "",
     "A run on Havne's simulated ECU proves a plan's sequence and Havne's "
     "checks on a made-up module, not on your vehicle. It doesn't prove that "
     "this vehicle takes the image, that the key is right, or that the write "
     "lands."},
    {ECUIO_CONSENT_LINE_RESTORE_LIMITS, 0, kAction, "restore-limits", "",
     "A saved original copy isn't a restore on its own. Putting it back "
     "needs a plugin whose plan fits this module, and a module another tool "
     "has flashed since, or replaced, may not take it. Havne can't check "
     "that this plugin's plan restores this vehicle."},
    {ECUIO_CONSENT_LINE_OWN_RESTORE, 0, kAction, "own-restore", "",
     "A flash writes every sector of the module and Havne keeps no restore "
     "for it. A restore of your own, a copy you made of this module or a "
     "file of your own, is optional."},
    {ECUIO_CONSENT_LINE_RECOVERY, 0, kAction, "recovery", "",
     "The last write to this module stopped before it finished. This write "
     "writes back the file its journal names, or any other flashable file. "
     "Until it finishes, the module may not run and the vehicle may not "
     "start."},
    {ECUIO_CONSENT_LINE_CLOSING_ROUTINE, 0, kAction, "closing-routine", "",
     "This run ends by starting a routine on the module before it leaves "
     "the run's session: the plan's closing step names its number. Havne "
     "can't check what the routine does; the plugin's publisher answers "
     "for it."},
    {ECUIO_CONSENT_LINE_CLEAR_MODULE, 0, kAction, "clear-module", "",
     "This run ends by clearing the module's trouble codes: they and their "
     "freeze frames are gone, and its emissions readiness monitors start "
     "over. The vehicle may fail an inspection until it has been driven "
     "enough for them to complete again."},
    {ECUIO_CONSENT_LINE_CLEAR_EVERY, 0, kAction, "clear-every", "",
     "This run ends by clearing every module's trouble codes: they and their "
     "freeze frames are gone, and the emissions readiness monitors start "
     "over. The vehicle may fail an inspection until it has been driven "
     "enough for them to complete again."},
    {ECUIO_CONSENT_LINE_CLEAR_MODULES, 0, kAction, "clear-modules", "",
     "This run ends by asking each of the vehicle's modules this session "
     "knows, one at a time, to clear its trouble codes, those the run "
     "caused among them: they and their freeze frames are gone, and the "
     "emissions readiness monitors start over. The vehicle may fail an "
     "inspection until it has been driven enough for them to complete "
     "again."},
    {ECUIO_CONSENT_LINE_CLEAR_CAUSED, 0, kAction, "clear-caused", "",
     "Havne reads every module's trouble codes before the run and again "
     "after it, then clears the codes on all of those modules, one at a "
     "time, not only where the run set a code: every stored code and its "
     "freeze frame is gone, those from before the run too, and the "
     "emissions readiness monitors start over. The vehicle may fail an "
     "inspection until it has been driven enough for them to complete "
     "again. The codes the run caused are listed when the run ends, with "
     "any that weren't cleared."},
    {ECUIO_CONSENT_LINE_NO_WAY_BACK, 0, kAction, "no-way-back", "",
     "This plan holds the vehicle's modules in a special session and has "
     "no closing step to bring them back. If a run of it stops early, a "
     "module may stay silent, with warning lamps lit, until the engine is "
     "started."},
    {ECUIO_CONSENT_LINE_MONITORS, 0, kAction, "monitors", "",
     "A write usually resets the vehicle's emissions readiness monitors. The "
     "vehicle may fail an inspection until it has been driven enough for "
     "them to complete again."},
    {ECUIO_CONSENT_LINE_ROAD_USE, 0, 0, "road-use",
     "Road use, insurance and inspection.",
     "A changed calibration may be illegal to drive on public roads, may "
     "need a disclosure to your insurer, and may fail an inspection. This "
     "depends on the vehicle, the change and where you live."},
    {ECUIO_CONSENT_LINE_COPY_DATA, kRead, 0, "copy-data",
     "The copy holds identifying data.",
     "The copy holds the module's identifiers and may hold the vehicle's "
     "identity or security data (a VIN, immobilizer data) that no scrub "
     "removes. Havne never deletes it without asking, but it can still be "
     "lost with the phone, an uninstall or a disk. On Android it is not in "
     "the phone's backup, so export it from Havne to keep it. A shared copy "
     "can identify the vehicle and the owner."},
    {ECUIO_CONSENT_LINE_COPYRIGHT, kRead | kWrite, 0, "copyright",
     "The calibration is someone's software.",
     "A calibration is software the manufacturer or a supplier wrote, and "
     "its license or the law may limit copying, changing or sharing it. What "
     "you do with a copy is your responsibility."},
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
    {ECUIO_CONSENT_LINE_OWN_RISK, kWrite, kAction, "own-risk", "",
     "To the extent the law allows, Havne's authors accept no responsibility "
     "for damage, warranty refusals or legal consequences from this write. "
     "The plugin's publisher answers for what the plugin contains and causes "
     "to be sent; read its terms below. You're responsible for the vehicle "
     "and for the law where you drive it."},
    {ECUIO_CONSENT_LINE_WHAT_RISKS, 0, 0, "what-risks", "What this risks",
     "What this risks: the risks you agreed to when you allowed this "
     "plugin, and the terms this run goes on under. They hold for this run "
     "as they stand."},
    {ECUIO_CONSENT_LINE_OWN_RISK_READ, 0, kAction, "own-risk-read", "",
     "To the extent the law allows, Havne's authors accept no responsibility "
     "for damage, warranty refusals or legal consequences from this read. "
     "The plugin's publisher answers for what the plugin contains and causes "
     "to be sent. You're responsible for the vehicle and for the law where "
     "you drive it."},
};

constexpr uint32_t at(uint32_t confirm)
{
    return 1u << confirm;
}

constexpr uint32_t kDump = at(ECUIO_CONFIRM_DUMP);
constexpr uint32_t kRestores = at(ECUIO_CONFIRM_RESTORE_COPY) |
                               at(ECUIO_CONFIRM_RESTORE_FILE) |
                               at(ECUIO_CONFIRM_RECOVERY);
constexpr uint32_t kWrites = at(ECUIO_CONFIRM_FLASH) | kRestores;
constexpr uint32_t kEvery = at(ECUIO_CONFIRM_UNLOCK) | kDump | kWrites;

struct confirm_row {
    uint32_t id;
    uint32_t at;
    uint32_t needs = 0;
    uint32_t behind = 0;
};

constexpr uint32_t kBehind = kDump | kWrites;

constexpr confirm_row kConfirm[] = {
    {ECUIO_CONSENT_LINE_ENGINE_STATE, kEvery, 0, kBehind},
    {ECUIO_CONSENT_LINE_LOCKOUT, kEvery, 0, kBehind},
    {ECUIO_CONSENT_LINE_LOCKOUT_COUNT, kEvery},
    {ECUIO_CONSENT_LINE_POWER_READ, kDump},
    {ECUIO_CONSENT_LINE_POWER, kWrites},
    {ECUIO_CONSENT_LINE_BRICKED, kWrites, 0, kBehind},
    {ECUIO_CONSENT_LINE_NO_UNDO, kWrites},
    {ECUIO_CONSENT_LINE_RESTORE_LIMITS, kDump | kWrites, 0, kBehind},
    {ECUIO_CONSENT_LINE_OWN_RESTORE, at(ECUIO_CONFIRM_FLASH)},
    {ECUIO_CONSENT_LINE_RECOVERY, at(ECUIO_CONFIRM_RECOVERY)},
    {ECUIO_CONSENT_LINE_CLOSING_ROUTINE, kDump | kWrites,
     ECUIO_CONFIRM_ROUTINE},
    {ECUIO_CONSENT_LINE_CLEAR_MODULE, kDump | kWrites, ECUIO_CONFIRM_CLEAR},
    {ECUIO_CONSENT_LINE_CLEAR_EVERY, kDump | kWrites,
     ECUIO_CONFIRM_CLEAR_EVERY},
    {ECUIO_CONSENT_LINE_CLEAR_MODULES, kDump | kWrites,
     ECUIO_CONFIRM_CLEAR_MODULES},
    {ECUIO_CONSENT_LINE_CLEAR_CAUSED, kDump},
    {ECUIO_CONSENT_LINE_CLEAR_CAUSED, kWrites, ECUIO_CONFIRM_CLEAR_CAUSED},
    {ECUIO_CONSENT_LINE_NO_WAY_BACK, kDump | kWrites,
     ECUIO_CONFIRM_NO_WAY_BACK},
    {ECUIO_CONSENT_LINE_MONITORS, kWrites, 0, kBehind},
    {ECUIO_CONSENT_LINE_EMISSIONS, kWrites, 0, kBehind},
    {ECUIO_CONSENT_LINE_STABILITY, kWrites, 0, kBehind},
    {ECUIO_CONSENT_LINE_RESTRAINTS, kWrites, 0, kBehind},
    {ECUIO_CONSENT_LINE_WARRANTY, kWrites, 0, kBehind},
    {ECUIO_CONSENT_LINE_ROAD_USE,
     at(ECUIO_CONFIRM_FLASH) | at(ECUIO_CONFIRM_RESTORE_FILE) |
         at(ECUIO_CONFIRM_RECOVERY),
     0, kBehind},
    {ECUIO_CONSENT_LINE_WARRANTY_READ, kDump, 0, kBehind},
    {ECUIO_CONSENT_LINE_COPY_DATA, kDump | kRestores, 0, kBehind},
    {ECUIO_CONSENT_LINE_OWN_RISK, kWrites | at(ECUIO_CONFIRM_UNLOCK), 0,
     kBehind},
    {ECUIO_CONSENT_LINE_OWN_RISK_READ, kDump, 0, kBehind},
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

struct confirm_ask {
    uint32_t confirm;
    uint32_t kind;
    bool repeat;
    uint32_t shown;
};

bool shows(const confirm_row& c, const confirm_ask& a)
{
    const line_row& row = row_of(c.id);
    const bool own = c.needs == ECUIO_CONFIRM_ROUTINE ||
                     c.needs == ECUIO_CONFIRM_CLEAR_MODULES ||
                     c.needs == ECUIO_CONFIRM_CLEAR_CAUSED ||
                     c.needs == ECUIO_CONFIRM_NO_WAY_BACK;
    return (c.at & at(a.kind)) != 0 &&
           (!a.repeat || (row.flags & kAction) != 0) &&
           (!own || (a.confirm & c.needs) != 0) &&
           (c.needs == 0 || own || c.needs == a.shown);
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
    const uint32_t modules = clear & ECUIO_CONFIRM_CLEAR_MODULES;
    const uint32_t one = clear & ~ECUIO_CONFIRM_CLEAR_MODULES;
    const confirm_ask ask{confirm, kind, repeat,
                          (one & ECUIO_CONFIRM_CLEAR_EVERY) != 0
                              ? ECUIO_CONFIRM_CLEAR_EVERY
                          : modules != 0 ? 0u
                                         : one};
    uint32_t seen = 0;
    for (const bool behind : {false, true}) {
        bool header = !behind;
        for (const confirm_row& c : kConfirm) {
            if (!shows(c, ask) || ((c.behind & at(kind)) != 0) != behind) {
                continue;
            }
            if (!header) {
                header = true;
                if (seen++ == index) {
                    put(row_of(ECUIO_CONSENT_LINE_WHAT_RISKS), out);
                    return ECUIO_OK;
                }
            }
            if (seen++ == index) {
                put(row_of(c.id), out);
                out->flags |= behind ? ECUIO_CONSENT_LINE_BEHIND : 0u;
                return ECUIO_OK;
            }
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
