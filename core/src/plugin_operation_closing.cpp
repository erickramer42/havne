#include "operation_plan.h"
#include "plugin_loader.h"
#include "plugin_operation_read.h"

#include <string>
#include <vector>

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

void read_closing_target(const Value& v, const std::string& what,
                         const std::vector<conversation_ecu>& ecus,
                         const plan& p, ecuio_operation::closing_step& c)
{
    const Value* to = v.find("to");
    const Value* each = v.find("each");
    if (to == nullptr && each == nullptr) {
        return;
    }
    const Value& at = to != nullptr ? *to : *each;
    if (!p.close_ignition_off) {
        refuse(at, what + "'s \"to\" and \"each\" go with \"close\": "
                          "\"ignition_off\" alone");
    }
    if (!ecuio_operation::clears(c) || c.functional ||
        v.find("modules") != nullptr || (to != nullptr && each != nullptr)) {
        refuse(at, what + "'s \"to\" or \"each\" goes with one physical "
                          "\"04\" or \"14 FF FF FF\"");
    }
    if (each != nullptr) {
        expect(*each, Type::boolean, what + "'s each");
        c.each = each->boolean;
        return;
    }
    const std::string& id = text_of(*to, 1, 31, what + "'s to");
    for (const conversation_ecu& e : ecus) {
        c.to_rx = e.id == id ? e.rx : c.to_rx;
    }
    if (c.to_rx == 0) {
        refuse(*to, what + "'s to " + q(id) + " isn't one \"ecus\" lists");
    }
}

ecuio_operation::closing_step
read_closing_step(const Value& v, const std::string& what,
                  const std::vector<conversation_ecu>& ecus, plan& p)
{
    expect(v, Type::object, "a closing step");
    only_keys(v, {"request", "functional", "modules", "to", "each"},
              "a closing step");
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
    read_closing_target(v, what, ecus, p, c);
    if (const Value* m = v.find("modules")) {
        if (m->type != Type::string || m->text != "all") {
            refuse(*m, what + "'s modules is \"all\" (unused since v0.9.1: "
                              "the modules read before the run)");
        }
        if (!all || c.functional) {
            refuse(*m, what + "'s \"modules\" goes with a physical \"14 FF "
                              "FF FF\" alone");
        }
        p.closing_ignored = true;
    }
    return c;
}

}

std::vector<conversation_ecu> manifest_ecus(const Value& root)
{
    std::vector<conversation_ecu> out;
    const Value* ecus = root.find("ecus");
    if (ecus == nullptr || ecus->type != Type::array) {
        return out;
    }
    for (const Value& d : ecus->items) {
        const Value* id = d.type == Type::object ? d.find("id") : nullptr;
        if (id != nullptr && id->type == Type::string &&
            d.find("rx") != nullptr) {
            conversation_ecu e;
            e.id = id->text;
            ecuio_sf::ecu_addresses(d, &e.rx, &e.tx);
            out.push_back(std::move(e));
        }
    }
    return out;
}

void read_close(const Value& op, plan& out)
{
    const Value* close = op.find("close");
    if (close == nullptr) {
        return;
    }
    const std::string what = "operation " + q(out.id);
    const std::string& word = text_of(*close, 1, 31, what + "'s close");
    if (word != "ignition_off") {
        refuse(*close, what + "'s close " + q(word) +
                           " isn't one this Havne runs: \"ignition_off\"");
    }
    if (out.has_flash) {
        refuse(*close, what + " is a flash, whose close isn't "
                              "\"ignition_off\"");
    }
    const Value* list = op.find("closing");
    bool clear = false;
    if (list != nullptr && list->type == Type::array) {
        for (const Value& v : list->items) {
            const Value* r =
                v.type == Type::object ? v.find("request") : nullptr;
            clear = clear || (r != nullptr && r->type == Type::string &&
                              (r->text == "04" || r->text == "14 FF FF FF"));
        }
    }
    if (!clear) {
        refuse(*close, what + "'s \"ignition_off\" close needs a clear in "
                              "its \"closing\"");
    }
    out.close_ignition_off = true;
}

void read_closing(const Value& list, const std::vector<conversation_ecu>& ecus,
                  plan& out)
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
            read_closing_step(v, what, ecus, out);
        if (!ecuio_operation::clears(c) && cleared) {
            refuse(v, what + "'s routine comes before its clears: it goes "
                             "before the leave, they after");
        }
        cleared = cleared || ecuio_operation::clears(c);
        out.closing.push_back(c);
    }
    for (const conversation_ecu& e : ecus) {
        out.each_rx.push_back(e.rx);
    }
}

}
