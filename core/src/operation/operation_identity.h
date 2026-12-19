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
};

car_vin car_vin_of(const ecuio_session* s);
vin_state car_vin_held(const ecuio_session* s, char* out, size_t cap);
bool vin_may_come(const ecuio_session* s);

/* What a record says the module answers, by the plan's identifier */
struct ident_expect {
    bool on = false;
    bool compared = false;
    bool vin_unread = false;
    const char* holder = "its copy";
    uint8_t size[ECUIO_PLUGIN_MAX_IDENTS] = {};
    uint8_t value[ECUIO_PLUGIN_MAX_IDENTS][ECUIO_DUMP_IDENT_MAX] = {};
};

bool another_car(const module_ids& m, const car_vin& v);
ident_expect expect_of(const plan& p, const module_ids& m, const car_vin& v);

struct journal_ident;
struct journal_mark;

ident_expect pins_of(const plan& p, const journal_mark& m);
uint32_t pin_count(const ident_expect& x);

bool pins_held(const plan& p, const ident_expect& x, const uint8_t* size,
               const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX], char* why,
               size_t cap);

bool hardware_listed(const plan& p, bool boot_only, const uint8_t* size,
                     const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX],
                     const journal_ident* journaled, uint32_t count, char* why,
                     size_t cap);

bool hardware_bound(const plan& p, const uint8_t* size,
                    const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX],
                    const journal_ident* journaled, uint32_t count, char* why,
                    size_t cap);

/* size 0 is unread; why names a mismatch or the first id left unread */
identity judge_read(const plan& p, const ident_expect& x, const uint8_t* size,
                    const uint8_t (*value)[ECUIO_DUMP_IDENT_MAX], char* why,
                    size_t cap);

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_IDENTITY_H */
