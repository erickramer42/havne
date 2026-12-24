# Viewing, export and import decisions

How a recording is viewed (the viewer's panes), what leaves it (scrubbed by construction, as pcapng, CSV or a folder, or a health report) and what enters one (candump and CSV).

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
  | `ecuio_export_report_t`, 120 bytes | `left_out[8]` by `ECUIO_EXPORT_LEFT_OUT_*`: IDENTIFICATION 0, UNATTRIBUTABLE 1, TEXT_VALUES 2, ACTIVITY 3, VIN_SHAPED 4 (the check's alone, so 0), VIN_MASKED 5 (tokens); `failed_class` 80 (class plus one, 0 none), `values` 88, `files` 104, `files_left_out` 108, `rows` 112 |
  | `ecuio_import_report_t`, 80 bytes | `values` 48, `rows_no_time` 64 |
  | `ecuio_export_options_t`, 56 + 2 pointers | `layout` 24 + 2 pointers, `columns_utf8` 40 + 2 pointers |
  | `ecuio_csv_guess_t`, 48 bytes | `map_offset` 16, `reserved` 24 |

- **Section 2.** `ecuio_export(options, report)` (`FOLDER`, `CSV`, `PCAPNG`) and `ecuio_import(options,
  report)` (`CANDUMP`, `CSV`); `_with` variants take an `ecuio_cancel_t` (asked each pass, folder file and
  1024 rows; returns `ECUIO_ERR_CANCELED`, leaves nothing). An unknown format, flag or nonzero reserved word
  is `ECUIO_ERR_INVALID_ARGUMENT`. Writers are deterministic. Output goes to `<out>.partial-<pid>-<n>` made
  with an exclusive create, renamed without replacing where the file system allows, removed on any failure; an
  existing output is refused. The Log page's frames in memory go through `ecuio_scrub_frames` by the same
  rules. The viewer's Export covers the whole recording; `--from` and `--to` are `havne-cli`'s.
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
