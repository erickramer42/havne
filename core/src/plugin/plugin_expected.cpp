#include "plugin_loader.h"

#include <string>

namespace ecuio_plugin_loader {

void loader::read_expected(const Value& root, ecuio_plugin& p)
{
    const Value* expected = root.find("expected");
    if (expected == nullptr) {
        return;
    }
    expect(*expected, Type::array, "\"expected\"");
    if (expected->items.empty() ||
        expected->items.size() > ECUIO_MAX_CHANNELS) {
        refuse(*expected, "\"expected\" lists 1 to 32 of the manifest's "
                          "\"ecus\"");
    }
    for (const Value& e : expected->items) {
        const std::string& id = text_of(e, 1, 31, "an expected ECU");
        for (const conversation_ecu& known : p.expected) {
            if (known.id == id) {
                refuse(e, "\"expected\" lists " + q(id) + " twice");
            }
        }
        const Value* found = declared_ecu(root, id);
        if (found == nullptr) {
            refuse(e,
                   "the expected ecu " + q(id) + " isn't one \"ecus\" lists");
        }
        conversation_ecu ecu;
        ecu.id = id;
        ecuio_sf::ecu_addresses(*found, &ecu.rx, &ecu.tx);
        p.expected.push_back(std::move(ecu));
    }
    ecuio_least::raise(p.least, p.format >= 4 ? ecuio_least::kExpectedFormat4
                                              : ecuio_least::kExpected);
}

}

extern "C" {

ecuio_status_t ecuio_plugin_expected_count(const ecuio_plugin_t* plugin,
                                           uint32_t* count)
{
    if (plugin == nullptr || count == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *count = static_cast<uint32_t>(plugin->expected.size());
    return ECUIO_OK;
}

ecuio_status_t ecuio_plugin_expected(const ecuio_plugin_t* plugin,
                                     uint32_t index,
                                     ecuio_plugin_expected_t* out)
{
    if (plugin == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (index >= plugin->expected.size() ||
        out->struct_size < sizeof(ecuio_plugin_expected_t)) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_plugin_loader::conversation_ecu& from = plugin->expected[index];
    ecuio_plugin_expected_t ecu{};
    ecu.struct_size = sizeof(ecuio_plugin_expected_t);
    ecu.rx_id = from.rx;
    ecu.tx_id = from.tx;
    ecuio_sf::copy_text(ecu.id, sizeof ecu.id, from.id);
    *out = ecu;
    return ECUIO_OK;
}
}
