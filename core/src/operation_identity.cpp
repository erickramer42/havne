#include "operation_identity.h"

#include "operation_journal.h"
#include "request_engine_ident.h"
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

vin_state vin_read(const ecuio_session* s, char (&out)[ECUIO_VIN_TEXT_LEN])
{
    bool asked = false;
    bool refused = true;
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    for (uint32_t k = 0; k < s->support_count; ++k) {
        const ecuio_channel_identity_t& id = s->identity[k];
        const ecuio_ident_vin v = ecuio_identity_vin_of(id);
        if (v.in && record_vin(v.text)) {
            std::memcpy(out, v.text, sizeof out);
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

} // namespace

car_vin car_vin_of(const ecuio_session* s)
{
    car_vin out;
    char text[ECUIO_VIN_TEXT_LEN] = "";
    out.state = vin_read(s, text);
    out.text = text;
    return out;
}

uint64_t car_key_of(const ecuio_session* s)
{
    char text[ECUIO_VIN_TEXT_LEN] = "";
    return vin_read(s, text) == vin_state::in ? journal_vehicle_of(text) : 0;
}

bool another_car(const module_ids& m, const car_vin& v)
{
    return !m.vin.empty() && v.state == vin_state::in && v.text != m.vin;
}

ident_expect expect_of(const plan& p, const module_ids& m, const car_vin& v)
{
    ident_expect x;
    x.on = true;
    x.vin_unread = !m.vin.empty() && v.state == vin_state::unread;
    for (size_t i = 0; i < p.idents.size(); ++i) {
        if (p.idents[i].role != ECUIO_DUMP_ROLE_HARDWARE) {
            continue;
        }
        for (const ecuio_dump_ident_t& d : m.idents) {
            if (d.did == p.idents[i].did &&
                d.role == ECUIO_DUMP_ROLE_HARDWARE && d.length > 0 &&
                d.length <= ECUIO_DUMP_IDENT_MAX) {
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
                              "the module didn't answer its hardware id %04X",
                              did);
            }
            ++unread;
        } else if (size[i] != x.size[i] ||
                   std::memcmp(value[i], x.value[i], size[i]) != 0) {
            std::snprintf(why, cap,
                          "the module's hardware id %04X isn't the one %s "
                          "holds",
                          did, x.holder);
            return identity::mismatch;
        }
    }
    return unread == 0 && x.compared && !x.vin_unread ? identity::match
                                                      : identity::unchecked;
}

} // namespace ecuio_operation
