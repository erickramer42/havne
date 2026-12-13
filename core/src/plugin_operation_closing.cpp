#include "operation_plan.h"
#include "plugin_loader.h"
#include "plugin_operation_read.h"

#include <string>

namespace ecuio_plugin_loader {

using ecuio_operation::plan;

namespace {

size_t request_bytes_of(const Value& v, const std::string& what, uint8_t* out)
{
    const std::string& t =
        text_of(v, 2, 3 * ECUIO_PLUGIN_CLOSING_REQUEST_MAX - 1, what);
    bool ok = t.size() % 3 == 2;
    for (size_t i = 0; ok && i < t.size(); i += 3) {
        const int a = upper_hex(t[i]);
        const int b = upper_hex(t[i + 1]);
        ok = a >= 0 && b >= 0 && (i + 2 == t.size() || t[i + 2] == ' ');
        out[i / 3] = static_cast<uint8_t>(a * 16 + b);
    }
    if (!ok) {
        refuse(v, what + " " + q(t) +
                      " takes bytes of two hex digits, 0-9 and A-F, one "
                      "space between");
    }
    return (t.size() + 1) / 3;
}

ecuio_operation::closing_step
read_closing_step(const Value& v, const std::string& what, bool& ignored)
{
    expect(v, Type::object, "a closing step");
    only_keys(v, {"request", "functional", "modules"}, "a closing step");
    ecuio_operation::closing_step c;
    const Value& request = required(v, "request", "a closing step");
    c.len = static_cast<uint8_t>(
        request_bytes_of(request, what + "'s request", c.bytes));
    if (const Value* f = v.find("functional")) {
        expect(*f, Type::boolean, what + "'s functional");
        c.functional = f->boolean;
    }
    const uint8_t* b = c.bytes;
    const bool routine = ecuio_operation::routine_fits(c);
    const bool obd = b[0] == 0x04 && c.len == 1;
    const bool all = b[0] == 0x14 && c.len == 4 && b[1] == 0xFF &&
                     b[2] == 0xFF && b[3] == 0xFF;
    if (!routine && !obd && !all) {
        refuse(request, what + " is \"31 01\" with a routine's two bytes "
                               "(not FF00 or FF01), \"04\" or \"14 FF FF "
                               "FF\"");
    }
    if (routine && c.functional) {
        refuse(v, what + "'s routine goes to the plan's module alone: it "
                         "takes no \"functional\"");
    }
    if (const Value* m = v.find("modules")) {
        if (m->type != Type::string || m->text != "all") {
            refuse(*m, what + "'s modules is \"all\" (unused since v0.9.1: "
                              "the modules read before the run)");
        }
        if (!all || c.functional) {
            refuse(*m, what + "'s \"modules\" goes with a physical \"14 FF "
                              "FF FF\" alone");
        }
        ignored = true;
    }
    return c;
}

}

void read_closing(const Value& list, plan& out)
{
    const std::string what = "operation " + q(out.id) + "'s closing";
    expect(list, Type::array, what);
    if (list.items.empty() ||
        list.items.size() > ECUIO_PLUGIN_MAX_CLOSING_STEPS) {
        refuse(list, what + " lists 1 to " +
                         std::to_string(ECUIO_PLUGIN_MAX_CLOSING_STEPS) +
                         " steps");
    }
    bool cleared = false;
    for (const Value& v : list.items) {
        const ecuio_operation::closing_step c =
            read_closing_step(v, what, out.closing_ignored);
        if (!ecuio_operation::clears(c) && cleared) {
            refuse(v, what + "'s routine comes before its clears: it goes "
                             "before the leave, they after");
        }
        cleared = cleared || ecuio_operation::clears(c);
        out.closing.push_back(c);
    }
}

}
