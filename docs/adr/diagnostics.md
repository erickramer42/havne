# Diagnostics decisions

What a session learns about the car beyond live values: its identity and VIN, trouble codes and readiness,
clearing codes, trouble-code titles, the inspection verdict, and a survey of the diagnostic interface.

## ADR-0021: Vehicle identification, the VIN and the ECU's identifiers, asked once at connect

**Status:** Accepted.

**Context:** A session knows its adapter and what each ECU supports, but not which vehicle it talks to: a
recording cannot be told from another car's and per-vehicle profiles need a key. SAE J1979 Service 09 (VIN 02,
calibration IDs 04, verification numbers 06, ECU name 0A) and ISO 14229-1's identification DIDs
(`F187`-`F195`) carry it, read-only and unchanging, so they do not belong in the rotation.

**Decision:**
- One fixed list, asked once per requesting channel (section 1), in this order: `09 02`, `09 04`, `09 06`,
  `09 0A`, then `22 F187`, `F188`, `F189`, `F18A`, `F18C`, `F190`, `F191`, `F194`, `F195`
  (`ECUIO_IDENT_REQUESTS` in `core/src/request/request_engine.h`, each with its display name). A passive session
  asks nothing; `?poll=` asks its one PID alone; `?identify=0` turns it off.
- The items go through the channel's one-shot slot after the probe's walk, taking turns with the rotation and
  ahead of it, so live values start at once. A positive reply's data past the header (`49 <item> <count>` or
  `62 <DID>`) becomes the item's text; a negative reply records its code and the item is not asked again; a
  timeout leaves it unanswered, and every unanswered item is asked again when the link returns to ok
  (`ecuio_engine_rescan`). Nothing learned enters the rotation. A `7F 22 11` to an identification DID drops
  every Service 0x22 request of the channel's rotation while the probe is on.
- The text is made in core (section 2, `ecuio_identity_format`): ASCII when every byte is printable or padding
  (NUL, 0xFF), runs joined by ", ", trailing blanks dropped; otherwise hex pairs; cut to 63 characters at a
  whole pair. The UI parses no frames.
- The report (section 3), `ecuio_channel_identity_t` in `core.h`: `flags` (`ECUIO_IDENTITY_COMPLETE` once every
  item has an outcome), `rx_id`, `generation` (bumped as each item settles, not when an item asked again goes
  unanswered again), and up to `ECUIO_IDENTITY_MAX_ITEMS` (16) `ecuio_identity_item_t` (request, outcome,
  negative code, text). The worker publishes it beside the support report under the same mutex;
  `ecuio_session_get_channel_identity` copies it (any thread, the last update after close);
  `ecuio_identity_request_name` gives an item's display name.
- The bridge polls the report on its coalesce tick and logs one line per ECU once complete, and again when a
  recovery's re-asks settle (answered items by name and text, refusals with codes, the unanswered count). The
  recorder routes it into `events.log`; the recording's folder keeps its date name.

**Why:** Identity is a fact about the session, not a signal, so it is not a def shown as a row. Taking turns
with the rotation costs nothing visible. Text is formed in core because a decode rule in the UI breaks the
layering. The recording's folder is not renamed by VIN (fragile on Windows). A connect costs thirteen extra
requests per channel (tests pinning write order use `?identify=0`); the VIN reaches the log and `events.log`.

## ADR-0037: Reading trouble codes, readiness and the freeze frame, asked at connect

**Status:** Accepted. Amends ADR-0015 section 3 (four more read services); ADR-0038 adds the one clear path.

**Context:** A scan tool is first plugged in for the MIL, the stored codes and the emissions monitors. SAE
J1979 carries them in read-only services: `01 01` (A7 the MIL, A6-A0 stored count, B3 engine type, B-D which
monitors exist and are incomplete), `03` stored, `07` pending, `0A` permanent codes (`n` then two bytes a
code), and `02 PID 00` the freeze frame. The engine already has the one-shot slot and a per-channel report.

**Decision:**
- Allowed services (section 1): `ecuio_engine_service_allowed` takes 0x02, 0x03, 0x07 and 0x0A beside 0x01,
  0x09 and 0x22, all reads. Anything that changes a session, unlocks or writes stays refused; 0x04 and UDS
  0x14 are sent by a clear alone, each behind its gate (ADR-0038), and neither joins a list.
- One fixed list, asked once per channel after identification (section 2): `01 01`, `01 41`, `03`, `07`,
  `0A`, then the freeze frame `02 00 00` (PIDs it holds), `02 02 00` (the code that stored it), and `02 <pid>
  00` for each PID in both that bitmap and the `obd2` set, through the one-shot slot, taking turns with the
  rotation. `03`, `07`, `0A` are matched by service byte (`43`, `47`, `4A`), `42` by PID and frame. A
  negative reply records its code; a timeout leaves it unanswered, asked again when the link returns to ok.
  `ecuio_session_read_diagnostics(session)` asks the whole list again on every channel. `?diagnose=0` turns it
  off; `?poll=` and passive sessions ask nothing.
- `01 41` (monitors for this drive cycle) has PID 01's layout with A always 0; it marks the monitors PID 01
  listed (`ECUIO_MONITOR_CYCLE_ENABLED`, `_CYCLE_COMPLETE`, `ECUIO_DIAG_CYCLE`) and adds none. A Service 01
  item whose PID the ECU's support bitmaps omit is not sent and settles `ECUIO_DIAG_UNSUPPORTED` (4).
- The report is raw codes; the words are core's (section 3): `ecuio_channel_diagnostics_t`, fixed size, pinned
  by static asserts and `test_c_abi.c`: `flags` (`COMPLETE`, `MIL_ON`, `COMPRESSION`, `FREEZE_FRAME`), `rx_id`,
  `generation` (bumped as each item settles, not when an item asked again goes unanswered again), three code
  lists (stored, pending, permanent: outcome, negative code, count reported, count held, up to
  `ECUIO_DIAG_MAX_DTCS` (32) two-byte codes), up to `ECUIO_DIAG_MAX_MONITORS` (12) monitors, the freeze
  frame's code, up to `ECUIO_DIAG_MAX_FREEZE` (16) freeze values, and reserved words.
  `ecuio_session_get_channel_diagnostics` copies it under the identity report's rules. `ecuio_dtc_format`
  names a code (letter from A7-A6, then four hex digits); `ecuio_monitor_name(id, compression)` names a
  monitor (C and D differ on spark and compression engines).
- The freeze frame decodes through the `obd2` set (section 4): core rewrites `42 PID 00 data` as `41 PID data`
  and decodes with the set's def, so each formula exists once and values arrive in the set's units
  (ADR-0022). A PID the set does not define is not asked.
- The bridge logs one line per ECU once complete, and again after Read again (MIL, the lists, readiness with
  incomplete monitors by short name, the freeze frame's code); the recorder routes it into `events.log`.
- `mock://` has one channel, `0x7E8`, whose report (`core/src/transports/mock_ecu.h`, mirroring the fake ECU in
  `tests/fakes/fake_ecu.h` byte for byte) is published complete at attach; `?diagnose=0` gives none. The fake's
  freeze frame (3000 rpm) differs from its live values so a test cannot pass by reading the wrong service.
- ELM327's response count (section 7): for OBD requests a digit counts frames, not messages, so a too-small
  digit cuts a reply mid-message. `elm327_response_count` gives a digit only to a two-byte Service 01 request
  to one ECU whose PID is in the one-frame set; `03`, `07`, `0A` and every `02` go out with none. A digit
  that cuts a reply is caught: the transport removes that PID from the one-frame set and logs it.

**Why:** The codes are a fact about the car, not a signal, so they are not text defs shown as Live rows.
They are asked at connect because the MIL and codes are what a user plugs in to see and belong in
`events.log`. Raw bytes keep the report exact and the formatting rule in core. The freeze frame reuses the
`obd2` formulas rather than a second table that could drift. A `7F 03 11` settles only that item.

## ADR-0038: Clearing trouble codes, each ECU by its own ID, behind a gate core checks

**Status:** Accepted. Amends ADR-0015 section 3 and ADR-0037 section 1 (04 and UDS 14, one path each).

**Context:** Service 04 is the first request that changes the car: on each ECU that obeys it, it erases stored
and pending codes, the freeze frame and the MIL, resets every readiness monitor to incomplete (so the car
fails an inspection until driven) and zeroes the distance and time since clear. Permanent codes stay. What is
erased cannot be read back, so the clear needs a gate: the report read and saved first, a check on the
engine, and a confirmation saying what clearing resets.

**Decision:**
- One path sends 04 (section 1). `ecuio_engine_service_allowed` stays reads only, and a `static_assert` keeps
  04 out of every one-shot list. A channel's clear is a small state in the engine that builds the one byte
  `04` itself after the gate passes, through the one-shot slot. A second `static_assert` checks that the
  clear's first request is a service the engine allows and that `04` is one it refuses, so the clear state is
  the one place `04` can come from. Nothing else can enrol it: not a def, a URI key or a list.
- The gate (section 2): `ecuio_session_clear_diagnostics(session, channel, generation)` clears one ECU, named
  by its channel, at the report generation the caller saved. Core refuses before sending when that report is
  not complete or its generation differs (`ECUIO_ERR_REPORT_CHANGED`, 17); a channel past the count is
  `INVALID_ARGUMENT`; after close `SESSION_CLOSED`. The worker checks the generation again on taking it.
  - Engine check: the worker asks `01 0C` first and sends `04` only on 0 rpm. A higher speed ends the clear
    unsent (`ECUIO_CLEAR_ENGINE_RUNNING`); no answer or a negative one ends it `_NO_ENGINE_SPEED`. The engine
    module is the channel a row asks PID 0C of, else the session's channel on J1979's engine reply ID
    (`0x7E8`, `0x18DAF110`); a functional channel (tx `0x7DF`) is never it and a functional `01 0C` is not
    asked. The user's confirmation is the front end's: core takes no flag for it.
- The user's word on the engine: `ecuio_session_clear_diagnostics` is `ecuio_session_clear_diagnostics_with`
  with flags 0. `ECUIO_CLEAR_ALLOW_RUNNING` records `01 0C`'s answer instead of gating on it (an ECU with no
  engine speed is cleared too) and asks `01 0D` next: `04` goes out at 0 km/h, and above it or with no answer
  the clear ends unsent as `ECUIO_CLEAR_MOVING` (7) or `ECUIO_CLEAR_NO_VEHICLE_SPEED` (8), unless
  `ECUIO_CLEAR_ALLOW_MOVING` gives the word on a moving vehicle too. Any other flag is `INVALID_ARGUMENT`.
- Each ECU by its own ID (section 3): a clear goes to one ECU's physical request ID, the channel that read
  it, never the functional `0x7DF`, so what is cleared is exactly what the report and saved file show.
- The result is in the report (section 4), in reserved room: the outcome (`ECUIO_CLEAR_NONE`, `_CLEARED`,
  `_REFUSED` with its code, `_UNANSWERED`, `_ENGINE_RUNNING`, `_NO_ENGINE_SPEED`, `_REPORT_CHANGED`,
  `_MOVING`, `_NO_VEHICLE_SPEED`), `clear_rpm` and `clear_kmh`, and `ECUIO_DIAG_CLEARING` while one runs.
  After a `44`, or no answer to `04` (which may have cleared), the channel reads its diagnostics again at
  once, at a new generation; a refusal changed nothing, so nothing is read.
- The app (section 5): saved first, always. Before any call the bridge writes every ECU's report to a file of
  its own in the recordings folder (`diagnostics-<YYYYMMDD-HHMMSS>[ <vehicle>].jsonl`, `havne-cli`'s
  `diagnostics` lines), whether or not Record sessions is on; a failed write stops the clear. The log names
  the file relative to Documents, never a path with an account name. "Clear codes..." is enabled once a read
  has completed while connected and opens a confirmation saying what clearing erases (permanent codes stay),
  that the engine works best off, that some ECUs refuse with it running, that a moving vehicle is asked about
  once more, and the saved file's name; Cancel sends nothing. Each ECU's outcome is an activity-log line.
- Transports (section 6): J2534 and ELM327 take a clear as an atomic request per channel with its generation
  on the worker's turn; `04` is one byte, its `44` matched by service, with no ELM327 count digit. `mock://`
  answers `01 0C` and `01 0D` from its drive cycle and clears its report as the fake ECU does (codes and
  freeze frame gone, P0420 permanent, byte C's monitors incomplete) at any engine speed; a new connect starts
  uncleared. Its drive cycle opens each loop with 15 s of key-on engine-off, then a 2 s start.
- `havne-cli clear <uri> --yes [--engine-running [--moving]]`: `--yes` is the user's word on the command
  line; without it the command is a usage error (exit 2) that sends nothing. Once every ECU's read has
  completed (30 s at most) each `diagnostics` line is written and flushed (output that fails asks no clear),
  and each clear is asked at that line's generation (`report-changed` if re-read; an ECU never read is
  `not-read`). A `clear` line per ECU, the read after, and an `end` line counting `cleared` and
  `not_cleared`, exit 0 only when every ECU answered `44`.
- A module's own clear through UDS 14: `ecuio_session_clear_module_codes(session, targets, count, flags)`,
  each target an `ecuio_module_clear_t` (channel, the codes report's generation, the group,
  `ECUIO_MODULE_CLEAR_ALL` for `FF FF FF`).
  - The gate is the same, on the module's codes report: read to its end at the generation given, else
    `ECUIO_ERR_REPORT_CHANGED` at the call or `ECUIO_CLEAR_REPORT_CHANGED` on the worker; its `19 02`
    answered, else `ECUIO_CLEAR_NOT_READ`, nothing sent. Speeds are judged once for every target under the
    same flags. A part-written module or a run or clear already under way is `ECUIO_ERR_IN_USE`.
  - Physical only: a functional channel is `ECUIO_ERR_INVALID_ARGUMENT`, since a functional `14` reaches
    modules nobody read. A plan's closing keeps its functional clear (ADR-0066).
  - One path sends 14: the clear state builds `14` and the group alone (a `static_assert` beside 04's); `54`
    is matched by service. A `14` goes inside a module's declared session (ADR-0067).
  - The codes report grows into reserved room (`clear`, `clear_nrc`, `clear_rpm`, `clear_kmh`,
    `clear_group`, `ECUIO_MODULE_CODES_CLEARING`). After a `54` or no answer the module's codes are read
    again (and its J1979 report when it reads one); a refusal reads nothing. The outcome stays until a read
    it does not owe starts.
  - `havne-cli clear <uri> --uds [--ecu <rx>]... [--group <hex>] [--yes] [--engine-running [--moving]]`
    writes and flushes each module's `enhanced_codes` line first; the confirmation on standard error names
    each module and the group, asks `yes` on a terminal and needs `--yes` elsewhere (exit 2, nothing sent).
  - Simulated modules answer `14` after their boot, session and security handling: `FF FF FF` takes every
    code, a code's own value that code, any other group `7F 14 31`.
- Python's `Session.clear` and `clear_module_codes` clear at the generation of the report the script read and
  kept (`report=`, `reports=`); without one they raise `ValueError` before anything is asked.

**Why:** Havne is no longer read-only; the README banner, DISCLAIMER.md and CONTRIBUTING follow the code. A car in limp mode may need a clear while moving, out of
traffic, and J1979 allows it either way, hence the explicit word. Refused: the user's word alone for the engine; a functional clear on `0x7DF` (reaches modules that never
answered the read, erasing codes unsaved); saving the report only into a recording (it may be off); a confirmation flag in core; 04 as a one-shot list item (keeping it
out of the shared path is the property worth keeping).

**Note (2026-12-17), a module's own clear goes whatever its read answered:** the `14` no longer waits on an answered `19 02` (owner, 2026-12-17: clear always sends `14`, as the reference tool clears each module with a physical `14 FF FF FF` whatever the one before answered, and reads none first). The report is still read to its end at the generation given and saved first; a module whose `19 01` or `19 02` went unanswered or refused, or which had no room to open (its clear's visit opens it or ends `ECUIO_CLEAR_NOT_OPENED`), gets its `14`. `ECUIO_CLEAR_NOT_READ` is no longer set; `havne-cli clear --uds` and the app's Clear send it alike. This supersedes the Why's "reaches modules that never answered the read" for a module's own physical `14`; the functional clear stays refused, as it reaches modules no channel names and whose report nobody saved. **Note (2026-12-21), an operation's clear waits P2* (owner's decision):** a clear (`04` or `14`) an operation sends to a module (its close, its caused-code clears) waits P2* (5.05 s, or the plan's longer P2*) from its send, with or without a `78`, where it waited 100 ms. A test car's module answered a close's `04` with `44` 368 ms on and no `78`; the clear settled unanswered, and the `44` arrived during the next `14`, where nothing took it. The clear's own outcome is answered only on that module's positive answer (`44` or `54`) inside the window; a `78` restarts it, silence past it stays unanswered, nothing is sent again, and the next clear goes only once this one settles. Over ELM327 a `NO DATA` still ends the wait at once (the adapter stops listening). A clear's answer that neither an open request nor the functional clear takes is written to the operation's log as `late: no request open`. Cost: a close waits about 5 s more per silent module, and silent caused-code clears spend the codes stage's window sooner. The engine's own clear (the app's Clear, `havne-cli clear`) keeps its 100 ms wait: there a long wait would hold a request slot and the J2534 hold from every other channel's reads. Constant change: none.

## ADR-0084: On-board monitor results (Service 06, CAN form), read only

**Status:** Accepted.

**Context:** The monitors in Service 01's readiness bits say whether a test ran; Service 06 says what it measured
against its limits, which is what separates a catalyst about to fail from one that passed. SAE J1979 and
ISO 15031-5 define it, and paywall the tables; the public ones are manufacturers' and open-source readers'.

**Decision:**
- One read, no write path: `ecuio_session_read_monitors(session, channel, &read_id)` starts it and returns at
  once; `ecuio_session_get_monitors` copies the last report (`ecuio_monitor_report_t`, `struct_size` first).
  One read runs at a time (`ECUIO_ERR_INVALID_ARGUMENT` while one does). It runs through the engine's one-shot
  slot as a talk kind of its own whose ceiling is `06` and one MID byte (`request_talk.h`); `06` stays out of
  the request table (`ecuio_engine_service_allowed`) and of every list, so nothing else can enrol it.
- The walk: `06 00`, then `06 20`, `06 40` ... while bit 0 of the last bitmap is set (`06 E0` is the last);
  then `06 <MID>` for each MID a bitmap lists, in order. A MID's reply is `46` and records of nine bytes, each
  beginning with the MID: TID, unit-and-scaling ID, value, minimum, maximum (16 bits each, big-endian). A refused
  or unanswered first bitmap ends the read with that outcome (an ECU with no Service 06); a later refusal, a
  silent MID or a reply that does not parse is skipped, the rest is read, and `ECUIO_MONITORS_PARTIAL` says so.
  At most `ECUIO_MONITOR_TESTS_MAX` tests are kept, `ECUIO_MONITORS_TRUNCATED` when more came.
- Pass or fail is the limits' rule alone: a test passes when minimum <= value <= maximum, read signed when its
  unit-and-scaling ID is in the signed range (0x81-0xFE) and the table lists it. A test whose ID the table does
  not list is judged only when value, minimum and maximum are all below 0x8000 (signedness cannot change the
  answer) and has no verdict otherwise; one whose minimum exceeds its maximum has none, nor one all `0000` (J1979's
  test not completed since the codes were cleared).
- Scaling is a table of IDs whose scale, unit and offset two public sources state alike
  (`tests/fixtures/obd2/service06_scaling.csv` names them; `core/src/monitor_scaling.h` is checked against it
  row for row). An ID in one source only, or on which they differ, is not in it: the test reports its raw words
  and its ID, `ECUIO_MONITOR_TEST_SCALED` clear, and no guessed unit.
- `havne-cli monitors <uri> [--ecu <rx>] [--timeout <s>]` writes one `monitor` line per test (MID, TID, ID, raw
  words, scaled value and unit where known, verdict) and a closing `monitors` line; Python's `Session.read_monitors` returns
  the same fields. No app screen yet.
- The simulated ECU answers `06` for the bitmaps and four MIDs, one of them failing its limits, so the CLI,
  Python and tests read the same results as the fakes give.

**Why:** A walk in core keeps every front end from parsing frames and from keeping its own
scaling table. Costs: a read is dozens of requests on a slow adapter, so it is asked for, never part of the
connect; a car's own Service 06 form was not available to check the nine-byte record against (the form is the
open-source readers' and the manufacturers' published tables'), so the first car run is the test of it.


## ADR-0087: A survey of a car's diagnostic interface that writes nothing to a module, as one shareable file

**Status:** Accepted (owner 2026-12-24). Nothing is built.

**Context:** A connection that fails says little: a module that never answers, a gateway that drops a session
request and a DID refused 31 or 33 look alike from the front ends. A person helping on a support thread needs
the car's interface, not its identity: which modules answer and on which reply ID, what a gateway does, the
sessions a module grants, the DIDs it answers or refuses, whether security access is open. Pieces exist: the
probe's walk (ADR-0015), the DID scan and its `scan_refused` (ADR-0020), the multi-DID read (ADR-0071),
triage's tester present (ADR-0080), the health report's scrubbed file (ADR-0054). None walks sessions, a
gateway or `27`, and each names a refusal its own way.

**Decision:**
- `havne-cli survey <uri> <out> [--ids <list>] [--sweep <from>-<to>] [--dids <ranges>] [--seed [--level <n>]]
  [--signals <file> | --plugin <pkg>] [--timeout <s>]` writes one JSON file (`havne_survey: 1`) and one
  `survey` line a module. The command is `survey`. Core runs the walk and writes the file, as it does the health report, so the app can
  offer it later with the same text; `cli/survey_lines.h` only prints.
- The modules: the probe's functional walk, the ISO 15765-4 physical pairs, the `ecus` of `--signals` or
  `--plugin`, and `--ids`; each is asked `3E 00` on its request ID. `--sweep` asks `3E 00` on every 11-bit
  request ID in its range (at most 256); the walk asks only named IDs unless `--sweep` is given. A module's convention is the reply ID that answered:
  read off the bus where the transport hears every ID (SocketCAN, J2534's CAN with a pass-all filter), else
  tried as ADR-0020's rule (request + 8, the `18DA` swap); `unknown` when neither answered.
- The walk, one module at a time and one request on the bus at a time: `3E 00`; `22` over ISO 14229-1's
  identification range `F180`-`F19F` plus `--dids` (at most `ECUIO_ENGINE_SCAN_MAX` a module), through
  ADR-0020's scan; `19 01 FF` and `19 02 FF`; `10 03`, then the same reads again in it; `29 08` (the
  authentication configuration, a presence check); with `--seed`, one `27 <level>` (odd, 01 unless `--level`);
  `10 01` last. `--seed` is off by default: without it no `27` is sent.
- What it changes on a module: it writes nothing (no write, routine, reset, clear or key; never `10 02`). It
  enters the extended session and leaves it with `10 01`. With `--seed` it asks one seed a module, which on
  some ECUs starts the module's attempt delay, so the seed is opt-in and never repeated.
- The ceiling is a talk kind of its own, `survey`, with a `static_assert` list (`core/src/survey_ceiling.h`):
  `10 01`, `10 03`, `3E 00`, `22`, `19 01`, `19 02`, `29 08` and `27` with an odd sub-function 01 to 41. Never
  `10 02`, an even `27` (a key), `2E`, `31`, `14`, `11` or anything else; a survey runs no plugin code.
- Pacing and lockout: ADR-0020's scan pace and the channel's `?gap=`; `7F xx 78` waits as the engine does; `21`
  is asked once more after 200 ms, then recorded. `36` or `37` to any request ends that module's walk, and the
  walk of every module behind the same gateway. A seed is asked at most once a module a run, never while the
  attempts' store (ADR-0066 section 2.3) holds its delay open, and never followed by a key; the store is read,
  never written, since no key is offered. A positive seed is reported as its length and whether it is all zero
  (open), never its bytes.
- A gateway is told apart by its answers, not its make: a reply from an ID that is not the module's, or one
  outcome for one service class (the same NRC, silence, or `33`/`34` until an unlock) across every module that
  answers reads. The file names each class's outcome (`forward`, `nrc`, `silent`, `challenge`) and whether a
  later request saw a lockout (`36`, `37`, or silence after answers).
- Every refusal is structured: `{service, sub, did, session, nrc, name}`, the name from core's NRC table, so a
  file's refusals read as `scan_refused` and a replay's notes do. Each request's outcome is `answered`,
  `refused`, `silent` or `skipped` with its reason (lockout, store delay, not asked).
- Scrubbed by construction: no DID value at all (an answer is its length), no VIN, serial, seed, URI (the
  transport kind only), adapter version, label or time of day; `scrub::check` runs over the file before the
  rename, as for the health report. Core holds no make's IDs, DIDs or levels; they come from `--ids`, `--dids`,
  `--level` or a plugin, so manufacturer specifics stay out of the repository.
- ABI, appended: `ecuio_session_survey_start(session, const ecuio_survey_plan_t*, uint32_t* out_id)`,
  `ecuio_session_get_survey(session, ecuio_survey_report_t*)` (`struct_size` first; modules and refusals
  bounded by `ECUIO_SURVEY_MODULES_MAX` and `ECUIO_SURVEY_REFUSALS_MAX`, `ECUIO_SURVEY_TRUNCATED` past them)
  and `ecuio_survey_write(session, path)`. One survey runs at a time; a session running a conversation or an
  operation refuses one. The code is `core/src/survey/` (walk, judge, model, writer).

**Why:** One walk in core keeps the CLI and the app from parsing frames and wording refusals twice, and its own
ceiling makes "no write, routine, reset, clear or key" a compile-time fact, not a flag. A seed tells open from
delayed from locked out. On ISO 14229 modules a key counts the attempt, and on some a seed alone does; that is
why the seed is opt-in. Refused: building it in the CLI from `dids`
and triage's probe (no session control, no shared text); a default sweep of the 11-bit IDs (it sends on IDs a
car may use for its own traffic); `10 02` or a maker's sessions (a programming or unknown state can change
the module); keeping DID values (a make's serial DIDs are unknown to the scrub); retrying a refused seed; a make's
cues in core.

**Test plan, on the simulated ECU:** `mock://sim?modules=2&gateway=1&behind=7E9` with `route=` set to
`refuse`, `silent` and `gated` per class gives each gateway outcome; `sa=never`, `faults=seeddelay:1` and
`faults=relock` give locked out, delayed and a lockout seen mid-walk (the walk stops and the gateway's other
modules read `skipped`); `faults=sessionrefused` a refused `10 03`; the sim's `7F 29 11` an absent `29`; `vin=`
a VIN the scrub check must not find in the file. A ceiling test sends every service and sub-function byte
through the `survey` kind and pins the list. `CliSurveyTest` checks the file against its schema, and a
`replay://` of a recording surveys to the same file twice.
