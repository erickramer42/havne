# Recordings, the store and reply timing

The one store, reply timing per request and session-time labels. The recording formats and the session clock are in
[recordings.md](recordings.md).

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
