# ADR-0056: The analysis log: picked signals logged at the bus's own pace between an explicit Start and Stop, exported as one wide row per sweep

- **Status:** Accepted. Built: the focus (section 2), the recorder
  attached to a running session (section 3), the rows and the wide CSV
  with its estimate (sections 4 and 5), `havne-cli log` and the app's
  Start log and Stop log, the viewer's Export and a focus's minimum time
  between sweeps (the appendices). The navigation aids (section 6) are
  v0.7.3's. The unasked list and the default pick, the focus's second
  use, are v0.8.0's (the appendices of 2026-11-13).
- **Date:** 2026-11-07.
- **Builds on:** [ADR-0015](0015-request-engine.md) (the request
  engine) and [ADR-0039](0039-full-service01-coverage.md) (its two rate classes);
  [ADR-0049](0049-recordings-in-core.md) (recordings in core, markers,
  the viewer); [ADR-0054](0054-exports-and-imports.md) (exports
  scrubbed by construction, the CSV export as built).

## Context

People who study a car's behavior over a drive (timing under load,
knock, fuel trims, boost) work from a log of a few dozen signals they
chose, taken over a planned run and read in a spreadsheet or a
dedicated analysis tool. The logs they pass around share one shape:
one header row, a time column first, one column per signal named with
its unit, one row per pass through the signals with every cell filled,
and a few hundred KB to about 1 MB for a 10-20 minute drive.

Havne records already, but not in that shape or by that workflow:

- **Record sessions is all or nothing.** The recorder (ADR-0049)
  attaches after `ecuio_session_create` and before
  `ecuio_session_start`, so a recording spans the whole session. There
  is no "start logging now" on a running session.
- **The request set is the profile's.** A session polls every request
  its profile and URI give (after the probe drops what the ECU
  refuses), in two rate classes. Ticking a signal on Live picks what is
  plotted, not what is asked, so a log of five signals is paced like a
  log of fifty.
- **The CSV export is long form** (`time_s,signal,unit,value`, one row
  per sample), in `havne-cli` only. The app has no export of a
  recording; its Log page exports the frames in memory.

## Decision

### 1. The workflow

Connect; pick signals (Live's checkboxes, the same list that picks the
plotted traces); **Start log**; drive; **Stop log**. Stop closes the
recording, which then opens in the viewer and exports. Record sessions
stays as it is, the always-on mode beside this deliberate one.

- **Nothing waits for a save.** The recorder writes as it goes, so a
  crash or a dropped link keeps everything up to that moment; Stop
  only closes the folder.
- **No buttons while driving** beyond Start and Stop: nothing to mark,
  nothing to press during a run. What happened is in the signals
  (throttle, RPM, load), and the whole log is the record, steady state
  as much as any pull.
- **A live readout beside Stop log:** the time logged and the size so
  far at the current row rate (`12:30, 0.8 MB`).

### 2. Requests narrowed to the picked signals

A new call narrows a running session's rotation to the picked signals:

```c
/* Asks only the requests that carry these signals, until called again;
 * count 0 asks the whole set again. Append-only ABI. */
ecuio_status_t ecuio_session_set_focus(ecuio_session_t* session,
                                       const uint32_t* signal_ids,
                                       uint32_t count);
```

- The engine parks every request whose defs are all outside the focus
  (it stays in the table, it isn't refused) and runs the picked ones
  in the fast class, so the rotation is as short as the picks allow.
  Packing (several Service 01 PIDs to a request) keeps working over
  what is left.
- Passive signals (broadcast frames a listener hears) aren't asked;
  the focus only chooses which of them the log keeps.
- The probe and the DID scan are untouched: the focus applies to the
  rotation after them.
- One call on the worker's own queue, so the rotation changes between
  two requests, never inside an exchange.

### 3. The recorder attaches to a running session

`ecuio_session_record` also accepts a session that has started: the
recorder's ring is attached on the worker between two frames, and the
recording starts at that frame, its time 0 there. ADR-0049's rule
(attach before start) gets a dated amendment: before start is still how
Record sessions works; after start is the analysis log. A second
attach while one is live stays refused.

### 4. Rows: one per sweep, derived at export

A row is written once **every picked signal has a sample newer than the
previous row's**. For a polled set that is one row per sweep through
the rotation; for a mix of polled and broadcast signals it follows the
slowest picked signal, which is the rate at which every cell is new.

- Derived from the values at export, so it needs no new record in the
  recording, and it works on every recording already made, replays and
  imports included.
- No ceiling while logging: the bus and the ECU set the pace, and fewer
  signals run faster. An advanced setting, a minimum time between
  sweeps (default off), exists for a slow adapter or a busy ECU, not
  for file size.
- A row's time is the sample that completed it, in integer ms from the
  log's start. Each cell is that signal's newest value at the row's
  time: held, never interpolated or averaged, so a spike is shown as
  read or not at all.
- **A signal that stops answering never holds up the rest.** One with
  no new sample for 1 s, or 3x its own usual interval if that is
  longer, leaves the rule, and rows go on without it; its cells are
  left empty, never 0 and never its last value, since 0 is a reading
  and a held value hides the loss. It rejoins the rule with its next
  sample. Spreadsheets and analysis tools read an empty cell as
  missing.

### 5. The export: the wide CSV, sized at export

The wide layout becomes the CSV export's default, in core
(`ecuio_export`), the app and `havne-cli`:

```
Time (ms),Engine speed (rpm),Vehicle speed (km/h),Ignition timing (deg)
0,812,0,10.5
48,815,0,10.0
```

- `Time (ms)` first, then each signal as `Name (unit)` in the picked
  order; every cell filled unless its signal is silent (section 4); comma, CRLF, no
  quoting needed (a name or unit holding a comma or a quote is quoted
  per RFC 4180, a formula-shaped one still fails the export as today).
- **Units:** the app's export in the units the app shows (its metric
  or imperial choice), `havne-cli`'s by its `--units`, metric by
  default; both through core's `ecuio_display_convert`.
- **Decimals:** each signal's own decimal places, as the app shows it
  (`decimal_places`, 0 to 3, one more where a conversion needs it, kPa
  to psi). Compared with logs other tools write for the same OBD
  signals, these match (engine speed, coolant and intake temperature,
  speed, timing, throttle) or give exactly the PID's resolution (load
  and fuel trims at one decimal: their steps are 0.39 % and 0.78 %).
  The one that rounds a step away is the MAF (0.01 g/s shown to one
  decimal), which goes to two.
- The long form stays, behind `--layout long` (`havne-cli`) and an
  option in the app, for pandas and R. This is a change in the default:
  a CHANGELOG "Changed" line, in a minor release (ADR-0048).
- **The whole log, sized by its time resolution.** The export always
  covers the whole log (steady state is as much the analyst's as any
  pull); its size is set by the row interval: every sweep (the
  default), every 100 ms, every 250 ms, or a custom interval, with the
  file's size estimated beside each choice before anything is written,
  and the last choice remembered. Thinning keeps each row's newest
  values, as above. The other two levers are the driver's: fewer
  signals picked, and a shorter log between Start and Stop.
- Scrubbed as every export is (ADR-0054): identification and text
  signals left out, the file checked for the car's identity.

### 6. The viewer, for the analyst

The log reads as well in Havne's viewer as in the analyst's own tool,
and the viewer aims to be the better of the two: moving around a long
log quickly, never cutting it.

- Zoom and pan over the whole log, the cursor reading every picked
  signal at once (built).
- Navigation aids, not trims: jump to the next or previous stretch of
  high load and of steady cruise, found from the signals, with
  thresholds the user can change:
  - high load: throttle at 80 % or more while engine speed rises, for
    at least 1 s; engine load at 80 % or more where there's no
    throttle signal;
  - steady cruise: speed within 2 km/h and throttle within 3 % for at
    least 10 s.

  The defaults are a starting point, tuned against real logs before
  the feature ships.
- The roadmap's chart panes, two cursors and a span's statistics (the
  time between the cursors, each signal's change, lowest, highest and
  mean), which an analyst reaches for first; their own ADR.

### 7. Front ends

- **The app:** Start log, Stop log and the readout in the header while
  connected; the viewer's Export (pcapng, CSV wide or long, a folder
  copy) with the row interval and its size estimate. This also closes
  the app's missing recording export.
- **`havne-cli`:** `havne-cli log <uri> --signals <names> <folder>`
  (focus, record, stop on Ctrl+C or `--seconds`);
  `havne-cli export ... --format csv [--layout wide|long] [--rows
  sweep|<ms>]` (`--from`/`--to` stay for scripts).
- **Python:** `session.set_focus([...])` and recording a running
  session; pandas reads the export or `signals.csv`, so no wrapper of
  the export is needed.

## Alternatives considered

- **Reconnect behind the scenes with the picked set.** No new core
  call, but Live goes blank for the reconnect, the probe runs again,
  and an adapter that takes seconds to set up (ELM327 over Bluetooth)
  makes Start feel broken. Kept as the fallback if the focus call
  proves hard on a transport.
- **The recorder marks each sweep's end** (a record per pass). Exact,
  but a new record kind, no help for recordings already made, and
  undefined for broadcast signals. The derived rule gives the same
  rows for a polled set.
- **A rate ceiling while logging, for file size.** Throws away data
  that can't be had again; the size belongs at export, where the full
  log is kept.
- **Trimming the export to marks or to detected pulls.** Marks need a
  button pressed while driving, and both cut away the steady state an
  analyst reads alongside the pulls. The size comes from the row
  interval instead, and the viewer's navigation finds the pulls.
- **Averaging when thinning.** Smooths a knock spike or a misfire into
  nothing; held values are what was read.
- **A spreadsheet workbook (`.xlsx`) instead.** Overlaps the wide CSV,
  which spreadsheets and analysis tools read as is; left in the
  potential roadmap.

## Consequences

- Two append-only ABI additions (the focus call, attach after start)
  and a change of the CSV export's default.
- The engine gets a parked state beside refused; tests pin that a
  parked request comes back on `count 0` and that the probe's results
  survive a focus.
- The app gains its recording export, and with it the scrubbed copy to
  share from the phone.
- What a log of N signals reaches on each adapter is measured, not
  promised: a bench row per transport (J2534, ELM327 over USB, WiFi and
  Bluetooth, SocketCAN) in the run sheets.

## Appendix: the build (2026-11-07)

Steps 1-6 of the build (the focus, the recorder attached to a running
session, the wide CSV and its estimate, `havne-cli log`, the app's Start
log and Stop log, the viewer's Export) are v0.7.0's; the minimum time
between sweeps (section 4) and the navigation aids (section 6) are
v0.7.1's, decided 2026-11-07.

**Section 2, the focus, as built:**

- `ecuio_session_set_focus(session, const uint16_t* signal_ids, count)`
  (`core.h`): the ids are `uint16_t`, as every other id list in the ABI
  (`ecuio_session_get_unsupported_signals`, the absent signals), not the
  `uint32_t` section 2 wrote. A NULL session, or NULL ids with a count,
  `ECUIO_ERR_NULL_ARGUMENT`; an id the session's set lacks
  `ECUIO_ERR_INVALID_ARGUMENT` with "no signal with id N in profile P" in
  the detail and nothing changed; after close `ECUIO_ERR_SESSION_CLOSED`.
  Before or after start alike.
- The session keeps the picks (the ids in the caller's order, one byte
  per def) under a mutex with a generation; each requesting worker
  (J2534, ELM327, SocketCAN) takes a new generation once before its
  loop and then between passes, beside the clear and Read again
  requests (`ecuio_take_focus`), maps each picked def to its request
  (the mux key at offset 0, the channel of its `message_id`) and calls
  the engine: a request none of the picks reads is `parked`, a state
  beside `dropped` (out of the rotation, in the table, back on a count
  of 0); the kept ones run in the fast class and get their class back at
  the end (`slow_default`). The walk, the DID scan, identification,
  diagnostics, a clear and a request already out are untouched; a
  dropped request stays dropped; packing gathers kept requests alone.
- A request added under a focus (a scanned DID found) starts parked,
  and the worker resolves the stored picks again at its next pass: a
  pick that names the DID unparks it, and one that doesn't leaves it
  parked until the focus's end.
- The engine moves a channel's generation only when the focus changed
  its count of requests in the rotation, so a channel the focus leaves
  as it was isn't republished in its support report.
- A requesting session refuses a focus that would leave it nothing to
  ask: none of the picks reads a request the session can make (passive
  signals, Service 09's, a request the walk dropped, a DID the scan
  hasn't found, under `?poll=` any but the polled PID's).
  `ECUIO_ERR_INVALID_ARGUMENT`, "the focus leaves nothing to request" in
  the detail, and the focus it had stands. A focus with one askable
  pick among others is taken. The worker keeps what is askable in step
  with the table (a drop, a DID found), so the call judges by the table
  as it stands.
- `mock://`, `replay://` and a listening session ask nothing and accept
  any focus, changing nothing: their values aren't asked for.
- The call clears the thread's detail on entry, so a refusal without
  words of its own leaves none from an earlier call.
- Python: `Session.set_focus(signals)`, ids or names, before or after
  `start()`; an id outside 0-65535, or one that isn't an `int` (a
  `bool` among them), is a `ValueError` before the call.
- The focus is judged against the session's requests when the call is
  made. A focus taken and later left with nothing to ask isn't refused
  after the fact: the first walk after start, the walk of a focus set
  before start, a re-walk after a recovery, or an NRC can drop every
  pick, and the session then asks nothing until the focus changes or
  ends. The front ends see each drop in the support report, as for any
  dropped request. Between a drop and the worker's next take, the
  askable map the call judges by can still name a PID no longer asked.

**Section 3, the recorder attached to a running session, as built:**

- `ecuio_session_record` takes a started session. The recording starts
  at the call, whose moment is its zero, not at a frame boundary on
  the worker: the worker reads the recorder and its zero together, so
  every frame dispatched after the attach is in, with its `host_us`
  from that zero. A second attach while one is live is refused, as the
  section says; a recorder that has closed frees the session for
  another, which counts from its own attach. The session's link exists
  from create, so a worker started before the attach finds it.
- The header's `focus` line is the focus as it stands at the attach,
  the names in the order they were picked, written when one is set;
  the `link` line is the link's state and episode count at the attach
  (`ecuio_session_get_error_state`'s pair, in the link lines' words),
  written for a started session only. Both go between `frame flags` and
  the `signal` lines; [ADR-0049](0049-recordings-in-core.md)'s appendix
  of 2026-11-07 has the format.
- `latency.csv`'s `t_s` moves to the recording's clock with it (that
  appendix), so a log begun mid-session plots its reply timing against
  its frames.
- Python: `Session.record(root)` after `start()` as before it; one
  recorder at a time.
- The header's `link` line says `healthy (state 0, 0 episodes)` for a
  link that is OK with no episode; `link_text`'s "recovered" stays for
  the event lines, where OK after a vehicle timeout (which counts no
  episode) is a recovery.
- Reply timing's counts in `latency.csv` are the session's, cumulative
  since it started, as in any recording: a log begun mid-session finds
  them already counted up, and the rows still say which requests
  changed since the last snapshot. The attach resets nothing.
- A refused attach (another recorder is live) leaves the recorder as it
  was: everything the attach makes goes into locals and the recorder
  takes them only once the link is taken, under its mutex, so the same
  recorder attaches whole on a later try.
- `ecuio_session_record` runs on the thread that starts and closes the
  session, as `recording.h` says; `started` stays a plain bool.
- `RecorderTest`'s cases are listed in that appendix.

**Sections 4 and 5, the rows and the wide CSV, as built:**

- The rule as section 4 says, with two things it left open: a column
  with samples in range starts in the rule at its first sample, one
  with none (a named pick the session never answered) starts outside
  it and holds no row up, and a column's usual interval is the median
  gap between its samples. A row's time is the completing sample's
  host_us to the nearest ms.
- `ecuio_export_options_t` grows within its reserved words (`layout`,
  `row_ms`, `units`, `column_count`, `columns_utf8`), the report's
  reserved word is `rows`, and the estimate is `ecuio_export_estimate`
  over several intervals in one pass; [ADR-0054](0054-exports-and-imports.md)'s
  appendix "the wide CSV as built" has the file, the columns' order
  and the CLI's flags. Columns are picked by name: the file is keyed
  by name and so are the app's plot choices.
- With no columns named, the recording's `focus` header line (section
  3) picks them, so a log's export needs no list; with no focus line
  either, every number signal in range.
- The grid's last row sits on the step at or after the last sample, so
  the newest values reach the file.
- The MAF's two decimals (section 5) are the mock's and obd2's defs
  together, the sets' shared names and units pinned by
  `SignalsTest.MockAndObd2ShareDisplayNamesAndUnits`.
- `havne-cli export` writes the wide layout by default; the long form
  is `--layout long`. A named column the recording has no values for
  is said on stderr and counted in the `exported` line's `missing`, so
  a typo isn't silent. The app's Export (step 6) takes the same options.
- The export's report has no reserved word left (`rows` took the last):
  a later figure needs a struct of its own.

**Section 7, the app's Start log and Stop log, as built:**

- The bridge's `startLog()` and `stopLog()`, with `logActive`,
  `logElapsedMs`, `logBytes` and `logStopped(folder, byUser)` (the
  folder absolute; `byUser` true for Stop log alone). Start focuses the session on Live's plotted rows
  (`SignalListModel::plottedIds`, the ticked rows Live shows), then
  opens a recorder as Record sessions does (the same root, label and
  `caller` lines, the signal file) and attaches it to the running
  session. The focus goes first, so a focus core refuses opens no
  folder; a recorder that fails to open, or that the session refuses,
  puts the whole set back. A refused recorder's folder, made by that
  open and holding no frame, is removed (in the open Record sessions
  shares, so its refusal leaves none either).
- Start is refused, its reason in the activity log as "Log not
  started: ...", while a log runs, while not connected, while Record
  sessions' recorder is live ("Recording this session already": one
  recorder a session), on a replay unless replays are recorded, with no
  row plotted, and when core refuses the focus (its detail, "the focus
  leaves nothing to request: ..."). A refusal opens no recorder.
- The log takes the bridge's one recorder slot, so `recordingActive`
  holds during it and the notes, a failed write and a disconnect close
  it as they close a Record sessions recording. Every end (Stop log, a
  disconnect, a failed write) goes through the recording's close, which
  then ends the log: the focus back to the whole set while the session
  runs (after the close, so the log never holds the widened rotation),
  the readout's last figures kept, `logStopped` emitted. A Stop log
  during a teardown waits for the teardown's close. A disconnect or a
  failed write is reported as it is for a Record sessions recording
  ("Disconnected: ...", "Recording stopped: ..."), with `byUser` false.
  A teardown closes the recording before it clears `disconnecting`, so
  a connect started from that change finds the slot free.
- Ticks on Live during a log change the plot only; the focus is the
  one taken at Start.
- The readout: the time on the bridge's host clock, which counts a
  sleep, and the folder's file sizes summed once a second on the GUI
  thread. That is one directory listing of a handful of files a second,
  no file opened or read, so it holds the GUI thread for well under a
  millisecond on a phone's storage.
- Main's header: "Start log" while connected with no recorder live (not
  on a replay), enabled with a row plotted; while a log runs, the
  readout (`m:ss`, or `h:mm:ss` past an hour, over MB to a tenth: two
  lines, so a ten-hour log's fits beside the name) and "Stop log", with
  Mark and Disconnect hidden and the name hidden under 420 px, so the
  header fits 384 px. After Stop log the app goes to
  Recordings and opens the folder in the viewer; a log the session's
  end or a failed write closes leaves the page as it is, since the
  driver may be reading Live.
- Tests: `BridgeTest.StartLogIsRefusedWithItsReason` (a replay
  among them), `ALogRecordsTheRunningSessionUntilStopped` (mock; Stop
  log's end is the user's, a disconnect's isn't),
  `AStartLogTheSessionRefusesLeavesNoFolderAndNoFocus` (a recorder of
  the test's own holds the slot), `AFailedWriteEndsALogNotAsTheUsers`,
  `AConnectAtTheTeardownsEndFindsTheRecordingClosed`, and over the fake
  ECU `ALogAsksThePlottedPidsAlone` (the fake's writes are the plotted
  PIDs alone, a tick leaves them so, the first `host_us` is near zero,
  Stop asks the whole set again) and `AFocusCoreRefusesStartsNoLog`;
  `QmlTest.phone`'s `test_theHeadersLogStartsStopsAndOpensItsFolder`
  (the header within 384 px before and during a log, a ten-hour
  readout within 420 px with and without the name, a disconnect during
  a log staying on Live) and `test_theLogsTimeReadsMinutesThenHours`
  (a negative or non-finite time reads 0:00).

**Section 7, `havne-cli log`, as built:**

- `havne-cli log <uri> <folder> [--signal <name>]... [--label <name>]
  [--seconds S] [--signals <file> | --plugin <pkg>]` (`cli/log_lines.h`,
  `run_log` in `cli/main.cpp`): the session as `stream` makes it (the
  same profile sources), the names resolved against its set in the
  order given (a name it lacks, or one twice, is usage: exit 2 with the
  reason on stderr and nothing on stdout, the check made after the
  connect and before any line), `ecuio_session_set_focus` with the ids
  (a focus the session refuses, "the focus leaves nothing to request",
  is an `error` line, exit 3), then a recorder opened under `<folder>`
  and attached before start, so the header's `focus` line is the picks
  and `export` with no `--signal` takes those columns. Lines: `start`,
  `session`, `focus` {signals [{id, name}]}, `recording` started (or
  failed, exit 1), `health` on a change of the error state, `slept` as
  stream's, a `log` line every 10 s of session time {seconds, bytes (the
  recorder's files summed), values (rows in signals.csv)}, `end`
  {reason interrupted|seconds, folder, seconds, bytes, values}, the end
  line also the recording's last note. No frame or values lines: the
  folder is the output. `HAVNE_CLI_LOG_EVERY_MS` (tests only, 100 or
  more) shortens the period. The log runs until Ctrl+C, `--seconds`, a
  failed recording (reason `recording-failed`, exit 1: the log is what
  the command is for) or a replay's last frame (`replay-end`, as
  stream's); a lost or dead link is logged in health lines and waited
  out, since an unattended log must survive a dropout. An output that
  fails under it (a closed pipe) ends it quietly with the recording
  closed whole, `output-failed` the close's why (stream --record the
  same; its close had no why on that path and crashed). Exit codes as
  stream's; the recorder closes after the session's close, attached if
  an interrupted close hangs 2 s, as stream's does.
- Not built: markers typed on standard input (stream --record's); a log
  from the command line is left to run, and the app's Mark button marks
  the app's log.

## Appendix: the log on a car, over ELM327 (2026-11-08)

Amended 2026-11-08: the consequences section promised a bench row per
transport. [2026-11-08-linux-car](../bench-sessions/2026-11-08-linux-car.md)
gives the rows for ELM327 on native Ubuntu 26.04, on the test car at
idle: `havne-cli log` for about 70 s per run, a sweep one new value of
every picked signal, so sweeps per second is the slowest signal's rate.

| Signals | OBDLink MX+ (Bluetooth) | VX, USB | VX, WiFi | VX, USB, `&pack=0` |
|---|---|---|---|---|
| 1 | 27.45 | 47.38 | 45.31 | not run |
| 4 | 24.00 | 9.61 | 8.80 | 11.85 |
| 8 | 15.48 | 6.63 | 4.66, with stalls | 5.93 |

Every reply after the connect's reports carried only the picked PIDs,
`log` lines came every 10 s, SIGINT ended each run with `interrupted`
and the recording whole, and `havne-cli export --format csv --layout
wide` wrote exactly the picked columns. The VX is the faster adapter
with one signal and the slower with several packed: its packed requests
take about 100-113 ms each against about 21 ms for one PID. A pack
carries a response-count digit, and the VX in ELM mode still prints its
prompt about one `AT ST 19` timeout after a multi-frame reply, as the sheet's bus and prompt timings show. `&pack=0` helped at 4
signals and cost at 8. J2534 and SocketCAN sending have no row: they
have not run.

## Appendix: the viewer's Export as built (2026-11-08)

Step 6 ships in v0.7.1, not v0.7.0 as the appendix "the build" has it.

**The whole log, in every format.** The Export writes the whole
recording (`from_us` and `to_us` 0), the chart's zoom being a view, as
Save report's. `--from` and `--to` are `havne-cli`'s alone
([ADR-0054](0054-exports-and-imports.md)'s note of 2026-11-08).

**The panel** (`RecordingExportPanel.qml`), opened by Export... beside
Save report, takes the chart's place while it's open: a phone keeps the
rest of the viewer on its first screen. Inline, since a Popup doesn't
follow the zoom. Save as... and the last result come first, so they stay
on a phone's first screen, then CSV, pcapng or Folder (CSV disabled, with the reason,
for a folder with no `signals.csv`; pcapng hidden with no `frames.csv`);
Wide or Long under CSV; under Wide the row interval and the columns.
Every control is a touch's size on a phone.

**The sizes.** One row a choice: every sweep, every 100 ms, every 250 ms
and a custom interval (1 to 86400000 ms, `--rows`' range), each with its
rows and the file's exact bytes, from one `ecuio_export_estimate` call
over them all on a worker of its own. Asked at the open and 300 ms after
a custom interval or a column change; the Export never waits for one.
Core can't stop a call under way, so one runs at a time, a newer call
waits behind it and replaces any already waiting, and only the newest's
answer is shown. The long form, pcapng and the folder show no figure:
core sizes the wide CSV alone. The last interval is kept between runs;
format, layout, columns and Raw start over at each open.

**The columns:** the log's own (core's rule: the focus line, else every
number signal) or the viewer's ticks, by name in the recording's order.
The ticks aren't offered while the viewer shows values decoded through a
profile, whose names aren't the recording's columns. The panel says then
that the CSV holds the values as recorded, since `signals.csv` is what
core exports and no front end has a profile option.

**Raw** is the named option ADR-0054 section 1 asks for: "Raw, not
scrubbed", shown in Developer mode alone, off at each open, with a line
saying the file can hold the VIN and calibration IDs.

**Where it's written** (`app/recordingexport.{h,cpp}`, `RecordingExport`,
QtCore, on a thread of its own; its destructor waits, core having no
cancel). Core writes paths and refuses one that exists, and Android's
picker hands back a `content://` URI, so a file is written in a
`QTemporaryDir` and copied a chunk at a time to the place picked:
`QSaveFile` for a local file, whole or not at all; the provider's own
stream otherwise. *Amended 2026-11-09:* the destructor, which runs when
the app quits (an Android teardown included), stops both workers
through core's cancel and waits only for the next ask (ADR-0054's
appendix "an export canceled"); at startup the app removes an export's
temporary folder (`havne-export-` and six letters or digits) once it is
a day old. A picker makes its document before the export runs, so
a refused export or a failed copy removes a provider's document; a local
file stays as it was. A folder copy on a local disk is core's own, made
whole under its partial name; through a provider it is made in the
temporary folder, then a new folder is made under the one picked and
filled file by file, and removed if a file fails. The picker asks for a
folder, a copy's name being the app's to choose. Android's picker
offers neither the storage's root nor Download as that folder.

Run on the test phone (Android 16) over a `mock://demo` recording,
2026-11-08: through the document picker, the folder copy, a wide CSV and
a pcapng each byte for byte what `havne-cli export` writes for the same
recording and options, and a second copy named `<stamp>-2`.

**The names** offered are the recording's stamp alone (`<yyyyMMdd-HHmmss>`
with its `-n`, or "recording"), never the rest of its folder's name,
which can hold the vehicle's label. A folder copy takes the first of
`<stamp>`, `<stamp>-2` and on that is free.

**The result** says what was written and what was left out, by class, in
the panel and as one activity line, never a path.

**`havne-cli export <recording> --format csv --estimate`** (no `<out>`)
writes the same sizes, one `estimate` line {format, layout, columns,
missing, sizes [{row_ms, rows, bytes}]}: at `--rows`' interval, else
the three the panel offers. Exit codes as `export`'s; other formats, the
long form and a file named are usage.

**Tests:** `RecordingExportTest` (test_bridge: each format byte for byte
against core's own call for the same options, a provider's path through
`setThroughProviderForTesting`, the sizes against the files written, the
newest estimate winning), `QmlTest.recordings`' Export cases,
`QmlTest.phone`'s `test_theExportPanelFitsAPhone`, `CliTransferTest`,
`CliUsageTest.ExportEstimate*`, `CliGoldenTest.ExportEstimateSizesTheWideCsv`
and `CliTransferRunTest.csv` (each estimate's bytes the file's).

## Appendix: the minimum time between sweeps as built (2026-11-08)

Section 4's advanced setting belongs to the focus: it is asked for with
the picks and lasts as long as they do.

- `ecuio_session_set_focus_with(session, ids, count, min_sweep_ms,
  flags)` (`core.h`); `ecuio_session_set_focus` is the same call with
  0 and 0. 0 is none; the most is `ECUIO_FOCUS_MIN_SWEEP_MAX_MS`
  (60000). A flag, a time past that, or a time with no signals picked
  is `ECUIO_ERR_INVALID_ARGUMENT` with nothing changed.
- It is on the focus call rather than a URI key, since a key needs a
  reconnect to change, and rather than a call of its own, which would
  be a second state that does nothing outside a focus.
- **Only a focused session has one.** Live, Record sessions and
  `havne-cli stream` keep their pace, and the focus's end takes it
  away. A sweep is defined here because a focus runs every pick in one
  class; across the fast and slow classes of a whole set it isn't, and
  a busy ECU gets no relief on Live.
- **In the engine, per channel, from one sweep's start to the next's**
  (`ecuio_engine_focus`'s `min_sweep_us`, `ecuio_engine_count_sweep`;
  the time is the driver's, as for every engine rule). A sweep ends once
  as many rows have been asked as the rotation holds, and the rows are
  consecutive, so every pick has been asked. A sweep longer than the
  minimum waits for nothing.
- **Packing:** a pack counts each of its rows. Eight picks at six PIDs
  a pack are two requests a sweep, four rows asked twice; the count
  starts over at each sweep, since the wait can only fall between two
  requests.
- **Only the rotation waits.** The walk, identification, diagnostics, a
  clear and the DID scan go out in the gap.
  `ecuio_engine_next_event_us` reports the wait, so the workers sleep
  through it and, still having something to ask, count no quiet reads:
  a long minimum raises no link-health banner. "Not responding" stays
  ten unanswered requests in a row, so with one request a sweep it comes
  after ten times the minimum: 10 s at 1000 ms.
- A later call with the same time keeps a wait under way; a different
  time ends it. A scanned DID joining the focus changes neither the
  sweep under way nor its wait, so DIDs found faster than a sweep runs
  can't keep it from ending.
- `mock://`, `replay://` and a listening session accept it and change
  nothing, as with the focus, so neither the recording's header nor the
  activity log's line names it there. `ECUIO_SESSION_INFO_REQUESTS` (set
  at create) says which sessions ask.
- **The front ends:** Settings' Advanced page, Off (the default), 100,
  250, 500 or 1000 ms, kept between runs and read at each Start log, so
  no reconnect, and the activity log's line says it;
  `havne-cli log --min-sweep <ms>` (with `--signal`), the `focus` line's
  `min_sweep_ms` when one is set; Python's `set_focus(signals,
  min_sweep_ms=0)`.
- **The recording** has `min sweep  250 ms` after its `focus` line, so
  a log's row rate can be explained later; the folder export keeps it.
  A row of the wide CSV is unchanged: a minimum gives fewer of them, and
  the silence rule's 3x interval follows the sweep's.
- **The frames check** reads that line and adds the minimum to its
  bus-gap limit (the default or the caller's): a sweep of one reply can
  be that quiet, start to start, plus its overshoot. A limit of the
  larger of the two would call every sweep at 1000 ms a gap.
- No real adapter has run it; the checks are the fakes' and the
  simulated ELM327's.

## Appendix: where the later steps landed (2026-11-09)

The appendix "the build" places the minimum time between sweeps
(section 4) and the navigation aids (section 6) in v0.7.1. The minimum
time is v0.7.1's and is built (the appendix "the minimum time between
sweeps as built"). The navigation aids moved to v0.7.3, with the
analysis viewer, since they need logs from real drives to design
against.

## Note: a focus on a computed signal (2026-11-10)

Section 2's focus names signals to ask, and a computed signal asks nothing
itself. A picked computed def now keeps its inputs' requests in rotation:
`ecuio_session_set_focus` adds each input's def to the session's picked
defs (`focus_defs`), which `ecuio_take_focus` and the askable judgment
read, and leaves the caller's ids (`focus_ids`) as given, so the recorder's
`focus` line, the CLI's `focus` line and the app's picks name what was
picked. A focus naming obd2's Boost alone is taken and keeps MAP (01 0B)
and baro (01 33); a focus whose picks, inputs included, have no askable
request is refused as before. `CoreTest.AComputedPickKeepsItsInputsRequested`
and `J2534AdoptionTest.AFocusOnBoostAsksItsInputsAndComputesIt` pin it.

## Appendix: a sparse column and the sweep (2026-11-11)

Section 4's rule waits for every column in the rule. A column far
sparser than the rest, such as a logger's event counter that holds a
value in a small fraction of its rows, has a long usual interval and so
a long silence: it stays in the rule and sets every row's pace. Fixture
A (`tests/fixtures/import/csv/logger-c/`, made up in a tuner log's
shape) shows it: its `Flux counter` has six values in 420 rows, and
section 4's rule alone gives 6 rows by sweep against 401 at a 300 ms
interval.

- **The rule:** a column whose usual interval (the median of its gaps,
  the one that sets its silence) is over 16 times the lower median of
  the other columns' usual intervals is far sparser, and it sets no
  sweep's pace. A row is written once every other column in the rule
  has a sample newer than the previous row. The sparse column's cell
  follows section 4: its newest value at the row's time, held, empty
  before its first sample and once it is quiet past its silence (1 s,
  or 3x its own usual interval if longer), never 0 and never
  interpolated.
- **When the rest stop:** once every other column has left the rule
  through its silence, the sparse column is alone in it and each of its
  samples is a row, as a lone column's are. A sample of it that a later
  one replaces before any row is written is in no row, as section 4
  allows ("as read or not at all").
- **Judged once, in the survey** over the range exported, beside the
  silence; the rule's other parts stand. A row interval (the grid) is
  unchanged: it waits for no column.
- **One sample in range:** a column with one sample has no interval of
  its own, so the span of the values exported stands in for it (the
  range held no other sample of it), and it is never among the others.
  Beside a column with an interval it is sparse when that span is over
  16 times the others' lower median: fixture A from 10 s to 20 s holds
  one counter value and keeps a row for each of its 34 log rows. Over a
  range a few sweeps long, one sample can't be told from a slow column,
  and it keeps the rule.
- **The edges:** every column as sparse as the rest keeps the rule (none
  is over 16 times the others). With no other interval to compare, no
  column is sparse: one column alone, or one beside named picks that
  never answered, and each of its samples is a row either way. Each
  column is judged against the lower median of the others, so a
  near-even split goes against the slow class: with 3 fast columns and
  4 slow ones at 20x, the 4 slow ones are sparse; with 3 fast and 5
  slow, none is. Two slow columns beside one fast one both leave, the
  lower median of one fast and one slow interval being the fast one.
- **Why 16:** the request engine's two rate classes (ADR-0039 section
  3, two fast requests to one slow) put a slow request's interval 2S/F
  times a fast one's, F and S the classes' sizes; while the fast class
  holds the median, F is at least S and the ratio is 2 at most. Over the
  distinct recordings on hand (the test car's runs over J2534 and
  ELM327, the test phone's and the bench's), the largest column over
  the others' median was 6x, a DID that answered a few times in a
  session scanning DIDs; every obd2 rotation was within 1.01x. The
  committed recordings in `tests/fixtures/recording/` poll coolant once
  a second beside 100 ms signals, 10x, a slow signal the sweep follows;
  `CsvExportTest.WideASlowColumnsIntervalSetsItsSilence`'s slow column
  is 5x. Fixture A's counter is 73x. 16 stays more than 2.5x above the
  polled sets and 1.6x above the fixtures' 10x, wider than the
  histogram's rounding of a median (12.5 % at most), and still takes a
  column holding a value in under about one row in 16.
- **The guess:** the CSV map guess's note on a number column with a
  value in under half the rows read says "a wide export by sweep holds
  its newest value in the rows the other columns set" when under one row
  in 16 has one, else "a wide export by sweep follows its rate; pick a row
  interval". The guess judges by the rows filled and the export by
  intervals, so the note is a hint and the export's rule decides.
- **Fixture A** by sweep gives 420 rows, one for each of the log's, the
  counter held in 383 of them; at 300 ms, 401; from 10 s to 20 s, 34.
- **Where:** `export.cpp`'s `mark_sparse` (one sort of the intervals:
  a column above their lower median keeps it when it leaves the rest,
  and one at or below it can't be over the rest's) and the sweep's check in `wide_rows::sample`; the bound,
  `kSparseTimes`, in `recording_rows.h`, which the guess reads. The
  app's Export, `havne-cli export`, Python's `export_csv` and
  `ecuio_export_estimate` all go through it. No ABI change.
- **Tests:** `CsvExportTest.WideAFarSparserColumnPacesNoSweep`,
  `.WideTheSparseBoundIsSixteenTimesTheOthersInterval` (16x keeps the
  rule, 17x leaves it), `.WideColumnsSparseAlikeAllKeepTheRule`,
  `.WideTwoSparseColumnsBesideOneLeaveTheRuleBoth`,
  `.WideAOneSampleColumnHoldsNoRowUp`,
  `.WideAOneSampleColumnLeavesTheBoundAsItIs`,
  `.WideASparseColumnMakesTheRowsOnceTheRestStop`,
  `.WideWritesARowPerSweepOverEveryNumberSignal` (a range one sweep long
  keeps its one-sample columns in the rule), `CsvGuessTest`'s two notes,
  and `CliTransferRunTest.csv-guess` (fixture A by sweep, at 300 ms and
  from 10 s to 20 s).

## Appendix: the navigation aids as built (2026-11-09)

Section 6's stretches of high load (a pull) and steady cruise are found
from the signals in core, with levels the caller can change, and listed by
`havne-cli view`. v0.7.3 adds them as a PATCH under ADR-0048: new reader
calls and structs, a `view` line type and flags, nothing changed in shape.
The viewer's Compare lines recordings up on a pull; its Jump row, the bands
on the axis and a panel for the levels and roles are a later change, and
the viewer reads pulls with core's default rules.

**What a stretch is.**

- *A pull:* a run of throttle samples at or above `pull_level` (80 %)
  lasting `pull_hold_us` (1 s), over which the vehicle moved faster. A dip
  under the level shorter than `pull_gap_us` is kept inside the pull,
  measured from the dip's first sample under the level to the next sample at
  or above it. Without a throttle signal, engine load at or above
  `pull_load_level` (80 %) stands in (`ECUIO_RECORDING_STRETCH_BY_LOAD`).
  The pull ends at vehicle speed's first sample at its highest in the run,
  so the limiter's flat speed ends it. Without a speed signal the whole run
  is the pull and only its ends are compared
  (`ECUIO_RECORDING_STRETCH_BY_ENGINE_SPEED`), since an upshift's drop would
  end it at the first shift. Section 6 wrote "while engine speed rises";
  vehicle speed is the test because a pull through an upshift drops engine
  speed by a third and rises again, while speed rises through the whole
  pull. The rise and gain rules are in the appendix against road logs.
- *A steady cruise:* a run of at least `cruise_hold_us` (10 s), starting at
  a speed sample at or above `cruise_floor` (35 mph, 56.33 km/h: the
  constant is 56.32704, exactly 35 mph), in which speed stays within
  `cruise_speed_band` (2 km/h) and throttle within `cruise_throttle_band`
  (3 %), the throttle band taken from the throttle in force at the run's
  start. Without a throttle signal speed alone decides
  (`ECUIO_RECORDING_STRETCH_NO_THROTTLE`). A sample that would put a band
  past its width ends the run, and the next run starts at the next speed
  sample.
- A stretch reaching past the asked range is cut at its edge
  (`ECUIO_RECORDING_STRETCH_CUT_START`, `_CUT_END`), measured again over
  what is left, and left out when that is shorter than its hold or a pull no
  longer rises as its rule asks.
- A stretch is `[from_us, to_us]` with its kind. Stretches of one kind never
  overlap, and the two kinds can't by their rules, so one time-ordered list
  holds both.

**The roles.** A recording holds names and units, not IDs, so core picks
each role at open: by unit, then by the name (ASCII case ignored), the
lowest nonzero plot rank winning, else the first in the recording's order.
Engine speed: unit `rpm` (the pick `ECUIO_RECORDING_FIND_ENGINE_START` uses).
Vehicle speed: unit `km/h` or `mph`, the name holding `speed`. Throttle:
unit `%`, the name holding `throttle` or `pedal` and neither `relative` nor
`commanded`. Engine load: unit `%`, the name holding `load`. A role not
found is none, and a rule that needs it finds nothing of its kind. The
speeds of the rules are in km/h; when a recording's speed signal is in mph,
core converts them through the unit table `ecuio_display_convert` uses, so
the default floor reads 35 mph.

**The calls** (`ecuio/recording.h`). `ecuio_recording_role_signal(r, role,
&index)` gives the signal core picked for `ECUIO_RECORDING_ROLE_ENGINE_SPEED`
(1), `_VEHICLE_SPEED` (2), `_THROTTLE` (3) or `_ENGINE_LOAD` (4), or
`UINT32_MAX` for none. `ecuio_recording_stretches(r, rules, from_us, to_us,
out, capacity, &count)` finds the stretches of `rules->kinds`
(`ECUIO_STRETCH_PULLS`, `ECUIO_STRETCH_CRUISES`; 0 is refused, so a zeroed
struct finds nothing silently otherwise) in time order, in one pass over the
role signals' raw rows. `ecuio_stretch_rules_t` (120 bytes) holds the
levels, times and bands, the four role signal indexes (`UINT32_MAX` takes
core's pick) and `pull_min_rise` and `pull_min_gain` at 88 and 96; a zero
level takes its default, a negative or NaN one is refused, and the defaults
are public (`ECUIO_STRETCH_DEFAULT_PULL_LEVEL` and the rest). An
`ecuio_recording_stretch_t` (64 bytes) carries `kind`, `signal` (the index
measured: a pull's vehicle speed, or engine speed with
`BY_ENGINE_SPEED`; a cruise's vehicle speed), `from_us`, `to_us`, `start`
and `end` (a pull's two ends; a cruise's mean in both) and the flags above.
The rules are one struct with a flag per kind rather than a general
condition because the condition model of a later release belongs to the
session; these two rules are then two of its instances.

**`havne-cli view <recording>... --stretches [pulls|cruises|all]`** adds a
`roles` line per recording (`{type: "roles", recording, throttle,
engine_load, vehicle_speed, engine_speed, cruise_floor, cruise_speed_band,
pull_gain}`, each role a signal name or null, the speeds in km/h so a reader
sees what was searched with) and one `stretch` line per stretch in time
order (`{type: "stretch", recording, kind, from_us, to_us, length_us,
signal (the name of the signal measured), start, end, by_load, by_engine_speed, no_throttle, cut_start, cut_end}`),
after the `signal` lines and before `columns`. `--stretch-level <key>=<value>`
sets `pull-throttle`, `pull-load`, `pull-hold`, `pull-gap`, `pull-rise`,
`pull-gain`, `cruise-hold`, `cruise-speed-band`, `cruise-throttle-band` and
`cruise-floor` (seconds, percent, rpm, and speeds in the units `--units`
names); `--role <role>=<name>` names a role's signal (`throttle`, `load`,
`speed`, `rpm`). A kind whose role is missing writes no `stretch` lines and
exits 0, since a view is a list; a malformed level or an unknown name is
usage (exit 2). Schema 1 grows by line types and keys, appended (ADR-0031).
Python: `Recording.stretches(kinds, from_us, to_us, roles, **levels)`.

**Tested against** two pull fixtures (throttle with the engine-speed
fallback, the pulls aligning as `--align-on` aligns them), a recording of
the demo's drive cycle (two gear pulls, the limiter's flat speed ending
each, the 100 km/h cruise, the quarter mile's upshifts kept whole by the
gap), a hand-written cruise fixture (two cruises ended by a 3 km/h step) and
`fuzz_recording`, which runs the rules over its folders.

## Appendix: the navigation aids against road logs (2026-11-12)

The appendix "the navigation aids as built" left two things for a real log to
settle: whether the pull's gap holds against a driver's shifts, and whether a
pull needs a minimum gained. Five road logs of one car, read through a logger
at 3 to 4 Hz (250 to 350 ms between samples, uneven), settled both, and
showed a third: a comparison lined up on a level's first crossing compares
unlike events. The rule was replayed over the logs' decoded speed, engine
speed and throttle: 35 pulls, 5 to 10 a log.

**The gap's default is 1.5 s.** The longest lift between two gears inside one
pull measured 925 ms from the first sample under the level to the next at it;
the closest two separate pulls stood 2.2 s apart. A gap of 1 s would hold
every pull whole with 75 ms to spare: one slower shift or one dropped sample
splits one. At 3 to 4 Hz a lift is measured between samples, so it reads up
to a sample longer than it was. 1.5 s clears the lifts and stays well under
the pulls' separation. `ECUIO_STRETCH_DEFAULT_PULL_GAP_US` is 1500000.

**A pull must climb in engine speed, not gain speed.** A floor on the speed
gained can't tell a pull in top gear from a stab at the throttle: pulls that
began fast gained 14 to 18 km/h, and the one false pull in the logs, a brief
stab, gained 8. Engine speed tells them apart: the real pulls rose 1000 to
4000 rpm, the stab 180. The demo engine's launch, held on the two-step at a
standstill, is the other false pull on hand: 1.25 s at full throttle, 2 km/h
gained, engine speed climbing some 540 rpm onto the limiter. So:

- `pull_min_rise` (rpm, default 750, `ECUIO_STRETCH_DEFAULT_PULL_RISE`): where
  the recording has an engine-speed signal, engine speed must climb that much
  inside the pull. The climb is the most a sample stands above an earlier
  one, the value in force at the pull's start counted. It is not the end less
  the start: a pull through an upshift can end under where it began, and it
  is still a pull. 750 sits between the largest false climb (540) and the
  smallest real rise (1000).
- `pull_min_gain` (km/h, default 10, `ECUIO_STRETCH_DEFAULT_PULL_GAIN`,
  converted for a speed signal in mph): only where the recording has no
  engine-speed signal, vehicle speed must gain that much. It sits between the
  stab's 8 and the top-gear pulls' 14. With engine speed in the recording the
  gain is no floor at all.
- With both signals, speed must still rise over the pull; that keeps a free
  rev at a standstill out, whatever it climbs.
- A pull cut by a range's edge is judged again by the same rule over what is
  left.

A zero field takes the default and a negative or NaN one is refused. A caller
that wants no floor passes a small value, as for every level.

**A comparison lines up on a chosen pull.** Lined up on the first time engine
speed crossed 3000 rpm, a log from before a change and one from after
overlaid a part-throttle rise on a pull. The pulls are the anchors:

- `havne-cli view <a> <b> --align-on pull:<n>[,<n>...]` puts each recording's
  nth pull's start at 0 (1 is the first): one number for every recording, or
  one for each in order, so `pull:3,1` lays the first's third pull on the
  second's first. The pulls are found over the whole recording with
  `--stretch-level`'s and `--role`'s rules, which `--align-on pull:` takes as
  `--stretches` does. A recording with fewer pulls isn't found and has no
  columns, as with any alignment.
- The viewer's Compare has "Align a pull" and a choice of pull for each
  recording, the first of each to begin with. `RecordingView::stretches(pulls,
  cruises)` reads them with core's default rules as a task of the global
  thread pool per ask that shares the reader: a pass over a dense hour (1.8
  million rows) takes 0.2 to 0.6 s on the desktop, and core has no way to
  stop one, so a close never waits for it. The pass ends on its own and its
  answer is dropped; only the application's end waits for one (Qt's
  destructor waits for the global pool). A cancel for the reader's long calls
  is a later ABI step.
- The Nth crossing of a level isn't offered: the pulls cover the case that
  was seen.

**A column says its mean, and a later recording its difference.** `view`'s
`columns` line has `mean` (each column's samples' mean, null where it is
empty), and for a recording after the first aligned one that shows a number
signal of the same name in the same unit (the unit's case aside), `delta` (its
mean less the first's, null where either is empty) and `delta_from` (the
first's place): a speed in km/h is never taken from one in mph. A column's
`samples`, `lowest`, `highest` and `mean` are over one set of samples. In an
unaligned view, or in columns under a second, they are the samples a query
counts there: a column of a second or more holds the whole host seconds that
start in it, in the recording's own time. In an aligned view (any
`--align-on`) with columns of a second or more, that rule would fill one axis
column from windows a part of a second apart in two recordings whose offsets
differ by that much, and their `delta` would carry the shift (a recording
against itself half a second later differed by up to 272 rpm at eight columns
over 40 s). There every number of a column comes from the reader's statistics
(`ecuio_recording_stats`, which reads the partial seconds from the rows) over
the column's own microseconds of the recording's time, so one axis column is
one stretch of the axis in every recording and `delta` compares like with
like. An unaligned view keeps the query's seconds: every recording there sits
at offset 0, so a column is the same window in each already. The axis's last
column holds the axis's last microsecond too, in every view, so a sample
exactly at the end is counted once. The `roles` line has `pull_gain` in km/h, and `--stretch-level` takes
`pull-rise=` (rpm) and `pull-gain=` (speed in `--units`).

**Tested against** recordings written to the logs' shape (uneven 3 to 4 Hz; a
925 ms and a 1.4 s lift inside pulls, two pulls 2.2 s apart, a pull in top
gear gaining 15 km/h, a stab gaining 8 km/h and 180 rpm, a pull through an
upshift that ends under its start), with and without an engine-speed signal
and with speed in mph; the demo engine's loop (its launch is no pull); and a
committed fixture of the same shape, `tests/fixtures/recording/pull-twice`,
which the CLI, the package and the viewer read to the same two pulls.

**Left for its own change:** the viewer's Jump between stretches, the bands
on the axis and a Stretches panel for the levels and roles. The viewer's
comparison uses core's defaults, and it shows no column difference: the
`delta` is `havne-cli view`'s alone.

*Note of 2026-11-12, later the same day.* The viewer's comparison has its
difference (the appendix "a difference in the viewer"), and a span's
statistics and a cursor's step are tasks of the global thread pool too, as
the stretches pass is: a statistics ask over the dense hour with a NaN in
each second of one signal reads every second's rows, 200 to 270 ms on the
desktop (measured with a build running beside it, so an upper bound),
which a close waited out on the GUI thread while the asks had a thread of
their own that the close joined.

## Appendix: the Jump row as built (2026-11-12)

Section 6's Jump row and bands. The viewer asks core for the recording's
pulls and cruises once per open (`RecordingView::stretches(pulls, cruises,
rules)`), and the Jump row, the bands on the axis and Compare's pull numbers
share that answer; the other recording's ask is its own. The row (previous
and next for each kind, and a line saying "Pull 2 of 5 · 12.9 s") sits under
the title row on the desktop and under the chart on a phone. A jump puts the
stretch in view with the cursor at its start. Each stretch is a band drawn
under the traces (`StripChart.decorateBelow`), pulls and cruises in their own
colors, hidden by the Bands switch (in the panel on a phone).

Stretches... opens a panel with the finder's ten levels in the viewer's units
(throttle, load, hold, gap, engine-speed rise, speed gain, and the cruise's
bands and floor), the defaults shown in the fields. A field left empty, or 0,
takes core's default. The values are checked before a pass starts: a
percentage from 0 to 100, a time up to an hour, a speed up to 1000 km/h, any
other value refused with words naming the rule and no ask taken. The levels
are kept between runs, and a stored level core refuses reads as the defaults,
with the words shown. A change of the unit system asks again in the new unit.
The roles stay core's picks.

The app's alignment follows the panel's levels: Compare's pull numbers use the
levels in force for both recordings, where `havne-cli view --align-on pull:`
uses core's defaults unless it is given levels (`--stretch-level`, `--role`),
so the same numbers need the same levels on both sides.

## Appendix: the signals a focus leaves unasked (2026-11-13)

`ecuio_session_get_unasked_signals` (profile.h) lists, in the set's
order, the signals the focus leaves unasked: a def whose request the
focus parks, and a computed signal with such an input, followed through
its chain. A def that shares a picked def's reply is asked, so it isn't
listed; neither is a passive def, Service 09's, a request the probe or
an NRC dropped (the unsupported and absent lists say those), nor a DID
the scan hasn't found. With no focus, and on a session that asks
nothing, the list is empty. The worker works it out as it takes each
focus and whenever its table changes, so it follows a focus call
between two requests. A front end shows "Not asked" from it, where
"waiting for data" would promise a value that isn't coming; "not sent"
and "refused" come from the other two lists and win over it.

Python reads it as `Session.unasked_signals()`.

## Appendix: a front end's default pick (2026-11-13)

The focus has a second use: a front end asking only its default pick
(the set's ranked signals, the gauges shown and the signals the user
ticks), so a large set's rotation stays short. The worker asks it as
any focus, with every rule above. `ecuio_session_set_focus_with` takes
it under the flag `ECUIO_FOCUS_DEFAULT_PICK`, which changes one thing:
a recording begun under it names the picks on a `pick` line where a
log's focus has its `focus` line, so a reader tells a session's default
from an analysis log's choice. The wide CSV takes its columns from a
`focus` line alone; under a `pick` line it exports every number signal,
as with no line. The folder export keeps the line.

A pick with no signals is refused (INVALID_ARGUMENT): a front end
whose pick is empty sets no focus and the whole set is asked. Any
other flag is refused as before. Python takes it as
`Session.set_focus(signals, default_pick=True)`.

A pick runs in one rate class, as a log's focus does: every picked
request is asked once in each sweep, so `obd2`'s ranked signals no longer
take turns two fast to one slow. A set asked whole keeps its classes.
The pick is short by design, and a slow request among a few picks
costs little; keeping the classes would need the focus to keep each
request's own class, a change to every focus, a log's included.

## Appendix: the default pick in the app and havne-cli (2026-11-13)

**The union.** `cli/default_pick.h` holds the rule every front end
uses: a set's ranked defs (`plot_rank` nonzero, a text or hex def's
rank not counted, as Live's default plot leaves text rows out) and the
ids a front end adds, in the set's order, each once. A set that ranks
none gives an empty pick, and an empty pick is no focus, so the whole
set is asked (uds-generic, a signal file with no `plot` keys). Python's
`Session.ranked_signals(added)` is the same rule, empty on a session
that asks nothing.

**The app.** The bridge adds the Dashboard's gauges (Main hands it
every page's cells of the current form as lists of refs, each already
holding its counterparts in the built-in sets, through `pickGauges`;
the bridge finds each cell's first ref the set answers to, as
`SignalHub` does) and the rows ticked on Live past their default. It
sets the pick under `ECUIO_FOCUS_DEFAULT_PICK` with the minimum time
between sweeps:

- before `ecuio_session_start`, so a large set never runs one whole
  sweep first, and before the recorder attaches, so the header names
  the pick. The vehicle's ticks come after the connect, so the header's
  `pick` line is the pick at the attach: the ranked signals and the
  gauges, without the vehicle's ticks;
- on the next coalesce tick after a tick, a gauge change or a new
  minimum time, when the pick or the minimum changed (the minimum paces
  a requesting session's pick, not a log's alone; core takes a minimum
  only with a focus, so the whole set is never paced);
- when a log ends (Stop log, a failed write, the log's recorder
  refused), in place of the whole set.

A session that asks nothing (the mock, a replay, a listening session)
gets no pick. Under a log the log owns the focus, and ticks don't
refocus. A pick core refuses (none of its signals is asked on this
session, as under a `?poll=` that names none of them) leaves the
session asking its whole set, and so does one the walk leaves with
nothing to ask: the bridge sets the same pick again whenever the
support reports' drops rise, and core's refusal decides. Each change
writes one activity line, a note in a recording: "Asking N signals:
<names>", "Asking every signal: the profile ranks none", or "Asking
every signal: <core's words>"; with a minimum set, a whole-set line
ends "; no minimum time between sweeps applies to it". Under `?poll=`
the session asks its polled signals alone, so the lines say "Picked N
signals; ?poll= asks only the polled ones among them: <names>" and
"Asking every polled signal: ...".

**What the user sees.** Live's row says "Not asked", dimmed, in the
value's place while the focus leaves it unasked
(`ecuio_session_get_unasked_signals`, read each tick); a refusal's
words come first, and a hidden row isn't shown. A line under the list
counts them ("N signals not asked: tick a row to ask it"; while a log
runs, whose signals stay as it started, "N signals not asked while the
log runs"), and the Filter popup has Asked only. A gauge reads "not
asked", never its last value as no new data. A text row's box ticks
it: the tick asks it and plots nothing, kept in the vehicle's `plotted`
list. A log records the ticked rows, text rows among them: Start log is
offered on the ticked count, and Live says "Logging the N ticked
signals"; Plotted only and the swatch stay with the plotted numbers.

**havne-cli.** `stream` and `log` take `--pick ranked`, under the app's
rules: `stream` asks the set's ranked signals, `log` the ranked ones
and its `--signal` names, both under the flag, the `focus` line adding
`"pick":"ranked"` and the recording's header saying `pick`. A session
that asks nothing takes no pick, and a set that ranks none adds none:
`log`'s names stay an ordinary focus with its `--min-sweep`, and with
no names the whole set is asked with no minimum; each says so on
standard error. A pick core refuses leaves `stream` asking the whole
set, said on standard error, as the app does. Two differences stay,
each the app's own: `log`'s focus core refuses is an `error` line and
exit 3, as the app's Start log refuses one; and the gauges and the
per-vehicle ticks are the app's state, so a CLI user names those
signals with `--signal`. Without the option both commands ask what
they did, so no golden changes.

**Gaps.** A refused pick is asked again only when the reports' drops
rise, not when the request table grows (core works `focus_askable` out
again then, `request_setup.h`); no profile today grows its table under
a pick that ranks something (uds-generic ranks none).

## Appendix: a cancel for the reader's searches (2026-11-12)

`ecuio_recording_stretches_with` and `ecuio_recording_find_with`
(`recording.h`) are the two searches with an `ecuio_cancel_t`. The cancel is
asked once the arguments pass and before each second whose rows the search
reads; a find passes by a second its summary rules out without asking. A
nonzero answer ends the call with `ECUIO_ERR_CANCELED`, "the search was
canceled" in the detail, a count of 0 or `ECUIO_RECORDING_NONE`. The plain
calls are these with a NULL cancel. `RecordingStretchesTest.ACancelStops*`
pin each ask.

The statistics, the step and the queries take no cancel. One call over the
dense hour (1.8 million rows) is at most about 270 ms, and only the
application's end waits for one, so the viewer checks its own stop between
calls instead.

The viewer's stop. Each open has a stop flag, which its close, the next open
and the view's destructor set. A stretches pass hands it to core and ends at
its next second. The asks' task makes no statistics or step call, and starts
no column of a means pass, once it is set. A call under way runs to its end
and its answer is dropped, as before. `RecordingViewTest.ACloseStopsAStretchesPassUnderWay`
times a close in the middle of a pass over a dense recording against a whole
pass, and `.AClosedOpensStatsAndStepAreNotRead` closes during the asks' hold.

`havne-cli view` hands its interrupt to the opens (their progress) and to
both searches, and checks it between recordings while it writes the columns
and the spans. An interrupt ends the view with the interrupted end line and
exit 1 (`CliViewRunTest.AnInterruptEndsEachSearch`, which holds the first
search's ask through `HAVNE_CLI_EXPORT_HOLD_MS`).

Python's `Recording.stretches`, `find_threshold` and `find_marker` take no
cancel yet, so a script's interrupt during one waits for the call to end.
That is the gap this step leaves; v0.8.0 closes it, the three ending on a
`KeyboardInterrupt` through the `_with` calls as the other front ends do.

*Note of 2026-11-12, later the same day.* v0.7.4 closes that gap, not
v0.8.0: each of the three takes `cancel=`, a callable taking no arguments,
over `ecuio_recording_stretches_with` and `ecuio_recording_find_with`. A
true answer ends the call with `Error` `ECUIO_ERR_CANCELED`; an exception
the cancel raises, or a Ctrl+C on the main thread, ends it and is raised
again, as the imports do.

*Note of 2026-11-13.* `RecordingViewTest.ACloseStopsAStretchesPassUnderWay`
times nothing: it holds the pass at half a pass's asks until the close and
wants the pass ended CANCELED at that ask. A whole pass over the dense
recording takes about 10 s on CI's unoptimized macOS build, so a close
placed by a measured time could come after the pass.

## Appendix: a difference in the viewer (2026-11-12)

The viewer's Compare has a Difference switch (`compareDifference`), off
until asked for and only for two recordings lined up. For each plotted
number that the compared recording holds under the same name in the same
displayed unit (the unit's case aside, as `havne-cli view`'s `delta`), the
chart draws the compared recording's mean less this one's, column by
column, in a pane of the signal's quantity labeled with a delta and the
unit, in the signal's color. The same name in another unit has no
difference; the dashed overlay still draws it.

**The own-window rule.** The chart's traces come from the reader's query,
whose columns of a second or more hold the whole seconds that start in
them, in each recording's own time: two recordings lined up half a second
apart fill one column of the axis from two windows, and a difference taken
from them carries the shift. So the difference never reads those columns.
`RecordingView::columnMeans(signals, t0, t1, columns)` gives each column's
mean from the reader's statistics over the column's own microseconds
(`ecuio_recording_stats`, which reads a part of a second from the rows),
and the page asks both recordings for the same grid, its ends rounded to
whole microseconds so each column's two spans lie exactly the offset
apart. One rule for every column width. A column empty in either recording
has no difference.

**Off the GUI thread.** A pass is one statistics call for each column, each
reading up to two partial seconds from the rows, so it runs as the view's
asks do: a task of the global pool, the newest ask replacing a waiting one
and ending one under way at its next column, a close ending it too. The
page asks once the view rests (150 ms after its last move); until the
answer the last one stays drawn where its own columns lie, which is still
true, only coarser or short of the view's ends. A view that can't take
the ask is asked once more at a later paint and then left until the grid
changes; an ask the task has no memory for is answered empty, so the page
never waits for an answer that isn't coming.

**Tested by** a recording of ten minutes sampled three to four times a
second compared with a copy half a second later, lined up on a rise: no
difference in any column at columns of 1.7 s and at columns under a
second, while the traces the chart draws there differ; a copy 100 rpm
higher reads 100 in every column; a copy in another unit has no
difference; a refused ask and a lost one. `RecordingViewTest.ColumnMeans*`,
`QmlTest.recordings`'
`test_aRecordingAgainstItselfHalfASecondLaterShowsNoDifference`,
`test_aRefusedDifferenceAskIsAskedOnceMoreThenLeft` and
`test_aLostDifferenceAskIsAnsweredEmptyAndNotAskedAgain`,
`QmlTest.chartlayout`'s `test_aSeriesOwnPaneWinsAndNamesItsLabel`.

**Left out:** the difference at the cursor in the signal's row, a
difference of the lowest and highest, and a difference pane kept apart
past the pane limit (on a phone's three panes the differences fold into
the mixed pane, which has no axis).

*Amended 2026-11-18:* "the same name in the same unit" is a pair in the same
unit: the rule of ADR-0065's appendix "step 3 as built", the same for the
viewer and `havne-cli view`'s `columns` line's `delta`.

## Note: the viewer's asks give way, and a newer stretches ask ends an older pass (2026-11-13)

A column means pass gives way to a cursor's statistics or step ask: before
each column after its first it checks whether one is waiting, and if so it
stops there, the ask is answered, and the pass resumes at that column. Over
the dense recording (three signals, 1.8 million rows each, 65,536 columns)
a statistics ask made during a pass is answered within about a millisecond;
without it, the ask waited for the rest of the pass, up to about 410 ms. A
newer means ask still replaces a pass, whether it is running or has given
way, and the replaced pass has no answer.

A newer stretches ask ends an older pass at its next second, as a close
does. Only a pass that has started does this: the request number the older
pass compares against is written after the newer pass's start succeeds, so
an ask that can't start leaves the pass under way to answer.
`RecordingViewTest.AStatisticsAskDuringAMeansPassIsAnsweredBeforeItEnds`,
`.ANewerMeansAskReplacesAPassThatGaveWay`,
`.ANewerMeansAskTakenWithTheAskAPassGaveWayToReplacesIt`,
`.ACloseEndsAMeansPassThatGaveWay`,
`.ANewerStretchesAskStalesTheOlderPass`,
`.AStretchesAskThatCantStartLeavesTheOlderPassAlone`.

## Appendix: a pick's lines in a recording (2026-11-13)

**The header.** The focus a recording begins under (a log's `focus`, a
default pick's `pick`) is written on as many header lines as its names
take, each holding at most 4 KiB of them, so a pick of the cap's 1024
signals with the longest names stays far inside a row (32 KiB). The
readers append the lines in order (the export's and the health
report's header read did already). A pick given twice is picked once,
at its first place, so a recording never names a signal twice. A line
past a row, which an older core wrote for a large pick, is passed by
whole: the signal lines after it are still read, though its names are
lost to the wide CSV's default columns. The folder export still refuses
such a line rather than drop a header line without a word.

**A change after the attach.** A focus set or ended while a recorder
takes the session's frames is an activity line, stamped at the call,
of the header's kind word:

    12:00:31.250  +31.250  pick  15 signals: "Engine Load","Coolant Temp",...
    12:00:31.250  +31.250  pick  more: "Fuel Level"
    12:00:48.100  +48.100  pick  15 signals, at least 250 ms between sweeps: "Engine Load",...
    12:01:02.900  +62.900  focus  none: every signal asked

The names are quoted as the header quotes them (signals.csv's rule), so
a name holding a quote or a comma reads back whole; past 4 KiB of names
the rest follow on `more: ` lines of the same time and kind. On a
session that asks requests, a minimum time between sweeps follows the
count (the words of the app's "Log started" line), so a new minimum on
the same picks is a change of its own; a session that asks nothing
takes a minimum and changes nothing, and its line never names one. An
ended focus is `focus  none: every signal asked`. A line is written
only when the picks, their kind word or the minimum differ from what
the header or the last line named: the app's pick applied again as a
walk drops requests, or a whole set asked again, writes nothing. Core
writes the line for every front end, so havne-cli's and Python's
recordings have it too, and the folder export keeps both kinds in its
range, as it keeps `link` and `asleep`: a scrubbed copy says why a
signal's samples begin or end mid-file, where the front end's note was
left out. A range that starts after a change opens with that change's
lines again, at its start (the clock and session time carried on, as
ADR-0063 section 8's held cond lines are), so a copy from 120 s says
what was asked then. A line that finds the recorder's queue full is
dropped and counted with the notes.

A change made while the recorder attaches is not lost between the two:
the recorder keeps the focus its header named, and the attach compares
the session's focus with it once attached, writing a line when they
differ; a call that pinned the recorder first wrote it already, and the
compare keeps it from being written twice. Older cores pass both kinds
by (the reader skips a kind it doesn't know, the folder export counts
one as left out); the format stays 3.

**The app.** The bridge's "Asking N signals: ..." line is shown on the
Log page and no longer noted in the recording, since core's line says
the same; the lines that say why the whole set is asked ("Asking every
signal: the profile ranks none", or core's refusal) are still notes,
since core's `focus  none` line doesn't say why.

## Note: where a pull ends (2026-11-16)

## Note: where a pull ends (2026-11-16)

A pull ends at the throttle's lift: the run's last sample at or above the
level, a dip under the gap kept inside it. A pull run onto the limiter
then holds the limiter's bounce and its fuel cut, where the rule of
"What a stretch is" ended it at vehicle speed's first sample at its
highest. The owner's phone run of 2026-11-15 read the band stopping where
the fuel cut starts while the throttle stayed down, and expected it to run
to the lift. The earlier end leaves the fuel cut out of a pull's statistics
and of a compared pull's alignment, which a lambda or boost mean wants, so
it stays as a choice: `ECUIO_STRETCH_PULL_ENDS_AT_TOP_SPEED` in
`ecuio_stretch_rules_t.flags` (`flags` was zero and refused otherwise; the
struct's layout is unchanged). The flag changes nothing with no
vehicle-speed signal, where the run was the pull already. With a speed
signal, speed must still end above its start over the pull as ended.
`havne-cli view --pull-end lift|top-speed` (the `roles` line's
`pull_end`), Python's `pull_end=` and the viewer's Stretches panel (kept
in `recordings/stretchRules` as `pullEnd`) carry the choice.

## Note: a session asking only its picks (2026-11-16)

On a session that asks only its picks (ADR-0065), a focus of count 0
leaves nothing asked but an attached condition's signals. A focus that
would put more than `ECUIO_PROFILE_MAX_REQUESTS` requests in the rotation,
with the attached conditions', is refused with nothing changed. Core maps
each def to its table row once at attach (`focus_rows`), so judging a
focus is linear in the defs.

## Appendix: what a log reached (2026-11-18)

`havne-cli log` ends with one `interval` line for each signal in the window and a `summary` line, after the recording's closed line and before `end` (schema 1 growth: two new types, no line changed).

- **The signals counted:** the picks when there are any (a passive bus or the mock decodes signals nobody picked, which would swell a pick's figures), else every def of the set.
- **Counted on the worker, written after the close.** A values callback and the frame callback count into tables sized from the set before the start (a slot for each def, found through a table from the def's id, so ids needn't be dense): no allocation on the worker. The lines are built after `ecuio_session_close` joins the worker and before the destroy frees the set.
- **The window** starts at the last first value: the time of the frame that brought the last signal's first value (a frame holding several first values, a pack's, starts it once, all of them in it) and ends at the last value. Values before it are set aside, each signal's tally starts again at its first value in it, and an interval spanning its start isn't counted. A late first value (a slow DID, a DID a scan finds late) shortens it: `short_window` is said when it is under half the time from the first value to the last. An armed log's summary covers the whole session, not each window.
- **Times** are the batches' `timestamp_us`, the clock `frames.csv`'s `timestamp_us` gives (each channel's monotonic; the first value's time is the least over channels).
- **Percentiles** read at a bucket's top: eighth octaves from 2^10 us (1 ms) to 2^26 us (67 s), so at most 12.5% above the true interval and never above the signal's maximum; the minimum and maximum are exact. The same bound as the reply timing report's (ADR-0042).
- **The lines:** `{"type":"interval", signal, key, values, p50_ms, p99_ms, min_ms, max_ms}` (the times null for a signal with one value in the window); `{"type":"summary", from_s, span_s, from_us, to_us, short_window, signals, single, silent, values, values_per_s, sweeps_per_s, frames_per_s, p50_ms, worst_p50_ms, worst: {signal, key}, worst_p99_ms}`. `from_s` is seconds after the first value; `from_us` and `to_us` are on `frames.csv`'s clock, so a reader can line the window up with the recording or a bus capture. `signals` answered in the window, `single` of them with one value (left out of the interval figures), `silent` (with picks only) the picks that never answered. `sweeps_per_s` is `values_per_s` over `signals`; `p50_ms` the median of the signals' P50s (the lower of two middles). Rates and seconds to a thousandth; a rate is null for a window of no time.

Note of 2026-12-01: cases are folded into tables.
`CsvExportTest.WideSparseColumnsKeepOrLeaveTheRule` holds
`.WideColumnsSparseAlikeAllKeepTheRule`,
`.WideTwoSparseColumnsBesideOneLeaveTheRuleBoth`,
`.WideAOneSampleColumnHoldsNoRowUp`,
`.WideAOneSampleColumnLeavesTheBoundAsItIs` and
`.WideASparseColumnMakesTheRowsOnceTheRestStop` as its rows.
`RecordingViewTest.ANewerMeansAskReplacesAPassThatGaveWay` holds
`.ANewerMeansAskTakenWithTheAskAPassGaveWayToReplacesIt` and
`.ACloseEndsAMeansPassThatGaveWay` as its later parts, and
`.ANewerStretchesAskStalesTheOlderPassOrLeavesItAlone` holds
`.ANewerStretchesAskStalesTheOlderPass` and
`.AStretchesAskThatCantStartLeavesTheOlderPassAlone`, each part with a
view of its own over one dense recording.

Note of 2026-12-01 (second): the `CliGoldenTest` cases are tables, one case a command family, each golden a row in it. `CliGoldenTest.ExportEstimateSizesTheWideCsv` is the `export-estimate.jsonl` row of `CliGoldenTest.FramesReadsAStretchAsRecorded`.

Note of 2026-12-01 (third): `CliTransferRunTest.csv` and `.csv-guess` are modes `csv` of `CliTransferRunTest.exports` and `csv-guess` of `CliTransferRunTest.imports`; see ADR-0054's note of the same date.

Note of 2026-12-01: the cases this record names were folded into fewer
cases, each old case a block of the new one under its own trace:
`CsvExportTest.WideASlowColumnsIntervalSetsItsSilence` is part of
`CsvExportTest.WideSparseColumnsKeepOrLeaveTheRule`;
`CsvExportTest.WideAFarSparserColumnPacesNoSweep` is part of
`CsvExportTest.WideSparseColumnsKeepOrLeaveTheRule`;
`CsvExportTest.WideTheSparseBoundIsSixteenTimesTheOthersInterval` is
part of `CsvExportTest.WideSparseColumnsKeepOrLeaveTheRule`.
