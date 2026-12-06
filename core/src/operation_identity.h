#ifndef ECUIO_OPERATION_IDENTITY_H
#define ECUIO_OPERATION_IDENTITY_H

#include "ecuio/dump.h"
#include "operation_plan.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct ecuio_session;

namespace ecuio_operation {

enum class identity : uint8_t { unchecked, match, mismatch };

struct module_ids {
    std::string name;
    std::string vin;
    std::vector<ecuio_dump_ident_t> idents;
};

enum class vin_state : uint8_t { unread, none, in };

struct car_vin {
    vin_state state = vin_state::unread;
    std::string text;
    bool settled = false; /* each VIN item refused or answered */
};

car_vin car_vin_of(const ecuio_session* s);
car_vin car_vin_locked(const ecuio_session* s); /* under support_mutex */

/* A module's 22 F18C: all zero bytes count as none */
bool serial_given(const char* text);

enum class serial_state : uint8_t { none, in, unasked };

struct module_serial {
    serial_state state = serial_state::none;
    std::string text;
};

module_serial module_serial_locked(const ecuio_session* s, uint32_t rx);

/* Whether the car's VIN can still come: an item asking it unasked on a
 * module not held part-written (a held module is asked nothing) */
bool vin_can_come(const ecuio_session* s);
bool vin_can_come_locked(const ecuio_session* s); /* under support_mutex */

/* What a journal's car and serial say of the session: another car or
 * module's, not settled yet (the identification still out), or never to
 * be checked (no module left to give the VIN, or none gives it). A held
 * module's serial is never read: the car's VIN alone settles it. */
enum class car_is : uint8_t { same, other, unsettled, unchecked };

car_is journal_car_is(const ecuio_session* s, uint32_t rx,
                      const std::string& vin, const std::string& serial);

/* The VIN and serial a flash's journal is kept against: ECUIO_OK;
 * ECUIO_ERR_TOO_SOON, with why, while the identification reads them;
 * ECUIO_ERR_NOT_IMPLEMENTED, with why, where the car answers no VIN */
ecuio_status_t journal_car_of(const ecuio_session* s, uint32_t rx,
                              std::string* vin, std::string* serial,
                              std::string* why);

/* What a record says the module answers, by the plan's identifier */
struct ident_expect {
    bool on = false;
    bool compared = false; /* a hardware DID in common */
    bool vin_unread = false;
    const char* holder = "its copy";
    uint8_t size[ECUIO_PLUGIN_MAX_IDENTS] = {};
    uint8_t value[ECUIO_PLUGIN_MAX_IDENTS][ECUIO_DUMP_IDENT_MAX] = {};
};

bool another_car(const module_ids& m, const car_vin& v);
ident_expect expect_of(const plan& p, const module_ids& m, const car_vin& v);

/* size 0 is unread; why names a mismatch or the first id left unread */
identity judge_read(const plan& p, const ident_expect& x, const uint8_t* size,
                    const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX], char* why,
                    size_t cap);

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_IDENTITY_H */
