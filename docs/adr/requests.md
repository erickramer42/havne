# Requests, sessions and timing decisions

How a session chooses a profile, asks the ECU, enters a diagnostic session, reports what it connected to and
measures how fast the car answers.

## ADR-0013: Protocol profiles, selection by URI, capability by probe

**Status:** Accepted. ADR-0015 supersedes the placement of request correlation in the profile and the callback
table as the plugin seam (ADR-0052 section 6 is the seam now), and amends the probe semantics.

**Context:** Decode was bound to the mock set and the request loop sat in the J2534 transport, so a second
request pattern meant a transport fork. Vehicles describe their supported PIDs but not UDS DIDs.

**Decision:**
- A profile is a core-resident object owning what to request, how to correlate replies and which signal set
  describes the vehicle. The transport only moves bytes; the bridge reads the active set over the ABI. Core owns
  threads, filters, teardown and routing; a plugin sees requests and replies only (ADR-0052's conversation
  table; each variant is a profile `plugin.<id>.<variant>`). Everything is read-only telemetry.
- Selection is static, in the URI: `mock://` is `mock`, `j2534://` defaults to `obd2`, `?profile=<name>` overrides,
  `?profile=raw` is the null profile (no requests, no set, Log page only). Names are lowercase, last occurrence
  wins, an unknown name is `ECUIO_ERR_UNKNOWN_PROFILE` and a malformed value `ECUIO_ERR_BAD_URI`, both before any
  DLL loads. The URI fully determines behavior, so a recorded URI is complete provenance. Profiles are
  string-keyed in a registry, not an ABI enum.
- Probing is a phase inside a profile, never a selection mechanism; probe failure degrades to the static set and
  never fails a session. What you connect to is a decision; what it supports is a discovery.
- A profile declares channels (`rx_id`, `tx_id`, fixed-width); the session registers one filter per channel,
  resolved at attach before the device opens: an explicit `?filter=` wins outright; otherwise the profile's
  channels fill the table, a lone `?txid=` rewriting every derived tx (with no profile channels it yields none).
  A log-only profile (`raw`, or any with no set) on J2534 with no `?filter=` takes the default profile's
  channels (engine ECU, 0x7E8 asked on 0x7E0); `?profile=raw&poll=` asks it. A profile with signals and no
  channels dispatches verbatim with `arbitration_id` 0.

**Why:** Only OBD-II can be confirmed by detection and it is already the default. Refused: auto-detecting the
profile; selection in UI settings (splits provenance); a compile-time enum (forecloses out-of-tree profiles);
the loop staying in the transport; failing on an unknown vehicle (`raw` always connects).

## ADR-0015: Request engine, correlated, response-paced requests derived from signal definitions

**Status:** Accepted. Supersedes ADR-0013's request correlation and callback table. ADR-0039 amends section 1
(rate classes, packing), ADR-0016 section 2 (3-byte keys), ADR-0037, 0038 and 0060 section 3's service list.

**Context:** A fixed 100 ms slot cannot tell which request a reply answers or handle "pending". Rotation,
`?poll=`, probe and vehicle information want one mechanism, and a manufacturer set should be data, not code.

**Decision:**
- One engine (`core/src/request_engine.h`) does no I/O and reads no clock: the worker passes the time in, writes
  what it hands out and gives it the frames read. One request is outstanding per channel (an rx/tx pair);
  channels progress independently on J2534 and SocketCAN, while an ELM327 asks one channel at a time (turns).
- Correlation: a frame on the channel's rx ID answers the outstanding request when it starts with service + 0x40
  and the request's key bytes, or `7F`, the service and a code; any other frame completes nothing.
- Pacing: the next request goes out when the last completes or its wait ends, never sooner than the floor after
  the last write began. Wait `ECUIO_ENGINE_WAIT_US` 100 ms (P2 50 ms plus 50 ms for the adapter, timed from the
  write's return); pending (`7F xx 78`) wait `ECUIO_ENGINE_PENDING_WAIT_US` 5.05 s (P2* plus margin); floor
  `ECUIO_ENGINE_GAP_US` 20 ms per channel, overridden by `?gap=`; J2534 read slice 10 ms. The request table is
  sized from the set at attach and never grows; `ecuio_engine_plan` counts a module's requests and refuses the
  first def past its `ECUIO_MODULE_MAX_REQUESTS`.
- Every request ends as exactly one of positive, negative (with code) or timed out; pending is a state. Any
  answer is the ECU answering (`ECUIO_OK`); consecutive timeouts count toward the quiet debounce (ten in a row;
  in passive mode ten empty reads). With nothing due on any channel the worker reads as passive mode does.
- `?poll=` is a one-request rotation. One-shots (probe, vehicle information, diagnostics, scan, clear, session
  step) go out once through the same correlation and pacing; a walk's bitmap is kept apart from the one-shot
  slot, and the slot's holder settles first.
- Requests derive from defs: a mux key at offset 0 starting 0x41 or 0x62 enrols one request (service - 0x40 plus
  the rest of the key: `41 0C` gives `01 0C`, `62 1E 1C` gives `22 1E 1C`) to the channel whose rx ID is the def's
  `message_id`, deduplicated per channel. Service 09 never enrols. One set may mix services. Decode checks the
  whole key.
- Read-only by construction: the engine sends 0x01, 0x09, 0x22 and, from core's one-shot slot, 0x02, 0x03, 0x07,
  0x0A (ADR-0037), and refuses any other service. 0x04 goes by one path only, a channel's gated clear
  (ADR-0038); `10 01`, `10 03`, `3E 00` come from a second list (ADR-0060). Security access, writes and routine
  control are out of scope.
- The probe runs before the rotation. Service 01: the bitmap chain `01 00` to `01 E0`, one request at a time per
  channel, each next bitmap asked while the last bit of the one before is set (PID base + k is bit
  `0x80 >> ((k - 1) % 8)` of byte `(k - 1) / 8`); a clear last bit ends the chain and marks later PIDs
  unsupported. Service 0x22: one request per enrolled DID. A request leaves the rotation only on an explicit "not
  supported" from an ECU that answered something in the same pass: bitmap bit clear, negative 0x31 or 0x12 (that
  request); 0x11 (every request of that service to that ECU); 0x33 or 0x7F (with a log line). 0x22 stays
  (transient) and a timeout stays (silence is no answer). The table applies to every reply while the probe is on.
- A negative reply carries no key, so a channel is out of step from a timeout until its next positive reply and
  a negative reply drops nothing meanwhile.
- The walk resumes whenever the link returns to `ECUIO_OK`, at the first unanswered bitmap; a chain answered to
  its end is not walked again and a dropped request stays dropped. Each channel's walk has its own budget
  `ECUIO_ENGINE_PROBE_BUDGET_US` (1 s) from its first bitmap: no bitmap goes out after it, one out is waited
  for, and it stands still while the turn is elsewhere. `?probe=0` skips the walk and the drops (`?poll=`
  implies it). `ecuio_session_get_channel_support` reports bitmaps, answered ranges, dropped requests with reason
  and code, `pids_supported` and `pids_through`.
- Turns on an adapter that asks one channel at a time (`core/src/request_turns.h`): the holder keeps the turn
  until it has asked as many rotation rows as it held at the start (a pack counts each row, a one-shot none),
  nothing is due but a wait, the turn lasted `ECUIO_ENGINE_TURN_US` (1 s, unless it is asking its walk), another
  channel's session is urgent (entry due, or last request `max(keepalive_ms, S3 - 1 s)` ago) or a talk's key
  (ADR-0066 section 2.4) is offered elsewhere. `ecuio_engine_turn_pick` prefers a channel with anything due but
  a not-yet-urgent keep-alive. A key past its window settles `lapsed`; `unsent` means a failed write.

**Why:** Refresh follows the ECU's response time, and core enforces read-only. Refused: a shorter fixed slot;
native profile callbacks as the plugin seam (deadlock and teardown risk, allow-list unenforceable); a set-wide
request service; pruning on timeout (ignition off would empty the rotation); interleaving turns by channel (an
`AT SH` per switch pushed values past the 3 s dimming age).

**Note (2026-12-14):** a chain of `7F xx 78` holds a request at most `ECUIO_ENGINE_PENDING_MOST_US` (five pending
waits, 25.25 s) from its write: each 78 still waits on, but never past that bound, which then times the request
out. A scanned DID given up this way keeps 78 as its code, is not asked again in its round's retry, and counts in
`ecuio_channel_support_t.scan_capped` (`"capped"` on havne-cli's scan line). A conversation's talk (an operation,
a flash) keeps its own bound. Why: a module that answered 78 every 5 s for hours held a DID scan on one DID until
the scan's own ceiling.

## ADR-0019: Sessions say what they run on, an info struct and the activity log's "Session:" line

**Status:** Accepted. Amends ADR-0011's ioctl relay, which took an output capacity in-proc only.

**Context:** After a connect the log showed the URI alone: not the backend, baud, channels or the profile when the
URI names none, and the adapter's battery and versions were never fetched.

**Decision:**
- `ecuio_session_get_info` copies an `ecuio_session_info_t` (`core.h`; no padding, size pinned by static asserts
  and `test_c_abi.c`, reserved words for growth, `flags` saying which optional readings came back): `backend`
  (`ECUIO_BACKEND_MOCK`, `_J2534_INPROC`, `_J2534_SURROGATE`), `dll_arch`, `protocol_id`, `baud`,
  `connect_flags`, the channel table, `vbatt_mv` (`ECUIO_SESSION_INFO_VBATT`), `firmware_version`,
  `dll_version`, `api_version` (`ECUIO_SESSION_INFO_VERSIONS`) and `profile`. The transport fills it in attach,
  core adds the profile before create returns, and nothing writes it after, so it needs no lock and stays
  readable until destroy.
- Neither reading can fail a connect: a refusal, or a DLL without `PassThruReadVersion`, clears the flag. Both
  take the device ID; the battery is read once. `OP_READ_VERSION` (12) relays the version through the surrogate.
- The ioctl relay takes `output_cap` on both backends: the output gets the first `output_cap` bytes and the
  reported length is the whole result's. After "Connected:" the bridge logs one "Session:" line from the struct
  (`QtTuneBridge::sessionInfoText`), also recorded in `events.log`.

**Why:** A struct with reserved room grows without a symbol per field, and the app owns the wording. Refused: a
getter per field; a formatted string from core; requiring `PassThruReadVersion` (would refuse DLLs that load);
reading versions at discovery (opens every adapter; the VX and VT refuse when absent).

## ADR-0020: `uds-generic`, DIDs named in the URI, a set built per session, and a scan

**Status:** Accepted.

**Context:** Curated sets need research: which Service 0x22 DIDs answer, reply lengths, what moves. A registered
profile is static, and a block of 256 DIDs is mostly refused and must not sit in the rotation.

**Decision:**
- URI: `?profile=uds-generic&did=<entry>[,...]`, `entry := [<ecu>:]<DID>[-<DID>][:<type>]`; a DID is 1 to 4 hex
  digits; type is `hex` (default), `text` or `u8 u16 u24 u32 i8 i16 i24 i32` (big-endian, scale 1, offset 0).
  `<ecu>` is the response ID in hex; the request goes 8 below (`7E9` asks on `7E1`), or on the swapped pair for
  29-bit `18DA<a><b>`; any other ID is refused; the default is `7E8` asked on `7E0`. Every `did=` key counts.
  `did=` belongs to this profile alone and the profile needs `did=`: both `ECUIO_ERR_BAD_URI` before attach.
  Limits, refused at create: `ECUIO_PROFILE_MAX_REQUESTS` polled DIDs, `ECUIO_ENGINE_SCAN_MAX` (1024) scanned,
  `ECUIO_MAX_CHANNELS` ECUs (ADR-0065); a repeated DID is kept once; `fuzz_uds_query` covers the grammar.
- The registry binds `uds-generic` to an empty valid set; `ecuio_session_create` builds the session's own set
  (`core/src/uds_generic.h`), so `ecuio_session_signal_set` is the only way to a session's set. One def per DID
  keyed `62 <DID>` at offset 0, value from byte 3, named `DID 1E1C` (`0x7E9 DID 1E1C` off the default ECU), IDs
  from `ECUIO_UDS_GENERIC_SIG_ID_BASE`, one channel per ECU. Polled defs come first and the session records how
  many, so the transport derives the rotation from that head.
- A single DID is polled; a range `A-B` is scanned, each DID asked once through the one-shot slot after the
  probe's walk, taking turns with the rotation (probe on or off). A positive reply puts it in the rotation while
  the table has room; a negative counts it refused; unanswered ones are asked again at a link recovery and once
  more when the channel's scan has asked every entry and the channel answered any (one round per entry per link
  episode, only while the unanswered are at most an eighth of the entries, 16 at least). A positive reply naming
  a scanned DID left unanswered answers it whenever it comes (`ecuio_engine_scan_late`); a late negative can at
  worst count a DID refused, since it carries no DID.
- `?scan=first` (default `turns`) sends a channel's scan one-shots back to back with the rotation waiting; other
  profiles refuse it. `havne-cli stream` writes a `scan` line and takes `--until-scanned`. Scan counts and
  `ECUIO_SUPPORT_SCAN_COMPLETE` sit in `ecuio_channel_support_t`'s reserved room. `mock://` under `uds-generic`
  answers every DID of the set each tick from the ECU the def names.

**Why:** The engine already enrols, correlates and drops, so only the set needed building. Refused: `did=`
implying the profile; an `rx/tx` pair per ECU; scanning before the rotation (26 s of silence for 256 DIDs);
hiding unanswered rows (the set is fixed at create); a def flag for scanned DIDs (an ABI change).

## ADR-0042: Reply timing per request: latency on the host's clock, the refresh interval on the frames' own

**Status:** Accepted.

**Context:** Only the worker sees both ends of a request (the host clock, including adapter, link and bus), while
frames carry stamps of their own (J2534 adapter clock, SocketCAN kernel time, the host's for an ELM327 line).

**Decision:**
- The engine keeps per rotation request (a PID, or a DID under `uds-generic`; one-shots, walk and scan are not
  rows): outcomes (answered, refused, timeouts; a pack's PIDs share its outcome, a PID the reply leaves out gets
  nothing, `packed` counts pack answers), latency (write to completing reply, host clock, a pending reply extends
  it) and refresh interval (one answer to the next, on the frames' stamps; one with a clock fallback between is
  left out and counted `interval_mixed`). The interval clock is named `adapter` (J2534), `kernel` (SocketCAN) or
  `host` (ELM327).
- Each figure is a fixed-memory log-linear histogram (`app/latencystats.h`: eight buckets to a power of two,
  exact below 16 microseconds, a quantile at most 12.5% high and never low, maximum exact), recorded with no
  lock and no allocation.
- `ecuio_session_get_timing(session, &timing, rows, capacity, &count)` (`profile.h`) copies the report, readable
  any time and after close. A row (`ecuio_request_timing_t`, 80 bytes) holds channel, request bytes, outcomes,
  latency and interval quantiles (P50, P99, P99.9, max; the interval's count and mixed count) and flags; a P99
  needs 100 samples and a P99.9 1,000, else its flag is clear. The session part (`ecuio_session_timing_t`) holds
  the snapshot time, the interval clock and ISO-TP counts (ADR-0040 section 5). A session with no rotation
  reports none. The worker publishes at most once a second and once as it stops. Rows are a pool of
  `ECUIO_PROFILE_MAX_REQUESTS` taken as requests enter the rotation; one kept after that is counted `untimed`.
- `latency.csv` and the CLI's `timing` lines are the same snapshot in the same columns (`ECUIO_TIMING_COLUMNS`):
  every 10 s of session time and at the end, rows whose counts changed, cumulative from connect, so a request's
  last row is its total. The recorder appends from the bridge's tick (a crash loses at most the last snapshot)
  with `t_s` as the recording's time; the CLI writes session time and its `end` line carries ISO-TP counts.
- The surrogate holds a 1 ms timer for its life (`timeBeginPeriod`), and the J2534 and ELM327 workers' waits use
  a high-resolution waitable timer (`core/src/precise_wait.h`), so waits do not round up to Windows' 15.6 ms step.
- The pacing model (`tests/pacing_bench.h`, `bench_pacing`, pinned by `PacingTest`) runs the real engine on a
  simulated clock over the simulated ECU's timing (ADR-0046). A pacing lever ships when the model shows its gain,
  a bench (`bench_timing`) shows it loses nothing and a car run lands within 10% of the model.

**Why:** Every session measures its own timing, kept with its recording, and the two writers cannot drift.
Refused: a raw row per request (70,000 rows per half hour); latency on the adapter's clock (its meaning is the
vendor's); host-clock intervals everywhere (host scheduling in every interval); rewriting `latency.csv` whole (a
crash loses the file); a recorder thread for one file.

## ADR-0060: Reads in the extended session, one built-in step

**Status:** Accepted. Amends ADR-0015 section 3's "session control stays out of scope". Run against the fakes
and the simulated ECU only.

**Context:** Many modules answer some DIDs only in the extended session (`10 03`); in default they read
`7F 22 31` or `7F 22 7F`, so a scan counts them refused. The conversation tier would need a WASM runtime for it.

**Decision:**
- `?session=03` enters the extended session; `?session=01` or no key sends no session request; other values are
  BAD_URI. Only `profile=uds-generic` takes it. `?keepalive_ms=` (500 to 4500, default 2000) sets how long a
  channel goes without a request before tester present and needs `?session=03` or a declared session (ADR-0067).
  `j2534://`, `elm327://`, `socketcan://` take both keys; `mock://` and `replay://` refuse them.
- Each channel's one-shot sends `10 03` before anything else (`ecuio_engine_session`); `7F 10 78` extends to
  P2*. A refusal or no answer leaves the channel reading in default with the code kept and never fails the
  connect; a refusal stands for the session; an unanswered entry is asked again at a link recovery.
- Tester present: S3 is 5 s (`ECUIO_ENGINE_S3_US`). Any request resets it; a channel idle for `keepalive_ms`
  sends `3E 00`, never `3E 80` (the reply keeps link health and one-outstanding whole), and a bare keep-alive
  gives way to other channels' rows. A channel idle for `ECUIO_ENGINE_S3_LATE_US` (S3 less 250 ms) enters again
  and counts a loss in place of `3E 00`; the J2534 hold's session gate opens 300 ms before S3, an event of a held
  channel's own (`core/src/j2534_hold.h`, `ecuio_engine_due_session`).
- A `7F <sid> 7E` or `7F <sid> 7F` to another request means the session was lost: `10 03` again, and the
  request asked again first (a one-shot goes back unasked). The same code from that request again before it has
  answered is its own answer: it drops with the probe on (`ECUIO_DROP_ACCESS`) and the first loss is given back
  once; 7E drops nothing; with the probe off one request is remembered per channel. `ECUIO_SESSION_LOSSES_MAX`
  (3) losses within `ECUIO_SESSION_LOSS_WINDOW_MS` (60 s) abandon the session (`ABANDONED`, reads in default);
  losses to silence, S3 or a recovery do not count. A waking module re-enters only when its `10 03` went
  unanswered or its first frame after a quiet spell comes S3 or more after its last.
- A close sends `10 01` on each channel that entered, after the worker's loop ends with `session->closed` set,
  waiting for the module within one bound. J2534: at most 200 ms (`J2534_CLOSE_US`); a request out is read for
  until answered or 100 ms, then `10 01` and its `50 01` or `7F 10` for 100 ms, before the filters stop. ELM327:
  a cut reply is read to its prompt (a running one stopped with one space), `10 01` is sent, once more if
  answered `STOPPED`, each read ending 1 s after its send, the whole within 2 s (`ELM327_CLOSE_MS`). SocketCAN
  waits as J2534 does (`ecuio_engine_leave_wait_until`), answers Flow Control, writes `10 01` as a Single Frame
  and leaves its answer unread. A hard failure ends a close at once.
- Allow-list: `ecuio_engine_session_request_allowed` names the only session requests sent (`10 03`, `10 01`,
  `3E 00`), built only through it; `ecuio_engine_service_allowed` is unchanged (0x10 and 0x3E never enter a
  rotation, def or one-shot list). A `static_assert` pins never `10 02`, `10 04`, `3E 80`, 0x27, 0x2E, 0x2F, 0x31,
  0x14, 0x11. A conversation plugin opens a session through the tier's `begin`, and the built-in step does not
  run on a module it holds. Havne sends no write, routine or security request in the session.
- The report is append-only in `ecuio_channel_support_t`'s reserved room (size 152 kept, offsets
  static-asserted): `session_asked`, `session`, `session_state` (`ECUIO_SESSION_STATE_*`: 0 NOT_ASKED, 1 ENTERING,
  2 ENTERED, 3 REFUSED, 4 UNANSWERED, 5 ABANDONED), `session_nrc`, `session_entries`, `session_lost` (saturating
  at 65535); `ECUIO_SUPPORT_EXTENDED` (0x20) while reading extended. `havne-cli` `stream` and `log` write a
  `session` line per module on each change, Python has `Session.session_state(channel)`, and the activity log
  words each session; none is written without `?session=`.
- The simulated ECU's engine node and the fakes' ECU answer D200 to D203 only in the extended session; a second
  module has none (`7F 10 12`, `ECUIO_FAKE_SESSION_NRC`) unless `sessions=1`.

**Why:** Refused: failing the connect when one module refuses (a body module usually has none); tester present
with the suppress bit (a request with no reply for link health to special-case); waiting for the conversation tier.

## ADR-0067: A module's session declared by its signals

**Status:** Accepted. Amends ADR-0060 section 1 (a module's own signals may ask the session) and DISCLAIMER.md's
sentence on the extended session. Run against the fakes, the simulated ECU and `mock://` only.

**Context:** A plugin knows which modules need the extended session, but a file's word sending `10 03` changes a
car's state on a third party's word, so it needs a person's consent and must stay out of OBD's own services.

**Decision:**
- An ECU entry in a signal file of any format, or a plugin manifest of format 3 only, takes
  `"session": "default"` or `"extended"`. ABI: `ecuio_channel_decl_t.session` (`ECUIO_CHANNEL_SESSION_NONE` 0,
  `_DEFAULT` 1, `_EXTENDED` 3), `ECUIO_VALIDATE_ERR_CHANNEL_SESSION` (-27), `ecuio_signal_module_t.session`,
  Python's `Module.session`. `ecuio_plugin_wrap` and `ecuio_plugin_put_variant` refuse a file declaring one.
- An explicit `default` wins: a module is asked only when some part declares `extended` and none `default`. The
  merge notes it (`ECUIO_NOTE_SESSION_OVERRULED`, 9); the merged text keeps the session and `session_parts`, each
  part naming its `fingerprint`.
- A declaration takes effect, judged at attach (`ecuio_declare_sessions`) and as the session runs, only when all
  hold; the first failing is `session_idle`: consent for the declaring part (`not-allowed`, 1); no part declares
  `default` (2); the set reads no OBD Service 01 signal from the module (`standard`, 3); the URI does not say
  `?session=01` (`off`, 4); a signal on the module is in the rotation (`not-read`, 5); no OBD-service item pending
  and no clear step running (`obd-item`, 6; `retry`, 7 after a clear).
- Consent is a record in the consent store (ADR-0066) for the declaring part's fingerprint: a plugin's when it
  names a publisher; a user's own file by the SHA-256 of its bytes (`ecuio_consent_store_give_file`,
  `ECUIO_CONSENT_RECORD_FILE`), refused unless it declares an extended session. `ecuio_session_declared_prints`
  lists prints and `ecuio_session_apply_consent` allows each module whose part has a record. Runs only read the
  store; consent is given in the app or by `havne-cli plugins consent`, applies at the next connect, and names a
  record with no signature check; `vcan` and the test door need none.
- A module the set reads a Service 01 signal from never enters a declared session (inert, note
  `ECUIO_NOTE_SESSION_STANDARD`, 10), so in the app the engine pair's declaration is inert. `?session=01` keeps
  every declaration inert; `?session=03` asks every module whatever is declared; a functional channel never takes
  one. `?keepalive_ms=` applies as for `?session=03`.
- A module enters when the first signal on it enters the rotation and leaves with one `10 01` when the last
  leaves; one open only for the emissions probe, Diagnostics or a clear enters nothing. OBD services `01` to `0A`
  asked on an entered module send `10 01` first, its rows waiting neither asked nor dropped, and it enters again
  once no item or clear step is left; UDS reads (`22`, `19`) stay inside. After a clear a refused or unanswered
  re-entry is asked again after 2 s, each later refusal counting a loss in ADR-0060's window. A conversation's
  entry (ADR-0066) takes a module over and waits likewise.
- The support report gains `session_source` (`ECUIO_SESSION_SOURCE_*`: none, URI, set, conversation) and
  `session_idle` (`ECUIO_SESSION_IDLE_*`); `havne-cli`'s `session` line gains `from` and `idle` last. A
  recording's header names each module whose extended session may be asked (`session  <rx>,03`) and writes a
  timed `session` line at each change.
- `mock://` honors a declaration under the same consent (without it the gated DIDs read `7F 22 31` and the
  report says why; `?session=03` is refused there). The simulated ECU's node takes `10 03` and gates its DIDs
  (`faults=sessionlost:<n>`, `sessionrefused:<n>`); sim and mock share the gating rule.

**Why:** One gate for `10 03` from a plugin's data, in the same store as a conversation's, with traffic that
follows what the user reads. Refused: the declaration alone sending it (a plugin installed today would change a
session on the road); a URI word `?session=declared` (nobody's word); entry at the module's open (emissions
modules open at every connect); latest part wins (depends on the caller's order); the engine pair allowed (new
engine logic on the dashboards' path for a case no car has shown). Still to measure on a car: a declared module
entering, holding and returning, and Service 01 answered inside the extended session on more than one car.
