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

## ADR-0085: A format 4 flash declares its check, and may name a dump plan to read back

**Status:** Accepted as a design; nothing of it is built. Built, it amends ADR-0077's "Services are derived" (the check's id default) and the 2026-12-14 note of ADR-0066 in flash.md (which read-back a plugin declares); every gate of ADR-0066 and ADR-0072 stands. It sits here beside ADR-0080 because the flash decisions' file is at its size cap.

**Context:** ADR-0077 lets a format 4 flash leave `check` out, so ISO 14229-1's `FF01` applies and only the `pass` bytes are written. A module with no routine there refuses it, and a module's routine may answer its pass bytes at once, whatever was written (the 2026-12-17 note: a helper flash's check passes after a run that wrote nothing). A lowered flash with no check of its own would end WRITTEN with no word that the module took the image. Nor does every module upload what it holds: a read-back that is required would refuse every module that can't, and one that is guessed would read a range the plan never wrote.

**Decision:**

- **A check is required.** A format 4 flash plan declares one of two, and the loader refuses a flash plan with neither ("`<plan>`: a flash declares no check after the write"), as it refuses any plan of its kind before a request:
  - the **module's check routine**: its id and the `pass` bytes it answers when the image is good, as format 3's `check` and `pass`, now both written for each flash (no default id: `FF01` is not assumed present); or
  - a **helper CRC**: a routine of the plan's helper (ADR-0066's RAM window and start routines) that answers the CRC of each written region, which core compares with the CRC it computes from the file's bytes for that region. A differing or unanswered CRC ends RECOVERY_NEEDED as a failed check does.
- **The check is the verification.** It runs after the last sector and before the close, exactly where format 3's does, and a run that wrote nothing or was canceled never reaches it as a pass. A helper CRC is judged by core's own CRC, never by pass bytes the module chose.
- **`read_back` is optional.** A flash plan may name a dump plan of the same plugin and map in `read_back`, where the module can upload. The loader accepts it only where that plan reads by `read` or `upload` (never a kernel read) and its regions cover every region the flash writes; any other is refused at load. Where named, core reads each written region after the check as the 2026-12-14 note says and compares it byte for byte; only then does `ECUIO_OPERATION_CHECK_READ_BACK` rise. Where left out, the check stays the verification, without the bit, and the end's words say the image wasn't read back (2026-12-17 note). A module that can't upload names no dump plan and loses nothing; no key is `read_back: false`.
- **Both run inside the gate.** The read-back's requests are the dump plan's, passed by ADR-0072's `WireInMap` on the bound map; a helper CRC's start and its answer are the plan's declared requests under the protocol's ceiling. Neither adds a service no format 4 plan could already name.
- **Order of the build.** The loader's refusal and the schema, the simulated ECU's check with a module that passes at once, then `FlashSequence.tla`'s abstraction (the check step before the close; mutant: no check). Constant change: none; the ABI appends the plan's check and its `read_back` name with the build.

**Why:** A flash that ends on a check the module may answer without looking is the one an owner can't tell from a good one; a required check keeps the end's words true, and a helper CRC gives a module with no routine of its own a check core computes itself. An optional read-back keeps what a dump gives where a module uploads and costs a module that doesn't nothing. Refused: a default `FF01` check (a module without it passes or fails by its answer to a request nobody declared); a required read-back (modules that can't upload would be unflashable); a `read_back` of a plan from another plugin (its map isn't this one's); a bit set by a check alone (ADR-0066's CHECK_READ_BACK means the bytes were read).

**Assumptions:** the module's check routine, where declared, looks at what was written (the plugin author's word, shown by a bench run); a helper's CRC code is the author's and runs under ADR-0066's helper gates, and core's own CRC of the file is the reference.
