// File/layer: core/src/sim/sim.cpp | C++17, Qt-free, every platform; the bus
//             is sim_bus.cpp's (Linux), a refusal elsewhere
// Testing: UNIT: SimTest (test_socketcan); SimRecordingTest, SimAskTest,
//          SimGatewayTest (test_obd2); HARNESS: SimBusTest (test_vcan)
//
// The simulated ECU (ADR-0046): its URI and profile planned, its ECUs
// built (the engine ECU, then modules=2's module or the profile's, then
// the gateway, a node each), what a node answers and the fate a fault
// gives it. A replay://
// recording is read whole at create (ecuio_sim_load_recording; a stretch
// of it alone under from= and to=, recording_stretch.h) and only read
// after.
//
// An unbound sim (ecuio_sim_create_unbound, ADR-0055) has the same ECUs
// and answers with no bus, worker or socket: ecuio_sim_ask ticks its
// clock to the caller's time and returns each ECU's whole reply, its
// fate as the time it starts and a flag.

#include "sim_build.h"
#include "sim_impl.h"
#include "sim_node_codes.h"

#include "error_detail.h"
#include "frames_csv.h"
#include "sim_dids.h"

#include "ecuio/profile.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace ecuio_sim_impl {

/* The reply's send is over: count it */
void sent(ecuio_sim* s, const sim_sending& r)
{
    switch (r.fate) {
    case ecuio_sim_fate::bad_sequence:
    case ecuio_sim_fate::stalled:
        break; /* counted when decided: never whole */
    default:
        s->replies.fetch_add(1, std::memory_order_relaxed);
        if (r.len == 3 && r.data[0] == 0x7F) {
            s->refused.fetch_add(1, std::memory_order_relaxed);
        }
        break;
    }
}

void log_event(ecuio_sim* s, uint32_t kind, uint32_t id, int64_t t_us,
               uint32_t flags, const uint8_t* data, uint32_t len)
{
    if (!s->logging.load(std::memory_order_acquire)) {
        return;
    }
    const std::lock_guard<std::recursive_mutex> lock(s->log_mutex);
    if (s->log != nullptr) {
        ecuio_sim_log_event_t e{};
        e.t_us = t_us;
        e.kind = kind;
        e.id = id;
        e.flags = flags;
        e.length = len;
        s->log(&e, data, s->log_user);
    }
}

/* n's answer to a whole request, into out: the profile's DIDs, the
 * engine ECU's or modules=2's module's; 0 for none */
static uint32_t answer_gateway(ecuio_sim* s, sim_node& n, const uint8_t* req,
                               uint32_t len, uint8_t* out)
{
    const bool was = n.session.security.unlocked != 0;
    const uint32_t m = ecuio_sim_gateway_answer(
        s->ecu.config.gateway, n.session, s->ecu.time_us, req, len, out);
    ecuio_sim_gateway_count_answer(s->gateway_tally, was, n.session, req, len,
                                   out, m);
    publish_gateway(s);
    return m;
}

/* sessions=1's modules take 10 03 but have no security access */
ecuio_sim_fault_reach reach(const ecuio_sim* s, const sim_node& n)
{
    ecuio_sim_fault_reach r;
    r.reply_id = n.reply_id;
    const bool engine = n.role == sim_role::engine && !n.from_set;
    r.extended =
        s->ecu.recording == nullptr &&
        (engine || (n.from_set && (s->ecu.config.sessions || n.declared)));
    r.programs = r.extended && engine && n.session.memory.vin != nullptr;
    return r;
}

uint32_t answer(ecuio_sim* s, sim_node& n, const uint8_t* req, uint32_t len,
                bool functional, uint8_t* out)
{
    if (n.role == sim_role::gateway) {
        return functional ? 0 : answer_gateway(s, n, req, len, out);
    }
    const bool engine = n.role == sim_role::engine && !n.from_set;
    const bool has_extended = reach(s, n).extended;
    if (s->ecu.recording == nullptr) {
        n.session.security.strict = s->strict.load(std::memory_order_relaxed);
    }
    if (s->ecu.config.boot.on && !engine) {
        bool cleared = false;
        const uint32_t m =
            other_module(n.session.boot, s->nodes[0].session.boot.restart,
                         s->ecu.time_us, functional, req, len, out, &cleared);
        if (cleared) {
            return m;
        }
    }
    if (functional) {
        /* every module hears 0x7DF: it comes between a strict one's seed
         * and its key, and is no node's session's but a quieter's */
        ecuio_sim_security_between(n.session.security);
        if (ecuio_sim_session_functional(
                n.session, has_extended && n.session.memory.vin != nullptr,
                s->ecu.time_us, req, len)) {
            return 0;
        }
    } else if (s->ecu.recording == nullptr) {
        if (has_extended && len == 2 && req[0] == 0x10 && req[1] == 0x03 &&
            n.faults.session_refused != 0 &&
            ++n.counts.entries % n.faults.session_refused == 0) {
            return ecuio_sim_detail::refuse(0x10, 0x22, out);
        }
        if (n.session.extended && n.faults.session_lost != 0 &&
            ++n.counts.in_session % n.faults.session_lost == 0) {
            ecuio_sim_session_enter(n.session, 0x01);
        }
        bool handled = false;
        const uint32_t m =
            ecuio_sim_session_answer(n.session, has_extended, engine,
                                     s->ecu.time_us, req, len, out, &handled);
        if (handled) {
            return m;
        }
    }
    if (n.declared && !n.session.extended &&
        ecuio_sim_declared_gated(req, len)) {
        return ecuio_sim_detail::refuse(0x22, s->ecu.config.gated_nrc, out);
    }
    if (s->ecu.recording == nullptr && len > 0 &&
        req[0] == ECUIO_CODES_SERVICE) {
        return functional ? 0 : answer_codes(s, n, req, len, out);
    }
    if (s->ecu.recording == nullptr && len > 0 &&
        req[0] == ECUIO_CLEAR_UDS_SERVICE) {
        return clear_codes(s, n, req, len, functional, out);
    }
    if (n.from_set &&
        (n.role != sim_role::engine || (len > 0 && req[0] == 0x22))) {
        const ecuio_sim* self = s;
        return ecuio_sim_did_answer(
            *s->set, n.reply_id, req, len, functional,
            [self](uint32_t i) {
                return self->values[i].load(std::memory_order_relaxed);
            },
            out, ECUIO_SIM_REPLY_MAX);
    }
    if (n.role == sim_role::engine) {
        return ecuio_sim_answer(s->ecu, n.session, req, len, functional, out);
    }
    return ecuio_sim_module_answer(req, len, functional, out);
}

ecuio_sim_gateway_verdict route(ecuio_sim* s, const sim_node& n,
                                const uint8_t* req, bool functional)
{
    ecuio_sim_session& gw = s->nodes[s->gateway].session;
    const bool was = gw.security.unlocked != 0;
    const ecuio_sim_gateway_verdict v = ecuio_sim_gateway_route(
        s->ecu.config.gateway, gw, &s->gateway_tally.gated, n.reply_id, req,
        functional, s->ecu.time_us);
    ecuio_sim_gateway_count_route(s->gateway_tally, v, was, gw);
    publish_gateway(s);
    return v;
}

void publish_gateway(ecuio_sim* s)
{
    ecuio_sim_gateway_t v;
    ecuio_sim_gateway_view(s->ecu.config.gateway, s->nodes[s->gateway].session,
                           s->gateway_tally, s->ecu.time_us, &v);
    const std::lock_guard<std::mutex> lock(s->gateway_mutex);
    s->gateway_view = v;
}

/* The fate of n's reply to req, a clear and the fault counted */
ecuio_sim_fate decide(ecuio_sim* s, sim_node& n, const uint8_t* req,
                      uint32_t len, const uint8_t* reply, uint32_t reply_len)
{
    if (n.role == sim_role::engine && reply[0] == 0x44) {
        s->clears.fetch_add(1, std::memory_order_relaxed);
    }
    const ecuio_sim_fate fate =
        ecuio_sim_next_fate(n.faults, n.counts, req, len, reply_len);
    switch (fate) {
    case ecuio_sim_fate::silent:
        s->silent.fetch_add(1, std::memory_order_relaxed);
        break;
    case ecuio_sim_fate::late:
        s->late.fetch_add(1, std::memory_order_relaxed);
        break;
    case ecuio_sim_fate::pending:
        s->pending.fetch_add(1, std::memory_order_relaxed);
        break;
    case ecuio_sim_fate::bad_sequence:
        s->bad_sequence.fetch_add(1, std::memory_order_relaxed);
        break;
    case ecuio_sim_fate::stalled:
        s->stalled.fetch_add(1, std::memory_order_relaxed);
        break;
    case ecuio_sim_fate::intact:
        break;
    }
    return fate;
}

} // namespace ecuio_sim_impl

namespace {

/* A reply into the caller's entries, counted whether or not it fits: on
 * the node's reply ID, or the module's the gateway answers for */
void put_reply(ecuio_sim* sim, int64_t t, ecuio_sim_reply_t* replies,
               uint32_t capacity, uint32_t* n, const sim_node& node,
               uint32_t flags, int64_t delay_us, const uint8_t* data,
               uint32_t len)
{
    {
        const bool gateways = node.r.on_id != 0;
        const int64_t top = (std::numeric_limits<int64_t>::max)();
        log_event(sim, ECUIO_SIM_LOG_REPLY,
                  gateways ? node.r.on_id : node.reply_id,
                  t > top - delay_us ? top : t + delay_us,
                  flags | (gateways ? ECUIO_SIM_REPLY_GATEWAY : 0u), data, len);
    }
    if (*n < capacity) {
        ecuio_sim_reply_t& r = replies[*n];
        std::memset(&r, 0, sizeof r);
        const bool for_module = node.r.on_id != 0;
        r.reply_id = for_module ? node.r.on_id : node.reply_id;
        r.flags = flags | (for_module ? ECUIO_SIM_REPLY_GATEWAY : 0u);
        r.delay_us = delay_us;
        r.length = len;
        r.fc_us = node.timing.fc_us;
        r.cf_us = node.timing.cf_us;
        std::memcpy(r.data, data, len);
    }
    ++*n;
}

/* A busy node's way with a request at t (busy=): false when it answers
 * as usual, true when it ignores it or answered 7F <service> 21 */
bool ask_busy(ecuio_sim* sim, const sim_node& node, const uint8_t* request,
              int64_t t, ecuio_sim_reply_t* replies, uint32_t capacity,
              uint32_t* n)
{
    using ecuio_sim_timing::busy_mode;
    if (node.timing.busy == busy_mode::unset || t >= node.busy_until_us) {
        return false;
    }
    if (node.timing.busy == busy_mode::nrc21) {
        const uint8_t refusal[3] = {0x7F, request[0], 0x21};
        put_reply(sim, t, replies, capacity, n, node, 0, 0, refusal, sizeof refusal);
        sim->replies.fetch_add(1, std::memory_order_relaxed);
        sim->refused.fetch_add(1, std::memory_order_relaxed);
    }
    return true;
}

/* node's reply in node.r to an ask's request at t: drawn, its fate
 * decided, into replies at *n (counted past capacity), and its busy
 * window */
void ask_send(ecuio_sim* sim, sim_node& node, const uint8_t* request,
              uint32_t length, bool functional, int64_t t,
              ecuio_sim_reply_t* replies, uint32_t capacity, uint32_t* n)
{
    sim_sending& r = node.r;
    /* Drawn before the fate, so a fault never moves the next draws */
    const int64_t drawn =
        ecuio_sim_timing::sim_timing_draw(node.timing, node.rng);
    r.fate = decide(sim, node, request, length, r.data, r.len);
    uint32_t flags = 0;
    int64_t delay = drawn;
    switch (r.fate) {
    case ecuio_sim_fate::silent:
        return;
    case ecuio_sim_fate::pending: {
        const uint8_t wait[3] = {0x7F, request[0], 0x78};
        put_reply(sim, t, replies, capacity, n, node, ECUIO_SIM_REPLY_PENDING, 0, wait,
                  sizeof wait);
        delay = ecuio_sim_pending_wait_us(sim->ecu.config.pending_us,
                                          sim->ecu.config.pending_service,
                                          request[0]);
        if (!functional) {
            ecuio_sim_session_answers_after_pending(node.session,
                                                    sim->ecu.time_us + delay);
        }
        break;
    }
    case ecuio_sim_fate::late:
        flags = ECUIO_SIM_REPLY_LATE;
        delay = drawn + ECUIO_SIM_LATE_US;
        break;
    case ecuio_sim_fate::bad_sequence:
        flags = ECUIO_SIM_REPLY_BAD_SEQUENCE;
        break;
    case ecuio_sim_fate::stalled:
        flags = ECUIO_SIM_REPLY_STALLED;
        break;
    case ecuio_sim_fate::intact:
        break;
    }
    put_reply(sim, t, replies, capacity, n, node, flags, delay, r.data, r.len);
    sent(sim, r);
    /* As the bus holds it: a stalled reply's last frame waits too. Any
     * time from ECUIO_SIM_NOW up is an ask's, so the end saturates */
    int64_t span =
        delay + ecuio_sim_timing::frames_after_first_us(node.timing, r.len);
    if (r.fate == ecuio_sim_fate::stalled) {
        span += ECUIO_SIM_STALLED_US;
    }
    node.busy_until_us =
        t > (std::numeric_limits<int64_t>::max)() - span
            ? (std::numeric_limits<int64_t>::max)()
            : t + span;
}

/* The gateway's verdict on an ask's request for node, a module behind
 * it: true when it withholds it, its refusal put as the gateway's own
 * reply (its busy window, draw and fate) */
bool ask_gateway(ecuio_sim* sim, const sim_node& node, const uint8_t* request,
                 uint32_t length, bool functional, int64_t t,
                 ecuio_sim_reply_t* replies, uint32_t capacity, uint32_t* n)
{
    const ecuio_sim_gateway_verdict v = route(sim, node, request, functional);
    if (v.fate == ecuio_sim_gateway_fate::forward) {
        return false;
    }
    sim_node& gw = sim->nodes[sim->gateway];
    gw.r.on_id = node.reply_id;
    if (v.fate == ecuio_sim_gateway_fate::withhold &&
        !ask_busy(sim, gw, request, t, replies, capacity, n)) {
        std::memcpy(gw.r.data, v.out, sizeof v.out);
        gw.r.len = sizeof v.out;
        ask_send(sim, gw, request, length, functional, t, replies, capacity,
                 n);
    }
    return true;
}

/* node's answer to an ask's request at t into replies at *n, the
 * gateway's verdict first for a module behind it */
void ask_node(ecuio_sim* sim, sim_node& node, const uint8_t* request,
              uint32_t length, bool functional, int64_t t,
              ecuio_sim_reply_t* replies, uint32_t capacity, uint32_t* n)
{
    sim->requests.fetch_add(1, std::memory_order_relaxed);
    node.r.on_id = 0;
    if (node.behind && ask_gateway(sim, node, request, length, functional, t,
                                   replies, capacity, n)) {
        return;
    }
    if (ask_busy(sim, node, request, t, replies, capacity, n)) {
        return;
    }
    node.r.len = answer(sim, node, request, length, functional, node.r.data);
    if (node.r.len != 0) {
        ask_send(sim, node, request, length, functional, t, replies, capacity,
                 n);
    }
}

/* An ask's clock catches up at most this much a call, tick by tick; a
 * longer step moves the ECU's time without stepping the drive cycle
 * through it */
constexpr int64_t kCatchUpUs = 3600LL * 1000000;

/* A read recording judged: a stretch that played no row, a store past
 * its range or no engine reply sets the detail and is refused */
bool loaded_whole(const ecuio_sim_recording& rec,
                  const ecuio_stretch::stretch& stretch, bool none_played,
                  uint64_t first_us, uint64_t last_us)
{
    if (none_played) {
        char why[192];
        ecuio_stretch::describe_empty(stretch, first_us, last_us, why,
                                      sizeof why);
        ecuio_detail_set("%s", why);
        return false;
    }
    if (rec.full) {
        ecuio_detail_set("the recording's replies from the engine ECU "
                         "(0x7E8) come to more than 4 GiB, past what "
                         "the simulated ECU keeps");
        return false;
    }
    if (rec.replies.empty()) {
        ecuio_detail_set(stretch.given()
                             ? "the stretch holds no reply from the "
                               "engine ECU (0x7E8) to answer with"
                             : "the recording holds no reply from the "
                               "engine ECU (0x7E8) to answer with");
        return false;
    }
    return true;
}

} // namespace

ecuio_status_t ecuio_sim_load_recording(const std::string& path,
                                        ecuio_sim_recording* out,
                                        const ecuio_stretch::stretch& stretch)
{
    using namespace ecuio_frames_csv;
    try {
        std::string file = path;
        to_file(file);
        native_path native;
        if (!native.set(file)) {
            ecuio_detail_set("couldn't open the recording's frames.csv");
            return ECUIO_ERR_LOAD_FAILED;
        }
        const std::unique_ptr<FILE, int (*)(FILE*)> f(native.open(),
                                                      &std::fclose);
        if (f == nullptr) {
            ecuio_detail_set("couldn't open the recording's frames.csv");
            return ECUIO_ERR_LOAD_FAILED;
        }
        std::vector<char> line(kLineMax + 2);
        const std::unique_ptr<ecuio_frame_t> frame(new ecuio_frame_t());
        if (!read_header(f.get(), line)) {
            return ECUIO_ERR_LOAD_FAILED;
        }
        ecuio_sim_recording rec;
        row prev, cur;
        uint64_t at_us = 0, rows = 0, played = 0, line_no = 1;
        uint64_t first_us = 0, last_us = 0;
        bool too_long = false;
        bool torn = false;
        ecuio_stretch::cursor in(stretch);
        while (read_line(f.get(), line, &too_long, &torn)) {
            ++line_no;
            if (torn) {
                break; /* a write cut short: left out (ADR-0049) */
            }
            const char* why = nullptr;
            if (too_long) {
                why = "the line is longer than any frame's row";
            } else if (!parse_row(line.data(), &cur, frame.get(), &why)) {
                /* why is set */
            }
            if (why != nullptr) {
                ecuio_detail_set("frames.csv line %llu: %s",
                                 static_cast<unsigned long long>(line_no), why);
                return ECUIO_ERR_LOAD_FAILED;
            }
            if (rows == 0) {
                first_us = cur.host_us;
            }
            last_us = cur.host_us;
            ++rows;
            if (!in.plays(cur.host_us)) {
                continue;
            }
            if (played > 0) {
                at_us += step_us(prev, cur);
            }
            prev = cur;
            ++played;
            ecuio_sim_recording_take(rec, static_cast<int64_t>(at_us), *frame);
        }
        if (!loaded_whole(rec, stretch, rows > 0 && played == 0, first_us,
                          last_us)) {
            return ECUIO_ERR_LOAD_FAILED;
        }
        *out = std::move(rec);
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    return ECUIO_OK;
}

extern "C" {

ecuio_status_t ecuio_sim_create(const char* uri, const char* ifname,
                                ecuio_sim_t** out)
{
    return ecuio_sim_create_with(uri, ifname, 0, out);
}

ecuio_status_t ecuio_sim_create_with(const char* uri, const char* ifname,
                                     uint32_t options, ecuio_sim_t** out)
{
    return ecuio_sim_create_logged(uri, ifname, options, nullptr, nullptr, out);
}

ecuio_status_t ecuio_sim_create_logged(const char* uri, const char* ifname,
                                       uint32_t options,
                                       ecuio_sim_log_callback_t callback,
                                       void* user_data, ecuio_sim_t** out)
{
    ecuio_detail_clear();
    if (uri == nullptr || ifname == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out = nullptr;
    if ((options & ~ECUIO_SIM_ALLOW_DESK_BUS) != 0) {
        ecuio_detail_set("option bits 0x%x aren't the simulated ECU's",
                         options & ~ECUIO_SIM_ALLOW_DESK_BUS);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    sim_plan p;
    const ecuio_status_t planned = plan_sim(uri, false, &p);
    if (planned != ECUIO_OK) {
        return planned;
    }
#if !ECUIO_HAVE_SOCKETCAN
    (void)callback;
    (void)user_data;
    ecuio_detail_set("the simulated ECU needs Linux, whose vcan is a "
                     "virtual CAN bus");
    return ECUIO_ERR_NO_TRANSPORT;
#else
    std::unique_ptr<ecuio_sim> s;
    const ecuio_status_t built = build_sim(p, &s);
    if (built != ECUIO_OK) {
        return built;
    }
    // trap: set before open_bus starts the worker, or its first event is lost
    s->log = callback;
    s->log_user = callback != nullptr ? user_data : nullptr;
    s->logging.store(callback != nullptr, std::memory_order_release);
    const ecuio_status_t opened = open_bus(s.get(), ifname, options);
    if (opened != ECUIO_OK) {
        return opened;
    }
    *out = s.release();
    return ECUIO_OK;
#endif
}

ecuio_status_t ecuio_sim_create_unbound(const char* uri, uint32_t options,
                                        ecuio_sim_t** out)
{
    ecuio_detail_clear();
    if (uri == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    *out = nullptr;
    if (options != 0) {
        ecuio_detail_set("option bits 0x%x aren't an unbound sim's", options);
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    sim_plan p;
    const ecuio_status_t planned = plan_sim(uri, true, &p);
    if (planned != ECUIO_OK) {
        return planned;
    }
    std::unique_ptr<ecuio_sim> s;
    const ecuio_status_t built = build_sim(p, &s);
    if (built != ECUIO_OK) {
        return built;
    }
    s->unbound = true;
    s->created = std::chrono::steady_clock::now();
    *out = s.release();
    return ECUIO_OK;
}

ecuio_status_t ecuio_sim_ask(ecuio_sim_t* sim, uint32_t request_id,
                             const uint8_t* request, uint32_t length,
                             int64_t time_us, ecuio_sim_reply_t* replies,
                             uint32_t capacity, uint32_t* count)
{
    ecuio_detail_clear();
    if (sim == nullptr || request == nullptr || count == nullptr ||
        (replies == nullptr && capacity > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (!sim->unbound) {
        ecuio_detail_set("this simulated ECU answers on its bus; "
                         "ecuio_sim_create_unbound makes one to ask");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (length == 0 || length > ECUIO_ISOTP_MAX) {
        ecuio_detail_set("a request is 1 to %u bytes, not %u",
                         static_cast<unsigned>(ECUIO_ISOTP_MAX),
                         static_cast<unsigned>(length));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (time_us < ECUIO_SIM_NOW) {
        ecuio_detail_set("time_us counts from create, or is ECUIO_SIM_NOW");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    int64_t t = time_us;
    if (t == ECUIO_SIM_NOW) {
        t = static_cast<int64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - sim->created)
                .count());
    }
    t = t < sim->ask_us ? sim->ask_us : t;
    sim->ask_us = t;
    ecuio_sim_ecu& e = sim->ecu;
    if (t - e.time_us > kCatchUpUs) {
        e.time_us += (t - e.time_us - kCatchUpUs) / ECUIO_SIM_TICK_US *
                     ECUIO_SIM_TICK_US;
    }
    /* A difference, never a sum: t may be within a tick of the end */
    while (t - e.time_us >= ECUIO_SIM_TICK_US) {
        ecuio_sim_tick(e);
    }

    uint32_t n = 0;
    const bool functional = request_id == ECUIO_SIM_FUNCTIONAL_ID;
    bool heard = false;
    for (int i = 0; i < sim->node_count; ++i) {
        sim_node& node = sim->nodes[i];
        if (functional ? node.role == sim_role::gateway
                       : request_id != node.request_id) {
            continue; /* the gateway hears no functional request */
        }
        if (!heard) {
            heard = true;
            log_event(sim, ECUIO_SIM_LOG_REQUEST, request_id, t, 0, request,
                      length);
        }
        ask_node(sim, node, request, length, functional, t, replies, capacity,
                 &n);
    }
    *count = n;
    return ECUIO_OK;
}

ecuio_status_t ecuio_sim_get_stats(const ecuio_sim_t* sim,
                                   ecuio_sim_stats_t* out)
{
    if (sim == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    std::memset(out, 0, sizeof *out);
    out->requests = sim->requests.load(std::memory_order_relaxed);
    out->replies = sim->replies.load(std::memory_order_relaxed);
    out->refused = sim->refused.load(std::memory_order_relaxed);
    out->silent = sim->silent.load(std::memory_order_relaxed);
    out->late = sim->late.load(std::memory_order_relaxed);
    out->bad_sequence = sim->bad_sequence.load(std::memory_order_relaxed);
    out->stalled = sim->stalled.load(std::memory_order_relaxed);
    out->unflowed = sim->unflowed.load(std::memory_order_relaxed);
    out->clears = sim->clears.load(std::memory_order_relaxed);
    out->pending = sim->pending.load(std::memory_order_relaxed);
    out->flags = sim->flags.load(std::memory_order_acquire);
    return ECUIO_OK;
}

ecuio_status_t ecuio_sim_set_log(ecuio_sim_t* sim,
                                 ecuio_sim_log_callback_t callback,
                                 void* user_data)
{
    if (sim == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    const std::lock_guard<std::recursive_mutex> lock(sim->log_mutex);
    sim->log = callback;
    sim->log_user = user_data;
    sim->logging.store(callback != nullptr, std::memory_order_release);
    return ECUIO_OK;
}

ecuio_status_t ecuio_sim_get_gateway(const ecuio_sim_t* sim,
                                     ecuio_sim_gateway_t* out)
{
    ecuio_detail_clear();
    if (sim == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (sim->gateway < 0) {
        ecuio_detail_set("the simulated ECU has no gateway (no gateway= in "
                         "its URI)");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::lock_guard<std::mutex> lock(sim->gateway_mutex);
    *out = sim->gateway_view;
    return ECUIO_OK;
}

ecuio_status_t ecuio_sim_get_gateway_override(const ecuio_sim_t* sim,
                                              uint32_t index,
                                              ecuio_sim_gateway_override_t* out)
{
    ecuio_detail_clear();
    if (sim == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (sim->gateway < 0) {
        ecuio_detail_set("the simulated ECU has no gateway (no gateway= in "
                         "its URI)");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_sim_gateway_config& g = sim->ecu.config.gateway;
    if (index >= g.entry_count) {
        ecuio_detail_set("the gateway has %u route= entries for a service "
                         "or a module",
                         static_cast<unsigned>(g.entry_count));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    bool unlocked = false;
    {
        const std::lock_guard<std::mutex> lock(sim->gateway_mutex);
        unlocked = (sim->gateway_view.flags & ECUIO_SIM_GATEWAY_UNLOCKED) != 0;
    }
    ecuio_sim_gateway_override_of(g, index, unlocked, out);
    return ECUIO_OK;
}

#ifdef ECUIO_TEST_SEAMS
void ecuio_sim_test_set_strict(ecuio_sim_t* sim, int on)
{
    if (sim != nullptr) {
        sim->strict.store(on != 0, std::memory_order_relaxed);
    }
}
#endif

ecuio_status_t ecuio_sim_set_value(ecuio_sim_t* sim, uint16_t signal_id,
                                   double value)
{
    ecuio_detail_clear();
    if (sim == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (sim->set == nullptr) {
        ecuio_detail_set("the simulated ECU answers no profile's DIDs "
                         "(no profile= in its URI)");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    for (uint32_t i = 0; i < sim->set->count; ++i) {
        const ecuio_signal_def_t& d = sim->set->defs[i];
        if (d.id != signal_id || !ecuio_sim_did_def(d)) {
            continue;
        }
        uint32_t raw = 0;
        if (!ecuio_sim_raw_for(d, value, &raw)) {
            ecuio_detail_set(ecuio_sim_text_def(d)
                                 ? "signal %u is text: it answers its name"
                                 : "signal %u's field can't hold that value",
                             static_cast<unsigned>(signal_id));
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
        sim->values[i].store(value, std::memory_order_relaxed);
        return ECUIO_OK;
    }
    ecuio_detail_set("signal %u isn't a Service 22 DID's field of the profile",
                     static_cast<unsigned>(signal_id));
    return ECUIO_ERR_INVALID_ARGUMENT;
}

void ecuio_sim_destroy(ecuio_sim_t* sim)
{
    if (sim == nullptr) {
        return;
    }
#if ECUIO_HAVE_SOCKETCAN
    if (!sim->unbound) {
        close_bus(sim);
    }
#endif
    delete sim;
}

} // extern "C"
