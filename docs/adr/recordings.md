# Recordings decisions

How a session is recorded (one folder per connect, and the one file designed to follow it), what time means in it, the reply timing kept
with it, how recordings are read, and the one store that holds signal files and plugins. Exports and imports (ADR-0054) are in [exports.md](exports.md).

## ADR-0017: Session recording, one folder per connect, frames.csv as the replay format

**Status:** Accepted. Amended by ADR-0049, which moves the recorder into core; the files below stand. ADR-0088
designs the one file that follows this folder, which stays readable.

**Context:** The first vehicle session is costly to repeat. The session log has no decoded values and the Log
page holds at most 10,000 frames and none while paused. Nothing machine-readable recorded what was decoded,
and the replay transport needs fixtures from a real bus in one raw format.

**Decision:**
- Recording is opt-in (a Settings switch, off by default, locked while a session is up, connecting or
  disconnecting). It opens before the session starts and closes when the disconnect's teardown completes.
- One folder per connect, `<yyyyMMdd-HHmmss>[-n][ <label>]`, named by core (ADR-0049 section 2) under
  `Documents/Havne/recordings/`. Settings shows it relative to Documents so no account name reaches a screen.
- `frames.csv`: `host_us,timestamp_us,id,flags,data`. `host_us` is microseconds since the recording's start on
  `ecuio_clock_us` (ADR-0033), stamped as dispatch takes the frame; `timestamp_us` is the frame's session time;
  `id` and `flags` are `0x` hex, `data` spaced uppercase hex, ASCII. Every dispatched frame is written.
- `signals.csv`: `host_us,signal,value,unit`, one row per decoded value, 12 significant digits, UTF-8 with a
  byte-order mark; a text value is CSV-quoted when it holds a comma or quote (newline bytes show as `.`).
- `events.log`: header, timed activity lines, summary. `latency.csv` (reply timing snapshots every 10 s, only
  changed rows, cumulative) exists for a requesting session; `markers.csv` once something is marked.
- The header row of `frames.csv` is the format's version: a reader accepts only header rows it knows, and a
  column change is a new header row. `replay://` refuses a bad row with its line number. A round-trip test
  (record a mock session, replay, compare) holds writer and reader together; change both in one commit.
- Recording sets `ECUIO_SUR_LOG_FRAMES=1` before a connect spawns a surrogate unless set at launch, and the
  next unrecorded connect removes its own setting.
- A failure never stops the session: `Recording failed: <cause>` and it runs unrecorded. The writer flushes
  every 100 ms and syncs every 2 s; a failed write logs `Recording stopped: <reason>` at the bridge's next tick.
- Raw files are evidence and never escaped for a spreadsheet (the export is the way in, ADR-0049 section 8).
  Lines end in LF or CRLF and readers take both. `events.log` records the URI, which can hold a local path, so
  a recording is scrubbed like a session log before it is committed.

**Why:** Refused: exporting the Log page (bounded, misses paused frames, no values), one file with a kind
column, JSON lines or binary (not spreadsheet-readable). The app recorder missed dropped frames and could not
serve the CLI, hence core.

## ADR-0033: Session time counts sleep, one host clock for core and the app, and a sleep that says so

**Status:** Accepted.

**Context:** `steady_clock` stops during sleep on Linux and Android (`CLOCK_MONOTONIC`) and counts on Windows
and Apple, so on two platforms a sleep vanished from session time: Live and recordings joined values with no
gap, as if unread data had been read. Sleep still happens under `mock://` and `replay://` on a phone, on a
laptop whose lid closes, and wherever a wake lock does not hold.

**Decision:**
- **Section 1.** `ecuio_clock_us()` counts sleep on every platform and `ecuio_clock_slept_us()` is the sleep so
  far on the same clock (a rise between two reads is a sleep between them). Linux and Android: `CLOCK_BOOTTIME`;
  Windows: `QueryPerformanceCounter` (slept = interrupt time minus unbiased interrupt time); macOS and iOS:
  `CLOCK_MONOTONIC_RAW` (minus `CLOCK_UPTIME_RAW`). Each is named outright; `core/src/host_clock.h` wraps it.
- **Section 2, on it:** every live transport's session time, the request engine's schedule, the recorder's
  `host_us`, the bridge's arrival stamps, the model's value ages, the CLI's `--seconds`. After a sleep Live
  draws a gap and `signals.csv` skips the span.
- **Section 3, stays on `steady_clock`:** waits, a replay's pacing, the mock's tick schedule.
- **Sections 4 and 5:** a request outstanding across a sleep is counted unanswered and asked again (one quiet
  window for link health). `socketcan_clock_step` lets the host delta stand in only when the kernel's (on
  `CLOCK_REALTIME`, which counts sleep) would put a frame over a second past the read.
- **Section 6:** the bridge reads the slept count on its 100 ms timer; a rise of a second or more logs `Asleep
  for N s: nothing was read meanwhile` (also in `events.log`); the CLI writes a `slept` line (`us`) by
  `cli::SleepWatch`. Smaller rises are absorbed so they never add up. A reply wait ending across a sleep says
  "the machine slept N s with <command> out: its reply is lost" in the wire log.
- **Keep awake.** `ecuio_session_keep_awake(session, what, why)` (`ECUIO_AWAKE_SYSTEM`) and
  `ecuio_session_get_awake`: held from the call until the close or a call with 0 (never waits); only a live
  transport holds, never `mock://` or `replay://`; a refusal is `ECUIO_ERR_NOT_IMPLEMENTED` with a detail and
  the session runs on. It covers reopen backoff and the close's `10 01`, holds the system not the display, and
  a write step holds a claim of its own. Windows: a power request (not `SetThreadExecutionState`, which is a
  thread's); Linux: logind's idle inhibit plus the desktop's inhibit, libsystemd loaded at first use, all
  inside one second, and logind's sleep lock for a write; macOS: an `IOPMAssertion`; Android: the service's
  wake lock (ADR-0029); iOS: nothing. A lid closing is out of reach. A read never blocks a user-requested
  sleep. The app's "Keep the computer awake while connected" is on by default; `havne-cli stream` and `log`
  hold unless `--allow-sleep` and add `awake` to `session`; Python has `Session.keep_awake()`.

**Why:** Refused: leaving `CLOCK_MONOTONIC`, stamps on the new clock with the engine on the old (a reply and
its deadline from clocks differing by every sleep), the wall clock (steppable; session time must never
decrease), a frame flag after a sleep (spends an ABI bit). For keep-awake: per-front-end code, a
`systemd-inhibit` child process, a libsystemd build dependency, holding the display, logind's sleep lock for a
read (the suspend key would do nothing while connected).

## ADR-0049: Recordings in core: a shared writer and an indexed reader

**Status:** Accepted. Amends ADR-0017 items 1, 3, 4, 7, ADR-0023's refusal of a torn row, ADR-0024 section 1
(a session decodes while it records), ADR-0027's label rule and ADR-0016 section 8's validator codes. The
`.xlsx` spreadsheet export is not built; ADR-0054's CSV export is the way into a spreadsheet.

**Context:** The app's recorder missed frames the bridge dropped, left `havne-cli` needing a second writer,
and held one format together with a round-trip test alone. A recording outlives its session (reply timing and
`Disconnected:` log after destroy), and a viewer needs a reader whose memory follows length, not size.

**Decision:**
- **Section 1, a recorder handle.** `ecuio_recorder_open` creates the folder and starts a writer thread;
  `ecuio_session_record` attaches; `ecuio_recorder_close(recorder, why)` ends it. The caller opens after
  `ecuio_session_create` succeeds. Attach copies each def's name, unit and kind into the recorder's own table,
  writes the header and sets the zero (`host_us` counts from the attach on `ecuio_clock_us`, UTC read beside
  it). A session takes a recorder before or after `ecuio_session_start` (ADR-0056 section 3); after start the
  header adds `focus` and `link` lines and `latency.csv`'s `t_s` is the recording's time. One recorder at a
  time; a second, or a started-session misuse, is `ECUIO_ERR_INVALID_ARGUMENT`.
- The worker stamps `host_us` as dispatch takes the frame and writes one record (frame times, ID, flags,
  length, used bytes, then each value) into a single-producer ring (4 MiB default); a frame and its values go in
  whole or not at all. Every transport dispatches from one thread. The path allocates, locks and formats
  nothing. Dispatch decodes while recording even with no values callback. Link transitions and reply-timing
  snapshots (every 10 s and a final one) are queued as records.
- **Ring records** are packed, unpadded: a 16-byte head (size, type, drop count), then for a frame 32 bytes, its
  used bytes and per value an 8-byte head plus a double or the text's bytes. A classic 8-byte frame is 56 bytes
  raw, 72 with one number, 68 as a Service 01 reply through `obd2`; a 64-byte FD frame is 112. So 4 MiB holds
  about 19 s of a saturated 500 kbit/s classic bus raw (about 4,000 frames/s), about 15 s with a number decoded,
  and about 7 s of a saturated 5 Mbit/s FD bus (about 5,500 frames/s). `ecuio_record_options_t`: `ring_bytes` 0 =
  4 MiB, `note_lines` 0 = 256; `ecuio_recorder_state_t` is 200 bytes, its `reason[128]`
  (`ECUIO_RECORDING_REASON_LEN`) the OS's reason, never a path.
- **Cost gates** (`tests/bench/bench_bridge*.h`): recording adds at most 75 ns a frame to the worker (`kMaxRecordedNs`);
  `bench_bridge --record` fails a recorded looping run under 0.9 of the unrecorded one (the 10% bar) and CI's
  `--load` pair, the faster of each, under 0.66 on Linux or 0.6 elsewhere (`bench_load_judge.h`).
- **A full ring drops, never blocks.** The count rides the next record that fits and the writer logs "the
  recording dropped N frames: the disk fell behind". A link record carries its latest state when it does not
  fit. The writer wakes every 10 ms (100 ms idle), flushes every 100 ms, syncs every 2 s (a power cut loses at
  most 2 s) and opens files shared so a reader can open a recording still being written.
- **Detach and close.** Destroy detaches through one atomic pointer under an in-use count and waits for zero,
  so the worker never holds a freed recorder. Close writes the summary (`why`, then frames, values, records and
  notes dropped), frees the handle regardless, and returns `ECUIO_OK` only when every file ended whole, else
  `ECUIO_ERR_RECORDING_FAILED`. Closing while attached detaches first and the session runs on unrecorded.
- **Section 2, folder and `events.log`.** Core creates `<root>/<yyyyMMdd-HHmmss>[-n][ <label>]/`, taking `-n` by
  creating, never checking first. A label is untrusted: letters, digits, space, `-`, `_`, `.`, at most 40
  characters. `havne-cli stream --record <root> --label <name>` writes the same folder; `--label` alone is usage.
- The first line names the format, `ecuio session recording, format N (ADR-0049)` (format 1 is ADR-0017's,
  recognized by its ending). Format 3 adds enum `label` lines (at most 27 bytes a label, 256 labels a signal, raw values ascending) and optional `signal file  signals.json,<SHA-256>`
  and `plugin  <id>,<version>,<variant>` lines; format 4 keys a signal's values so two of one name stay two
  (ADR-0065 section 9). Header: start local and UTC, core version, URI, profile, a `signal` line per def (name,
  kind, unit, decimals, plot rank, group), `frame flags`, then the caller's lines under `caller`. A reader
  ignores unknown keys. `frame flags  complete` says `ECUIO_FRAME_FLAG_REASSEMBLED` (0x100) is set per frame
  wherever a transport reassembled ISO-TP and unset on frames as they crossed the bus; otherwise its absence
  says nothing. `ECUIO_FRAME_FLAG_FD_ESI` (0x200) carries CAN FD's error state indicator.
- Later lines: `HH:mm:ss.zzz  +S.sss  <kind>  <text>`; kinds `note` (caller's, via `ecuio_recorder_note`,
  newlines as spaces, at most 1 KB) and core's `link`, `asleep`, `drop`, `named` (ADR-0083), `end`. Notes and markers use a
  bounded queue (256 lines) under a mutex and drop and count when full; both are refused before the first
  attach. `ecuio_recorder_mark` writes `host_us,label` to `markers.csv`.
- **Section 3, statuses.** `ECUIO_ERR_RECORDING_FAILED` (18) names the cause, never the path. A failed write
  stops that file while the writer keeps draining; a file system's size limit (FAT32's 4 GiB) is one. Option
  structs put pointers last with `flags` and `reserved`, offsets pinned.
- **Section 5, the reader.** `ecuio_recording_open` (progress callback; nonzero cancels with
  `ECUIO_ERR_CANCELED`, 19; `*out` NULL on every failure). One pass builds per-signal per-second summaries
  (low, high, last, count, sum) and a sparse offset index. Memory: 40 bytes per number signal and 16 per text
  signal per second with samples, 16 per second for the index, plus an 8 MiB raw-rows cache (the viewer keeps at most 150,000 raw rows in view, `rawRowsCached`, to stay inside it). A range query
  returns min/max per column: second-wide columns use summaries, narrower ones read raw rows. Queries are
  thread-safe on one handle; only close must not overlap. Rows must be in `host_us` order or are refused with
  their line. `ecuio_recording_find` finds a threshold crossing with hysteresis, a marker, or an engine start
  (the lowest-ranked rpm signal rising to 500 after under 100); finding nothing is `ECUIO_OK` with
  `ECUIO_RECORDING_NONE`. Older recordings have no kinds, UTC start or plot rank.
- `ecuio_recording_open_frames` decodes `frames.csv` through a signal set via the shared
  `frame_decoder`, so values equal what Live showed; frames not `REASSEMBLED` on ISO 15765-4's IDs (0x7DF, 0x7E0 to 0x7EF, 29-bit
  `18DAxxxx` and `18DB33F1`) go through the ISO-TP receiver first; the frames check reads ISO-TP on the same set. `ecuio_recording_read_frames` hands back raw rows in a `host_us` range by binary
  search on offsets, decoding and scrubbing nothing.
- **Untrusted input:** every row is bounds-checked and refused with its line, never a path; every parser has a
  fuzz target; a name over 31 bytes or unit over 15 is a bad row.
- **Section 6, the frames check.** `ecuio_recording_check` streams `frames.csv` with memory per ID and reads
  `link` and `asleep` lines. Findings come as they settle (`at_us` places them): `GAP` (no frame for 1 s,
  outside an asleep stretch), `RATE_DROP` (an interval past 10x the ID's P-square median, judged after 16
  intervals, ignored under 100 ms, between messages on ISO 15765-4 IDs seen as they crossed the bus),
  `LATE_ID` (first seen over 2 s after the first frame), `OVERFLOW`, `ISOTP` (only for wire frames in a
  `frame flags  complete` recording, only on ISO 15765-4 IDs), `LINK`, `ASLEEP`. Defaults are public
  (`ECUIO_CHECK_DEFAULT_*`); the summary says why ISO-TP went unchecked.
- **Section 7:** a torn last row (no newline) is dropped and counted by the reader, check and `replay://`.
- **Section 8, compatibility and spreadsheets.** CSV names, columns and header rows never change. The raw
  files stay exact and unescaped (a writer-side escape guards only recordings core wrote); signal-set
  validation refuses a name or unit starting `=`, `+`, `-`, `@`; the export is the way into a spreadsheet. The
  container file deferred here is ADR-0088's design. A recording's `signals.json` is bounded by
  `ECUIO_SIGNAL_SET_MAX_BYTES`. Test seams live in `internal.h`, never `recording.h`.
- The viewer's chart uses second-wide summaries past 20,000 raw rows in view; its Frames view reads at most
  10,000 rows. A vehicle's baseline is one recording the caller names; core never knows which.

**Why:** Refused: the recorder in the app (loses dropped frames, two writers), a lossless queue to each front
end, a recording that dies with its session (it would not bracket the teardown), refusing close while attached
(a hung teardown could never end the files), formatting on the worker, blocking on a full ring (a counted drop
is better evidence than a stalled bus), an index file (a second format; measured opens are well within
budget), SQLite (a core dependency, no longer a folder), indexing every row (memory grows with the file).

## ADR-0064: One store: every import becomes a plugin

**Status:** Accepted. Amends ADR-0051 section 4, ADR-0052 sections 2, 4, 5, ADR-0027's book entries and
ADR-0057's layout-file `sha256`. Q5's stand-in rule and Q8's gap are closed by ADR-0065 section 9: a vehicle's
picks are parts of one merged set, offered by the vehicle's label.

**Context:** A signal file lived in a vehicle-owned `SignalStore` (`user.<slug>`) and a plugin in the
app-owned `PluginStore` (`plugin.<id>.<variant>`), though a plugin variant is signal files merged. Two
buttons, lists, save paths and rule sets trapped users. Kept: the signal-file format, dashboard refs
(`id:<n>`, `key:<k>`), selection as a decision, OBDb attribution in every copy, and nothing lost in the move.

**Decision:**
- **One store, the plugin store.** A package lands as is, a bare signal file is wrapped in a generated
  manifest, an OBDb set is converted then wrapped. One Import takes all three, told apart by the first key
  (`havne_plugin`, `havne_signals`, an OBDb set's `commands`).
- **Q1, the wrap is core's:** `ecuio_plugin_wrap`, `ecuio_plugin_put_variant`, `ecuio_plugin_drop_variant`
  (never the last variant), `ecuio_plugin_text_free`. Every output is loaded before it is returned and is
  deterministic, so the store finds its copy by SHA-256. A data file's own `source` wins for its variant, so
  OBDb's CC BY-SA block survives mixing. `lineage`, an optional manifest key, is 32 lowercase hex digits
  (the start of the first wrapped file's SHA-256), written by the wrap and kept by put and drop; it names no
  person, device or vehicle.
- **Q2, names.** Id is the file's `name` as a slug (other runs one `-`, 31 bytes, `signals` if empty); variant
  is `base`, the added file's slug (24 bytes) or `my<year>` for a typed OBDb year (`base` when the year came
  from a VIN); version starts `1.0.0` and each put or drop raises the minor. A clash: the same bytes change
  nothing; an OBDb set for the same vehicle replaces its earlier conversion; any other id gets `-2` to `-99`;
  a package whose id is a plugin of the user's own updates it only with that plugin's `lineage` and a higher
  version, else is refused with words naming that plugin.
- **Q3:** no `match` is written from a VIN (it would put the car's manufacturer code and year in every shared
  file, which ADR-0027 section 3 keeps out of stored data); the store records `importedFor` and lists the
  plugin first for that vehicle. The CLI takes `--wmi` and `--years`.
- **Q4, whose plugin.** `plugins/store.json` (never a manifest key, which would travel) holds by id `mine`,
  `importedFor`, `wrappedFrom` (each file's SHA-256 to its variant). Only the user's own plugins take a new
  or changed variant; "Copy to my plugin" copies another's variant into one. A package can be marked Mine;
  a newer version updates in place keeping the store's facts and a pick of a variant the new version lacks
  (shown missing); the same `lineage` at the same or lower version with other bytes is refused naming both
  versions. A colliding ECU id with other addresses is renamed on put. The index is never written over when
  untrusted: a non-index file moves aside as `store.json.bad-N`; a `format` above 1 is read, never written.
- **Q5, picks:** a vehicle keeps an ordered `picks` list (at most 16); every variant of every plugin is
  listed, "For this car:" first. No plugin extends another's variant by name (Q8): Copy is the way.
- **Q6, migration:** once, in the bridge, reading old state only: wrap each referenced file in book order,
  keep unwrappable ones as `unmigrated` under `plugins/unmigrated/<sha256>.json`, write the book under a new
  key `vehicles/book` (`"format": 2`; an older Havne would read a changed book under the old key as empty and
  could write it back), rewrite `profile=user.<slug>` addresses to `plugin.<id>.base` in `uri`, `session/uri`
  and `session/recentUris`, and set `"migrated": 1` last. Each step is safe to rerun. Dashboard refs and
  recordings need nothing: a wrapped variant keeps every `key` and `extends`, and a recording replays with its
  own `signals.json`. The old data is removed at a later start, only copies whose bytes are held elsewhere,
  each step safe to stop after; an unreadable old book stays.
- **Q7:** "Save as a signal file..." writes the variant's file (`ecuio_plugin_variant_file`). "Export
  plugin..." writes the store's packed copy byte for byte, each variant keeping its own `source`; the store's
  facts and anything derived from a VIN never travel, and a note says a CC BY-SA variant makes it share-alike.
  The form edits the vehicle's own variant through `put_variant`.
- **Q9, the CLI** has no store and reads only given paths: `plugins wrap`, `put`, `drop` and `signals import
  obdb --plugin --out` write new files; `plugins check` adds each variant's license and share-alike line.
- Updating by `lineage` trusts the hash, not a signature: it guards against accidental id clashes, not an
  attacker, and a plugin is data only.

**Why:** Refused: wrapping in the app alone (a second writer for the CLI and Python), two stores behind one
list, "Mine" as a manifest key (it marks a receiver's plugin), updating by id and version alone (a stranger's
package would replace the user's edits), rewriting the book in place, a `match` from the VIN, plugins
extending plugins before a format names it, and keeping `user.<slug>` for wrapped files (one name, two meanings).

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
- Each figure is a fixed-memory log-linear histogram (`app/bridge/latencystats.h`: eight buckets to a power of two,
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
- The pacing model (`tests/bench/pacing_bench.h`, `bench_pacing`, pinned by `PacingTest`) runs the real engine on a
  simulated clock over the simulated ECU's timing (ADR-0046). A pacing lever ships when the model shows its gain,
  a bench (`bench_timing`) shows it loses nothing and a car run lands within 10% of the model.

**Why:** Every session measures its own timing, kept with its recording, and the two writers cannot drift.
Refused: a raw row per request (70,000 rows per half hour); latency on the adapter's clock (its meaning is the
vendor's); host-clock intervals everywhere (host scheduling in every interval); rewriting `latency.csv` whole (a
crash loses the file); a recorder thread for one file.

## ADR-0083: Session-time signal labels: a name the car's own answer settles

**Status:** Accepted and built (2026-12-23: core, ABI, Python, recorder). It adds to ADR-0039, ADR-0031, ADR-0049.

**Context:** O2 PIDs 14-1B, 24-2B and 34-3B are named B/S by the car's PID 13 or 1D answer; a def's `name` is static.

**Decision:**
- The static name stays the identity (ids, keys, signal files, conditions, plots, pages); a label is display only.
  `ecuio_session_get_signal_label(session, id, buf, cap, &length)`, append-only in `profile.h`, gives the label,
  else the static name (UTF-8, at most 31 bytes; bad arguments by status).
- Core judges on the worker, per channel: the probe reads PID 13 (two banks of up to four sensors, bit 0 first)
  and PID 1D (four banks of two) once when the bitmap lists them (again after a rescan); one answered gives its
  layout, bit i naming the sensor of PID 14+i (24+i, 34+i); neither, both or an unset bit leaves the static name.
- `events.log` gains a timed `named` line (`<key>  <label>`, the whole name: "O2 B1S1 Voltage") when a label is
  judged or changes; a recorder attached later writes the current labels, an armed one none. Header `signal`
  lines and `signals.csv` keys stay. Readers skip an unknown kind (`SignalLabelSessionTest` pins it).
- Planned, part 2 (not built): `havne-cli stream` writes a `label` line (`id`, `key`, `label`, `t_us`), a new type
  in schema 1; the app's signal model gains a `label` role that every view shows, its filter matching both names.

**Why:** Only core in the session knows the answer. Refused: a static "O2 S1" with a Live note (not in a recording,
the CLI or the viewer); per-car signal files (the user must know the layout); a set per layout (the profile comes
first); the label in `name` (names are keys); a label per batch.

## ADR-0088: The recording container: one indexed, compressed file, raw frames beside their decoded values

**Status:** Accepted as a design (2026-12-24); nothing of it is built, and its sizes are reckoned, not measured
(the last item gates them). Built, it amends ADR-0017 (what a recording is on disk), ADR-0049 sections 1, 2, 5,
7 and 8 (the files written, the open, the torn tail, the deferral) and ADR-0023 (what `replay://` opens).
Formats 1 to 4 stay readable.

**Context:** A recording is a folder of text files. A classic frame is a `frames.csv` row of about 55 bytes, so
a saturated 500 kbit/s bus (about 4,000 frames/s) writes about 800 MB an hour and reaches FAT32's 4 GiB limit in
about five. A diagnostic session at tens of frames a second never came near that; listening to the whole bus
will. A value is 12 digits of text joined to its frame by `host_us` alone, a row has no place for the frame's
`channel_id` (which two channels heard at once need), an open reads every row of `signals.csv`, and nothing
notices a damaged byte in the middle of a file. ADR-0049 section 8 deferred a container, and the freeze locks
the recording format, so the container is decided before it.

**Decision:**
- **One file per recording,** `<yyyyMMdd-HHmmss>[-n][ <label>].havnerec`, named and created by core where the
  folder was (ADR-0049 section 2); an armed recorder's window is a file of its own. It is format 5 of the one
  format number (`ECUIO_RECORDING_FORMAT_CONTAINER`), its header's first line `ecuio session recording, format 5
  (ADR-0088)`. Fixed fields are little-endian; integers in records are LEB128 varints of at most 10 bytes,
  zigzag where signed.
- **Chunks, appended only.** After 8 magic bytes (`HAVNEREC`) the file is chunks, each a 32-byte head and a
  payload. The head: a 4-byte marker (`HVCK`), `kind` (16 bits), `codec` (8 bits: 0 stored, 1 an LZ4 block), a
  zero byte, the stored size and the raw size (32 bits each), the first record's `host_us` (64 bits), the record
  count (32 bits) and a CRC-32C over the head before it and the stored payload. A payload is at most 1 MiB raw,
  a `file` chunk's at most `ECUIO_SIGNAL_SET_MAX_BYTES` plus 4 KiB. The writer closes a `data` chunk at 64 KiB
  raw or one second, whichever comes first.
- **Kinds.** `head` (1): the header lines of ADR-0049 section 2 as text, once, first. `data` (2): frame and
  value records. `events` (3), `markers` (4) and `timing` (5): the lines `events.log`, `markers.csv` and
  `latency.csv` hold today, as that text, so each keeps one grammar and one parser in both forms (ADR-0042's two
  writers still cannot drift). `file` (6): a named file whole, with its SHA-256 (`signals.json`,
  `conditions.json`). `index` (7).
- **Records in a `data` chunk.** A record is its length, its type, then its fields. A frame (type 1): `host_us`
  as the unsigned step from the frame before it (so order holds by construction), `timestamp_us` as the signed
  step from that frame's (a chunk's first frame takes both steps from the head's `host_us`, so a chunk decodes
  alone), `arbitration_id`, `flags`, `channel_id`, the data length and the used bytes. A value follows the frame
  it was decoded from, as the ring holds them (ADR-0049): a number (type 2) is the signal's index among the
  header's `signal` lines and the double's 8 bytes; a text (type 3) is the index and the text's bytes. So a
  value names its frame by position, a number is exact where the folder kept 12 digits, and a frame and its
  values share one chunk, whole or not at all. A classic 8-byte frame is about 20 bytes before LZ4 and a number
  about 12.
- **A reader skips what it does not know:** a chunk of an unknown kind by its stored size, a record of an
  unknown type by its length, and bytes past the fields it knows in a known record by the same length; it counts
  each in the recording's info. Unknown header keys and event kinds are skipped as now (ADR-0049 section 2,
  ADR-0083). A later release therefore adds a kind, a record type or a field at a record's end under format 5: a
  sent frame, per-request timing, a field kept out of shared files. A scrubbed export leaves out what it does
  not know and counts it (ADR-0054 section 1); a raw copy keeps it. A new codec, or a known field that changes,
  is a new format number, and a reader refuses a number it does not know.
- **The index.** Close appends an `index` chunk (24 bytes a chunk: its offset, first `host_us`, kind and record
  count) and then 16 last bytes, the index's offset and `HAVNEIDX`. A file without them (still being written, or
  its writer died) is indexed by walking the heads: 32 bytes read a chunk, no payload. An entry is checked
  against the head it points at before that chunk is used. A time range is a binary search on the index, then
  only the chunks it names; `replay://`'s `from` and `to` and `ecuio_recording_read_frames` seek that way.
- **The reader's ABI does not change.** `ecuio_recording_open`, the queries, the find, the check, the export and
  `replay://` take a container's path where they take a folder's and answer in the same structs; a folder or a
  `frames.csv` path reads as now, so the committed replay fixtures stay text. Open reads the index, `head`,
  `events`, `markers` and `file` chunks, then builds its per-second summaries in one pass over `data` (section
  5's memory rule stands). A replay reads a chunk at a time and carries `channel_id`.
- **Torn tails and damage.** A last chunk that is short or fails its CRC is dropped and counted, as section 7's
  torn row is. The writer syncs after a chunk closes, every 2 s as now: a power cut still loses at most 2 s, a
  crash of the process at most the open chunk (1 s, where the folder's flush lost 100 ms). A chunk damaged in
  mid-file is refused by its offset, never a path; the chunks around it still read, and a walk finds the next
  head by its marker and a CRC that passes.
- **The writer.** The worker's path and the ring are as they were, so ADR-0049's cost gates stand; the writer
  thread turns ring records into `data` records and compresses there. LZ4's block format comes from upstream
  `lz4.c`, vendored and pinned by SHA-256 as WAMR is, and CRC-32C is a table in core. A failed write ends the
  recording and the session runs on (ADR-0049 section 3); what was synced stays readable.
- **Untrusted input.** Every size, count, offset and varint is bounds-checked before it is used. A raw size over
  its cap, or a block that does not decode (`LZ4_decompress_safe`) to exactly its raw size, is a bad chunk; a
  step that overflows, a data length past `ECUIO_FRAME_DATA_MAX` or a signal index past the table is a bad
  record. The walk, the record parser, the index and the decode each get a fuzz target.
- **Migration.** Nothing is converted unasked: a recording is evidence. The reader, the check, the export and
  `replay://` keep reading formats 1 to 4, and ADR-0049 section 8's promise about the CSVs stands for them.
  `havne-cli export <recording> <out> --format container` (`ECUIO_EXPORT_CONTAINER`; the Recordings page's
  "Pack") writes a container from either form, scrubbed unless `--raw`. A raw one made from a folder has
  `channel_id` 0 and each value's double from its 12 digits; it is read back and every row compared with the
  folder's before the rename, and the folder is left for the person to remove. `--format folder` is the way back
  to text, and the CSV export stays the way into a spreadsheet.
- **Steps, and what gates the number.** (1) The reader, the export both ways, the fuzz targets and a round-trip
  test. (2) The recorder writes a container when asked (`ECUIO_RECORD_CONTAINER`, `--container`, a Settings
  choice); listening to the whole bus requires it. (3) Core writes only the container and the folder writer is
  removed, in the last release before the freeze, once a car run's container exports to a folder that passes the
  frames check and replays frame for frame. Before step 3, measured on the car runs on file and on a generated
  hour of a saturated classic bus (a looped fixture flatters LZ4): a container is at most a quarter of its
  folder's bytes, `bench_bridge --record`'s cost gates hold, and the saturated hour opens in 2 s on the desktop.
  A miss changes the design before the freeze (a stronger codec, stored summaries), never after.

**Why:** One file is one thing to copy, share, hash and delete, and chunks give what a folder of text cannot:
compression, a check on every byte, a seek by time and room for kinds an older reader steps over. Records in the
ring's order keep each value with its frame, and the small text streams stay text so nothing has two grammars.
Refused: MDF4 as the native format (a large standard to write, read and fuzz; it stays an export for other
tools); SQLite (ADR-0049: a core dependency, and its pages are not an append that a power cut tears cleanly); a
zip of the folder (ADR-0052's deflate reader to fuzz, no seek into a row, still text inside); compressing each
CSV (12-digit values, no `channel_id`, no skip rule); zstd (a better ratio for many times the code in core; the
gate decides); a codec of our own; each payload XORed with its ID's last (state in every reader; a later format
if the gate asks); frames and values in chunks of their own (a better ratio, but the pairing needs an ordinal to
rejoin); stored per-second summaries (derived data the freeze would lock; a later kind can add them); a side
index file (ADR-0049: a second format); fixed-width records (about twice the bytes before LZ4); converting old
recordings at start (evidence rewritten unasked); keeping both writers (the drift ADR-0049 ended).
