// File/layer: core/src/sim/sim_build.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SimTest (test_socketcan); SimRecordingTest, SimAskTest,
//          SimGatewayTest (test_obd2)
//
// The simulated ECU planned from its URI and built (ADR-0046): the
// config and profile set, then each ECU a node, on no bus yet.

#include "sim_build.h"

#include "error_detail.h"
#include "sim_dids.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace ecuio_sim_impl {

namespace {

bool declares_extended(const ecuio_signal_set_t& set, uint32_t reply_id)
{
    for (uint32_t c = 0; c < set.channel_count; ++c) {
        if (set.channels[c].rx_id == reply_id &&
            set.channels[c].session == ECUIO_CHANNEL_SESSION_EXTENDED) {
            return true;
        }
    }
    return false;
}

/* Whether each fault of the plan lands on an ECU that takes it, judged
 * from the URI and profile alone as reach() judges the built ECUs */
bool plan_faults_reach(const sim_plan& p, char* why, size_t why_cap)
{
    const ecuio_sim_config& config = p.config;
    const bool recording = config.source == ecuio_sim_source::replay;
    ecuio_sim_fault_reach nodes[ECUIO_SIM_NODES_MAX];
    uint32_t count = 0;
    const bool from_set = p.set != nullptr && p.modules.engine;
    nodes[count].reply_id = ECUIO_SIM_REPLY_ID;
    nodes[count].extended =
        !recording && (!from_set || config.sessions ||
                       declares_extended(*p.set, ECUIO_SIM_REPLY_ID));
    nodes[count++].programs = !recording && !from_set;
    if (p.set != nullptr) {
        for (uint32_t i = 0; i < p.modules.count; ++i) {
            nodes[count].reply_id = p.modules.rx[i];
            nodes[count++].extended =
                !recording &&
                (config.sessions || declares_extended(*p.set, p.modules.rx[i]));
        }
    } else if (config.second_module) {
        nodes[count++].reply_id = ECUIO_SIM_MODULE_REPLY_ID;
    }
    if (config.gateway.given) {
        nodes[count++].reply_id = config.gateway.reply_id;
    }
    return ecuio_sim_faults_reach(config.faults, config.aimed, nodes, count,
                                  why, why_cap);
}

/* Why a memory or boot test can't aim at the engine ECU while a
 * profile's set answers for it, or null */
const char* engine_refuses(const sim_plan& p)
{
    if (p.set == nullptr || !p.modules.engine) {
        return nullptr;
    }
    if (p.config.kernel) {
        return "kernel: the engine ECU has no memory to read through a "
               "helper while a profile's set answers for it";
    }
    if (p.config.flash) {
        return "flash: the engine ECU has no memory to write while a "
               "profile's set answers for it";
    }
    if (p.config.memory.given) {
        return "mem: the engine ECU has no memory to break while a "
               "profile's set answers for it";
    }
    if (p.config.boot.on) {
        return "boot: the engine ECU has no boot mode to enter while a "
               "profile's set answers for it";
    }
    return nullptr;
}

} // namespace

/* The URI and its profile, on every platform; bus= only with a bus */
ecuio_status_t plan_sim(const char* uri, bool unbound, sim_plan* p)
{
    char why[256] = {};
    if (ecuio_sim_parse_uri(uri, &p->config, why, sizeof why) !=
        ecuio_sim_uri_result::ok) {
        ecuio_detail_set("%s", why);
        return ECUIO_ERR_BAD_URI;
    }
    if (unbound && p->config.timing.bus_kbps != 0) {
        ecuio_detail_set("bus: times the frames on a bus, and an unbound "
                         "sim has none: its caller times them");
        return ECUIO_ERR_BAD_URI;
    }
    if (p->config.profile_len != 0) {
        const std::string name(p->config.profile, p->config.profile_len);
        const ecuio_status_t found =
            ecuio_profile_acquire(name.c_str(), &p->set);
        p->hold.set = p->set;
        if (found != ECUIO_OK) {
            ecuio_detail_set("profile: no profile '%s' is registered",
                             name.c_str());
            return ECUIO_ERR_UNKNOWN_PROFILE;
        }
        if (p->set != nullptr &&
            !ecuio_sim_plan_modules(*p->set, &p->modules, why, sizeof why)) {
            ecuio_detail_set("profile '%s': %s", name.c_str(), why);
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
    }
    /* An aim and the gateway need the modules, known only once the
     * profile is */
    uint32_t ids[ECUIO_SIM_NODES_MAX] = {ECUIO_SIM_REPLY_ID};
    uint32_t asks[ECUIO_SIM_NODES_MAX] = {ECUIO_SIM_REQUEST_ID};
    uint32_t count = 1;
    if (p->config.second_module) {
        asks[count] = ECUIO_SIM_MODULE_REQUEST_ID;
        ids[count++] = ECUIO_SIM_MODULE_REPLY_ID;
    }
    for (uint32_t i = 0; i < p->modules.count; ++i) {
        asks[count] = p->modules.tx[i];
        ids[count++] = p->modules.rx[i];
    }
    const ecuio_sim_gateway_config& g = p->config.gateway;
    if (!ecuio_sim_gateway_lands(g, asks, ids, count, why, sizeof why)) {
        ecuio_detail_set("%s", why);
        return ECUIO_ERR_BAD_URI;
    }
    if (g.given) {
        ids[count++] = g.reply_id; /* its faults and timing are aimed too */
    }
    if (!ecuio_sim_aims_land(p->config.aimed, ids, count, why, sizeof why) ||
        !ecuio_sim_timing::aims_land(p->config.timing, ids, count, why,
                                     sizeof why) ||
        !ecuio_sim_gateway_relock(&p->config.gateway, p->config.faults,
                                  p->config.aimed, why, sizeof why)) {
        ecuio_detail_set("%s", why);
        return ECUIO_ERR_BAD_URI;
    }
    if (!plan_faults_reach(*p, why, sizeof why)) {
        ecuio_detail_set("%s", why);
        return ECUIO_ERR_BAD_URI;
    }
    const char* engine = engine_refuses(*p);
    if (engine != nullptr) {
        ecuio_detail_set("%s", engine);
        return ECUIO_ERR_BAD_URI;
    }
    p->config.profile = nullptr; /* the URI's, gone after create */
    p->config.profile_len = 0;
    return ECUIO_OK;
}

namespace {

/* The gateway's node after s's ECUs, and the modules behind it marked */
void build_gateway(ecuio_sim* s, const ecuio_sim_gateway_config& g)
{
    for (int i = 0; i < s->node_count; ++i) {
        sim_node& n = s->nodes[i];
        for (uint32_t b = 0; b < g.behind_count; ++b) {
            n.behind = n.behind || n.reply_id == g.behind[b];
        }
    }
    sim_node& gw = s->nodes[s->node_count];
    gw.request_id = g.request_id;
    gw.reply_id = g.reply_id;
    gw.role = sim_role::gateway;
    gw.rx.timed = true;
    gw.session.security.keying = &g.keying;
    gw.session.security.never = g.never;
    if (g.delay_us != 0) {
        gw.session.security.delay_us = g.delay_us;
    }
    s->gateway = s->node_count++;
}

/* s's ECUs as p plans them: the engine ECU, then modules=2's module or
 * the profile's, then the gateway, each with its faults and timing;
 * false out of memory */
bool build_nodes(ecuio_sim* s, const sim_plan& p)
{
    const ecuio_sim_config& config = p.config;
    const uint32_t nodes = (p.set != nullptr       ? 1 + p.modules.count
                            : config.second_module ? 2u
                                                   : 1u) +
                           (config.gateway.given ? 1u : 0u);
    s->nodes.reset(new (std::nothrow) sim_node[nodes]);
    if (s->nodes == nullptr) {
        return false;
    }
    s->nodes[0].rx.timed = true;
    if (config.second_module) {
        sim_node& m = s->nodes[1];
        m.request_id = ECUIO_SIM_MODULE_REQUEST_ID;
        m.reply_id = ECUIO_SIM_MODULE_REPLY_ID;
        m.role = sim_role::module;
        m.rx.timed = true;
        s->node_count = 2;
    }
    if (p.set != nullptr) {
        s->nodes[0].from_set = p.modules.engine;
        for (uint32_t i = 0; i < p.modules.count; ++i) {
            sim_node& m = s->nodes[1 + i];
            m.request_id = p.modules.tx[i];
            m.reply_id = p.modules.rx[i];
            m.role = sim_role::module;
            m.from_set = true;
            m.rx.timed = true;
        }
        s->node_count = 1 + static_cast<int>(p.modules.count);
        for (int i = 0; i < s->node_count; ++i) {
            sim_node& n = s->nodes[i];
            n.declared = n.from_set && declares_extended(*p.set, n.reply_id);
        }
    }
    if (!s->nodes[0].from_set && s->ecu.recording == nullptr) {
        /* the engine ECU with security access has memory to read */
        s->nodes[0].session.memory.vin = s->ecu.config.vin;
        s->nodes[0].session.memory.faults = config.memory;
        s->nodes[0].session.kernel.on = config.kernel;
        s->nodes[0].session.kernel.faults = config.kernel_faults;
        s->nodes[0].session.boot = config.boot;
        if (config.flash && !ecuio_sim_flash_arm(s->nodes[0].session.flash,
                                                 s->nodes[0].session.memory,
                                                 config.flash_faults)) {
            return false;
        }
    }
    if (config.gateway.given) {
        build_gateway(s, s->ecu.config.gateway); /* the sim's, kept */
    }
    for (int i = 0; i < s->node_count; ++i) {
        sim_node& n = s->nodes[i];
        n.faults = ecuio_sim_faults_taken(
            ecuio_sim_faults_for(config.faults, config.aimed, n.reply_id),
            reach(s, n));
        n.session.boot.entry_unanswered = n.faults.entry_unanswered;
        n.session.boot.seed_delay = n.faults.seed_delay;
        n.session.boot.busy = n.faults.busy;
        n.timing = ecuio_sim_timing::for_node(config.timing, n.reply_id);
        n.rng = ecuio_sim_timing::sim_timing_rng(n.timing.seed, n.reply_id);
    }
    return true;
}

} // namespace

/* The sim p plans, on no bus yet: its values, its recording and its
 * ECUs */
ecuio_status_t build_sim(sim_plan& p, std::unique_ptr<ecuio_sim>* out)
{
    std::unique_ptr<ecuio_sim> s(new (std::nothrow) ecuio_sim);
    if (s == nullptr) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    s->profile_hold = std::move(p.hold);
    const ecuio_signal_set_t* set = p.set;
    ecuio_sim_config& config = p.config;
    if (set != nullptr) {
        s->set = set;
        s->values.reset(new (std::nothrow) std::atomic<double>[set->count]);
        if (set->count > 0 && s->values == nullptr) {
            return ECUIO_ERR_OUT_OF_MEMORY;
        }
        /* Until it's given one, each field holds raw 0 */
        for (uint32_t i = 0; i < set->count; ++i) {
            s->values[i].store(set->defs[i].offset, std::memory_order_relaxed);
        }
    }
    if (config.source == ecuio_sim_source::replay) {
        ecuio_status_t loaded = ECUIO_OK;
        try {
            loaded = ecuio_sim_load_recording(
                std::string(config.path, config.path_len), &s->recording,
                config.stretch);
        } catch (const std::bad_alloc&) {
            loaded = ECUIO_ERR_OUT_OF_MEMORY;
        }
        if (loaded != ECUIO_OK) {
            return loaded;
        }
        /* A loop with no span would answer one instant forever */
        if (config.loop && s->recording.span_us == 0) {
            ecuio_detail_set(config.stretch.given()
                                 ? "loop=1 needs a stretch that spans time; "
                                   "its replies all share one time"
                                 : "loop=1 needs a recording that spans "
                                   "time; its replies all share one time");
            return ECUIO_ERR_BAD_URI;
        }
        s->recording.loop = config.loop;
        s->ecu.recording = &s->recording;
    }
    config.path = nullptr; /* the URI's, gone after create */
    config.path_len = 0;
    s->ecu.config = config;
    s->bus_frame_us = ecuio_sim_timing::frame_us(config.timing.bus_kbps);
    if (!build_nodes(s.get(), p)) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    if (s->gateway >= 0) {
        publish_gateway(s.get());
    }
    *out = std::move(s);
    return ECUIO_OK;
}

} // namespace ecuio_sim_impl
