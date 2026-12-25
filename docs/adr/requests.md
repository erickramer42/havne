# Requests, sessions and timing decisions

How a session chooses a profile, asks the ECU, enters a diagnostic session and reports what it connected to,
and KWP2000 on the K-line as a plan's second protocol.
Reply timing (ADR-0042) is in [recordings.md](recordings.md).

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
- One engine (`core/src/request/request_engine.h`) does no I/O and reads no clock: the worker passes the time in, writes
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
- Turns on an adapter that asks one channel at a time (`core/src/request/request_turns.h`): the holder keeps the turn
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

**Note (2026-12-21), J2534's defaults after T6's car runs:** the floor stays `J2534_GAP_US` 5 ms, and a pack's reply takes at most `J2534_PACK_FRAMES` (2) CAN frames without `?packframes=` (ADR-0039; `15` for no limit). Through the VX on the test car, `gap=0` gave single-frame DIDs 7.2% more (160.3 against 149.5 values a second) and an 1800 s soak ran with no timeout and none lost (154.6), but its last 5 minutes ran 6.9% over its first, past the 5% bar, and `obd2` packed lost 10% at `gap=0` (52.7 against 58.7 requests a second). Two-frame packs gave `obd2` 414.1 and 410.3 values a second on two visits against 390.2 and 392.2 with no limit (+6.1%, +4.6%), the worst signal's refresh P99/P50 1.4 to 1.6 against 1.9 to 2.0, no timeout and no `7F xx 21`. Why: the floor's gain is one shape's and its cost another's; the packs passed T6's bar (values a second at least the unlimited run's, P99/P50 at most 1.6) twice. The model gives the packs +1.9% on the car's PIDs and -7% with all of `obd2` supported, so a car that answers every PID is the case to watch. ELM327 and SocketCAN keep no limit: no car run measured them.

**Note (2026-12-23), functional and unpaired channels:** a request ID is functional when it is `0x7DF` or a 29-bit `18DBxxF1` (ISO 15765-2's functional target from the tester), not only `0x18DB33F1`; the ELM327 count digit and the Flow Control ID follow the same rule. A channel whose request ID is functional or not its reply ID's pair (`isotp_physical_pair`: any `18DB` target, the same ID, a `7E0` to `7E7` ID not answered from 8 above, an `18DA` ID answered from another module) reads as before, and the engine refuses it any seed, key, write, session or closing talk, and an OBD `04` or UDS `14` clear; a clear's `01 0C` is never asked of a functional channel, a row's included (ADR-0038 section 3, ADR-0066).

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
  channel's own (`core/src/transports/j2534_hold.h`, `ecuio_engine_due_session`).
- A `7F <sid> 7E` or `7F <sid> 7F` to another request means the session was lost: `10 03` again, and the
  request asked again first (a one-shot goes back unasked). The same code from that request again before it has
  answered is its own answer: it drops with the probe on (`ECUIO_DROP_ACCESS`) and the first loss is given back
  once; 7E drops nothing; with the probe off one request is remembered per channel. `ECUIO_SESSION_LOSSES_MAX`
  (3) losses within `ECUIO_SESSION_LOSS_WINDOW_MS` (60 s) abandon the session (`ABANDONED`, reads in default);
  losses to silence, S3 or a recovery do not count. A waking module re-enters only when its `10 03` went
  unanswered or its first frame after a quiet spell comes S3 or more after its last.
- A close sends `10 01` on each channel that entered, after the worker's loop ends with `session->closed` set,
  waiting for the module within one bound. J2534: a request out is read for until answered or 100 ms, then `10 01` and its
  `50 01` or `7F 10` for 100 ms, before the filters stop. ELM327:
  a cut reply is read to its prompt (a running one stopped with one space), `10 01` is sent, once more if
  answered `STOPPED`, each read ending 1 s after its send, the whole within 2 s (`ELM327_CLOSE_MS`). SocketCAN
  waits as J2534 does (`ecuio_engine_leave_wait_until`), answers Flow Control, writes `10 01` as a Single Frame
  and leaves its answer unread. A hard failure ends a close at once.
  **Note (2026-12-15):** a request answered `7F xx 78` is waited for on any channel to P2* from the close's start
  (each `78` extends the wait by P2*, the first 5 s caps it), so its final answer, a multi-frame one's Flow Control included, is read before the channel
  closes. A `dids` read waits while the rotation's own identical ask is out.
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

## ADR-0078: KWP2000 on the K-line: a plan's second protocol, and writes behind ADR-0066's gates

**Status:** Accepted as a design; nothing of it is built. Built, it amends ADR-0069 (read only, the source filter), ADR-0066 (the Transport bullet, the flash part's sequence) and ADR-0072 (the erase's decode, the resend after a timeout), and settles the `kwp2000` list ADR-0077 leaves open. Every gate of ADR-0066 and ADR-0072 stands.

**Context:** Engine modules before CAN are read and flashed over one K-line wire in KWP2000 (ISO 14230). Its services are UDS's ancestors: most SIDs are the same and the parameter layouts are not, and every maker bends them, so core cannot infer a shape from a SID. Havne reaches a K-line only through ADR-0069, read only and functional. No capture of a K-line flash is on hand; each rule below is held against the open flashers' code and the commercial tools' manuals (Sources), and a bench module comes before any car.

**Decision:**

- **The lift.** ADR-0069 stays whole for a session with no bound plugin: its read list, its functional headers, its sources `0x10` to `0x17`. A K-line session leaves it only through ADR-0066's gates, in their order: a format 4 plugin whose `protocol` is `kwp2000` attached (refused in words on a CAN link, as a `uds` one is on a K-line), its consent by fingerprint, core's word before the first `27`, a write's confirmation. Then, for that plugin's `target` alone, the transport types what core's KWP ceiling passed, asks by the physical header `8x <address> F1` (the manifest's ECU states `address`, one byte; the three bytes ADR-0069's `?txid=` types) and takes replies only from that source to `F1`, keyed by the address itself. `baud`, `session` and `keepalive_ms` stay refused in the URI: session, rate and timing are the plan's, under its fingerprint. NefMoto, GKFlasher and nisprog each talk to one module by its own header and nothing else on the wire.
- **The ceiling** is a pair of lists of its own (`kwp2_ceiling.h`, `kwp3_ceiling.h`, pinned by `static_assert`), never a widening of the UDS pair. Conversation: `1A`, `21`, `18`, `27` (odd seed, even key), `3E`, and `10` with `81` or the one of `86` and `87` the manifest states. A plan adds `10 85` with at most one rate byte, `23`, `34` to `37`, `31`, `33`, `83` and `11 01`. Core's own: `81`, `82`, the `3E` keep-alive and `83 01`. Never: `14`, `2E`, `30`, `32`, `38`, `3B`, `3D`, a session past `87` (three makers give `89` three meanings) and a maker's own SIDs.
- **The dialect** `kwp2000` picks in the runner, the wire gate and the journal. A routine is `31 <id>` with no sub-function, so `31 01` is routine 01 here and ADR-0072's UDS decode never reads a KWP frame. An erase is `31`, one of the map's erase ids, a 3-byte start, a 3-byte last address and the map's fixed `tail` where it states one (`"erase_record": "start_end"`; the Bosch ME7 form NefMoto sends), naming exactly one chosen sector. Its answer is final, or, where the map says so, asked by `33 <id>` after each answer while the module answers `23` or `21`, to a give-up ceiling: no timer runs an erase. The check is a routine of the same shape carrying the image's sum. `34` is address (3), format (1), size (3), fixed, so a map's ranges fit 24 bits. `74` is one byte and the plan states whether it counts the SID (ME7's does, by NefMoto's code); core sends the lesser of the plan's block and that value, inside what the module's key bytes allow a frame (254 data bytes with a length byte, 62 without). `36` is data alone. A map's identifier is a `1A` option.
- **A `36` is sent once.** With no block counter a lost `76` and a lost `36` look alike, and a resend can land at the next address. ADR-0072's byte-identical resend after a timeout is the `uds` runner's alone. On `kwp2000` a `78` is waited out; any other end of a floor-moving request but its positive answer (a timeout, an NRC, a `21`) ends RECOVERY_NEEDED, the module held. NefMoto, nisprog and GKFlasher resend no block either (GKFlasher's code gives this reason), and a recovery's fresh erase is the one state core can know.
- **Session, rate and timing.** The plan may state a rate byte for `10 85` and the rate it means (the byte is each maker's: BMW's, Siemens' and Bosch's tables differ). Core changes rate only after `50 85` arrives at the old one; a lost answer is tried once at the new rate with `3E`, never replayed at the old (GKFlasher's rule), and silence there ends the run before the floor. A rate the link cannot make within 2% is refused before the request. A plan may lower P3min and P4min by `83 03`; P2max and P3max stay the standard's, so a module left alone is back at its init rate within P3max, which a recovery waits out before its init, and core sends `83 01` before any leave. The keep-alive is core's `3E` at half of P3max (NefMoto's period), only between an answer and the next request; an adapter's own wakeup is off. The plan states the init (fast, or 5-baud with its address and parity) and may state a second for a held module (an ME7's RAM kernel answers the slow one). The leave is `11 01`, the module found again by the init, or none where the plan says the module keeps its kernel until the key goes off (ME7). The close is the ignition-off close with `3E` as its poll and, in this scope, no clear.
- **Transports.** `kline://<port>` drives a K-line cable (an FT232R and a transceiver, sold as KKL): the host makes the init by break timing (25 ms low, 25 ms high; 5 baud a bit at a time, as freediag and NefMoto do), the header and checksum, reads back each byte it sends (one wire: a differing echo is a bus error), holds P1 to P4 and sets the rate and the chip's latency timer. The port layer gains break and latency, an Android stream the same as an op later. It sends nothing, the init included, without a bound and consented `kwp2000` plugin. `elm327://<port>?protocol=kwpfast|kwp5baud` carries the same plans on an STN adapter (an OBDLink MX+): `STPX` for a request past the line buffer, `STIP4 0`, `STPBR` checked by `STPBRR`, `AT SW 00`. A generic ELM327 keeps ADR-0066's rule by length: 7 data bytes carry a `23` dump and a key, never a `36` block, at no rate above 10400. A flash on the STN stays refused until a bench spike shows a 255-byte request over Bluetooth, the rate after `10 85` and a block's time, since no public tool flashes through one. `judge_link` admits a `kwp2000` write on `kline://`, on the simulated module's link and on an STN so proven, a request's fit sized by protocol. J2534's K-line stays out (ADR-0025: its init ioctls have no wire form).
- **Journal, recovery and the model.** The journal's format stands; its reply ID is the module's address and it adds the protocol. A recovery replays the whole entry (the wait, the init, the session and rate, the key, then each journaled sector erased and written), and the held end's words stand (keep the ignition on, recover now): NefMoto and nisprog say the same after a failed write. `FlashSequence.tla` takes the protocol as a constant: under `kwp2000` the module has a cursor and no counter, each side has a rate, and a routine's result may be polled. `NoProtectedWrite`, `WireInMap` and `WrittenIsWhole` hold for both. New: `CursorKnown` (when a `36` goes out, the bytes core holds acknowledged are the module's cursor; mutant resend-after-timeout) and `RateAgreed` (no floor-moving request while the rates differ; mutant switch-before-answer). `FlashRecovery.tla` is unchanged.
- **Before a car,** in order: the simulated K-line module (ADR-0046: KWP framing, both inits, the rate switch, a polled erase, a bootloader that keeps its flash status) with every interrupted flash recovered in CI (before the erase, mid-write, at the check, a lost `76`); then a Bosch ME7 on a bench supply: dumps that agree, an aborted dump, NefMoto's own flash recorded by a second K-line listener and Havne's plan matched to it request for request, then Havne's interrupted flashes recovered over the diagnostic socket; then a car, its own dump written back first. ME7 because NefMoto's source and docs are the fullest open reference to match, it takes both inits and the rate byte, and its boot mode is a documented bench way back.
- **Out of this scope:** authentication by routine (BMW's `31 07` and `31 08`, which the conversation ceiling forbids), an erase done by `34` (Siemens SIMK), a maker's SIDs through a RAM kernel (Nissan), a rate for each service (Subaru), a clear at the close.

**Why:** The plan declares every shape a maker bends and core holds what ADR-0066 gives it (the wire, the ceiling, the keep-alive, the moment of the rate change, the map), so a second protocol adds lists and a decode, not a second set of gates. Refused: widening the UDS lists; a `36` resent after a timeout; rate or session keys in the URI (nobody's word); an adapter's keep-alive beside core's; a flash on a generic ELM327; shapes inferred from a SID.

**Sources:** NefMoto (<https://github.com/NefMoto/NefMotoOpenSource>: `Communication/KWP2000*.cs`, `docs/KWP2000.md`, `docs/user-guide/`); GKFlasher (<https://github.com/Dante383/GKFlasher>: `flasher/ecu.py`, `flasher/memory.py`); nisprog and npkern (<https://github.com/fenugrec/nisprog>, <https://github.com/fenugrec/npkern>); freediag (<https://github.com/fenugrec/freediag>: `scantool/diag_l0_dumb.c`, `diag_l2_iso14230.c`); the OBDLink reference manual (<https://www.obdlink.com/frpm>); the ELM327 data sheet (<https://www.elmelectronics.com/wp-content/uploads/2016/07/ELM327DS.pdf>); the Alientech KESS manual (<https://manualzilla.com/doc/5652746/user-manual>); SAE J2534-1.

**Assumptions:** a module answers `50 85` before it changes rate; one left without requests is back at its init rate within P3max; `7F 33 23` means the routine still runs.

**Note (2026-12-24), the K-line journal and recovery: designed, not built.** This amends the decision's "`FlashRecovery.tla` is unchanged"; every other line of it stands. **The journal.** Record, states, floor and posts are UDS's; the format stays 1. The head adds `protocol` (`"kwp2000"`; absent reads as `"uds"`, so every older journal still reads), `rx` as the tagged address `0x40000000 | address` (bit 30 lies outside every 29-bit CAN ID, so address `0x10` never shares a file name with reply ID `0x010`), `init` (`"fast"`, `"5baud:<addr>"` or `"held"`, the one that answered), `keybytes` and the agreed `rate`. A mark adds `erase_final` (sectors whose erase got its final `71`, or `73` to a `33` poll) and `last` (the floor-moving request that ended a held run: SID, sector, NRC, `timeout` or `echo`). Only `protocol` and `rx` bind; the rest picks the words and the init order. No cursor is journaled: a recovery never resumes inside a sector. The C ABI's journal info shows the address and its protocol through an appended field, never the tag. **Recovery differs from UDS** in its entry: wait out P3max, then the plan's primary init once, then its held init once if the plan states one (never an init it doesn't state, and only to its address); then one `10 85` with the rate, `27`, and an erase before every `34`, each sector rewritten from its first byte. No floor-moving request is resent: past the floor a timeout, an NRC, `21`, an echo mismatch or an erase poll's give-up ceiling ends RECOVERY_NEEDED. `83 01` goes before any leave; the close re-inits after the `11 01` before its `3E` polls and sends no clear. **A module still busy after a stopped erase.** A recovery whose init, `10 85` or `27` is answered `7F xx 21` or `23` ends before its floor: it sends no `33` (core polls only its own run's pending erase), the journal stays `writing`, the module stays held, and the words ask for an ignition cycle, then a recovery again. **Every ADR-0066 and ADR-0072 gate stands:** the VIN rules for finding a journal (the unread-VIN path is the common case on these links), the map checked at the start, `WireInMap` through the KWP decode, the boot ranges, the floor, cancel only before the first erase offer, identity by the map's `1A` identifier, ADR-0081's label entry and ADR-0085. Added: a recovery, a flash over the part-written module and a file flash over it are refused before any request unless the plan's protocol and address equal the journal's. **The model.** A new `KwpLink.tla` holds operators only (cursor, rate, init, P3max idle, erase poll); `FlashSequence.tla` EXTENDS it with `CONSTANT Protocol`, and the `uds` configs keep their state space. `FlashRecovery.tla` takes `Protocols` and `Busy` constants (`{"uds"}` and FALSE give today's model) and an `IgnitionCycle` action. Every invariant holds on both protocols except the counter, burst and wake ones (replaced by `CursorKnown`, an answered init, or not applicable) and `ClearAfterKeyOff` (becomes `NoClearKwp`). New: `CursorKnown`, `RateAgreed` (the init included), `OpenAfterFinalErase`, `PollOwnErase`, `TimingBackBeforeLeave` and `ProtocolHeld`; `NeverLockedOut` and `RecoveryCompletes` hold with `Busy`. Each new property is first broken by its mutant, and every `uds` mutant still fails. **The runner's hooks** a recovery reads: the run's dialect (resend is its property, never a plan key), the link state (init used, key bytes, each side's rate, timing lowered, last traffic), the gate's cursor and erase state, the entry as data a recovery starts cold, and the journal posts above. The busy end, the poll give-up and an echo mismatch are causes in words; no end constant is added.
