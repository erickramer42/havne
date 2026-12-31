// File/layer: core/include/ecuio/internal.h | internal, not ABI-exported;
//             C declarations, Qt-free; included by core sources,
//             test_core, test_elm327, test_j2534_load and
//             test_j2534_routing
// Testing: UNIT: CoreTest, RecorderTest, ImportTest,
//          ConditionSessionTest, ConditionRecordingTest (test_core);
//          test_elm327; HARNESS: test_j2534_load; test_j2534_routing

#ifndef ECUIO_INTERNAL_H
#define ECUIO_INTERNAL_H

#include "ecuio/core.h"
#include "ecuio/j2534.h"
#include "ecuio/j2534_ptypes.h"
#include "ecuio/queue.h"
#include "ecuio/recording.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void ecuio_session_dispatch_callbacks(ecuio_session_t* session,
                                      const ecuio_frame_t* frame);

/* A change of the session's link state, for its conditions' link terms
 * (ecuio/conditions.h): on the worker that dispatches the session's
 * frames, after it published the state and recorded it (link_health.h's
 * link_set_state), at timestamp_us on the frames' clock. Takes a set
 * attached since, judges the change and delivers its events as dispatch
 * delivers a frame's. Allocates nothing. */
void ecuio_session_dispatch_link(ecuio_session_t* session, int32_t state,
                                 uint64_t timestamp_us);

/* Nonzero while a set of conditions attached waits for the worker to take
 * it (ecuio_session_set_conditions), read on that worker without a lock:
 * a worker that judges the link then hands the set the state through
 * ecuio_session_dispatch_link, so a set attached during a fault with no
 * frame is judged at once. */
int ecuio_session_conditions_waiting(const ecuio_session_t* session);

/*
 * Transport abstraction (internal): sessions own a transport instance
 * polymorphically. ops is a pointer to static, immutable vtable storage
 * owned by the transport implementation TU; impl is the implementation's
 * private state. Both start() and detach() are invoked by the session,
 * never by transports themselves: no re-entry into session lifecycle.
 *
 * Contract:
 * - start(): called from ecuio_session_start. Must be idempotent
 *   (second call on a running transport returns ECUIO_OK).
 * - detach(): called exactly once from ecuio_session_close, AFTER the
 *   closed flag is set. Must stop any worker threads and free impl. The
 *   ecuio_transport wrapper is the session's: attach allocates it with
 *   new, and close deletes it after detach. May not touch session
 *   afterwards.
 */
typedef struct ecuio_transport_ops {
    ecuio_status_t (*start)(ecuio_session_t* session, void* impl);
    void (*detach)(ecuio_session_t* session, void* impl);
} ecuio_transport_ops_t;

typedef struct ecuio_transport {
    const ecuio_transport_ops_t* ops;
    void* impl;
} ecuio_transport_t;

/* A URI's query, split once by ecuio_session_create (core/src/uri_query.h,
 * where it's defined). Each transport's attach reads its values from it;
 * create has already refused any key not in the transport's list below,
 * so attach judges values only. */
struct ecuio_uri_query;

/* The keys each transport's query takes, NULL-terminated. profile and
 * did are core's, read by create (did under uds-generic, ADR-0020). */
extern const char* const ecuio_mock_query_keys[];
extern const char* const ecuio_j2534_query_keys[];
extern const char* const ecuio_replay_query_keys[];
extern const char* const ecuio_elm327_query_keys[];
extern const char* const ecuio_socketcan_query_keys[];
extern const char* const ecuio_dvi_query_keys[];
/* The room create's refusal joins a list into ("a, b and c", its NUL
 * too); QueryKeysTest holds every list to it */
#define ECUIO_QUERY_KEYS_TEXT_MAX 256

/* SocketCAN builds on Linux alone (ADR-0032): Android's kernels ship
 * without CAN */
#if defined(__linux__) && !defined(__ANDROID__)
#define ECUIO_HAVE_SOCKETCAN 1
#else
#define ECUIO_HAVE_SOCKETCAN 0
#endif

#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
#define ECUIO_HAVE_J2534 1
#else
#define ECUIO_HAVE_J2534 0
#endif

/* Mock transport factory: attaches a transport to a session
 * (idempotent). Its keys, profile and did, are core's, so it reads
 * nothing from the query; under uds-generic its worker answers the
 * session's DIDs with synthetic values. */
ecuio_status_t ecuio_mock_transport_attach(ecuio_session_t* session,
                                            const char* uri,
                                            const struct ecuio_uri_query* query);

/* Replay transport factory (ADR-0023), every platform:
 *   replay://<path>[?profile=...][&did=...][&speed=<0.1..100>|max][&loop=1]
 *            [&from=<s>][&to=<s>][&faults=...][&seed=...]
 * <path> is absolute: a recording's folder, or a path ending in .csv for
 * its frames.csv. from and to play a stretch alone, in the recording's
 * host_us seconds (recording_stretch.h). Attach reads the whole file and refuses a bad row with
 * its line number (LOAD_FAILED); a bad value or path is BAD_URI. Fills
 * the session info's replay fields; the worker starts with
 * ecuio_session_start. */
ecuio_status_t ecuio_replay_transport_attach(ecuio_session_t* session,
                                              const char* uri,
                                              const struct ecuio_uri_query* query);

/* ELM327 transport factory (ADR-0026), every platform:
 *   elm327://<port>[?profile=...][&did=...][&baud=500000|250000][&serial=<n>]
 *                  [&filter=...][&txid=...][&poll=...][&probe=0|1][&identify=0|1]
 * <port> is COMn on Windows, a /dev/ path elsewhere, a WiFi adapter's
 * address, or an app-fed stream's name (ecuio/stream.h). Attach checks the
 * values, derives the channels and requests as J2534 attach does
 * (core/src/request/request_setup.h), refuses a session with nothing to ask
 * (NOT_IMPLEMENTED: passive listening is a later step), then opens the
 * port (LOAD_FAILED with the OS's reason) and runs the adapter's setup
 * (VENDOR_REFUSED naming the command and its answer). The worker starts
 * with ecuio_session_start. */
ecuio_status_t ecuio_elm327_transport_attach(ecuio_session_t* session,
                                              const char* uri,
                                              const struct ecuio_uri_query* query);

ecuio_status_t ecuio_dvi_transport_attach(ecuio_session_t* session,
                                          const char* uri,
                                          const struct ecuio_uri_query* query);

/* SocketCAN transport factory (ADR-0032), Linux only
 * (ECUIO_HAVE_SOCKETCAN):
 *   socketcan://<interface>[?profile=...][&baud=500000|250000]
 *                          [&filter=<id>[/<mask>],...]
 * Listens: refuses a profile that requests (NOT_IMPLEMENTED), reads the
 * interface through rtnetlink and refuses one that isn't CAN, is down,
 * is a controller not in listen-only mode (LOAD_FAILED) or runs at
 * another rate than ?baud= (BAD_URI), then opens a CAN_RAW socket. The
 * worker starts with ecuio_session_start. Elsewhere create answers the
 * scheme NO_TRANSPORT and never calls this. */
ecuio_status_t ecuio_socketcan_transport_attach(ecuio_session_t* session,
                                                const char* uri,
                                                const struct ecuio_uri_query* query);

/* The byte stream an ELM327 session runs over: an OS serial port
 * (core/src/transports/elm327_port.h), or a test's fake ELM327 behind the opener
 * below. Called from one thread at a time: attach's, then the worker's. */
typedef struct ecuio_elm327_port_ops {
    /* Writes all len bytes; false when the port failed. */
    bool (*write)(void* impl, const uint8_t* data, uint32_t len);
    /* What has arrived, up to cap bytes, waiting up to timeout_ms (0: not
     * at all) for the first: the count, 0 when nothing came, -1 when the
     * port failed (a read error, the link dropped). */
    int32_t (*read)(void* impl, uint8_t* buf, uint32_t cap,
                    uint32_t timeout_ms);
    /* Closes the port and frees impl. */
    void (*close)(void* impl);
} ecuio_elm327_port_ops_t;

typedef struct ecuio_elm327_port {
    const ecuio_elm327_port_ops_t* ops;
    void* impl;
} ecuio_elm327_port_t;

/* Opens the port the URI names at serial_baud (bit/s; a Bluetooth port
 * ignores it) into *out: ECUIO_OK, or LOAD_FAILED with the reason, on
 * one line, in why (why_cap bytes): "no such port", "the port is in use
 * by another program". */
typedef ecuio_status_t (*ecuio_elm327_port_open_t)(const char* name,
                                                   uint32_t serial_baud,
                                                   ecuio_elm327_port_t* out,
                                                   char* why,
                                                   uint32_t why_cap);

typedef ecuio_status_t (*ecuio_test_awake_take_t)(uint32_t level,
                                                  const char* why,
                                                  void** out_handle,
                                                  const char** out_detail);
typedef void (*ecuio_test_awake_release_t)(void* handle);
typedef int (*ecuio_test_host_power_t)(int* percent);

#ifdef ECUIO_TEST_SEAMS
/* TEST-ONLY: the opener ELM327 sessions created after this call use;
 * NULL restores the OS's serial ports. HARNESS use (the session tests'
 * fake ELM327, tests/fakes/fake_elm327.h): it replaces only the port, so the
 * protocol layer, the worker and link health run as they do on an
 * adapter. */
void ecuio_elm327_set_port_opener(ecuio_elm327_port_open_t open);

/* TEST-ONLY: how long an app-fed stream's open waits for the app's
 * answer (ms; ecuio/stream.h, ADR-0028); 0 restores the 10 s. The session
 * tests' open that never answers ends in a fraction of it. */
void ecuio_elm327_set_stream_open_ms(uint32_t ms);

/* TEST-ONLY: how long the worker waits with no line and no prompt, and
 * how long a quiet monitor runs before its check (ms; ADR-0026);
 * 0 restores 5 s, for each. The worker reads them on every pass, so a
 * running session takes them at once. get gives the waits in force. */
void ecuio_elm327_set_timeouts_ms(uint32_t prompt_ms,
                                  uint32_t monitor_check_ms);
void ecuio_elm327_get_timeouts_ms(uint32_t* prompt_ms,
                                  uint32_t* monitor_check_ms);

/* TEST-ONLY: adds to the slept count the ELM327 worker reads, as a sleep
 * of the machine would; for the process, never taken back (the count
 * never decreases). The public clock's own count is untouched. */
void ecuio_elm327_test_add_slept(uint64_t us);

void ecuio_session_test_add_slept(ecuio_session_t* session, uint64_t us);

/* TEST-ONLY: how often a session that asks only its picks, with nothing
 * picked and its link down, asks one request to see whether an ECU
 * answers (ms; request_setup.h's ecuio_unpicked_pass); 0 restores 5 s.
 * A worker reads it on every such pass, so a running session takes it
 * at once. */
void ecuio_set_unpicked_check_ms(uint32_t ms);

/* TEST-ONLY: on (the default, nonzero) or off (0) for the start's
 * emissions probe at a requesting attach (request_probe.h). Off, a session
 * is attached as one the probe heard no answer on: the declared modules in
 * the emissions range are RANGE. For the suites that pin a fake's first
 * writes, filters or commands; an attach reads it once. */
void ecuio_set_start_probe(int on);

/* TEST-ONLY: how far a J2534 vendor clock may fall behind the host's
 * before core stops trusting it (us; j2534_clock.h's J2534_CLOCK_LAG_US);
 * 0 restores 10 s. A worker reads it on every frame. */
void ecuio_set_j2534_clock_lag_us(uint64_t us);

/* TEST-ONLY, for the transports' own cases (ADR-0066): hands
 * a session that asks requests one request of 1 to 60 bytes for
 * channel's ECU, which its worker sends as a talk at its next pass
 * (core/src/request/request_talk.h, talk_seam.h; handed over before start, a
 * socketcan:// session's first request): the reply is matched on the
 * request's first echo bytes (1 to 3). kind is what the request is to
 * the key's window: 0 plain (any service but 27), 1 a seed (27 with an
 * odd sub-function; sent, it opens the channel's window, and its key may
 * take window_ms, 50 to 4000, after its reply), 2 a key (27 with an even
 * sub-function: taken only while the window is open, and sent ahead of
 * everything). Nothing outside tier 2's ceiling is sent, nor a 27 that
 * is no seed or key: the result says refused. NULL_ARGUMENT for a NULL;
 * INVALID_ARGUMENT for a session that asks nothing, a channel it lacks,
 * no bytes or more than 60, a kind outside 0 to 2, or while the one
 * before is unread. */
ecuio_status_t ecuio_session_test_talk(ecuio_session_t* session,
                                       uint32_t channel, const uint8_t* pdu,
                                       uint32_t len, uint8_t echo, int kind,
                                       uint32_t window_ms);

ecuio_status_t
ecuio_session_test_talk_waiting(ecuio_session_t* session, uint32_t channel,
                                const uint8_t* pdu, uint32_t len, uint8_t echo,
                                int kind, uint32_t window_ms, uint32_t wait_ms);

/* TEST-ONLY: the request above, once it has ended: 1, with *offer (0
 * taken, 1 busy, 2 too long for the transport, 3 refused) and, when
 * taken, *end (1 answered, 2 refused with its code in *nrc, 3
 * unanswered, 4 unsent: its write failed, 5 lapsed: a key's window
 * ended before its turn, so it never touched the bus); read once. 0
 * while it is on its way, or there is none. */
int ecuio_session_test_talk_result(ecuio_session_t* session, int* offer,
                                   int* end, uint8_t* nrc);

/* TEST-ONLY: a simulated ECU (ecuio/sim.h) whose security access is
 * strict while on is non-zero: any request but a 27 between a seed and
 * its key spends the seed, so the key answers 7F 27 24
 * (core/src/sim/sim_security.h). Off by default; a NULL changes nothing. */
struct ecuio_sim;
void ecuio_sim_test_set_strict(struct ecuio_sim* sim, int on);

/* TEST-ONLY: opens (on non-zero) or shuts the door behind which a
 * session started over a conversation plugin's set binds the plugin's
 * module (core/src/consent_gate.h), process-wide. Shut by default: the
 * session is then data only and no byte of the module's code runs. */
void ecuio_test_conversation_binding(int on);

/* TEST-ONLY, Linux only (ECUIO_HAVE_SOCKETCAN): requesting sessions on
 * vcan created after this call start with the rate unproven, as on a
 * real controller, and an error frame within quiet_us of the first echo
 * halts their sending (ADR-0040 and its appendix of
 * 2026-11-02); 0 restores vcan's proven start. HARNESS use: vcan has no
 * rate, so the proof is otherwise reached only through a controller. */
void ecuio_socketcan_set_vcan_unproven(int64_t quiet_us);

/* TEST-ONLY, Linux only (ECUIO_HAVE_SOCKETCAN): sessions created after
 * this call judge a vcan link as a car's for the consent gate
 * (consent_gate.h), as a can link is; 0 restores vcan's "no car". */
void ecuio_socketcan_test_vcan_as_can(int on);

/* TEST-ONLY: the directory (UTF-8) the wire logs of ELM327 sessions
 * created after this call go to; NULL restores the temporary directory.
 * The session tests keep their logs, and their pruning, out of the
 * user's. */
void ecuio_elm327_set_log_dir(const char* dir);
#endif

/*
 * J2534 transport factory (Win32). URI grammar:
 *   j2534://[<selector>][?<key>=<value>[&<key>=<value>...]]
 *   keys: those ecuio_j2534_query_keys lists (any order)
 *
 * Selector:
 *   j2534://                        first discovered device
 *   j2534://<vendor-name>           discovered vendor, matched
 *                                   case-insensitively
 *   j2534://<path ending .dll or    direct DLL load (tests/dev)
 *            containing \ or />)
 *
 * Query parameters (strict: malformed URIs fail at session_create
 * with ECUIO_ERR_BAD_URI, before any DLL load):
 *   baud    decimal, nonzero; default resolved by connect_channel to
 *           the ISO 15765 500k default
 *   flags   0x-prefixed hex or decimal, passed to PassThruConnect
 *           verbatim: no bit is interpreted
 *   filter  CAN id 1..0x1FFFFFFF: receive ID; overrides the profile's
 *           declared channels with this single channel (registers a
 *           FLOW_CONTROL filter; frames matching it get their 4-byte
 *           address header stripped and arbitration_id stamped)
 *   txid    CAN id 1..0x1FFFFFFF: transmit ID; default is the
 *           profile's declared tx, else 0x7E0
 *   poll    PID 0x00..0xFF: one Service 01 request, repeated as the
 *           whole rotation (0x00 reads the supported-PIDs bitmap);
 *           replaces the profile's requests, sent as asked: no probe,
 *           nothing dropped. Needs a channel, from filter or the
 *           profile's declarations; rejected at attach (still before any
 *           DLL load) when neither supplies one
 *   probe   0 or 1 (default 1, ADR-0015): walk each ECU's
 *           supported-PID chain before the rotation and drop the
 *           requests it explicitly refuses; 0 sends the set as written
 *   profile name: validated by ecuio_session_create before attach
 *   did     the uds-generic profile's DIDs (core/src/uds_generic.h,
 *           ADR-0020), read by create: single DIDs join the rotation,
 *           ranges are scanned once; every did= key adds up
 *   lowercase keys only, unknown keys rejected (by create), duplicate
 *   keys last-wins (did excepted); the query grammar is the one every
 *   scheme shares (core/src/uri_query.h)
 *
 * Attaches a transport to the session (idempotent like mock).
 */
ecuio_status_t ecuio_j2534_transport_attach(ecuio_session_t* session,
                                            const char* uri,
                                            const struct ecuio_uri_query* query);

/* Vendor-call helpers implemented in j2534_loader.cpp: the
 * j2534_transport.cpp policy layer goes through these, and each checks
 * its arguments and forwards to the surrogate client
 * (j2534_surrogate.h), so the transport never sees the pipe. */
ecuio_status_t ecuio_j2534_connect_channel(ecuio_j2534_handle_t* handle,
                                           unsigned long baud,
                                           unsigned long flags,
                                           unsigned long* out_channel);
ecuio_status_t ecuio_j2534_disconnect_channel(ecuio_j2534_handle_t* handle,
                                              unsigned long channel);
/* One received message, as the vendor gave it (ecuio_pt_rx_t,
 * j2534_ptypes.h): RxStatus, the raw 32-bit stamp, and Data whole with
 * the 4-byte CAN ID in front. Indications are skipped (the child does
 * it); the transport makes the message a frame (pump_one). */
ecuio_status_t ecuio_j2534_read_msg(ecuio_j2534_handle_t* handle,
                                    unsigned long channel,
                                    ecuio_pt_rx_t* out_msg,
                                    uint32_t timeout_ms,
                                    bool* got_msg);

/* ---- Write / ioctl / filter vendor-call helpers ----
 *
 * Like the helpers above, each forwards to the surrogate client. All
 * SCONFIG traffic is FLATTENED (Parameter, Value) u32 pairs,
 * little-endian, 8 bytes per pair, max ECUIO_PT_SCONFIG_MAX_PARAMS
 * pairs: pointer-bearing structs (SCONFIG_LIST, raw PASSTHRU_MSG*)
 * never cross the internal seam, so it maps onto the pipe one to one.
 *
 * Status codes (ADR-0018):
 *   ECUIO_ERR_NULL_ARGUMENT     a required pointer is NULL
 *   ECUIO_ERR_INVALID_ARGUMENT  a length or shape the call can't take,
 *                               refused before any vendor call
 *   ECUIO_ERR_NOT_IMPLEMENTED   an ioctl outside the whitelist, or a
 *                               DLL without an optional export
 *   ECUIO_ERR_VENDOR_REFUSED    the vendor's status wasn't
 *                               STATUS_NOERROR, or the child's own
 *                               refusals, which answer as a strict
 *                               vendor would)
 *   ECUIO_ERR_SURROGATE_FAILED  the surrogate child didn't answer, or
 *                               answered past the wire's limits
 * Disconnect is best-effort and ignores the vendor's status, so it
 * returns only the first and the last. The read path keeps its own
 * mapping into link health (read_msg, above).
 */

/* Single-message PassThruWriteMsgs relay. data_len <= ECUIO_PT_WRITE_LONG_MAX
 * (the CAN ID included). tx_flags carries J2534 TxFlags verbatim (bit 8 =
 * CAN_29BIT_ID for 29-bit targets). timeout_ms passes through to the
 * vendor unchanged; 0 = non-blocking. out_num_written may be NULL;
 * *out_num_written < 1 after ECUIO_OK means the vendor reported
 * success-but-wrote-nothing: callers treat that as a failed send. */
ecuio_status_t ecuio_j2534_write_frame(ecuio_j2534_handle_t* handle,
                                       unsigned long channel,
                                       const uint8_t* data,
                                       uint32_t len,
                                       uint32_t tx_flags,
                                       uint32_t timeout_ms,
                                       uint32_t* out_num_written);

/* Generic PassThruIoctl relay. For GET_CONFIG/SET_CONFIG: input is a
 * flattened SCONFIG array as described above, input_len a nonzero
 * multiple of 8; for GET_CONFIG the vendor-updated pairs return in
 * output. For READ_VBATT: input_len 0, 4-byte result in output.
 * Pointer-bearing ioctls (FAST_INIT etc.) are out of contract: the
 * relay refuses them at this seam rather than guessing layouts.
 * output receives the first output_cap bytes of the result, and
 * *out_len its full length, so a caller spots a cut by comparing. */
ecuio_status_t ecuio_j2534_ioctl(ecuio_j2534_handle_t* handle,
                                  unsigned long channel,
                                  uint32_t ioctl_id,
                                  const uint8_t* input,
                                  uint32_t input_len,
                                  uint8_t* output,
                                  uint32_t output_cap,
                                  uint32_t* out_len);

/* PassThruStartMsgFilter relay. mask/pattern(/flow_control) are flat
 * byte arrays, 1..12 bytes each (J2534-1 spec max); mask_len MUST
 * equal pattern_len; flow_control participates only with
 * ECUIO_PT_FLOW_CONTROL_FILTER (fc_len must then equal mask_len;
 * for PASS/BLOCK filters pass fc_len 0 and flow_control NULL).
 * tx_flags stamps the filter messages' TxFlags (CAN_29BIT_ID for
 * 29-bit matching: mask and pattern are compared against the frame
 * ID in the filter messages' Data[], big-endian, per J2534-1 section 5.7). */
ecuio_status_t ecuio_j2534_start_msg_filter(ecuio_j2534_handle_t* handle,
                                            unsigned long channel,
                                            uint32_t filter_type,
                                            const uint8_t* mask,
                                            uint32_t mask_len,
                                            const uint8_t* pattern,
                                            uint32_t pattern_len,
                                            const uint8_t* flow_control,
                                            uint32_t fc_len,
                                            uint32_t tx_flags,
                                            unsigned long* out_filter_id);

/* PassThruStopMsgFilter relay. Idempotence is the VENDOR'S contract
 * (a strict one answers a second stop with ERR_FAILED, so
 * ECUIO_ERR_VENDOR_REFUSED): we pass the refusal on rather than
 * second-guessing it. */
ecuio_status_t ecuio_j2534_stop_msg_filter(ecuio_j2534_handle_t* handle,
                                           unsigned long channel,
                                           unsigned long filter_id);

/* A line of core's own in the session's log; a NULL handle drops it */
void ecuio_j2534_log_line(ecuio_j2534_handle_t* handle, const char* line);

/* PassThruReadVersion relay: the adapter's firmware, its DLL and the
 * J2534 API versions into three buffers of ECUIO_SESSION_INFO_TEXT_LEN
 * bytes, each NUL-terminated on one line (control characters become
 * spaces). The export is optional, as PassThruGetLastError's is:
 * ECUIO_ERR_NOT_IMPLEMENTED without it; on any failure the buffers
 * hold "". */
ecuio_status_t ecuio_j2534_read_version(ecuio_j2534_handle_t* handle,
                                        char* firmware,
                                        char* dll,
                                        char* api);

/* For ecuio_session_info_t: the backend, always
 * ECUIO_BACKEND_J2534_SURROGATE (ADR-0025), and the DLL's PE machine as
 * ECUIO_DLL_ARCH_* (core.h), which chose the surrogate. 0 for a NULL
 * handle. */
uint32_t ecuio_j2534_backend(const ecuio_j2534_handle_t* handle);
uint32_t ecuio_j2534_dll_arch(const ecuio_j2534_handle_t* handle);

#ifdef ECUIO_TEST_SEAMS
/* TEST-ONLY: inject a frame into the child's fake DLL through its
 * InjectFrame hook (OP_INJECT). HARNESS use: never in product paths;
 * real messages arrive via ecuio_j2534_read_msg. */
ecuio_status_t ecuio_j2534_inject_test_frame(ecuio_j2534_handle_t* handle,
                                             const uint8_t* data,
                                             uint32_t len,
                                             uint32_t timestamp,
                                             uint32_t rx_flags);
#endif

#ifdef ECUIO_TEST_SEAMS
/* Test-only (ADR-0049), never in recording.h: hold keeps the
 * recorder's writer from draining its ring until released, so a test
 * fills it; fail_writes makes its next write fail as a full disk does;
 * syncs counts its syncs to the storage; add_slept adds to the slept
 * count its writer reads, as a sleep of the machine would; wakes counts
 * its writer's wakes. */
void ecuio_recorder_test_hold(ecuio_recorder_t* recorder, int hold);
void ecuio_recorder_test_fail_writes(ecuio_recorder_t* recorder);
uint64_t ecuio_recorder_test_syncs(const ecuio_recorder_t* recorder);
void ecuio_recorder_test_add_slept(ecuio_recorder_t* recorder, uint64_t us);
uint64_t ecuio_recorder_test_wakes(const ecuio_recorder_t* recorder);
void ecuio_recorder_test_skew_sync(ecuio_recorder_t* recorder, int64_t ms);

/* Test-only: the recordings' clock for the whole process (each record's
 * host time, an attach's zero, a note's or a mark's time). on nonzero
 * makes it read now_us, as set by each call, so a case puts every frame
 * at a time of its choosing; 0 gives it back to ecuio_clock_us. */
void ecuio_recorder_test_set_clock(int on, uint64_t now_us);

/* Test-only (ADR-0064): the version a plugin's requires.core is
 * compared with and a wrap's or a put's least core is cut to, for the
 * whole process: major.minor.patch (each 0 to 65535) while on is
 * nonzero, core's own when 0. A case plays a later core with it. */
void ecuio_plugin_test_set_core_version(int on, uint32_t major, uint32_t minor,
                                        uint32_t patch);

/* Test-only, never in queue.h: the reads waiting on a queue for an
 * entry, so a test closes it only once a read on another thread waits
 * (a read begun after ecuio_queue_close is undefined) */
uint32_t ecuio_queue_test_waiting(ecuio_queue_t* queue);

/* Test-only (ADR-0049's memory bound): the bytes a reader's
 * per-second tables hold (the summaries and the offset index, by
 * capacity), and its raw rows' cache now; set_cache_limit lowers the
 * cache's 8 MiB, so a test sees it evict. */
uint64_t ecuio_recording_test_table_bytes(const ecuio_recording_t* r);
uint64_t ecuio_recording_test_cache_bytes(const ecuio_recording_t* r);
void ecuio_recording_test_set_cache_limit(ecuio_recording_t* r, uint64_t bytes);

/* Test-only (ADR-0054), never in recording.h: an import,
 * a candump log's or a CSV's, calls hook(user) after its first pass and
 * before its second, so a test changes the file between them; NULL takes
 * it away. One for the process. */
void ecuio_import_test_between_passes(void (*hook)(void* user), void* user);

/* Test-only (ADR-0063), never in conditions.h:
 * ecuio_session_set_conditions calls hook(user) on its caller's thread
 * once the worker can take the new set, before it returns, so a test
 * dispatches a frame there; NULL takes it away. One for the process. */
void ecuio_session_test_after_conditions_handover(void (*hook)(void* user),
                                                  void* user);

/* Test-only (ADR-0063): ecuio_session_record calls hook(user)
 * on its caller's thread under the link's mutex, just before the recorder
 * takes frames, so a test can try a new set of conditions there; NULL
 * takes it away. One for the process. */
void ecuio_session_test_before_record_attach(void (*hook)(void* user),
                                             void* user);
void ecuio_session_test_after_label_read(void (*hook)(void* user), void* user);

/* Test-only (ADR-0063): dispatch calls hook(user) on the worker
 * once it has taken the set it judges the frame by, before it looks for a
 * recorder, so a test can attach another set and a recorder there; NULL
 * takes it away. One for the process. */
void ecuio_session_test_after_dispatch_takes(void (*hook)(void* user),
                                             void* user);

/* Test-only (ADR-0033 "the host kept awake while a session
 * reads"): take and release stand in for the platform's hold
 * (core/src/host_awake.h), so a test counts them. take gets the level (0
 * idle, 1 sleep) and the reason; it returns ECUIO_OK with *out_handle
 * set, or a refusal with *out_detail the words core puts in the detail.
 * A hold keeps the release it was taken under; NULL for both restores the
 * platform's. One for the process. */
void ecuio_test_set_awake_platform(ecuio_test_awake_take_t take,
                                   ecuio_test_awake_release_t release);

/* Test-only: read stands in for the host's power (core/src/host_power.h):
 * -1 unknown, 0 on its battery, 1 on mains, *percent the battery's (-1
 * none). NULL restores the platform's. One for the process. */
void ecuio_test_set_host_power(ecuio_test_host_power_t read);

/* Test-only: every run's start judges its plan write-class (1) or by its
 * steps (0), so the write envelope is reached before a write step exists.
 * One for the process. */
void ecuio_test_operation_write_class(int on);

void ecuio_test_operation_before_arm(void (*hook)(void* user), void* user);
void ecuio_test_operation_arming(void (*hook)(void* user), void* user);
void ecuio_test_operation_cancel_taken(void (*hook)(void* user), void* user);
#endif

#ifdef __cplusplus
}
#endif

#endif /* ECUIO_INTERNAL_H */
