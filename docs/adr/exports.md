# Viewing, export and import decisions

How a recording is viewed (the viewer's panes) and a copy's calibration tables are read, what leaves it (scrubbed by construction, as pcapng, CSV or a folder, or a health report) and what enters one (candump and CSV).

## ADR-0054: Exports and imports: scrubbed by construction, PCAP out, candump and CSV in

**Status:** Accepted. Built: pcapng, CSV and folder exports, frames in memory, the health report, candump and
CSV imports.

**Context:** A recording is the most useful thing to share and the most personal: VIN, calibration IDs,
serials, a Bluetooth address or path in the URI, the vehicle's label in the folder name. A user exporting a
file should not need to know what to look for.

**Decision:**
- **Section 1, scrubbed by construction, then checked.** Each field is classified and only a known-safe class
  is written as it is. Identification replies (Service 09; `62` for DIDs `F180`-`F1FF`) are left out with
  every segment and counted. Text signals keep name and unit; values are left out (enum labels stay). The URI
  keeps scheme, profile and plain query pairs core reads; host, port, address and paths become `<address>` or
  `<path>`. The vehicle label becomes `<vehicle>`. Activity lines of unknown kinds are left out.
  A segment on a diagnostic reply ID that cannot be reassembled is left out as unattributable (any `18DA` ID
  either direction; frames over 8 bytes on a reply ID no adapter reassembled; identification replies on other
  IDs read in normal and extended ISO-TP layouts, with their Consecutive Frames up to `ECUIO_FRAME_DATA_MAX`).
- **Then checked, before the rename.** Core collects the recording's identity values and searches the written
  bytes (text and hex, both cases, spaced or not; values under 6 bytes are skipped) and for any VIN-shaped
  token (17 of the VIN alphabet with a letter and a digit, not all hex, alone between non-alphanumerics, or a
  window inside a longer run whose ninth character is the check digit or whose maker code is listed). A match
  fails the export naming the class, never the value, and leaves no file. A recording whose `signals.json` is
  present but will not load refuses a scrubbed export.
- **Masked, not failed:** a VIN-shaped token that is not one of the recording's own identity values is masked
  as `*` in text a user wrote (CSV, events.log, signals.csv, markers.csv, signals.json, conditions.json;
  counted in `ECUIO_EXPORT_LEFT_OUT_VIN_MASKED`) and its whole message is left out in frames. The recording's
  own identity values anywhere, and a VIN shape in bytes core writes, still fail the export. Lowercase VINs
  are not recognized by design. A mask can span a write, so the last 49 bytes (`kMaskReach`, 3 x 16 + 1) wait
  for the next.
- **Raw** (`--raw`, `raw=True`) is explicit, never the default, and says so. Every export reports left-out
  counts by class and `failed_class` in a 120-byte report with reserved room:

  | Struct | Layout |
  |---|---|
  | `ecuio_export_report_t`, 120 bytes | `left_out[8]` by `ECUIO_EXPORT_LEFT_OUT_*`: IDENTIFICATION 0, UNATTRIBUTABLE 1, TEXT_VALUES 2, ACTIVITY 3, VIN_SHAPED 4 (the check's alone, so 0), VIN_MASKED 5 (tokens), ACCESS 6 (frames in memory alone: a seed, key or memory no capture cut); `failed_class` 80 (class plus one, 0 none), `values` 88, `files` 104, `files_left_out` 108, `rows` 112 |
  | `ecuio_import_report_t`, 80 bytes | `values` 48, `rows_no_time` 64 |
  | `ecuio_export_options_t`, 56 + 2 pointers | `layout` 24 + 2 pointers, `columns_utf8` 40 + 2 pointers |
  | `ecuio_csv_guess_t`, 48 bytes | `map_offset` 16, `reserved` 24 |

- **Section 2.** `ecuio_export(options, report)` (`FOLDER`, `CSV`, `PCAPNG`) and `ecuio_import(options,
  report)` (`CANDUMP`, `CSV`); `_with` variants take an `ecuio_cancel_t` (asked each pass, folder file and
  1024 rows; returns `ECUIO_ERR_CANCELED`, leaves nothing). An unknown format, flag or nonzero reserved word
  is `ECUIO_ERR_INVALID_ARGUMENT`. Writers are deterministic. Output goes to `<out>.partial-<pid>-<n>` made
  with an exclusive create, renamed without replacing where the file system allows, removed on any failure; an
  existing output is refused. The Log page's frames in memory go through `ecuio_scrub_frames` by the same
  rules, and (note 2026-12-25) leave out a security access's seed or key and a module's memory that no capture
  cut (ADR-0066's `27`, `67`, `63`, `76` and `36`, `ECUIO_EXPORT_LEFT_OUT_ACCESS`); a frame core already cut is
  kept. A bound channel's such frame reaches frame callbacks and queues cut, as its recording keeps it.
  Constant change: `ECUIO_EXPORT_LEFT_OUT_ACCESS` 6 (appended), `ECUIO_EXPORT_LEFT_OUT_COUNT` 7. The viewer's Export covers the whole recording; `--from` and `--to` are `havne-cli`'s.
- **Section 3, pcapng.** One interface (`LINKTYPE_CAN_SOCKETCAN`, 227; `if_tsresol` 6), FD flag kept, times the UTC
  start plus `host_us`. A frame stored reassembled is written as Single or First, Flow Control and
  Consecutive Frames, each with a packet comment that it was made up; a frame stored as it arrived is written
  as is. A frame no CAN frame can be is left out even raw. The section comment says scrubbed or raw, with counts.
- **Section 4, candump in.** can-utils `candump -L` grammar, strict and bounded; CAN XL and FD error frames and
  any unparsable line refuse the log (`line N: why`); a last line with no line end is dropped as torn. A frame
  up to 100 ms before its predecessor takes its time, further is refused. One recording is one bus
  (`interface_utf8` picks). The result is `frames.csv` as arrived (never `REASSEMBLED`) with no values of its
  own. Two passes must agree ("the log changed while it was read").
- **Section 5, CSV in.** A column map (`havne_column_map` 1; unknown keys refused by name; unit `s`, `ms`,
  `us`, `iso8601`, `time-of-day`; columns matched by header name, never index; a name or unit starting as a
  formula refused; map at most 1 MiB) over a strict RFC 4180 reader; a row with no time is left out and counted.
  Bounds: `header_row` 1 to 1000 (default 1; the preamble rows above it are skipped); 1 to 256 signals (`name` 1
  to 31 bytes, `unit` up to 15, `decimals` 0 to 3 default 2, `rank` 0 to 255); `missing` up to 16 texts of 1 to
  32 bytes; a row at most 64 KiB and 1024 columns; at most 1e8 rows; a time within 1e15 us (about 31 years);
  a row up to 100 ms before its predecessor takes its time; a time of day more than 12 hours back is the next day. `start` is never invented: with no UTC time the recording has no
  `utc` line and does not align on UTC. The result holds values alone (no frames: no replay, no frames check).
  `ecuio_import_csv_guess` writes a map from the header (the first 1000 rows within 1 MiB for the header, then
  up to 200 rows or 64 KiB below it), checked by the same `parse_map`; a time unit is never
  guessed except whole numbers in a column named as the time (read as ms, with a note).
- **CSV export.** The wide layout is the default (`Time (ms)` then `Name (unit)` per number signal; a row once
  every active column has a newer sample, or a fixed `row_ms` grid (`--rows sweep|<ms>`, 1 to 86400000); a column silent for 1 s or 3x its interval
  leaves the rule; at most 16384 columns; decimals and units from the def, locale-free). The long form
  (`time_s,signal,unit,value` under a `#` comment) is `ECUIO_CSV_LONG`. Both begin with a UTF-8 BOM (`EF BB BF`), refuse a
  formula-leading name or unit, and omit markers. `ecuio_export_estimate` sizes without writing.
- **Folder export.** A scrubbed copy, file by file by class (`events.log` by kind, markers kept but
  VIN-masked, unknown files left out and counted), each checked; the caller names the output folder.
- **Health report.** `ecuio_health_export` writes JSON or text from one model so both hold the same facts:
  scrubbed source, vehicle (model year, make, check-digit result; never the VIN, WMI or serial), the ADR-0045
  inspection, each ECU's readiness, codes, freeze frame, since-cleared values and identification outcomes
  (text left out), and ranked key values. It reads no clock (the caller gives time and ages), formats
  locale-free, takes a live session or a recording, and names a baseline by its `events.log` facts only.
  `havne-cli health` is reads-only (Services 01, 02, 03, 07, 09, 0A, never clear).

**Why:** Search-and-replace after writing misses shapes it does not know, so it is the second check, not the
method. Three front ends scrubbing means three drifting copies. libpcap cannot carry the made-up and scrub
comments. A raw default would be the path that leaks. An escaped CSV hands the apostrophe to the user's script.

## ADR-0080: Triage after another tool's failed flash, read only

**Status:** Accepted.

**Context:** A module another tool left part-written sits in its bootloader: it answers none of the default
session's reads, its peers log U0100, and a person can't tell whether it is alive or dead. Havne recovers only
its own journaled flash (ADR-0072), so the first help is a scan that says which modules still answer.

**Decision:**
- `havne-cli triage` and the app's Diagnostics **Copy triage** read each module as a scan does (identification,
  the emissions reads, UDS 19 01 and 19 02), then send one tester present, 3E 00, to a module none of those
  answered positively: `ecuio_session_probe_module` in `core.h`, through the DID read's slot, its own talk kind
  whose ceiling is 3E 00 alone. No session change, no clear, no write.
- The judgment (`cli/triage_lines.h`, shared by both front ends): `answering` on any positive read;
  `bootloader` ("answers, likely in its bootloader: recoverable over OBD by a flash tool") when it answers the
  tester present or a session request, refuses a read with 7E or 7F (not in the active session), or refuses
  its reads while a peer holds U0100 naming it; `refusing` when it only refuses; `unprobed` when the tester
  present was never sent (the DID read's one slot was busy past the wait); `not_answering` otherwise. One
  probe at a time: the next waits for the earlier answer to settle.
  Generic UDS cues only: U0100 names the engine ECU at 0x7E8 (ISO 15765-4); any other U0100 to U02FF is listed
  for the car, not tied to a module. A plugin may add a make's own cues.
- The output: one `triage` line a module (state, verdict, reasons, ids, codes) and, with `--text` or the
  app's button, a text for a support thread (with `--text` standard output holds the text alone). Both leave out
  the VIN (09 02, F190), the serial (F18C) and any item `ecuio_text_has_vin_shaped` takes, core's own scrub
  test, inside a longer token too. The app's button runs the scan without blocking the window.

**Why:** The cue that separates a module in its bootloader from a dead one is an answer to something no
default session refuses; 3E 00 is the least such request and changes nothing. Costs: a module whose
bootloader ignores 3E 00 and every read reads `not_answering`; a module that answers nothing in any session
is beyond any read.

**Note (2026-12-23): expected modules.** A plugin manifest's optional `expected` lists 1 to 32 of its `ecus` by
id, the modules a vehicle of the plugin's kind should have (core 0.10.0; an older core refuses the key; the
getters are `ecuio_plugin_expected_count` and `ecuio_plugin_expected`). Core asks nothing for the list:
`havne-cli triage --plugin <package>` names each expected module the session doesn't ask or that doesn't answer
as a `triage_gap` line ("expected at 0x7E9, silent"), and `--text` adds a line for each. The app's own display
of the gaps and a vehicle manifest apart from the plugin's are not part of this note.

**Note (2026-12-24): expected modules live.** A session on such a plugin's set judges each expected module from
the reads it already makes of the module's channel (identity, diagnostics, PID support), sending nothing more:
`ecuio_session_expected_count` and `ecuio_session_get_expected` give its state (waiting, answered, silent, not
asked) and, when silent or not asked, the words. A module is silent only once none of its reads is still out.
`havne-cli` commands that wait for identification say each such module on standard error once the session has
settled, and when that wait runs out first, each one still waiting as "expected at 0x7E9, no answer yet". A plugin
without the conversation tier keeps its list in a part that never talks, never needs consent and never refuses a
signal set another plugin's part holds.

## ADR-0061: The viewer's chart in panes, two cursors and a span's statistics

**Status:** Accepted.

**Context:** One plot with each trace on its own scale reads for a glance, not analysis: no axis, no span
statistics. Analysts read stacked panes on one time axis and a span between two cursors. The reader answers from
per-second summaries, and the CLI must print what the viewer computes.

**Decision:**
- Section 1: each trace is drawn in the pane of its unit (one quantity shares a pane through core's imperial
  table), panes stacked in order of first appearance, each with a y-axis of 2 to 4 round ticks and the unit at
  the top, range padded 5 %. At most 4 panes (3 on an upright phone), at least 72 px each; past a limit the
  lowest-ranked units fold into one "mixed" pane with per-trace scales and no axis. Value labels stay at the
  right. A user range (Ctrl+wheel, axis drag, pinch) lasts while the recording is open; a double-tap on the
  axis resets. Markers, findings and stretches span every pane. Live keeps one pane.
- Section 2: a tap places cursor A at the nearest sample of the first plotted signal; a long press or
  Shift+click places B. Handles drag and snap to a sample at release; the earlier cursor reads as A.
- Section 3: `ecuio_recording_stats` fills per signal over the closed span `[t0_us, t1_us]`: `samples`, `first`
  and `last` (the value in force at each end), `lowest`, `highest` with their first times, `mean` (arithmetic,
  to match a spreadsheet's AVERAGE over the wide CSV; NaN left out). Text signals give counts only.
  `ecuio_recording_step` finds the next or previous sample. Change and rate are formed by front ends. The
  per-second summary carries a sum, so a span reads raw rows only for its two partial seconds (memory 40 bytes
  per number signal per second). Core gives values as recorded; the app converts for display.
- Section 5: the app asks on a pool task. `havne-cli view --span A:B` adds `stats` lines; Python has
  `Recording.stats` and `.step`.
- Section 6, Live's pause: a drag on Live's chart snapshots each plotted signal's history and pauses only the
  chart (session, Dashboard and rows go on). A "Live" button, Space, or a drag past the snapshot's end resumes.
  Live, a disconnect, a unit change, a new signal set or leaving the page drops the snapshot.

**Why:** Refused: several y-axes on one plot, user-assigned panes, cursors fixed at the edges, a mean from raw
rows (slow on a phone), a time-weighted mean (disagrees with the analyst's sheet) and a pause that records.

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
  answer) and has no verdict otherwise; one whose minimum exceeds its maximum has none.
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

## ADR-0089: Calibration tables, read side: a definition file, a view of a copy, and a live cursor only on a proven calibration

**Status:** Accepted as a design; nothing of it is built. Out of its scope, for 2.0: editing a cell, importers (XDF, ECUFlash XML, A2L), checksum repair, and a flash of an edited image; table corrections from logs and hit maps come after it.

**Context:** A copy (`.havnedump`, [ADR-0066](writes.md)'s "A copy" bullet, under section 4's dump) is bytes; what a person reads in it is tables, a fuel map's cells over engine speed and load. Tuning editors keep a definition apart from the image, and a definition read against another calibration shows plausible numbers from the wrong bytes. Forces: core decodes and the UI is handed final values; the ABI is append-only; car definitions stay private, and Havne ships the format and a simulated example; nothing here sends a request beyond ADR-0021's identification.

**Decision:**
- **The file** is `havne_tables: 1`, UTF-8 JSON read by core's strict parser under a signal file's rules (ADR-0051: unknown and duplicate keys refused, line, column and key named, `notes` and `x-` ignored, bytes and never a path; fuzzed as `fuzz_tables_file`; bounds `ECUIO_TABLES_FILE_MAX_BYTES` 1 MiB, `ECUIO_TABLES_MAX` 1024 tables and axes each, `ECUIO_TABLE_MAX_CELLS` 65536). Keys: `name`; `source` as a signal file's, kept in every copy; `calibration` (below); `axes[]`, each `id`, `name`, `unit` (ADR-0022's codes), `decimals`, an optional `signal` (a signal key, the cursor's input), and either fixed `values` or stored (`address`, `count`, `dtype`, `order`, `stride`, `scale`, `offset`); `tables[]`, each `id`, `name`, `group` (ADR-0050), `kind` (`scalar`, `curve`, `map`, `flags`, `enum`), `address`, `dtype` (`u8` to `s32`, `f32`), `order` (`be` or `le`, required: makers differ), `major` (`row` or `column`, required on a map), `stride` and `row_stride` in bytes (packed when absent), `x` and `y` naming axes (one for a curve, two for a map), `scale` and `offset` or neither (a raw table, shown raw until a scale is known, never guessed), `unit`, `decimals`, an enum's `values` or a flag table's `bits`, `alias` (another table's id: its bytes read another way), `provenance` (`by`, `how`: `documented`, `derived` or `guessed`; `note`) and `limits` (`min`, `max`: the author's guidance, shown and never a gate). Addresses are the module's, as a copy's ranges are. Refused at load: a missing `order` or `major`, an axis of another count than its table's dimension, fixed values not strictly monotonic, a zero scale, two tables over one byte unless one is the other's `alias`.
- **The calibration it matches.** `calibration` names the module (`ecu`, its reply ID) and at least one of `calids` (Service 09 04 texts) and `marks` (an address and the byte strings allowed there, ADR-0077's form). Each key that is stated must hold: `calids` lists a calibration ID the copy recorded for that module, and every mark holds in the image's bytes. A copy that recorded no calibration ID and a raw file bind by marks alone, so a definition with `calids` and no marks binds neither, and a marks-only definition binds any image whose marks hold; each table and stored axis must lie wholly inside one of the image's ranges. Anything else is refused in core's words ("written for calibration `<id>`; this copy holds `<id>`") and nothing of the file shows. There is no override: a definition that is nearly right is the author's to edit.
- **Images.** A copy, through `ecuio_dump_t` (its ranges place each byte at its module address; its record holds the module's calibration IDs and CVNs; `ecuio_dump_verify` passes before it binds), or a raw file whose bytes the host reads and hands to core with the `base` address the person states. A stored axis that is not strictly monotonic as read shows, flagged, and draws no cursor; a non-finite `f32` cell shows no value.
- **The live proof.** The cursor is drawn only where core judges the running calibration is the image: the session's identity for the definition's `ecu` (ADR-0021's `09 04` and `09 06`) is complete and answers the calibration IDs and CVNs the copy recorded, each pair equal and in its place. The copy read them from the module whose bytes it holds, once, before its reads ([ADR-0066](writes.md)'s "Dump identity" bullet). The CVN is the module's own checksum over its calibration, so a byte it covers changes it; a calibration ID is text in the image that a tune's writer may leave as it was, and a part number (`F112`, say) stays the same under a custom calibration ([ADR-0072](flash.md)'s "a restore binds by the map's DID" note), so neither is a proof. Core re-judges when the identity's `generation` moves. Unproven, the view draws no cursor and shows core's reason: `NO_RECORD` (a raw file), `NO_CVN_RECORDED`, `NOT_READ_YET`, `NOT_ANSWERED` (no `09 06` reply), `CVN_DIFFERS`, `CALID_DIFFERS`, `OTHER_MODULE` or `NO_SESSION`; a replay reads no identity, so it draws none. There is no "likely" cursor.
- **The cursor** is computed in core: `ecuio_table_locate` takes each axis's input in the axis's unit, as the values callback gives it before display conversion, and returns the fractional column and row, the value interpolated linearly (bilinearly on a map) and flags `ECUIO_TABLE_CLAMPED_X` and `_Y` at an axis's end. An axis with no `signal`, a signal the session's set lacks, or a unit other than the signal's draws none (`AXIS_UNBOUND`). The point is Havne's interpolation, not a claim about the module's.
- **ABI** (`tables.h`, appended; opaque handles, POD structs with `struct_size` first, `flags` and `reserved`): `ecuio_tables_load(bytes, length, &tables)` and `ecuio_tables_free`, the refusal's words in `ecuio_last_error_detail()`; `ecuio_tables_get_info`, `ecuio_tables_get_table` (`ecuio_table_t`) and `ecuio_tables_get_axis` (`ecuio_table_axis_t`) by index; `ecuio_table_image_from_dump(dump, &image)`, `ecuio_table_image_from_bytes(bytes, length, base, &image)` and `ecuio_table_image_free`; `ecuio_tables_bind(tables, image, &bind)` with its refusal by name; `ecuio_table_cells(tables, image, table, cells, capacity, &count)` (`ecuio_table_cell_t`: raw, value, `ECUIO_TABLE_CELL_NO_VALUE`, `_OVER_LIMIT`), `ecuio_table_axis_values`, `ecuio_table_label` (an enum's or a flag's text), `ecuio_table_locate` and `ecuio_tables_live_match(tables, image, session, &match)`. Kinds 1 to 5, dtypes 1 to 7 and the reasons above are append-only values; a scale beyond linear (the formulas 2.0's importers bring) is an appended `scale_kind`, and a table this core can't scale reads raw.
- **The view.** A copy in Settings, Backups opens a Tables view; no page joins the navigation (ADR-0082). Tables are listed by group under ADR-0050's filter; a curve is a line and its cells, a map a heat-map grid with its breakpoints on the edges, a scalar, enum or flag table one value. Hover or tap shows a cell's raw and scaled value, its address and its provenance; a raw table is gray with "no scale known", a `guessed` one marked, `limits` a band. With a proven match the cursor is a ring at the point with its four cells outlined, moved on the 10 Hz tick (ADR-0005); without, one line under the grid gives core's reason. No cell takes input. `havne-cli tables check <file> [--dump <copy> | --image <file> --base <address>]` and `tables show <file> --dump <copy> [--table <id>]` (JSON lines of axes and cells) print the same words.
- **The simulated ECU** answers `09 04` and `09 06`, its CVN a checksum over its calibration range, so a changed byte changes its CVN; `examples/tables/sim.json` is a made-up definition over its memory and the one Havne ships.

**Why:** A definition bound by its calibration ID reads the layout it was written for, and a CVN the module computes over its own bytes is the one cheap proof that the running calibration is the image, read at every connect already. Refused: a calibration ID or a part number as the live proof (a tune may keep either); reading the calibration back at connect to hash it (an unlock and a dump's envelope for a view); a cursor on any image with a warning (a confident cursor on the wrong cell); a scale guessed for a raw table; a default byte order; `limits` as a gate (a 2.0 write stays held to ADR-0072's map); XDF as the format (its own grammar and string formulas: an importer's input, later); a page in the navigation. Assumptions: a module's CVN covers the bytes its definition's tables occupy, and a tune that forges its CVN defeats the proof, which the view names as the CVN's.

**Test plan:** each load and bind refusal pinned with its words, line and column; the fuzz target; `tables show` goldens over a sim copy for each dtype, byte order, major order, stride and alias; locate at the corners, mid-cell, clamped, on a descending axis and on a curve; on the sim, the match: equal (proven), a byte changed after the copy (`CVN_DIFFERS`), a `09 06` refused by a fault (`NOT_ANSWERED`), a raw file (`NO_RECORD`); mutants matching by calibration ID alone, by part number and by the first CVN only each fail a case; a QML test that the cursor is hidden unless proven and the reason line shows.
