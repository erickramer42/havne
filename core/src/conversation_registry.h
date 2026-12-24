// File/layer: core/src/conversation_registry.h | internal, C++17, Qt-free,
//             every platform
// Testing: UNIT: ConversationRegistryTest (test_core)
//
// A plugin's conversation part beside its registered sets (ADR-0066):
// nothing else maps a set back to the plugin that carries
// it. ecuio_plugin_register and _register_merged keep an immutable copy
// of the part under each set they register; ecuio_session_create takes it
// with its profile hold, before attach, and holds it for the session's
// life; ecuio_plugin_free (once no session holds a set), the set's last
// unregister and a merged file's free forget it, and a session's copy
// outlives that. A set registered under a caller's name alone has no part.

#ifndef ECUIO_CONVERSATION_REGISTRY_H
#define ECUIO_CONVERSATION_REGISTRY_H

#include "ecuio/core.h"
#include "ecuio/plugin.h"
#include "ecuio/signals.h"
#include "operation/operation_plan.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/* An ECU the module talks to: the manifest's id and both IDs */
struct ecuio_conversation_part_ecu {
    std::string id;
    uint32_t rx = 0;
    uint32_t tx = 0;
};

/* A plugin's conversation part as its loader judged it, never changed
 * once made */
struct ecuio_conversation_part {
    std::string plugin_id;
    std::string plugin_version;
    std::vector<uint8_t> code;
    uint8_t sha256[32] = {};
    uint32_t budget = 0;
    bool key_module = false;
    std::vector<ecuio_conversation_part_ecu> ecus;
    std::vector<ecuio_plugin_service_t> services;
    std::vector<ecuio_plugin_security_level_t> levels;
    uint8_t fingerprint[32] = {}; /* its plugin's (ecuio_plugin_fingerprint) */
    /* The operation tier's plans, in the manifest's order; none without it */
    std::vector<ecuio_operation::plan> operations;
    std::vector<std::vector<ecuio_operation::plan>> picks;
    bool has_publisher = false;   /* format 3: a consent can name it */
    bool tier = true;
    std::vector<ecuio_conversation_part_ecu> expected;
};

inline const ecuio_operation::plan*
ecuio_part_plan_in(const ecuio_conversation_part& part, size_t at,
                   const std::string& map)
{
    if (at >= part.operations.size()) {
        return nullptr;
    }
    if (!part.operations[at].by_file) {
        return &part.operations[at];
    }
    for (const std::vector<ecuio_operation::plan>& each : part.picks) {
        if (at < each.size() && each[at].memory.id == map) {
            return &each[at];
        }
    }
    return nullptr;
}

using ecuio_conversation_part_ref =
    std::shared_ptr<const ecuio_conversation_part>;

/* Keeps part under set: ECUIO_ERR_IN_USE for a set kept with another part,
 * ECUIO_ERR_OUT_OF_MEMORY, each with the table unchanged; *added says
 * whether the set is new to the table, so a caller undoing its own keep
 * forgets only a set it added. */
ecuio_status_t ecuio_conversation_keep(const ecuio_signal_set_t* set,
                                       ecuio_conversation_part_ref part,
                                       bool* added) noexcept;

/* Drops set's part from the table; a holder's copy lives on. NULL, or a
 * set not kept, is a no-op. */
void ecuio_conversation_forget(const ecuio_signal_set_t* set) noexcept;

ecuio_conversation_part_ref
ecuio_conversation_of(const ecuio_signal_set_t* set) noexcept;

ecuio_conversation_part_ref
ecuio_conversation_expected_of(const ecuio_signal_set_t* set) noexcept;

/* The sets the table keeps: the tests' count */
size_t ecuio_conversation_kept() noexcept;

/* ecuio_profile_register keeping part under set in the registry's lock */
ecuio_status_t
ecuio_profile_register_part(const char* name, const ecuio_signal_set_t* set,
                            const ecuio_conversation_part_ref& part);

#endif /* ECUIO_CONVERSATION_REGISTRY_H */
