# Recordings, the store and reply timing

The one store, reply timing per request, session-time labels and the recording container. The recording formats and
the session clock are in [recordings.md](recordings.md).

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
  `importedFor`, `wrappedFrom` (each file's SHA-256 to its variant); amended 2027-01-01 by ADR-0105 build 4:
  the three travel in the person's own setup file alone, and a restore gives them to a plugin it brought in. Only the user's own plugins take a new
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
  facts and anything derived from a VIN never travel, and a note says a CC BY-SA variant makes it share-alike
  (amended 2027-01-01 by ADR-0105 build 4: the store's facts travel in the setup file alone, VIN keys only
  with its tick; Save setup... shows the same note first).
  The form edits the vehicle's own variant through `put_variant`.
- **Q9, the CLI** has no store and reads only given paths: `plugins wrap`, `put`, `drop` and `signals import
  obdb --plugin --out` write new files; `plugins check` adds each variant's license and share-alike line.
  **Note 2027-01-02, one variant per model-year range:** with no `--year`, `signals import obdb --plugin` no
  longer leaves out every command of some years. Core's `ecuio_obdb_year_ranges` (obdb.h, appended) reads the
  set's filters, the commands' and the `ecu` entries' (`year_takes`: a `years` list, `from` and `to`, from past
  to meaning the years outside), over the manifest's 1980 to 2039, and joins neighbor years that take the same
  ones, each range with its count of commands. The CLI imports each range with at least one command at its
  first year and writes one plugin, a variant `my<first>-<last>` (`my<year>` for one year) with `years`
  [first, last] per range; a set whose filters make no break stays today's single `base`, with no `years`.
  Signals with no filter are in every variant, each data file keeps OBDb's `source` and license, and a match is
  written only from `--wmi`. More than 32 ranges is refused with the count, never cut: `--year` then makes one
  variant, byte for byte as before. A range whose import is refused refuses the whole plugin, naming its years.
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

**Status:** Accepted and built (2026-12-23: core, ABI, Python, recorder; 2026-12-24: part 2 below). It adds to ADR-0039, ADR-0031, ADR-0049.

**Context:** O2 PIDs 14-1B, 24-2B and 34-3B are named B/S by the car's PID 13 or 1D answer; a def's `name` is static.

**Decision:**
- The static name stays the identity (ids, keys, signal files, conditions, plots, pages); a label is display only.
  `ecuio_session_get_signal_label(session, id, buf, cap, &length)`, append-only in `profile.h`, gives the label,
  else the static name (UTF-8, at most 31 bytes; bad arguments by status).
- Core judges on the worker, per channel: the probe reads PID 13 (two banks of up to four sensors, bit 0 first)
  and PID 1D (four banks of two) once when the bitmap lists them (again after a rescan); one answered gives its
  layout, bit i naming the sensor of PID 14+i (24+i, 34+i); neither, both or an unset bit leaves the static name.
- `events.log` gains a timed `named` line (`<key>  <label>`, the whole name: "O2 B1S1 Voltage") when a label is
  judged or changes; a recorder attached later and an armed window write those in force at the start. Header
  `signal` lines and `signals.csv` keys stay. Readers skip an unknown kind.
- Part 2 (built 2026-12-24; Recordings page not yet): `stream --values` writes a `label` line (`id`, `key`, `label`,
  `t_us`); replay:// applies `named` at its time; Live and the Dashboard show the `signalLabel` role, filtered by both.

**Why:** Only core in the session knows the answer. Refused: a static "O2 S1" with a Live note (not in a recording,
the CLI or the viewer); per-car signal files (the user must know the layout); a set per layout (the profile comes
first); the label in `name` (names are keys); a label per batch.

## ADR-0088: The recording container: one indexed, compressed file, raw frames beside their decoded values

**Status:** Accepted as a design (2026-12-24); nothing of it is built, and its sizes are reckoned, not measured
(the last item gates them). Built, it amends ADR-0017 (what a recording is on disk), ADR-0049 sections 1, 2, 5,
7 and 8 (the files written, the open, the torn tail, the deferral) and ADR-0023 (what `replay://` opens).
Formats 1 to 4 stay readable. ADR-0096 (designed, not built) amends the frame record here: a K-line frame's ID is
the key `0x40000000 | address`, past 29 bits, flagged `ECUIO_FRAME_FLAG_KLINE`.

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

**Note (2026-12-25), `channel_id` is the bus:** a frame record's `channel_id` is the index of the bus that
heard the frame, as `ecuio_frame_t` defines it, and the freeze locks that meaning. It is never a module's or a
responder's index: ADR-0095 gives each responder of a functional ask a channel of the session's own, a module
index, and a reader tells responders apart by the frame's arbitration ID alone. A session on one bus writes 0,
so a field that later meant a module would be a new format number (the reader rule above).
