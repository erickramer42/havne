#include "operation_identity.h"

#include "operation_journal.h"
#include "request/request_engine_ident.h"
#include "session.h"

#include <cstdio>
#include <cstring>
#include <mutex>

namespace ecuio_operation {

namespace {

bool record_vin(const char* text)
{
    size_t n = 0;
    for (; text[n] != '\0'; ++n) {
        const char c = text[n];
        const bool ok =
            (c >= '0' && c <= '9') ||
            (c >= 'A' && c <= 'Z' && c != 'I' && c != 'O' && c != 'Q');
        if (!ok) {
            return false;
        }
    }
    return n == 17;
}

const char* role_word(uint32_t role)
{
    return role == ECUIO_DUMP_ROLE_SOFTWARE ? "software"
           : role == ECUIO_DUMP_ROLE_BASE   ? "base"
                                            : "hardware";
}

bool asked_of(const ident& d, bool boot_only)
{
    return !d.values.empty() && (!boot_only || d.boot);
}

void asked_roles(const plan& p, bool boot_only, char* out, size_t cap)
{
    const char* words[3] = {};
    size_t n = 0;
    for (const uint32_t role :
         {uint32_t{ECUIO_DUMP_ROLE_HARDWARE},
          uint32_t{ECUIO_DUMP_ROLE_SOFTWARE}, uint32_t{ECUIO_DUMP_ROLE_BASE}}) {
        for (const ident& d : p.idents) {
            if (asked_of(d, boot_only) &&
                role_word(d.role) == role_word(role)) {
                words[n++] = role_word(role);
                break;
            }
        }
    }
    std::snprintf(out, cap, "%s%s%s%s%s", n > 0 ? words[0] : "",
                  n > 2   ? ", "
                  : n > 1 ? " or "
                          : "",
                  n > 1 ? words[1] : "", n > 2 ? " or " : "",
                  n > 2 ? words[2] : "");
}

bool never_binds(uint32_t did)
{
    return did == 0xF190 || did == 0xF18C;
}

bool map_binds(const plan& p, uint32_t did)
{
    return did == p.memory.did && !never_binds(did);
}

bool binds_by_map(const plan& p)
{
    for (const ident& d : p.idents) {
        if (!d.values.empty() && map_binds(p, d.did)) {
            return true;
        }
    }
    return false;
}

} // namespace

car_vin car_vin_of(const ecuio_session* s)
{
    car_vin out;
    char text[ECUIO_VIN_TEXT_LEN] = "";
    {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        out.state = car_vin_held(s, text, sizeof text);
    }
    if (out.state == vin_state::in) {
        out.text = text;
    }
    return out;
}

vin_state car_vin_held(const ecuio_session* s, char* out, size_t cap)
{
    bool asked = false;
    bool refused = true;
    for (uint32_t k = 0; k < s->support_count; ++k) {
        const ecuio_channel_identity_t& id = s->identity[k];
        const ecuio_ident_vin v = ecuio_identity_vin_of(id);
        if (v.in && record_vin(v.text)) {
            std::snprintf(out, cap, "%s", v.text);
            return vin_state::in;
        }
        const uint32_t items = id.items < ECUIO_IDENTITY_MAX_ITEMS
                                   ? id.items
                                   : ECUIO_IDENTITY_MAX_ITEMS;
        for (uint32_t i = 0; i < items; ++i) {
            if (ecuio_ident_item_is_vin(id.list[i])) {
                asked = true;
                refused =
                    refused && id.list[i].outcome == ECUIO_IDENTITY_REFUSED;
            }
        }
    }
    return asked && refused ? vin_state::none : vin_state::unread;
}

bool vin_may_come(const ecuio_session* s)
{
    for (uint32_t c = 0; c < s->support_count; ++c) {
        const ecuio_channel_identity_t& id = s->identity[c];
        for (uint32_t i = 0; i < id.items && i < ECUIO_IDENTITY_MAX_ITEMS;
             ++i) {
            if (ecuio_ident_item_is_vin(id.list[i]) &&
                id.list[i].outcome == ECUIO_IDENTITY_UNASKED) {
                return true;
            }
        }
    }
    return false;
}

ident_expect pins_of(const plan& p, const journal_mark& m)
{
    ident_expect x;
    x.on = true;
    x.holder = "its journal";
    for (size_t i = 0; i < p.idents.size(); ++i) {
        const ident& d = p.idents[i];
        if (!d.boot || d.role == ECUIO_DUMP_ROLE_SOFTWARE) {
            continue;
        }
        for (uint32_t k = 0; k < m.ident_count; ++k) {
            const journal_ident& j = m.idents[k];
            if (j.did == d.did && j.role == d.role) {
                x.size[i] = j.size;
                std::memcpy(x.value[i], j.value, j.size);
                x.compared = true;
            }
        }
    }
    return x;
}

uint32_t pin_count(const ident_expect& x)
{
    uint32_t n = 0;
    for (const uint8_t size : x.size) {
        n += size > 0 ? 1u : 0u;
    }
    return n;
}

bool pins_held(const plan& p, const ident_expect& x, const uint8_t* size,
               const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX], char* why,
               size_t cap, bool vin_unread_began)
{
    bool matched = false;
    for (size_t i = 0; i < p.idents.size(); ++i) {
        if (x.size[i] == 0 || size[i] == 0) {
            continue;
        }
        if (size[i] != x.size[i] ||
            std::memcmp(value[i], x.value[i], size[i]) != 0) {
            std::snprintf(why, cap,
                          "the bootloader's id %04X isn't the journal's: the "
                          "journal is another module's; %s",
                          static_cast<unsigned>(p.idents[i].did),
                          vin_unread_began
                              ? "a flash over it goes by the module's own ids"
                              : "pick its own journal, else the bench "
                                "package is left");
            return false;
        }
        matched = true;
    }
    if (!matched) {
        std::snprintf(why, cap, "%s",
                      vin_unread_began
                          ? "the bootloader answered none of the journal's "
                            "pinned ids, and the flash began with the car's "
                            "VIN unread: confirm this is its car"
                          : "the bootloader answered none of the journal's "
                            "pinned ids: compare the journal with the "
                            "module's label and confirm this is its car");
    }
    return matched;
}

static bool listed_value(const ident& d, const uint8_t* v, size_t n)
{
    for (const std::vector<uint8_t>& x : d.values) {
        if (x.size() == n && std::memcmp(x.data(), v, n) == 0) {
            return true;
        }
    }
    return false;
}

bool hardware_bound(const plan& p, const uint8_t* size,
                    const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX],
                    const journal_ident* journaled, uint32_t count, char* why,
                    size_t cap)
{
    for (size_t i = 0; i < p.idents.size(); ++i) {
        const ident& d = p.idents[i];
        if (d.values.empty() ||
            (d.role == ECUIO_DUMP_ROLE_SOFTWARE && !map_binds(p, d.did))) {
            continue;
        }
        bool held = size[i] > 0 && listed_value(d, value[i], size[i]);
        for (uint32_t k = 0; size[i] == 0 && !held && k < count; ++k) {
            const journal_ident& j = journaled[k];
            held = j.did == d.did && j.role == d.role &&
                   listed_value(d, j.value, j.size);
        }
        if (!held) {
            std::snprintf(why, cap,
                          "the module's %s id %04X, read now or before the "
                          "unfinished flash, is none the plan lists: flash "
                          "with the plan that began it, or recover the module",
                          role_word(d.role), static_cast<unsigned>(d.did));
            return false;
        }
    }
    return true;
}

static bool unanswered_on_confirm(char* why, size_t cap, const char* role,
                                  unsigned did)
{
    std::snprintf(why, cap, "%s id %04X not answered: confirm this is its car",
                  role, did);
    return false;
}

bool hardware_listed(const plan& p, bool boot_only, const uint8_t* size,
                     const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX],
                     const journal_ident* journaled, uint32_t count, char* why,
                     size_t cap, bool confirm_car)
{
    bool asked = false;
    for (size_t i = 0; i < p.idents.size(); ++i) {
        const ident& d = p.idents[i];
        if (!asked_of(d, boot_only)) {
            continue;
        }
        if (size[i] == 0 && boot_only) {
            continue;
        }
        asked = true;
        const char* role = role_word(d.role);
        if (size[i] == 0 && confirm_car) {
            return unanswered_on_confirm(why, cap, role, d.did);
        }
        if (size[i] == 0) {
            std::snprintf(why, cap,
                          "the module didn't answer its %s id %04X: the "
                          "plan's %s only for the %s it lists",
                          role, static_cast<unsigned>(d.did),
                          p.has_flash ? "boot ranges hold" : "memory map holds",
                          role);
            return false;
        }
        if (!listed_value(d, value[i], size[i]) && confirm_car) {
            std::snprintf(why, cap,
                          "%s id %04X not listed: flash a plan that lists it",
                          role, static_cast<unsigned>(d.did));
            return false;
        }
        if (!listed_value(d, value[i], size[i])) {
            std::snprintf(why, cap,
                          "the module's %s id %04X is none the plan lists: "
                          "%s for other %s",
                          role, static_cast<unsigned>(d.did),
                          p.has_flash ? "its boot ranges are"
                                      : "its memory map is",
                          role);
            return false;
        }
    }
    if (asked) {
        return true;
    }
    for (uint32_t k = 0; k < count; ++k) {
        for (const ident& d : p.idents) {
            const journal_ident& j = journaled[k];
            const bool placed =
                map_binds(p, d.did) ||
                (d.role != ECUIO_DUMP_ROLE_SOFTWARE && j.role == d.role);
            if (placed && !d.values.empty() && j.did == d.did &&
                listed_value(d, j.value, j.size)) {
                return true;
            }
        }
    }
    char roles[32] = {};
    asked_roles(p, boot_only, roles, sizeof roles);
    const char* map = p.has_flash ? "boot ranges" : "memory map";
    if (roles[0] == '\0') {
        std::snprintf(why, cap,
                      "the bootloader is asked no id and the journal holds no "
                      "hardware, base or map id the plan lists: its %s can't "
                      "be matched",
                      map);
        return false;
    }
    if (binds_by_map(p)) {
        std::snprintf(why, cap,
                      "neither bootloader nor journal answers the plan's %s "
                      "ids or map id %04X: its %s can't be matched",
                      roles, static_cast<unsigned>(p.memory.did), map);
        return false;
    }
    std::snprintf(why, cap,
                  "the bootloader answers none of the plan's %s ids, nor does "
                  "the journal: the plan's %s can't be matched",
                  roles, map);
    return false;
}

ident_expect expect_of(const plan& p, const module_ids& m)
{
    ident_expect x;
    x.on = true;
    for (size_t i = 0; i < p.idents.size(); ++i) {
        const ident& want = p.idents[i];
        const bool binds = map_binds(p, want.did);
        if (want.role != ECUIO_DUMP_ROLE_HARDWARE && !binds) {
            continue;
        }
        for (const ecuio_dump_ident_t& d : m.idents) {
            if (d.did == want.did && (binds || d.role == want.role) &&
                d.length > 0 && d.length <= ECUIO_DUMP_IDENT_MAX) {
                x.size[i] = static_cast<uint8_t>(d.length);
                std::memcpy(x.value[i], d.value, d.length);
                x.compared = true;
            }
        }
    }
    return x;
}

identity judge_read(const plan& p, const ident_expect& x, const uint8_t* size,
                    const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX], char* why,
                    size_t cap)
{
    if (!x.on) {
        return identity::unchecked;
    }
    uint32_t unread = 0;
    for (size_t i = 0; i < p.idents.size(); ++i) {
        if (x.size[i] == 0) {
            continue;
        }
        const unsigned did = p.idents[i].did;
        if (size[i] == 0) {
            if (unread == 0) {
                std::snprintf(why, cap,
                              "the module didn't answer its %s id %04X",
                              role_word(p.idents[i].role), did);
            }
            ++unread;
        } else if (size[i] != x.size[i] ||
                   std::memcmp(value[i], x.value[i], size[i]) != 0) {
            const bool hw = p.idents[i].role == ECUIO_DUMP_ROLE_HARDWARE;
            std::snprintf(why, cap,
                          "the module's %s %04X isn't the one %s holds",
                          hw ? "hardware id" : "id", did, x.holder);
            return identity::mismatch;
        }
    }
    return unread == 0 && x.compared ? identity::match : identity::unchecked;
}

} // namespace ecuio_operation
