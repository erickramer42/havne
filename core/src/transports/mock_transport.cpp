// File/layer: core/src/transports/mock_transport.cpp | C++17, Qt-free, CI-validated headless build
// Testing: UNIT: CoreTest (test_core)

#include "bounded_text.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "session.h"
#include "ecuio/signals.h"
#include "ecuio/signal_sets.h"
#include "mock_drive_cycle.h"
#include "mock_ecu.h"
#include "mock_pids.h"
#include "mock_real.h"
#include "request/request_did_read.h"
#include "request/request_monitor_read.h"
#include "request/request_raw.h"
#include "host_clock.h"
#include "request/request_setup.h"
#include "consent_gate.h"
#include "sim/sim_session.h"
#include "status_guard.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>

namespace {

/* One drive-cycle step per frame, so the interval must match
 * ecuio_mock::kTickS. */
constexpr uint32_t DEFAULT_FRAME_INTERVAL_MS = 50;
constexpr uint32_t kMockDiagId = 0x18FF0C00u;

#ifdef ECUIO_TEST_SEAMS
constexpr unsigned long START_TICK_MOST = 1000000;

unsigned long seam_number(const char* name)
{
    unsigned long n = 0;
#ifdef _WIN32
    char* v = nullptr;
    size_t len = 0;
    if (_dupenv_s(&v, &len, name) == 0 && v != nullptr) {
        n = std::strtoul(v, nullptr, 10);
    }
    std::free(v);
#else
    const char* v = std::getenv(name);
    n = v != nullptr ? std::strtoul(v, nullptr, 10) : 0;
#endif
    return n;
}
#endif

uint32_t frame_interval_ms()
{
#ifdef ECUIO_TEST_SEAMS
    const unsigned long ms = seam_number("ECUIO_MOCK_INTERVAL_MS");
    if (ms >= 1 && ms < DEFAULT_FRAME_INTERVAL_MS) {
        return static_cast<uint32_t>(ms);
    }
#endif
    return DEFAULT_FRAME_INTERVAL_MS;
}

uint32_t start_tick()
{
#ifdef ECUIO_TEST_SEAMS
    const unsigned long n = seam_number("ECUIO_MOCK_START_TICK");
    if (n <= START_TICK_MOST) {
        return static_cast<uint32_t>(n);
    }
#endif
    return 0;
}

} // namespace

struct ecuio_mock_transport {
    std::atomic<bool> stop_requested{false};
    std::thread worker;
    ecuio_session_t* session = nullptr;   // Need this for dispatch
    uint32_t interval_ms = DEFAULT_FRAME_INTERVAL_MS;
    uint64_t frame_counter = 0;
    /* Session epoch, captured at attach (inside session_create).
     * Written once before the worker spawns and read-only after, so
     * thread creation publishes it; no further synchronization. */
    host_clock::time_point epoch{};
    /* The drive cycle, inside the simulated ECU that answers Service 01
     * from it (mock_pids.h): the worker's alone once it starts */
    ecuio_sim_ecu car;
    ecuio_mock_pids pids;  /* the set's PIDs the ECU answers: attach's */
    ecuio_frame_t reply{}; /* the worker's, for each PID's reply */
    /* The simulated ECU's diagnostics (mock_ecu.h): an engine asking
     * only the list, read once at attach and again on each Read again
     * or clear, and the codes of 0x19 on request; it asks no list under
     * ?diagnose=0. Attach's, then the worker's alone. */
    std::unique_ptr<ecuio_request_engine> diag;
    bool diagnose = true;
    uint32_t codes_published = 0;
    ecuio_mock_ecu ecu;          /* car's engine, cleared or not */
    int64_t diag_now_us = 0;     /* the engine's clock (mock_ecu.h) */
    uint32_t diag_seen = 0;      /* ecuio_take_diag_request's count */
    uint32_t clear_seen = 0;     /* ecuio_take_clear_requests' count */
    uint32_t diag_published = 0; /* the report's last generation out */
    /* The channels: the engine ECU's first, then each other the set
     * declares (attach's, read-only after) */
    uint32_t channels = 1;
    uint32_t rx_ids[ECUIO_MAX_CHANNELS] = {ECUIO_MOCK_ECU_RX_ID};
    uint32_t tx_ids[ECUIO_MAX_CHANNELS] = {ECUIO_MOCK_ECU_TX_ID};
    bool session_off = false;
    uint32_t gated_shut = 0; /* channels refusing their gated DIDs */
    bool real = false;
};

namespace {

void answer_dids(ecuio_mock_transport* t, uint64_t timestamp_us);
void send_real_quiet(ecuio_mock_transport* t, uint64_t timestamp_us);

/* Whether the set reads a Service 01 PID */
bool reads_pids(const ecuio_signal_set_t* set)
{
    for (uint32_t i = 0;
         set != nullptr && set->defs != nullptr && i < set->count; ++i) {
        if (ecuio_service01_keyed(set->defs[i])) {
            return true;
        }
    }
    return false;
}

/* The engine ECU's channel, then each other the set declares, once
 * each. False when they pass ECUIO_MAX_CHANNELS: a set that declares
 * that many and not the engine ECU's among them. */
bool take_channels(ecuio_mock_transport* t, const ecuio_signal_set_t* set)
{
    uint32_t rx[ECUIO_MAX_CHANNELS] = {};
    uint32_t tx[ECUIO_MAX_CHANNELS] = {};
    const uint32_t n = ecuio_resolve_channels(set, request_params{}, rx, tx);
    for (uint32_t i = 0; i < n; ++i) {
        bool seen = false;
        for (uint32_t k = 0; k < t->channels; ++k) {
            seen = seen || t->rx_ids[k] == rx[i];
        }
        if (seen) {
            continue;
        }
        if (t->channels == ECUIO_MAX_CHANNELS) {
            return false;
        }
        t->rx_ids[t->channels] = rx[i];
        t->tx_ids[t->channels] = tx[i];
        ++t->channels;
    }
    return true;
}

/* Walks each channel's supported-PID bitmaps (the simulated engine ECU's
 * on the first, an ECU listing no data PID on each other), hands the
 * session each one's support report and keeps the set's PIDs the engine
 * ECU answers, which the worker sends: core lists the set's other
 * Service 01 signals as unsupported (ADR-0039), so a front end
 * says they aren't sent rather than waiting for them. The engine is the
 * caller's to drop after: nothing is asked again. BAD_URI, with its
 * detail, for a set that asks the engine ECU more than a module's most:
 * the signals of no declared ECU are the engine ECU's here, and the
 * first declared ECU's where registration counted them. */
ecuio_status_t walk_pids(ecuio_mock_transport* t, ecuio_request_engine* probe)
{
    const ecuio_signal_set_t* set = t->session->active_signal_set;
    /* The table sized from the set, as a requesting attach sizes its own
     * (ecuio_build_requests); one past a rotation's most only counts, so
     * its rows need no pool row */
    std::vector<uint32_t> rows;
    ecuio_derived derived;
    const ecuio_status_t sized = ecuio_guard([&] {
        rows.assign(set != nullptr && set->defs != nullptr ? set->count : 0,
                    ECUIO_ROW_NONE);
        return ECUIO_OK;
    });
    if (sized != ECUIO_OK) {
        return sized;
    }
    switch (
        ecuio_engine_plan(set, t->rx_ids, t->channels, rows.data(), &derived)) {
    case ecuio_plan_result::out_of_memory:
        return ECUIO_ERR_OUT_OF_MEMORY;
    case ecuio_plan_result::module_full:
        ecuio_detail_set("the profile asks the mock's engine ECU (0x%03X) "
                         "more than %u requests: the mock reads the signals "
                         "of no declared ECU as the engine ECU's",
                         static_cast<unsigned>(t->rx_ids[0]),
                         static_cast<unsigned>(ECUIO_MODULE_MAX_REQUESTS));
        return ECUIO_ERR_BAD_URI;
    case ecuio_plan_result::ok:
        break;
    }
    if (!ecuio_engine_init(probe, t->channels, derived.total)) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    if (derived.total > ECUIO_PROFILE_MAX_REQUESTS) {
        ecuio_engine_pick_only(probe);
    }
    (void)ecuio_engine_derive_planned(probe, set, t->rx_ids, t->channels,
                                      rows.data());
    int64_t now_us = 0;
    ecuio_engine_probe(probe);
    ecuio_mock_pid_walk(
        probe, 0,
        [t](const uint8_t* req, uint32_t len, uint8_t* out) {
            return ecuio_sim_answer(t->car, req, len, false, out);
        },
        &now_us);
    for (uint32_t c = 1; c < t->channels; ++c) {
        ecuio_mock_pid_walk(probe, c, ecuio_mock_no_pid_reply, &now_us);
    }
    for (uint32_t c = 0; c < t->channels; ++c) {
        uint32_t published = 0;
        ecuio_publish_support(t->session, *probe, c, t->rx_ids[c], published);
    }
    ecuio_mock_pids_of(set, t->car, &t->pids);
    return ECUIO_OK;
}

/* Reads the simulated ECU's diagnostics to their end and hands the
 * report to the session */
void read_diagnostics(ecuio_mock_transport* t)
{
    ecuio_mock_ecu_read(t->diag.get(), &t->ecu, &t->diag_now_us);
    ecuio_publish_diagnostics(t->session, *t->diag, 0, ECUIO_MOCK_ECU_RX_ID,
                              t->diag_published);
}

/* The engine ECU's read on the engine; every other module, which the
 * mock doesn't simulate, ends its read at once with no answer */
void read_codes(ecuio_mock_transport* t)
{
    ecuio_take_codes_requests(t->session, t->diag.get());
    if (ecuio_engine_codes_asks(t->diag->chans[0])) {
        ecuio_mock_ecu_read(t->diag.get(), &t->ecu, &t->diag_now_us);
    }
    ecuio_publish_module_codes(t->session, *t->diag, 0, ECUIO_MOCK_ECU_RX_ID,
                               t->codes_published);
    ecuio_session_t* s = t->session;
    for (uint32_t c = 1; c < t->channels; ++c) {
        uint32_t id = 0;
        uint8_t mask = 0;
        {
            std::lock_guard<std::mutex> lock(s->codes.mutex);
            if (s->codes.asked[c] == s->codes.taken[c]) {
                continue;
            }
            id = s->codes.taken[c] = s->codes.asked[c];
            mask = s->codes.mask[c];
        }
        std::lock_guard<std::mutex> lock(s->support_mutex);
        if (c >= s->codes.reports.size()) {
            continue;
        }
        ecuio_module_codes_t& r = s->codes.reports[c];
        const uint32_t generation = r.generation + 3;
        r = ecuio_module_codes_t{};
        r.rx_id = t->rx_ids[c];
        r.generation = generation;
        r.read_id = id;
        r.mask = mask != 0 ? mask : uint8_t{ECUIO_MODULE_CODES_MASK_DEFAULT};
        r.count_outcome = ECUIO_DIAG_UNANSWERED;
        r.list_outcome = ECUIO_DIAG_UNANSWERED;
        r.flags = ECUIO_MODULE_CODES_COMPLETE;
    }
}

void read_dids(ecuio_mock_transport* t)
{
    ecuio_request_engine* e = t->diag.get();
    ecuio_take_did_read(t->session, e, t->diag_now_us);
    const ecuio_engine_talk_state& talk = e->chans[0].talk;
    if (!talk.offered && !talk.out) {
        return;
    }
    ecuio_mock_ecu_read(e, &t->ecu, &t->diag_now_us,
                        [t, e](const uint8_t* reply, uint32_t n) {
                            ecuio_did_read_frame(t->session, e, 0, reply, n);
                        });
    ecuio_take_did_read(t->session, e, t->diag_now_us);
}

void read_raw(ecuio_mock_transport* t)
{
    ecuio_request_engine* e = t->diag.get();
    ecuio_take_raw(t->session, e, t->diag_now_us);
    const ecuio_engine_talk_state& talk = e->chans[0].talk;
    if (!talk.offered && !talk.out) {
        return;
    }
    ecuio_mock_ecu_read(e, &t->ecu, &t->diag_now_us,
                        [t, e](const uint8_t* reply, uint32_t n) {
                            ecuio_raw_frame(t->session, e, 0, reply, n);
                        });
    ecuio_take_raw(t->session, e, t->diag_now_us);
}

void read_monitors(ecuio_mock_transport* t)
{
    ecuio_request_engine* e = t->diag.get();
    for (int step = 0; step < 512 && ecuio_monitor_running(t->session);
         ++step) {
        ecuio_take_monitor_read(t->session, e, t->diag_now_us);
        const ecuio_engine_talk_state& talk = e->chans[0].talk;
        if (talk.offered || talk.out) {
            ecuio_mock_ecu_read(e, &t->ecu, &t->diag_now_us,
                                [t, e](const uint8_t* reply, uint32_t n) {
                                    ecuio_monitor_read_frame(t->session, e, 0,
                                                             reply, n);
                                });
        }
        ecuio_take_monitor_read(t->session, e, t->diag_now_us);
    }
}

bool start_diagnostics(ecuio_mock_transport* impl, ecuio_session_t* session)
{
    impl->ecu.engine = &impl->car.car;
    if (!ecuio_engine_init(impl->diag.get(), 1)) {
        return false;
    }
    if (impl->diagnose) {
        ecuio_engine_diagnose(impl->diag.get(), ecuio_obd2_signal_set());
        read_diagnostics(impl);
    }
    session->codes.askable = true;
    return true;
}

void mock_worker(ecuio_mock_transport* t)
{
    const auto interval = std::chrono::milliseconds(t->interval_ms);
    /* Each tick is due one interval after the last one was due, not after
     * it ended: Windows rounds a sleep up to its 15.6 ms timer step, so a
     * plain 50 ms sleep ticks every ~62 ms and the drive cycle, whose
     * physics advance kTickS per frame, plays at 80 % against the frames'
     * own timestamps. A worker a whole interval behind (a stall, a
     * debugger) restarts the schedule rather than bursting to catch up. */
    auto due = std::chrono::steady_clock::now();

    while (!t->stop_requested.load()) {
        ecuio_frame_t frame{};
        /* Session-relative and monotonic, per the core.h contract. */
        frame.timestamp_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                host_clock::now() - t->epoch).count());
        frame.data_length = ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN_V2;

        /* Every 16th frame is a 29-bit "diagnostic" frame carrying the
         * same payload. It exercises FLAG_EXTENDED, and because decode
         * is gated on message ID, it proves unrelated IDs are rejected. */
        if ((t->frame_counter % 16) == 0) {
            frame.flags = ECUIO_FRAME_FLAG_EXTENDED | ECUIO_FRAME_FLAG_FD;
            frame.arbitration_id = kMockDiagId;
        } else {
            frame.flags = ECUIO_FRAME_FLAG_FD;
            frame.arbitration_id = ECUIO_MOCK_TELEMETRY_ARB_ID;
        }

        ecuio_sim_tick(t->car);
        ecuio_mock::encode_payload(t->car.car, frame.data);
        t->frame_counter++;

        ecuio_session_dispatch_callbacks(t->session, &frame);
        if (t->real) {
            send_real_quiet(t, frame.timestamp_us);
        }
        answer_dids(t, frame.timestamp_us);
        t->car.cleared = t->ecu.cleared;
        ecuio_mock_pid_replies(t->car, t->pids, frame.timestamp_us, &t->reply,
                               [t](const ecuio_frame_t* f) {
                                   ecuio_session_dispatch_callbacks(t->session,
                                                                    f);
                               });
        if (t->diag) {
            const uint32_t before = t->diag->chans[0].diag.generation;
            ecuio_take_diag_request(t->session, t->diag.get(), t->diag_seen);
            ecuio_take_clear_requests(t->session, t->diag.get(),
                                      &t->clear_seen);
            if (t->diag->chans[0].diag.generation != before ||
                ecuio_engine_clear_on(t->diag->chans[0])) {
                read_diagnostics(t);
            }
            read_codes(t);
            read_dids(t);
            read_raw(t);
            read_monitors(t);
        }
        due += interval;
        const auto now = std::chrono::steady_clock::now();
        if (due < now) {
            due = now;
        }
        std::this_thread::sleep_until(due);
    }
    if (t->diag) {
        ecuio_raw_end(t->session, t->diag.get());
    }
}

/* Whether set's def i is the first of its 62 <DID> reply */
bool first_did(const ecuio_signal_set_t* set, uint32_t i)
{
    const ecuio_signal_def_t& d = set->defs[i];
    if (d.mux_offset != 0 || d.mux_length != 3 || (d.mux_key >> 16) != 0x62u) {
        return false;
    }
    for (uint32_t j = 0; j < i; ++j) {
        if (set->defs[j].message_id == d.message_id &&
            set->defs[j].mux_length == 3 && set->defs[j].mux_key == d.mux_key) {
            return false;
        }
    }
    return true;
}

bool did_gated(const ecuio_signal_def_t& d)
{
    const uint8_t req[3] = {0x22, static_cast<uint8_t>(d.mux_key >> 8),
                            static_cast<uint8_t>(d.mux_key)};
    return ecuio_sim_declared_gated(req, 3);
}

bool shut(const ecuio_mock_transport* t, const ecuio_signal_def_t& d)
{
    if (t->real && d.mux_key == ECUIO_MOCK_REAL_REFUSED_KEY) {
        return true;
    }
    for (uint32_t c = 0; c < t->channels; ++c) {
        if (t->rx_ids[c] == d.message_id) {
            return ((t->gated_shut >> c) & 1u) != 0 && did_gated(d);
        }
    }
    return false;
}

uint8_t declared_of(const ecuio_signal_set_t* set, uint32_t rx)
{
    uint8_t declared = ECUIO_CHANNEL_SESSION_NONE;
    for (uint32_t k = 0; set != nullptr && k < set->channel_count; ++k) {
        if (set->channels[k].rx_id == rx) {
            declared = set->channels[k].session;
        }
    }
    return declared;
}

/* Under uds-generic (ADR-0020) the mock answers every DID of the session's
 * set each tick, as the J2534 transport would deliver it: 62 <DID> and the
 * tick count in a number's width (big-endian, as the defs read), four bytes
 * of it for a hex def, a line naming the DID and tick for a text def.
 * The set is written once before the worker starts (core.cpp): no lock.
 * The mock set has no such def, so mock:// is unchanged. */
void answer_dids(ecuio_mock_transport* t, uint64_t timestamp_us)
{
    const ecuio_signal_set_t* set = t->session->active_signal_set;
    if (set == nullptr || set->defs == nullptr) {
        return;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        const ecuio_signal_def_t& d = set->defs[i];
        if (!first_did(set, i) || shut(t, d)) {
            continue;
        }
        ecuio_frame_t frame{};
        frame.timestamp_us = timestamp_us;
        frame.arbitration_id = d.message_id;
        frame.flags = (d.message_id > 0x7FFu) ? ECUIO_FRAME_FLAG_EXTENDED : 0u;
        frame.data[0] = 0x62;
        frame.data[1] = static_cast<uint8_t>(d.mux_key >> 8);
        frame.data[2] = static_cast<uint8_t>(d.mux_key);
        const uint64_t tick = t->frame_counter;
        uint16_t n = 3;
        if (d.kind == ECUIO_VALUE_TEXT) {
            size_t at = n;
            ecuio_append_text(reinterpret_cast<char*>(frame.data),
                              sizeof(frame.data), at, "MOCK %04X #%llu",
                              static_cast<unsigned>(d.mux_key & 0xFFFFu),
                              static_cast<unsigned long long>(tick));
            n = static_cast<uint16_t>(at);
        } else {
            const uint32_t bytes = (d.kind == ECUIO_VALUE_HEX) ? 4u
                                 : (d.bit_length + 7u) / 8u;
            for (uint32_t b = 0; b < bytes; ++b) {
                frame.data[n++] = static_cast<uint8_t>(
                    tick >> (8 * (bytes - 1 - b)));
            }
        }
        frame.data_length = n;
        ecuio_session_dispatch_callbacks(t->session, &frame);
    }
}

void refuse_real_did(ecuio_mock_transport* t)
{
    std::lock_guard<std::mutex> lock(t->session->support_mutex);
    if (t->session->support.empty()) {
        return;
    }
    ecuio_channel_support_t& s = t->session->support[0];
    for (uint32_t k = ECUIO_SUPPORT_MAX_DROPPED - 1; k > 0; --k) {
        s.dropped_list[k] = s.dropped_list[k - 1];
    }
    ecuio_dropped_request_t& r = s.dropped_list[0];
    r = ecuio_dropped_request_t{};
    r.request[0] = 0x22;
    r.request[1] = static_cast<uint8_t>(ECUIO_MOCK_REAL_REFUSED_KEY >> 8);
    r.request[2] = static_cast<uint8_t>(ECUIO_MOCK_REAL_REFUSED_KEY);
    r.length = 3;
    r.reason = ECUIO_DROP_NOT_SUPPORTED;
    r.nrc = 0x31;
    ++s.requests;
    ++s.dropped;
    s.generation += 1;
}

void send_real_quiet(ecuio_mock_transport* t, uint64_t timestamp_us)
{
    if (t->frame_counter > ECUIO_MOCK_REAL_QUIET_AFTER) {
        return;
    }
    const ecuio_mock::DriveCycle& car = t->car.car;
    const auto byte = [](float v) {
        return static_cast<uint8_t>(v < 0.0f ? 0.0f : v > 255.0f ? 255.0f : v);
    };
    ecuio_frame_t frame{};
    frame.timestamp_us = timestamp_us;
    frame.arbitration_id = ECUIO_MOCK_REAL_ARB_ID;
    frame.flags = ECUIO_FRAME_FLAG_FD;
    frame.data_length = 2;
    frame.data[0] = byte(car.load_pct * 2.55f * 0.6f);
    frame.data[1] = byte(car.iat_c + 40.0f + car.load_pct * 0.2f);
    ecuio_session_dispatch_callbacks(t->session, &frame);
}

/* Held for the session's life, or its gated DIDs refused as a car's */
void hold_session(ecuio_mock_transport* t, uint32_t c, bool starting)
{
    const ecuio_signal_set_t* set = t->session->active_signal_set;
    const uint8_t declared = declared_of(set, t->rx_ids[c]);
    if (declared == ECUIO_CHANNEL_SESSION_NONE) {
        return;
    }
    bool standard = false;
    for (uint32_t i = 0; set->defs != nullptr && i < set->count; ++i) {
        standard = standard || (ecuio_service01_keyed(set->defs[i]) &&
                                set->defs[i].message_id == t->rx_ids[c]);
    }
    uint8_t idle = ECUIO_SESSION_IDLE_NONE;
    if (declared != ECUIO_CHANNEL_SESSION_EXTENDED) {
        idle = ECUIO_SESSION_IDLE_DEFAULT;
    } else if (t->session_off) {
        idle = ECUIO_SESSION_IDLE_OFF;
    } else if (standard) {
        idle = ECUIO_SESSION_IDLE_STANDARD;
    } else if (!ecuio_declared_session_allowed(t->session, c)) {
        idle = ECUIO_SESSION_IDLE_NOT_ALLOWED;
    }
    const bool held = declared == ECUIO_CHANNEL_SESSION_EXTENDED &&
                      idle == ECUIO_SESSION_IDLE_NONE;
    if (starting && !held && declared == ECUIO_CHANNEL_SESSION_EXTENDED) {
        t->gated_shut |= 1u << c;
    }
    std::lock_guard<std::mutex> lock(t->session->support_mutex);
    if (c >= t->session->support.size()) {
        return;
    }
    ecuio_channel_support_t& s = t->session->support[c];
    s.rx_id = t->rx_ids[c];
    s.generation += 1;
    s.session_asked = held ? uint8_t{ECUIO_SESSION_EXTENDED} : uint8_t{0};
    s.session =
        held ? uint8_t{ECUIO_SESSION_EXTENDED} : uint8_t{ECUIO_SESSION_DEFAULT};
    s.session_state = held ? uint8_t{ECUIO_SESSION_STATE_ENTERED}
                           : uint8_t{ECUIO_SESSION_STATE_NOT_ASKED};
    s.session_entries = held ? uint16_t{1} : uint16_t{0};
    s.session_source = held ? uint8_t{ECUIO_SESSION_SOURCE_SET}
                            : uint8_t{ECUIO_SESSION_SOURCE_NONE};
    s.session_idle = idle;
    for (uint32_t i = 0; starting && set->defs != nullptr && i < set->count;
         ++i) {
        const ecuio_signal_def_t& d = set->defs[i];
        if (d.message_id != t->rx_ids[c] || !first_did(set, i)) {
            continue;
        }
        ++s.requests;
        if (!shut(t, d)) {
            continue;
        }
        if (s.dropped < ECUIO_SUPPORT_MAX_DROPPED) {
            ecuio_dropped_request_t& r = s.dropped_list[s.dropped];
            r.request[0] = 0x22;
            r.request[1] = static_cast<uint8_t>(d.mux_key >> 8);
            r.request[2] = static_cast<uint8_t>(d.mux_key);
            r.length = 3;
            r.reason = ECUIO_DROP_NOT_SUPPORTED;
            r.nrc = 0x31;
        }
        ++s.dropped;
    }
}

/* Ops implementations */

ecuio_status_t mock_start(ecuio_session_t* session, void* impl)
{
    (void)session;   /* impl carries everything; fixes CI warning C4100 */
    ecuio_mock_transport* t = static_cast<ecuio_mock_transport*>(impl);
    if (t == nullptr) {
        return ECUIO_ERR_NO_TRANSPORT;
    }
    if (t->worker.joinable()) {
        return ECUIO_OK; /* already running: idempotent */
    }
    for (uint32_t c = 0;
         t->session->active_signal_set != nullptr && c < t->channels; ++c) {
        hold_session(t, c, true);
    }
    return ecuio_guard([&] {
        t->worker = std::thread(mock_worker, t);
        return ECUIO_OK;
    });
}

void mock_detach(ecuio_session_t* session, void* impl)
{
    (void)session;
    ecuio_mock_transport* t = static_cast<ecuio_mock_transport*>(impl);
    if (t == nullptr) {
        return;
    }
    t->stop_requested.store(true);
    if (t->worker.joinable()) {
        t->worker.join();
    }
    delete t;
}

const ecuio_transport_ops_t kMockTransportOps = {
    mock_start,
    mock_detach
};

ecuio_status_t take_params(const ecuio_uri_query* query, request_params* params)
{
    for (size_t i = 0; i < query->count; ++i) {
        const char* wanted = nullptr;
        if (ecuio_request_param(query->params[i], params, &wanted) &&
            wanted != nullptr) {
            ecuio_detail_bad_value(query->params[i], wanted);
            return ECUIO_ERR_BAD_URI;
        }
        if (query->params[i].is("session") &&
            params->session != ECUIO_SESSION_DEFAULT) {
            ecuio_detail_bad_value(query->params[i],
                                   "01 (mock:// enters only a declared "
                                   "session, and only with consent)");
            return ECUIO_ERR_BAD_URI;
        }
    }
    return ECUIO_OK;
}

void advance_to_start_tick(ecuio_mock_transport& t)
{
    for (uint32_t i = start_tick(); i > 0; --i) {
        ecuio_sim_tick(t.car);
    }
}

} // namespace

static ecuio_status_t make_transport(
    ecuio_session_t* session, const request_params& params,
    ecuio_mock_transport** out, std::unique_ptr<ecuio_request_engine>* probe)
{
    ecuio_mock_transport* impl = new ecuio_mock_transport();
    *out = impl;
    impl->interval_ms = frame_interval_ms();
    advance_to_start_tick(*impl);
    impl->diag.reset(new ecuio_request_engine());
    impl->diagnose = params.diagnose;
    impl->session_off = params.session == ECUIO_SESSION_DEFAULT;
    impl->real = session->active_signal_set == ecuio_mock_real_signal_set();
    if (reads_pids(session->active_signal_set)) {
        probe->reset(new ecuio_request_engine());
    }
    impl->session = session;
    impl->epoch = host_clock::now();
    return ECUIO_OK;
}

extern "C" {

/* profile and did are core's; diagnose is the request key
 * (ecuio_request_param), turning the simulated ECU's diagnostics off.
 * Create refuses every other key, as on j2534://. */
const char* const ecuio_mock_query_keys[] = {"profile", "did", "diagnose",
                                             "session", "real", nullptr};

ecuio_status_t ecuio_mock_transport_attach(ecuio_session_t* session,
                                           const char* uri,
                                           const ecuio_uri_query* query)
{
    /* The text before the query is a free label (mock://demo); create
     * has split the query into its keys. */
    (void)uri;
    if (session->transport != nullptr) {
        return ECUIO_OK; /* idempotent */
    }
    request_params params;
    const ecuio_status_t taken = take_params(query, &params);
    if (taken != ECUIO_OK) {
        return taken;
    }
    ecuio_mock_transport* impl = nullptr;
    std::unique_ptr<ecuio_request_engine> probe; /* attach's alone */
    const ecuio_status_t made = ecuio_guard(
        [&] { return make_transport(session, params, &impl, &probe); });
    if (made != ECUIO_OK) {
        delete impl;
        return made;
    }
    std::unique_ptr<ecuio_mock_transport> held(impl);
    session->info.backend = ECUIO_BACKEND_MOCK;

    /* The simulated engine ECU's channel first, then each other the set
     * declares. The identity reports stay empty (the mock answers no 09
     * here), and the support reports too unless the profile reads
     * Service 01 PIDs, which the engine ECU's drive cycle answers; its
     * diagnostics are read now, before start, so the report is there as
     * the session is (ADR-0037). */
    if (!take_channels(impl, session->active_signal_set)) {
        ecuio_detail_set("the profile declares %u ECUs and none is the "
                         "mock's engine ECU (0x%03X): with it they are one "
                         "more than the %u a session reads",
                         static_cast<unsigned>(ECUIO_MAX_CHANNELS),
                         static_cast<unsigned>(impl->rx_ids[0]),
                         static_cast<unsigned>(ECUIO_MAX_CHANNELS));
        return ECUIO_ERR_BAD_URI;
    }
    if (ecuio_session_set_modules(session, impl->rx_ids, impl->tx_ids,
                                  impl->channels) != ECUIO_OK) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    if (probe) {
        const ecuio_status_t walked = walk_pids(impl, probe.get());
        if (walked != ECUIO_OK) {
            return walked;
        }
        if (impl->real) {
            refuse_real_did(impl);
        }
    }
    if (!start_diagnostics(impl, session)) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    for (uint32_t c = 0;
         session->active_signal_set != nullptr && c < impl->channels; ++c) {
        hold_session(impl, c, false);
    }
    /* The session takes the transport last, so a refusal above frees it
     * here and leaves the session with none */
    auto* wrap =
        new (std::nothrow) ecuio_transport_t{&kMockTransportOps, nullptr};
    if (wrap == nullptr) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    wrap->impl = held.release();
    session->transport = wrap;
    /* NOTE: worker thread NOT started here; explicit start required.
     * Keeps registration-only sessions single-threaded for tests. */
    return ECUIO_OK;
}

} // extern "C"
