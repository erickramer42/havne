# Recordings decisions

How a session is recorded (one folder per connect), what time means in it, the reply timing kept with it, how
recordings are read, and the one store that holds signal files and plugins. Exports and imports (ADR-0054) are in [exports.md](exports.md).

## ADR-0017: Session recording, one folder per connect, frames.csv as the replay format

**Status:** Accepted. Amended by ADR-0049, which moves the recorder into core; the files below stand.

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
  validation refuses a name or unit starting `=`, `+`, `-`, `@`; the export is the way into a spreadsheet. A
  container file (MDF4, SQLite) stays deferred. A recording's `signals.json` is bounded by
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

**Status:** Accepted and built. It adds to ADR-0039, ADR-0031 and ADR-0049.

**Note (2026-12-23):** core, the C ABI, Python and the recorder are built; the label's name is the whole display name
("O2 B1S1 Voltage"), the static name with its "S<n>" turned. PID 13 reads two banks of up to four sensors (bit 0
first), PID 1D four banks of two; the n-th listed sensor, in bit order, names the n-th O2 PID of each group. A
recording's `named` line is written for each O2 signal of the module, the label the static name again when a
rescan finds no answer; a recorder attached later writes the current labels at its start. Readers skip a kind
they don't know, which `SignalLabelSessionTest.ARecorderAttachedLaterSaysWhatTheSessionHadJudged` pins, so the
format holds. Armed recorders write no `named` line. `mock://sim?values=canned` answers PID 1D (all eight).

**Context:** O2 PIDs 14-1B, 24-2B and 34-3B are named B/S by the car's PID 13 or 1D answer; a def's `name` is static.

**Decision:**
- The static name stays the identity (ids, recording keys, signal files, conditions, saved plots and pages); a
  label is for display, never a key. `ecuio_session_get_signal_label(session, id, buf, cap, &length)`, append-only
  in `profile.h`, gives the label, else the static name (UTF-8, at most 31 bytes; bad arguments by status).
- Core judges on the worker, per channel: the probe reads PID 13 and PID 1D once when the bitmap lists them; one
  answered gives its layout, neither or both leaves the static name. A rescan after a link recovery judges
  again; nothing else changes a label. A caller re-reads where it learns the support report moved.
- `events.log` gains a timed `named` line (`<static name>  <label>`) when a label is judged or changes; header
  `signal` lines and `signals.csv` keys stay, a replay applies it at its time, and a file without it shows static
  names. The format holds if each reader skips an unknown kind; the build pins that, else raises the format.
- `havne-cli stream` writes a `label` line (`id`, `key`, `label`, `t_us`), a new type in schema 1; the app's
  signal model gains a `label` role that every view shows, and its filter matches both names.

**Why:** Only core in the session knows the answer. Refused: a static "O2 S1" with a Live note (not in a recording,
the CLI or the viewer); per-car signal files (the user must know the layout); a set per layout (the profile
comes first); the label in the set's `name` (names are keys); a label per batch.
