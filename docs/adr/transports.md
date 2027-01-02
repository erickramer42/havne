# Transports decisions

How the session reaches a bus: URI-selected transports, connect failures, the replay transport, SocketCAN
(listening and requests through ISO-TP) and replay fault injection. The simulated ECU (ADR-0046) is in
[simulator.md](simulator.md).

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
- `replay://` is a core transport (`core/src/transports/replay_transport.cpp`) on every platform.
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
  ECU takes the same keys through `core/src/recording/recording_stretch.h`.
- The committed real-bus fixture (`tests/fixtures/replay/`) is scrubbed under the bench-session rules (every
  identification reply removed). A round-trip test (record the mock through core's recorder, replay at `max`,
  compare with `signals.csv`) holds writer and reader to one format.

**Why:** Core, not the app: the frame API is core's and the reader must run in Qt-free CI. Refused: a mock
mode (its meaning is "synthetic"); loading at attach (memory grows); pacing by `host_us` (queue jitter). No
link-health code at the end because "check the ignition" is wrong for a file.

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
- `?seed=` (1 to 2^32 - 1, default 1) seeds a pure xorshift generator (`core/src/transports/replay_faults.h`), one draw
  per fault per frame, then the bit or length: the same URI gives the same faults everywhere (a loop draws on).
- Section 2: `ECUIO_SESSION_INFO_REPLAY_FAULTS`; `ecuio_session_get_replay_faults(session, out)` copies frames
  read and each kind's count (zeros for other sessions); `havne-cli stream` writes them as `faults` in `end`.
- Section 4, ISO-TP level: `tests/fakes/vcan_recording_ecu.h` (Linux, test side) answers each Service 01 request of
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

## ADR-0069: Legacy OBD-II through an ELM327: the adapter inits the bus, core asks functionally and joins the lines

**Status:** Accepted.

**Context:** Cars before CAN OBD-II speak SAE J1850 (PWM, VPW), ISO 9141-2 or ISO 14230-4 (KWP2000) on one
wire at 10.4 or 41.6 kbit/s. An ELM327 runs them as protocols 1 to 5 and does their slow or fast init and the
keep-alive itself. The VX has no K-line or PWM, so this is the MX+'s and the clones'. With `AT H1` a reply line
is three header bytes (priority or format, target, source), the data and the check byte (J1850's CRC-8, the
K-line's sum); a KWP format byte carries the data length. No ISO-TP: a long answer (the VIN, a code list) is
several whole messages.

**Decision:**
- `elm327://<port>?protocol=j1850pwm|j1850vpw|iso9141|kwp5baud|kwpfast` sets `AT SP 1..5`; `auto` sets `AT SP 0`,
  asks `01 00` once in the setup and reads `AT DPN`, refusing a CAN answer (connect without `?protocol=`), and
  every later setup sends the found number. `can` is the default. `baud`, `session`, `keepalive_ms` and a
  session that only listens are refused at create.
- Channels stay the profile's: a reply's source address `0x10`..`0x17` is the CAN reply ID `0x7E8`..`0x7EF`
  (ECU #1 to #8), so every profile decodes unchanged; any other source is dropped. A channel's `tx` up to
  `0x7FF` asks through the protocol's functional header (`61 6A F1`, `68 6A F1`, `C1 33 F1`); `?txid=` of three
  bytes is typed as the header. No receive filter and no start probe.
- A line whose check byte or KWP length is wrong is malformed and dropped. `BUS INIT: ...ERROR` is no bus.
- Lines of `43`, `47`, `4A` and `49 02/04/06/0A` from one source are joined at the prompt into the CAN form
  (`43 <count> <codes>`, `49 <pid> <count> <data by sequence>`), so diagnostics and identification read them
  as they do on CAN. Everything else is one message per line.
- No count digit (the header is functional, several ECUs may answer), no packs (J1979 allows one PID a request
  off CAN), and a module's floor between requests is 100 ms unless `?gap=` (about 10 values a second).
- Read only: a request whose service is not `01`, `02`, `03`, `07`, `09`, `0A` or `22` is never typed; its wait
  runs out (a clear's `04` ends unanswered). `protocol_id` is J2534's (1 VPW, 2 PWM, 3 ISO 9141, 4 ISO 14230)
  and `baud` the bus rate.

**Why:** The adapter already owns the init and keep-alive timing a host can't hold over a serial link. Mapping
addresses onto CAN's reply IDs keeps profiles, recordings and the Dashboard on one key. Joining in the
transport keeps the engine one format. Proven on the fake ELM327 with recorded-style lines per protocol
(`test_elm327_legacy.cpp`); no car run yet.

**Note (2026-12-30), a bound K-line plugin (ADR-0078's notes of this date; designed, not built):** this record stays whole for a session with no bound plugin: its read list, its functional headers, its sources `0x10` to `0x17` and its floor. A bound, consented `kwp2000` plugin's physical header moves that plugin's `target` alone out of it; its bind stops this record's generic poll on that link. There an init answered from another source ends the run, a later frame from another source is dropped and counted in a log or a dump (ADR-0078's stray frame note), and the floor is the module's own P3min, or the lowered one its plan states, `?gap=` still overriding. `04` (a clear on a car before CAN, through the Clear codes path alone) and `05` and `06` join the read list by their own changes, each with its note, not here.

**Note (2026-12-31), the clear on a car before CAN (owner 12-28: clearing codes is offered one way everywhere):** a legacy bus now types `04`, and only as the Clear codes path's own request: ADR-0038's clear request of a report read to the end and still the caller's, past its judgment (`01 0C` at 0 rpm, or `01 0D` at 0 km/h under the caller's word on a running engine, or the caller's word on a moving car too). The front ends keep their own steps before that request (the app saves the report to a file and asks twice; `havne-cli` and Python go through the same call). The worker types `04` alone, no count digit, when the engine's one-shot is that clear's `04`; any other `04` (a raw request, a plugin's plain request, a plan's closing step, a table row) is never typed, as before. The read list above is otherwise unchanged; `14` stays off it and is never typed on a legacy bus. A legacy `04` goes out under the functional header, so it clears every module on the bus, one Havne has no channel for included (core never sees those: their replies match no channel). So a clear there is the whole bus's: the request is refused before anything is sent (`ECUIO_ERR_INVALID_ARGUMENT`, its detail naming the modules left out) unless every module that has answered in the session is a target whose report is read to the end at the caller's generation; a module that never answered doesn't block. The worker judges it again as it takes the request and right before the `04`: a module that first answered meanwhile, or a report read again, ends every target `ECUIO_CLEAR_REPORT_CHANGED`, nothing sent. One `04` goes per request, never a second: the first target types it, the others have it out with it, and one the adapter didn't put on the bus is not typed again. Each target settles on its own module's answer (`44` cleared, `7F` refused, silence unanswered), and its report is read again as on CAN. A clear can't be taken back and sets the readiness monitors an inspection reads back to incomplete, which is why there is no second route. Proven on the fake ELM327 on all five protocols, with a second module (source `0x11`) on ISO 9141-2, and on the engine's own steps (`test_elm327_legacy.cpp`, `test_clear_request.cpp`, `test_legacy_clear_gate.cpp`); no car run yet. This replaces "a clear's `04` ends unanswered" in the read-only bullet.

**Note (2027-01-02), `05` and `06` on a car before CAN (owner 01-02):** both join the read list. Nothing in core sends `05` yet; it is only listed. `06` is read by the monitor read (ADR-0084) in J1979's older layout, which differs from CAN's: a line is one test, `46`, the test ID, a byte whose top bit is the limit type and whose low 7 bits are the component ID, the value, and one limit (7 bytes); a listing test ID's line (`06 00`, `06 20` and on) is `46`, the test ID and a 4-byte bitmap, with or without a filler byte after the test ID (6 or 7 bytes, both taken by their length; any other length is refused). The transport joins a reply's lines only from the same source and the same test ID into `46 <test ID> <lines dropped> <records>`; a line cut short or of a wrong length, or a second bitmap, is dropped whole, never decoded in part, and counted there, and core marks the read partial as it does for a CAN reply that doesn't parse. Core decodes each record into a monitor test flagged `ECUIO_MONITOR_TEST_OLDER` (`core.h`): `mid` holds the test ID, `tid` the component ID, no scaling and no unit, and the one limit in `min` (top bit set, a minimum) or `max` (clear, a maximum), the other flagged absent (`ECUIO_MONITOR_TEST_NO_MAX`, `_NO_MIN`), never a 0 limit. Pass or fail is the value against that one limit: a minimum passes at or above it, a maximum at or below it. `havne-cli monitors` shows such a test as its raw test and component numbers, value and limit, the absent limit `null`, with no monitor name and no unit; Python gets the struct as is; no app screen reads the report. CAN's path and its output are unchanged. Proven on the fake ELM327 on all five protocols, both bitmap forms and a cut line (`test_elm327_legacy.cpp`, `test_monitors.cpp`, `test_cli_monitors.cpp`); no car run yet, and the filler byte after `06 00` is unsourced, which is why both forms are taken.

## ADR-0074: dvi:// enters OBDX's DVI from ELM327 mode on the same byte stream

**Status:** Accepted for a spike: proven on `tests/fakes/fake_dvi.h`, bench checks open. **Context:** The VX's J2534
is Windows-only; its public DVI (<https://obdxpro.com/developers/>, cited, never copied) is binary frames on
ELM327 mode's link, entered by `DXDP1`: no vendor DLL.

**Decision:**
- `dvi://<port>[?query]` is its own scheme (`ECUIO_BACKEND_DVI` 7, profile `obd2`), so `elm327://`'s rules (no
  `DX` command) hold and `DXDP1` is `dvi://`'s alone. Port, opener and request keys are `elm327://`'s; `baud` is
  500000 or 250000. Constant change: `ECUIO_BACKEND_DVI` 7.
- Entry: `25 00 DA` and a CR (a tool left in DVI reboots; an ELM327 reads an unknown line), `ATZ`, `DXDP1`
  answering `OK`; a `?` is `VENDOR_REFUSED`, pointing at `elm327://`. Close: network off, `31 02 06 00`.
- Setup: HS CAN, the rate, a FLOW filter per channel (the adapter sends Flow Control; over 8 channels is a bad
  address at create); a listening session gets PASS filters and listen-only mode. The adapter frames writes.
- A request is one write `10 LEN ID4 bytes` (`11` past 255); replies are `08` frames with the PCI, reassembled
  by `isotp.h` as for SocketCAN. One request is out at a time; link health is ELM327's. Left out: frame `06`
  and adapter timestamps, hardware reassembly, the app (**note 2026-12-25**: the start probe and BLE, built since).

**Bench checks (the owner's go):** `22 01 01`, `24 02 05 01`, `06`'s two uses, Flow Control from the FLOW
filter, the filter count, the entry from ELM327 and from DVI, Wi-Fi, BLE, USB, Known Issue #42.

**Why:** One port code, a path on every platform, the least new surface; host reassembly reuses a tested receiver.
