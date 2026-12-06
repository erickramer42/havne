#include "operation_identity.h"

#include "part_written.h"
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

bool held_locked(const ecuio_session* s, uint32_t rx)
{
    for (uint32_t k = 0; k < s->support_count; ++k) {
        if (s->identity[k].rx_id == rx && ecuio_module_part_written(s, k)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool serial_given(const char* text)
{
    for (const char* c = text; *c != '\0'; ++c) {
        if (*c != '0' && *c != ' ') {
            return true;
        }
    }
    return false;
}

car_vin car_vin_locked(const ecuio_session* s)
{
    car_vin out;
    bool asked = false;
    bool refused = true;
    bool open = false;
    for (uint32_t k = 0; k < s->support_count; ++k) {
        const ecuio_channel_identity_t& id = s->identity[k];
        const ecuio_ident_vin v = ecuio_identity_vin_of(id);
        if (v.in && record_vin(v.text)) {
            out.state = vin_state::in;
            out.text = v.text;
            return out;
        }
        const uint32_t items = id.items < ECUIO_IDENTITY_MAX_ITEMS
                                   ? id.items
                                   : ECUIO_IDENTITY_MAX_ITEMS;
        for (uint32_t i = 0; i < items; ++i) {
            if (ecuio_ident_item_is_vin(id.list[i])) {
                asked = true;
                const uint8_t o = id.list[i].outcome;
                refused = refused && o == ECUIO_IDENTITY_REFUSED;
                open = open || o == ECUIO_IDENTITY_UNASKED ||
                       o == ECUIO_IDENTITY_UNANSWERED;
            }
        }
    }
    out.settled = asked && !open;
    out.state = asked && refused ? vin_state::none : vin_state::unread;
    return out;
}

car_vin car_vin_of(const ecuio_session* s)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    return car_vin_locked(s);
}

module_serial module_serial_locked(const ecuio_session* s, uint32_t rx)
{
    module_serial out;
    for (uint32_t k = 0; k < s->support_count; ++k) {
        const ecuio_channel_identity_t& id = s->identity[k];
        if (id.rx_id != rx) {
            continue;
        }
        const uint32_t items = id.items < ECUIO_IDENTITY_MAX_ITEMS
                                   ? id.items
                                   : ECUIO_IDENTITY_MAX_ITEMS;
        for (uint32_t i = 0; i < items; ++i) {
            const ecuio_identity_item_t& it = id.list[i];
            if (it.length != 3 || it.request[0] != 0x22 ||
                it.request[1] != 0xF1 || it.request[2] != 0x8C) {
                continue;
            }
            if (it.outcome == ECUIO_IDENTITY_UNASKED) {
                out.state = serial_state::unasked;
            } else if (it.outcome == ECUIO_IDENTITY_ANSWERED &&
                       serial_given(it.text)) {
                out.state = serial_state::in;
                out.text = it.text;
            }
        }
    }
    return out;
}

bool vin_can_come_locked(const ecuio_session* s)
{
    for (uint32_t k = 0; k < s->support_count; ++k) {
        if (ecuio_module_part_written(s, k)) {
            continue;
        }
        const ecuio_channel_identity_t& id = s->identity[k];
        const uint32_t items = id.items < ECUIO_IDENTITY_MAX_ITEMS
                                   ? id.items
                                   : ECUIO_IDENTITY_MAX_ITEMS;
        for (uint32_t i = 0; i < items; ++i) {
            if (ecuio_ident_item_is_vin(id.list[i]) &&
                id.list[i].outcome == ECUIO_IDENTITY_UNASKED) {
                return true;
            }
        }
    }
    return false;
}

bool vin_can_come(const ecuio_session* s)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    return vin_can_come_locked(s);
}

car_is journal_car_is(const ecuio_session* s, uint32_t rx,
                      const std::string& vin, const std::string& serial)
{
    if (vin.empty()) {
        return car_is::same;
    }
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    const car_vin car = car_vin_locked(s);
    if (car.state != vin_state::in) {
        return vin_can_come_locked(s) ? car_is::unsettled : car_is::unchecked;
    }
    if (car.text != vin) {
        return car_is::other;
    }
    if (serial.empty()) {
        return car_is::same;
    }
    const module_serial mine = module_serial_locked(s, rx);
    if (mine.state == serial_state::unasked) {
        return held_locked(s, rx) ? car_is::same : car_is::unsettled;
    }
    return mine.state == serial_state::in && mine.text != serial ? car_is::other
                                                                 : car_is::same;
}

ecuio_status_t journal_car_of(const ecuio_session* s, uint32_t rx,
                              std::string* vin, std::string* serial,
                              std::string* why)
{
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    const car_vin car = car_vin_locked(s);
    if (car.state != vin_state::in && car.settled) {
        *why = "the car answers no VIN, so a flash can't be kept against "
               "it: the journal that lets a half-written module be "
               "recovered names the car";
        return ECUIO_ERR_NOT_IMPLEMENTED;
    }
    if (car.state != vin_state::in) {
        *why = "the car's VIN isn't read yet: a flash is kept against it, "
               "so start the flash once the car's identification is in";
        return ECUIO_ERR_TOO_SOON;
    }
    const module_serial mine = module_serial_locked(s, rx);
    if (mine.state == serial_state::unasked) {
        *why = "the module's serial isn't read yet: start the flash once "
               "the car's identification is in";
        return ECUIO_ERR_TOO_SOON;
    }
    *vin = car.text;
    *serial = mine.text;
    return ECUIO_OK;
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
