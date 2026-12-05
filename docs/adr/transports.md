# Transports decisions

How the session reaches a bus: URI-selected transports, connect failures, the replay transport, SocketCAN
(listening and requests through ISO-TP), replay fault injection, and the simulated ECU.

## ADR-0007: Transports selected by URI; failures surface at create

**Status:** Accepted. ADR-0018 amends its failure codes (a malformed query is `ECUIO_ERR_BAD_URI`).

**Context:** J2534 sits beside the mock without forking the session code, and Settings must learn early
whether a device is usable, while it can still offer another.

**Decision:**
- The session reaches its transport only through an ops table, `ecuio_transport_ops_t` (`start`, `detach`); a
  new transport is a prefix in `core.cpp` and an ops table. `ecuio_session_create` routes on the URI prefix
  (`mock://` everywhere, `j2534://` on Windows); any other scheme is `ECUIO_ERR_NO_TRANSPORT`.
- Create (attach) resolves the URI and loads and opens the vendor DLL, so load failures surface there. Start
  connects the channel and launches the worker. A failed create leaves no session, so a retry leaks nothing.
- URI parsing is strict: a malformed URI is rejected at create before any DLL loads, and the query is split
  off before the selector is resolved. Every new query parameter needs a rejection test for its bad forms.
- `baud = 0` is the internal "unset" (the loader uses 500 kbit/s); an explicit `baud=0` is rejected. `flags`
  passes through verbatim. The grammar is in `docs/j2534.md`.

**Why:** One ops table keeps transports on one session path; failing at create makes a retry cheap.

## ADR-0018: Connect failures say why, status codes and a thread-local detail

**Status:** Accepted. Amends ADR-0007 (and ADR-0013's unknown-profile failure).

**Context:** Every failed connect read as "no transport" or "failed to load library", though each cause (bad
URI, unknown profile, adapter not attached, broken install) needs a different user fix.

**Decision:**
- Codes appended to `ecuio_status_t`: `ECUIO_ERR_BAD_URI` (12: a query breaking the shared grammar, an
  untaken key, a bad value, `?poll=` with no channel, channels mixing 11- and 29-bit IDs);
  `ECUIO_ERR_UNKNOWN_PROFILE` (13); `ECUIO_ERR_VENDOR_REFUSED` (14: the driver refused a call or `PassThruOpen`
  never returned); `ECUIO_ERR_SURROGATE_FAILED` (15: the surrogate could not start or stopped answering).
  `ECUIO_ERR_NO_TRANSPORT` is "nothing handles this URI" (unknown scheme, no adapter matching the selector);
  `ECUIO_ERR_LOAD_FAILED` is "couldn't open what was named" (a DLL, a recording, an unfit SocketCAN link).
- `ecuio_last_error_detail(void)` returns, per calling thread, why the last `ecuio_session_create` or
  `ecuio_session_start` failed: the URI key and what it should hold, or the vendor call, its status in
  decimal and hex by its J2534-1 name ("34 (0x22, vendor-specific)"), and the vendor's
  `PassThruGetLastError` text. Both calls clear it on entry; the layer that knows the cause sets it once;
  success leaves "". It never carries a path with an account name (the log folder is `%TEMP%`). A
  `PassThruOpen` refused with an undefined status and no vendor text ends with "is the adapter attached, and
  not open in another program?".
- Both backends give the same words: in-proc the loader asks `PassThruGetLastError` after a refusal; the
  surrogate client sends `OP_GET_LAST_ERROR` (opcode 11, an 80-byte text field) before closing the child.
  The J2534 helpers below connect use the same codes (`INVALID_ARGUMENT` for a shape refused before any
  vendor call, `VENDOR_REFUSED` for any status but `STATUS_NOERROR`, `SURROGATE_FAILED` for a silent child)
  and set no detail; `ecuio_profile_lookup` answers an unknown name `UNKNOWN_PROFILE`. The bridge shows a
  failed connect as "<status>: <detail>".

**Why:** The detail is thread-local, like `dlerror()`, because create fails before a session exists and the
bridge creates and starts on different threads. Refused: codes only (vendor text would reach only the
surrogate log); detail only (callers cannot tell causes apart); a caller buffer on create (changes a stable
signature).

## ADR-0023: Replay transport

**Status:** Accepted.

**Context:** Real-bus recordings (`frames.csv`: `host_us,timestamp_us,id,flags,data`; accepted frames only,
never requests) could not be played back: a replay gives regression evidence, a load source and a demo.

**Decision:**
- `replay://` is a core transport (`core/src/replay_transport.cpp`) on every platform.
  `replay://<path>[?profile=][&did=][&speed=<x>|max][&loop=1][&from=<s>][&to=<s>]`. `<path>` is a recording
  folder or its `frames.csv` and must be absolute (`ecuio_is_absolute_path`) or `BAD_URI`. With no `?profile=`
  a replay decodes with `raw`; `events.log` is never read for it. `speed` is 0.1 to 100 (default 1), `max`
  unpaced; `loop=1` on a recording whose frames share one time is `BAD_URI`. Unknown keys and malformed
  values fail at create, before the file opens.
- Attach accepts only the `frames.csv` header row and reads every row once (five fields, decimal times,
  `0x`-hex `id` and `flags`, spaced hex data of at most `ECUIO_FRAME_DATA_MAX` bytes). A bad row, an unopenable
  or empty file is `LOAD_FAILED` with the line number; LF and CRLF both pass. Attach keeps only the row count
  and span; the worker rereads the file a row at a time, so memory stays constant. A last row with no newline
  is left out and counted in `replay_rows_torn`.
- Time: row i is sent when `(t_i - t_0) / speed` has passed, sleeping to a deadline. `t` is `timestamp_us`; a
  row stepping backwards uses its `host_us` step. A frame's stamp is session time rebased to 0, advanced by
  the span each loop, never decreasing, and at the recording's pace under any `speed`.
- A replay is passive: no engine, probe or identification. Session info gains `ECUIO_BACKEND_REPLAY`,
  `replay_frames`, `replay_span_ms`, `replay_speed_milli`, `ECUIO_SESSION_INFO_REPLAY_LOOP` (reserved words).
  A `replay://` path shows only its last component.
- The bridge's frame callback opens just before `ecuio_session_start`, so a replay's first frames are kept.
  End of file without `loop`: the worker stops, the session stays open and silent, and the bridge logs once
  "Replay finished: N frames; the session stays open" (no link-health code).
- A file that changes after attach (a bad row, gone, fewer rows than counted, a row that lost its newline)
  stops the worker with `ECUIO_ERR_RECORDING_CHANGED` (16), one episode, session still open; added rows are
  not played. The bridge shows link state `stopped` ("Replay stopped"). On Windows the file opens shared
  (`_wfsopen`, `_SH_DENYNO`).
- A stretch: `from=<s>` and `to=<s>` are in `host_us` seconds, the axis of the viewer and `havne-cli
  view`/`info`: the rows from the first at or after `from` to the first past `to`, either optional, at most
  three decimals, `to` after `from` (else `BAD_URI`). A stretch with no frame is `LOAD_FAILED`. Its first
  frame is 0, session info counts the stretch, faults (ADR-0041) fall on its frames alone, and the simulated
  ECU takes the same keys through `core/src/recording_stretch.h`.
- The committed real-bus fixture (`tests/fixtures/replay/`) is scrubbed under the bench-session rules (every
  identification reply removed). A round-trip test (record the mock through core's recorder, replay at `max`,
  compare with `signals.csv`) holds writer and reader to one format.

**Why:** Core, not the app: the frame API is core's and the reader must run in Qt-free CI. Refused: a mock
mode (its meaning is "synthetic"); loading at attach (memory grows); pacing by `host_us` (queue jitter). No
link-health code at the end because "check the ignition" is wrong for a file.

## ADR-0032: SocketCAN, listening

**Status:** Accepted. Amended by ADR-0040: a profile that requests runs on `socketcan://`, and the
listen-only rule here then holds for listening sessions only.

**Context:** Linux's CAN stack gives core every frame with the kernel's timing and no adapter doing protocol
work. A normal-mode controller acknowledges every frame and at a wrong rate sends error frames onto the car's
bus; listen-only never transmits. Interfaces are configured with `CAP_NET_ADMIN`.

**Decision:**
- `socketcan://<interface>` (`core/src/socketcan_transport.cpp`) builds on Linux, Android excluded; elsewhere
  `NO_TRANSPORT`. The name is 1 to 15 of letters, digits, `_`, `-`, `.`.
- Core reads the interface, never configures it (section 2). Attach asks rtnetlink (`RTM_GETLINK`) and
  refuses with `LOAD_FAILED`: no such interface, not CAN, down, or a `can` controller not in listen-only mode
  (each naming the commands). One up at another rate than `?baud=` (500000 or 250000) is `BAD_URI`; `vcan` is
  accepted.
- URI (section 3): `socketcan://<interface>[?profile=][&baud=][&filter=<id>[/<mask>],...]`; `profile` is `raw`
  by default, and a listening session refuses a profile that requests (`NOT_IMPLEMENTED`) while broadcast
  profiles (`mock`) decode. `filter` is up to 8 IDs with optional masks on the socket (`CAN_RAW_FILTER`);
  above 0x7FF is 29-bit. `poll`, `probe`, `identify`, `txid` are not taken.
- Socket and worker (section 4): one non-blocking `CAN_RAW` socket with FD frames, error frames,
  `SO_TIMESTAMPNS` and `SO_RXQ_OVFL`. The worker waits in `poll` up to 100 ms and reads every frame onto
  channel 0, allocating nothing per frame. The first frame after a kernel drop carries
  `ECUIO_FRAME_FLAG_OVERFLOW`; error frames carry `ECUIO_FRAME_FLAG_ERROR` and are never decoded.
- Time (section 5, `socketcan_clock_step`, pure): the first frame takes the session's host time; each later
  one adds the kernel's delta since the frame before. A backward delta, or one putting the frame over a
  second after the read, means the wall clock stepped and the host's delta stands in. Never decreasing. A
  session's own echoes leave the clock alone, and a frame stamped up to 100 ms before the newest
  (`SOCKETCAN_CLOCK_REORDER_US`) takes the newest frame's time.
- Link health (section 6): frames arriving is `OK`; none for about a second is `VEHICLE_TIMEOUT`; a bus-off
  or restart error frame is `TRANSPORT_HARD_FAILURE` in one episode; the interface down or gone is a hard
  failure while the worker reopens the socket on a backoff of 100 ms doubling to 5 s.
- Session info (section 7): `ECUIO_BACKEND_SOCKETCAN` (6), `baud` the interface's rate (0 for `vcan`),
  `ECUIO_SESSION_INFO_LISTEN_ONLY`. Discovery is `ecuio_can_interfaces(list, capacity, &count)` in
  `ecuio/socketcan.h` (name, kind, up, rate, listen-only).
- `havne-cli play <uri> --to <interface>` (section 8) writes a session's frames to a virtual bus at the
  session's pace, only to `vcan` (`LOAD_FAILED`): a recorded or simulated frame never goes onto a real bus.
  FD needs MTU 72 or more; unfit frames, error reports and failed writes are skipped and counted.

**Why:** Listen-only is the safe default on a car: a wrong rate harms the car, and a log warning is read
after the fact. Refused: core setting the rate (needs root in every front end); a warning instead of
refusing; the host clock at read (a batch would share one time); `libsocketcan` (a dependency for about a
hundred lines).

## ADR-0040: SocketCAN requests: ISO-TP in core, and a controller that sends only after its first request proves the rate

**Status:** Accepted. Amends ADR-0032 sections 2 and 3.

**Context:** A SocketCAN interface is a bare controller: nothing answers a First Frame unless core does.
ISO 15765-4 sets N_As and N_Ar 25 ms, N_Bs 75 ms, N_Cr 150 ms; Flow Control (ClearToSend, BS 0, STmin 0)
within 25 ms of a First Frame; DLC 8; and a tester must stop disturbing the bus after an error on its first
request at a wrong rate. A controller retransmits a failed frame in hardware until error-passive or bus-off,
and core cannot take the interface down unprivileged.

**Decision:**
- ISO-TP is one module for every transport (section 1): `core/src/isotp.h`, pure, header-only, no I/O or
  clock, so every rule is a unit test and a fuzz target.
  - The receiver keeps one slot per reply ID (eight), reassembles Single, First and Consecutive Frames, and
    with flow control on answers each First Frame with ClearToSend, BS 0, STmin 0. A Consecutive Frame later
    than N_Cr ends its message unfinished; a 32-bit escape length is refused. `elm327_isotp` is the receiver
    with flow control off and no timer, so ELM327 shares one reassembly (`fuzz_elm327_reply`).
  - The sender paces by the receiver's block size and STmin (0x00-0x7F ms, 0xF1-0xF9 as 100-900 microseconds,
    a reserved value as 127 ms); a wait frame restarts N_Bs; an overflow ends the send. The engine's longest
    request fits a Single Frame (`static_assert`).
  - Every frame core sends has DLC 8, padded 0x00; shorter received frames are taken when they hold what
    their PCI says. Finished and dropped messages and unusable frames are counted, not logged per frame.
  - A segmented reply's Flow Control after a functional request goes on the physical request ID paired with
    the reply (0x7E0 for 0x7E8; `isotp_flow_control_id`), as does the J2534 `FLOW_CONTROL` filter.
- Which controller may send (section 2): `vcan` accepts any profile. A `can` controller in listen-only mode is
  `LOAD_FAILED` for a requesting profile; in normal mode `LOAD_FAILED` for a listening one. A requesting
  session on a `can` controller needs at attach: `?baud=` in the URI and equal to the interface's rate (else
  `BAD_URI`); one-shot mode (`CAN_CTRLMODE_ONE_SHOT`), the only way user space meets "stop sending at once"
  (`SOCKETCAN_SEND_NEEDS_ONE_SHOT` stays true); and error-active state. Core never sets a rate or mode;
  refusals name the commands. The safe order on a car is listen-only first with traffic present, then normal
  mode. Driver-offered modes (`IFLA_CAN_CTRLMODE_SUPPORTED`, Linux 6.0 and later) are read: a driver without
  the needed mode is refused first (`one_shot_unoffered`, `listen_only_unoffered`), naming a command only for a
  mode the driver offers. Wording is in `core/src/socketcan_wire.h`.
- The first request proves the rate (section 3). The socket receives its own frames
  (`CAN_RAW_RECV_OWN_MSGS`); the echo confirms transmit. Until proven: an echo then a reply, or a Flow
  Control from the ECU, proves it; an echo with no reply proves it only if no error frame arrives within N_As
  after the echo, since an adapter may echo before any node acknowledges (`socketcan_proof_on`,
  `socketcan_proof_settle`); no echo and no error within N_As is sent again on the next pass, at most three
  times, then the next row; any error frame or state change, or no echo three times, stops all sending this
  session (`TRANSPORT_HARD_FAILURE`, one episode, telling the user to take the interface down and reconnect)
  and the session goes on listening. Once proven, link health is J2534's: a request with no echo is a failed
  write; bus-off is a hard failure and the session never sends again. `vcan` starts proven
  (`ecuio_socketcan_set_vcan_unproven` is test-only). A long request's failure counts by reason
  (`socketcan_send_failed`): a refused write or unechoed frame is a failed write; no Flow Control in N_Bs is
  one module's silence; an overflow or an unfollowable Flow Control counts nothing.
- URI (section 4): `socketcan://<interface>?profile=obd2&baud=500000[&filter=<rx id>][&txid=][&poll=]
  [&probe=][&identify=][&diagnose=][&pack=]`: a requesting profile takes the request keys of `j2534://` and
  `elm327://` (`core/src/request_setup.h`); `filter` is then one receive ID (a mask or list is `BAD_URI`).
- Worker (section 5): the kernel filter passes the channels' reply IDs, request IDs (the echo) and error
  frames. A reassembled message reaches callbacks and engine as a J2534 or ELM327 message does (reply ID,
  service byte first, no PCI). Flow Control goes out in the pass of its First Frame; an echo is matched to its
  request and never dispatched; then timers, then due requests as Single Frames. Nothing is allocated per
  frame.
- The kernel's `can-isotp` is the independent peer: the simulated ECU answers through it, and conformance
  tests hold core's sender and receiver to it (each length to 4095).

**Why:** Core owns ISO-TP because `can-isotp` is a socket per request/reply pair, hides the frames the proof
needs, and cannot be shared with ELM327, tested on Windows or fuzzed. Refused: normal mode without one-shot
(a first request at a wrong rate would repeat until bus-off); a warning instead of refusing; core configuring
the interface. A normal-mode controller at a wrong rate still disturbs the bus from the moment it comes up;
the listen-only check first is the only guard and it is the user's step.

## ADR-0041: Fault injection on a replay

**Status:** Accepted.

**Context:** Error handling was tested against the fakes' knobs, not real traffic, and a replay never goes
wrong. Real sessions lose frames silently or to an overflow, flip bits, cut replies short, or stall.

**Decision:**
- `replay://<path>?faults=<fault>[,<fault>...][&seed=<n>]` (section 1): `stall:<p>:<ms>` (before the frame the
  stream stops `<ms>`, 1 to 10000; it and later frames are paced and stamped later), `drop:<p>` (not delivered,
  nothing says so), `overflow:<p>` (not delivered; the next delivered frame carries
  `ECUIO_FRAME_FLAG_OVERFLOW`), `corrupt:<p>` (one data bit flips), `truncate:<p>` (data cut to 0 up to one
  byte less). `<p>` is a percentage above 0 to 100, up to three decimals; a kind appears once; a dropped
  frame is not also corrupted.
- `?seed=` (1 to 2^32 - 1, default 1) seeds a pure xorshift generator (`core/src/replay_faults.h`), one draw
  per fault per frame, then the bit or length: the same URI gives the same faults everywhere (a loop draws on).
- Section 2: `ECUIO_SESSION_INFO_REPLAY_FAULTS`; `ecuio_session_get_replay_faults(session, out)` copies frames
  read and each kind's count (zeros for other sessions); `havne-cli stream` writes them as `faults` in `end`.
- Section 4, ISO-TP level: `tests/vcan_recording_ecu.h` (Linux, test side) answers each Service 01 request of
  a requesting `socketcan://` session with the recording's reply for that PID at its own time, a multi-PID
  request with J1979's packed answer, a listed PID with no recorded reply `7F 01 12`. It frames replies on a
  raw socket to break them: silent; late (130 ms, past the engine's 100 ms wait); bad sequence (the last
  Consecutive Frame's number wrong); stalled (that frame 160 ms late, past N_Cr). Each fault hits every Nth
  reply, single-frame and segmented counted apart; bitmaps are never broken.
- Under every fault (`SocketCanFaultTest`) the session delivers each reply the bus carried whole and in order
  and nothing else (a late one yes, a broken one never); the walk, rotation and packing keep working; Flow
  Control is ISO 15765-4's; the link stays healthy.

**Why:** A query keeps the recording intact (editing a file would rewrite stamps for a stall). Seed 1 by
default so a failure repeats. The ISO-TP faults use fixed periods because seeded chances break three packs in
a row now and then and the session then rightly unpacks, failing a test at random. The kernel's ISO-TP cannot
break a frame, so the raw socket does, and the kernel stays the check of frames done right.

## ADR-0046: The simulated ECU as a product

**Status:** Accepted.

**Context:** SocketCAN requests (ADR-0040) were tested against ECUs living in test code, so nobody could run
them end to end, or try `obd2`, diagnostics and the inspection line on Linux, with no car.

**Decision:**
- Core holds the simulator behind `ecuio/sim.h` (section 1): `ecuio_sim_create`, `ecuio_sim_create_with`,
  `ecuio_sim_get_stats`, `ecuio_sim_destroy`. Answers are a pure function (`core/src/sim_ecu.h`); the bus
  side (`core/src/sim.cpp`) is Linux only (elsewhere `ECUIO_ERR_NO_TRANSPORT`).
- Only on a virtual bus (section 2): the interface must be `vcan` and up (`LOAD_FAILED` with the reason). A
  real controller is refused unless the caller passes `ECUIO_SIM_ALLOW_DESK_BUS` (`havne-cli sim
  --desk-bus`; an undefined bit is `INVALID_ARGUMENT`), an option and not a URI key so a saved URI cannot
  carry the permission. The controller must be up, able to transmit, reporting its mode and error-active
  (`socketcan_judge_sim`); it answers at the rate it is up at, with or without one-shot mode.
- Yield: a frame on a sim reply ID from another node sets `ECUIO_SIM_YIELDED` and the sim sends nothing
  more until destroyed (`havne-cli sim` ends `yielded`, exit 1); the option is the guard.
- URI (section 3): `mock://<label>[?values=drive|canned][&vin=][&faults=][&modules=][&profile=]` plus pace
  keys; any other key is `BAD_URI` naming those taken.
  - `values`: `drive` (default) answers Service 01 from the mock's drive cycle (`core/src/mock_drive_cycle.h`,
    stepped every 50 ms, `kTickS`, which the worker interval must match; the bitmaps list exactly the PIDs
    answered); `canned` answers each linear PID with the fakes' reading (`core/src/sim_canned.h`). `vin` is 17
    characters of the VIN alphabet, upper case, answered by `09 02`; a made-up VIN when none is given.
  - `faults=<fault>:<n>[@<reply ID>]`: `silent`, `late`, `bad_sequence`, `stalled` as ADR-0041's ECU, each
    every Nth reply (1 to 10000), plus `pending:<n>` (every Nth reply goes as `7F <service> 78` at once and
    whole 300 ms later). Without `@` the period applies to every module, with it to that module (at most 32
    aims per key); each module counts its own replies.
  - `modules=2` (default 1) adds a module on 0x7E1 answering as 0x7E9 with three made-up Service 22 DIDs and
    its own ISO-TP. `profile=<name>` (not with `modules=2`) makes the car answer a registered profile's
    Service 22 DIDs, looked up at create before the platform (unregistered is `UNKNOWN_PROFILE` everywhere):
    a channel on 0x7E0-0x7E8 (or a set with none) is the engine ECU, each other channel a module; only 11-bit
    IDs (else `INVALID_ARGUMENT`); `ecuio_sim_set_value(sim, signal_id, value)` sets a value from any thread.
  - Pace: `delay=<p50 us>:<p99 us>`, `fc=<us>`, `cf=<us>`, `seed=<n>` (each aimable with `@<reply ID>`),
    `busy=ignore|21` and `bus=<kbit/s>`. Each module has its own generator, so adding a module never moves
    another's draws; the draw is pinned bit for bit (the pacing bench copies it).
- Answers (section 4), as the engine ECU 0x7E8 to 0x7DF and 0x7E0, 11-bit: `01` one PID gives its value, a
  bitmap or readiness (`7F 01 12` for one it lacks); two to six PIDs get J1979's packed answer; `02`, `03`,
  `07`, `0A` the mock's diagnostics; `04` clears until the sim ends; `09` answers 00, 02, 0A; `22` is
  `7F 22 31`; anything else `7F <service> 11`. Requests use core's ISO-TP receiver, replies its sender.
- `havne-cli sim <uri> --on <interface> [--seconds N]` (section 5) writes `start`, `sim`, `sim_stats` and
  `end` lines; a failed create is an `error` line, exit 3. The app connects to the sim like any bus.
- A recording as the ECU (section 7): `replay://<absolute path>[?loop=][&vin=][&faults=][&from=][&to=]`, read
  as `replay://` reads it (`core/src/frames_csv.h`). It keeps the engine ECU's whole positive replies under
  the request each answers; a request gets the last reply at or before the simulated time since create (the
  last after the end, or with `loop=1` the time taken round the span). Packs are assembled from each PID's
  reply; bitmaps are the car's own, else worked out. A request with no recorded reply is refused; a clear
  `04` is always `7F 04 22`.
- Also: made-up engine ECU memory (`core/src/sim_memory.h`, `mem=` faults) and a gateway node (`gateway=`,
  `behind=`, `route=`, `sa=`) that judges a request before the module's own handling, so a withheld request
  moves none of the module's counts. Every value is made up.

**Why:** Core holds it because `havne-cli` includes only public headers and would otherwise need its own
ISO-TP and mock car. Refused: the kernel's `can-isotp` as the ECU (cannot break a frame); any SocketCAN link
(a sim on a car's bus talks over its ECU); canned values only (none move); a recording replayed frame for
frame (replies out of step with the session's requests); obeying a recording's clear (it would invent state
the recording never saw); a `?desk=1` URI key (the permission would travel with a saved URI);
resuming after yielding (an ECU on the bus does not leave).
