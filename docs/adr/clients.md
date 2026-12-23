# Client decisions

The programs and packages that sit beside the app over the same core: the command-line client, the plugin
framework, the Python bindings and the conditions that drive alerts and triggered logging.

## ADR-0031: The command-line client, `havne-cli` streams a session as JSON lines over the C ABI

**Status:** Accepted.

**Context:** The C ABI had one caller, the Qt app, and nothing drove it as an outside program would. A second
caller is wanted for scripts and pipelines, headless Linux (a Pi with a CAN hat, CI) and as the contract the Python
bindings later match.

**Decision:**

- `havne-cli` (`cli/`, C++17) links `ecuio-core` and includes public headers only, never `internal.h` or
  `core/src`. It has no Qt and builds in the core-only tree; it is not built for Android or iOS. It opens one
  session and owns it. It adds no request of its own: a session asks what its profile and URI make it ask.
- `stream <uri> [--values] [--count N] [--seconds S]` writes frames (and with `--values` the decoded values) and
  ends at SIGINT or SIGTERM (on Windows Ctrl+C, Ctrl+Break and close), after N frames, after S seconds or when a
  replay without `loop=1` has delivered its recording. `devices` lists serial ports, J2534 adapters (Windows) and
  CAN interfaces (Linux), opens nothing and writes no `end` line. `play <uri> --to <vcan>` (Linux) writes a
  session's frames to a virtual CAN interface. `view` and `info` read recordings offline through core's reader
  and frames check and write no `end` line; findings never change the exit code.
- **Output is JSON lines, schema 1.** Standard output holds only JSON lines, one object per line, UTF-8, `\n`
  everywhere, each with `"type"`. Messages for a person, usage text included, go to standard error, so a usage
  error writes nothing to standard output (`--help` and `--version` print plain text). The core types are
  `start`, `session`, `signals`, `frame`, `values`, `health`, `dropped`, `end` and `error`; later records add
  types such as `diagnostics`, `absent`, `refused`, `timing`, `scan`, `slept`, `condition` and the offline `view`
  and `info` lines.
- **Schema growth.** Later versions add types, fields and `end` reasons; a reader ignores what it does not know.
  A field's meaning never changes and none is removed within a schema; a change that breaks a reader raises
  `schema`. A line that names a signal by name also carries `key` (null for a recording older than format 4);
  lines that go by `id` are unchanged. Two lines carry `"type":"session"`: the opening line, and a module's
  session line, told apart by the `ecu` key.
- **Numbers and identifiers.** Numbers read back as the same double (15 significant digits when they round-trip,
  else 16 or 17); NaN and infinity are `null`. Values are core's metric units; conversion is a front end's.
  Identifiers and data use `frames.csv`'s forms (`"0x7E8"`, `"41 0C 1A F8"`).
- **Threads.** Callbacks run on the worker and only format a line into a stack buffer and copy it into one 1 MiB
  byte ring (a line at most 32 KiB); the main thread drains it to standard output and polls the error state every
  100 ms. Nothing on the worker allocates, writes a file or waits on output. A full ring drops a live session's
  line and counts it; the `dropped` line sits directly before the next line that gets in, and `end`'s totals count
  every drop. A replay waits for room instead, so its output is complete at any speed. An over-long line is cut
  with `"cut":true`.
- **Ending.** Signal handlers only set a flag; the main thread closes the session on a second thread while
  draining, then writes the `end` line. A closed standard output ends the stream silently (on Windows
  `ERROR_NO_DATA` and `ERROR_BROKEN_PIPE` count as closed). Exit codes: 0 the stream ended or its output closed,
  1 the CLI itself failed, 2 usage, 3 the connect, a recording's open or a check failed (an `error` line says
  why). `ecuio_session_create` runs on its own thread with a 60 s deadline; past it the CLI writes the error line
  and exits 3.
- **`view`** takes recordings, `--signal`, `--from`/`--to`, `--columns`, `--at` and `--align-on`
  (`rise:<signal>:<level>`, `fall:`, `marker:<label>`, `utc`, `pull:<n>`), with `--hysteresis`; the axis zero is
  each recording's start or the event. A `--signal` text is a key, else a name one signal has, by core's rule;
  `delta` pairs by key where both recordings have one, else by name and unit.
- **Plugins and reading together.** `--together <profiles>` (`obd2` or `obd2-modules` plus each `--plugin`'s
  variants and `--signals` files) merges and registers `merged.<16 hex>` as the app does; `plugins together`
  writes the merge; a failed merge is core's refusal, exit 3.
- **Tests.** Golden runs (`tests/golden.py`) compare the CLI's whole output with committed files, timing keys
  ignored; a change to what core shows a caller fails a golden and goes in only with the golden's diff. Usage
  cases assert exit 2 with empty standard output; signal cases send SIGINT, SIGTERM or Ctrl+Break and expect an
  `end` of `interrupted`.

**Why:** JSON lines are what `jq`, Python and log tools read with nothing installed. Formatting on the worker
keeps one text ring in dispatch order and sized by the output's rate, and dropping with a count keeps the
session honest where blocking would trip link health; replay is the one source where waiting harms nothing.
Refused: a C CLI (portable threads and signals are platform code), a ring of `ecuio_frame_t` formatted on the main
thread (megabytes, and values need a copy format), values-only or frames-only modes, a binary format.

## ADR-0052: The plugin framework: one package, three tiers, data first

**Status:** Accepted. The conversation and writes tiers are built under ADR-0066, which settles the runtime, the
trust model and the writes tier and reverses the write-signature rule below.

**Context:** ADR-0051 lets a user describe signals as data. A maker's data is larger and shared (many DIDs,
modules, names, scaling, differences by model year), and beyond data a maker's modules need conversations Havne
does not hold, and eventually writes. One framework has to carry three very different risks. Forces: core never
links Qt; iOS loads no native code; the URI is complete provenance and selection is never inferred from the car;
the request engine sends only reads; nothing touches the network; `havne-cli` is a first-class front end.

**Decision:**

- **One package, three tiers.** A package has one manifest, one registry entry, one lifecycle and one test
  harness; the tiers it declares set what it may do. Tier 1 is data (ADR-0051 signal files, nothing else). Tier 2
  is conversation (session, tester present, security access, routing) as sandboxed code. Tier 3 is writes as a
  declarative plan core runs. Tier 2 can never send a write (ADR-0066 section 1). Tier 1 is not signed: it is
  data, validated whole at load.
- **The package** is a folder (`manifest.json`, `data/`, `fixtures/`) or one packed file
  `<id>.havne-plugin.json` with each data file inlined under `files` (no fixtures; the app's Import takes it). No
  archive format: core reads no zip. The manifest is JSON read by ADR-0051's strict parser (unknown keys refused,
  `notes` and `x-` keys free, line and column in every refusal, never the path).
- **Manifest keys.** `havne_plugin` first and required (a reader refuses a format it does not know); `id` (1 to 31
  of `a-z`, `0-9`, `-`); `version` `X.Y.Z`; `requires.core` (the oldest core that reads it); `source` (required,
  copied into every set so attribution travels with each recording); `tiers`; `match` (manufacturer codes and an
  inclusive 1980 to 2039 model-year range; it only proposes); `ecus` (ADR-0051's shape, declared once, a data file
  names them by id and declares none); `variants`; `fixtures`; optional `pages`, `lineage`. A manifest naming a
  tier this core does not run is refused, never half-loaded.
- **Variants.** Each variant is a named, ordered list of data files, merged at load by signal `key` (a later
  file replaces the same key), with an optional year range. Variant ids are 1 to 24 of `a-z`, `0-9`, `-`. Variants
  are explicit so no merge depends on the car's year at connect. A merged variant is written out as one signal
  file that fits a signal file's 1 MiB and reads back to the same set, else the plugin is refused; a recording
  holds that text as `signals.json` with a `plugin  <id>,<version>,<variant>` header line.
- **Bounds.** 1 MiB a manifest, 16 MiB a package, 64 data files, 32 variants, 16 fixtures, 32 `match` entries of
  up to 64 codes. A path is relative, forward slashes, no `..`, no leading `/`, at most 127 bytes; a Windows device
  name is refused only where a folder's file is read from disk.
- **Registry.** `ecuio_plugin_load` parses and validates the whole package and registers nothing; a package with
  one bad file is refused whole. Registering a variant makes the profile `plugin.<id>.<variant>`, so a URI says
  what decoded it. One version per id: loading replaces it once no session uses its profiles, and
  `ecuio_plugin_free` returns `ECUIO_ERR_IN_USE` while one does. There is no search path or environment
  variable: the app loads from its data folder and `havne-cli` takes explicit paths, so nothing loads that the user
  did not name. Core reads bytes and never a path; the host's callback reads the folder.
- **Selection.** The VIN proposes, the user decides (ADR-0013 section 3). `ecuio_plugin_match` lists variants
  whose `match` covers the decoded VIN; the app lists every imported variant, matches marked and first, and
  keeps a session's matches on the vehicle as profile names (never the VIN). Matching by calibration is not in
  format 1.
- **`lineage`** is 32 hex characters, the start of the SHA-256 of the signal file a plugin was first made from;
  two packages with one `id` and one `lineage` are versions of one plugin. An ECU's `name` (1 to 63 bytes) is
  taken in any format. A variant mixing a format 3 file with format 1 or 2 files is a format 3 set. A merged set
  is never a plugin's file (a data file, a wrap and a put refuse one), and its recording writes a `plugin` line
  for each part that is a plugin's variant.
- **Pages.** A manifest may list 1 to 16 `pages`, each a layout file for one form (`phone` or `desktop`, required)
  holding one page, at most 82,400 bytes as core writes it. Core reads the envelope only; the dashboard's rules
  judge the cells. A page is never a data file. `plugins check` fails on a page that does not read whole, a `key:`
  reference in no variant, or a duplicate page name for a form.
- **The conversation and writes tiers.** Code runs in a metered WebAssembly interpreter with nothing reachable
  but the ops table (`begin`, `next_request`, `accept`, `end`), every struct sized and append-only. Every request
  is checked against the manifest's `services` and a compile-time ceiling. A release runs WASM only; native
  modules are developer-only. A write is an operation: a named plan core runs with preconditions, a backup
  before the first byte, a confirmation that names what changes, a read-back and a journal; plugin code only
  computes a value or a key. Details are ADR-0066's, including the later reversal that no signature is required.
- **`plugins check`** loads the package as a session would and runs its fixtures: value fixtures
  (`{"havne_fixtures": 1, "values": [...]}`, 1 to 4096 entries) are answered by the simulated ECU from the
  variant's own defs with the scaling inverted and must decode within half the field's step; required for a
  plugin in the repository, a warning for a user's own. Exit 3 for a refused package, 1 for a failed fixture.
- **What stays out.** Transports and buses (core work), fetching (no index, store or download), real makes'
  plugins in the repository (the example is for the simulated car), and seed and key algorithms.
- **ABI.** `ecuio/plugin.h`: opaque `ecuio_plugin_t`, sized structs, all additive (`ecuio_plugin_load`, `_info`,
  `_variant`, `_match`, `_register`, `_free`, `_values`, `_variant_file`, `_page`, `_lineage`). Refusals come
  through `ecuio_last_error_detail()`: the file, line and column, key. Format 3 adds the `publisher` block and the
  plugin fingerprint (ADR-0066); a manifest `signature` key is refused.

**Why:** One format with enforced tiers keeps data loading everywhere, iOS included, while confining danger to
the tiers core runs itself. Explicit variants and a URI that names the profile keep provenance complete.
Refused: TOML (a second grammar), a zip package (a deflate reader to fuzz), automatic VIN selection (breaks
ADR-0013), run-time model-year merges, native plugins (not on iOS), Lua or JavaScript (a second language's
sandbox), a search path, and one tier with full power.

**Note (2026-12-23): expected modules.** A manifest's optional `expected` lists 1 to 32 of its `ecus` by id, the
modules a vehicle of the plugin's kind should have (core 0.10.0; an older core refuses the key). Core reads it and
asks nothing for it (`ecuio_plugin_expected_count`, `ecuio_plugin_expected`): `havne-cli triage --plugin` names
each one the session doesn't ask or that doesn't answer as a gap ("expected at 0x7E9, silent"). A vehicle
manifest apart from the plugin's, and the app's own display of the gaps, are not part of this note.

## ADR-0053: Python bindings: ctypes over the C ABI, a wheel per platform

**Status:** Accepted.

**Context:** Everything a user can do in the app or `havne-cli` should be reachable from Python. Missing were a
shared library (core built only as a static archive), a home for the J2534 surrogates (under Python the running
executable is `python.exe`), and a way to receive frames without running Python callbacks on core's worker.

**Decision:**

- **ctypes over the C ABI only.** The bindings are pure Python on the standard library. `python/havne/_ecuio.py`
  is generated and committed by `scripts/ctypes_gen.py` from the public headers (`ECUIO_PUBLIC_HEADERS`): every
  constant, struct, handle and function type, with a test that reruns the generator and compares. Nothing is
  compiled at install time and nothing binds core's C++. A thin layer adds `Session` and `Recording` as context
  managers, iterators, `havne.Error` carrying the status name and detail, and `bytes` payloads; an unclosed
  object is closed at collection or exit in `close()`'s order.
- **A shared core exports the ABI and nothing else.** `ecuio` (`ecuio.dll`, `libecuio.so`, `libecuio.dylib`) is
  the static archive linked whole, built where `HAVNE_SHARED_CORE` is on (desktop, not Android, iOS or a fuzzing
  tree). The export list is generated from the public headers by `scripts/ecuio_exports.py`, never by hand, and
  CI checks that the exports equal the declarations and that every allocation handed to a caller has a release
  in core (a word of free, close, destroy or unregister), since the two C runtimes keep separate heaps.
  `SOVERSION` is major.minor while 0.x and the major from 1.0. `ecuio_version(&major, &minor, &patch)` gives
  the numbers.
- **The surrogates travel with the library.** On Windows the wheel carries both surrogate executables beside
  `ecuio.dll`; the package sets `ECUIO_SURROGATE_EXE` and `ECUIO_SURROGATE_X64_EXE` before the load unless the
  caller's environment sets them. The library is found by `HAVNE_LIBRARY`, else the package's folder, never the
  system search path.
- **No Python on the worker thread.** The bindings register no callbacks. Core's pull queue
  (`ecuio/queue.h`) is the ABI for foreign callers: `ecuio_queue_open(session, kind, capacity, &out)` before
  `ecuio_session_start`, one kind per queue (`ECUIO_QUEUE_FRAMES`, `_VALUES`, `_CONDITIONS`), read by a typed
  `ecuio_queue_read_*` that blocks up to a timeout. A queue is bounded (frames to 4096, values to 65536, at most
  four a session); a full queue drops its oldest entry and counts it. The value entry has no pointer, so one
  layout serves both widths. `ecuio_session_close` detaches queues after the worker has joined (ADR-0002's
  ordering). A replay that does not loop ends its queues (`ECUIO_ERR_STREAM_ENDED`); only a replay ends a stream.
  A script that needs every frame records the session and reads the recording.
- **What is bound.** Sessions on every transport the platform supports, profiles, signal files and plugins,
  recording, diagnostics and identification, the recording reader, exports, the health report, the simulated ECU
  with `ecuio_sim_ask`, VIN decode and code titles. Signals are defined through signal files (text or path),
  never by filling `ecuio_signal_def_t` in Python, because a layout version change would refuse every such
  script. Calls not wrapped are reachable through `havne.c`.
- **Safety stays core's.** The clear goes through core's gate (ADR-0038): `Session.clear(channel, report,
  confirm=True)` takes the report the script read and raises `ValueError` without one or with one the session did
  not read from that channel. The consent store gives consent only as a named act with the terms shown first,
  and `give` takes the terms the person was shown. The bindings add no write of their own.
- **Version rule.** While 0.x the package refuses a core whose major or minor differs from its own
  (`havne.LibraryVersionError`) and takes any patch; from 1.0 a different major is refused.
- **The wheel.** One wheel per platform, `havne-<version>-py3-none-<platform>.whl`: `win_amd64`,
  `manylinux_2_35_x86_64`, `manylinux_2_39_aarch64` and `macosx_13_0_arm64`, no x86 Windows wheel. Built by
  `packaging/python/make_wheel.py` with the standard library only; two builds of a commit are the same bytes.
  The Windows library links the C runtime statically; the wheel builder refuses a library or surrogate that
  imports a runtime DLL, a Linux library with a `NEEDED` outside manylinux's set or a `GLIBC_` version above its
  tag, and a macOS library that loads anything outside `/usr/lib` and `/System/Library`. Wheels are attached to
  each release with checksums, provenance and the SBOM, and are not published to PyPI. The minimum Python is the
  oldest still supported upstream (3.11).
- **Tests.** pytest on every desktop platform in CI, the wheel installed into a fresh virtual environment and
  used from outside the tree, and examples that run against the simulated ECU, never a car.

**Why:** ctypes ties a wheel to no Python version and keeps core's C++ internals unbound, so the bindings see what
`havne-cli` sees. A pull queue lets a slow or lock-holding script lose counted frames instead of stalling the
worker, the request engine and every other callback. Refused: cffi (a compile per version or ctypes with another
dependency), pybind11 or nanobind (a second public surface), a C extension (a wheel per interpreter), Python
callbacks on the worker, a queue in a compiled helper, shelling out to JSON lines as the only route, and PyPI
at the start.

## ADR-0063: Conditions: one model in core, stored as data and judged on the worker

**Status:** Accepted. Built: the loader, evaluator, signal and link terms, recording, replay, the armed recorder,
the focus keeping a condition's inputs, and the app's Alerts. A check term (the frames check run live, section 4)
and `ecuio_recording_evaluate` are designed and not built: a check term binds `ECUIO_CONDITION_WHY_NO_CHECK`.

**Context:** Triggered logging, alerts and markers all ask "does this hold". The UI sees coalesced values and
`havne-cli` has no gauges, so judging belongs in core once. A worker allocates nothing per frame; signals arrive
at their own pace; a value at a level crosses it often; a recording is evidence and a replay must fire the same;
data, not code (iOS, ADR-0015); a condition never sends anything.

**Decision:**

- **Model.** A condition has a `key` (1 to 31 of `a-z`, `0-9`, `_`, unique), a `name` (1 to 40 bytes, through the
  formula guard), one to four terms joined by `all` or `any` (one level), timing and uses. Core keeps OFF or ON
  and a `STALE` flag. A term is exactly one of: a signal (`above`, `below`, `equals`, `differs` a number), a link
  (`not_ok`, `timeout`, `request_failed`, `hard_failure`), or a check (`gap`, `rate_drop`, `late_id`, `overflow`,
  `isotp`). A term compares only and holds no expression; arithmetic belongs to computed signals (ADR-0062).
- **References.** A signal term's reference is an ordered list of at most 8 of `id:<n>` and `key:<key>` (or
  `obd2.<name>`, read as that def's `id:`); the first the set provides is taken and nothing is searched. An ID
  from 20000 up names nothing; any other reference form refuses the file. Levels are in the signal's own decoded
  unit and the term names it (`unit`, byte for byte); a mismatch makes the term unavailable. Enumerations take
  `equals` and `differs`; text and hex signals take nothing. An unavailable condition is never judged and is
  reported with its reason.
- **Uses** are a closed list and none sends a request: `alert` (level `warning` or `danger`, `sound`, `banner`;
  core carries it, a front end shows it), `record` (`before` 0 to 60 s and `after` 0 to 600 s) and `mark` (a row in
  `markers.csv` at each firing). A condition with no use is still judged and reported.
- **Time** runs on the frames' session time. A sample holds until the next. `clear` (hysteresis) lies on the off
  side of the level. `for` and `clear_for` run 0 to 600 s. A term's age bound is `max_age` (0.1 to 60 s), else
  three times its signal's pace (the larger of the last gap and the running average, at least
  `ECUIO_VALUE_STALE_US`, at most 180 s). The join is three-valued: unjudged when no term is decisive and one
  cannot be judged. An unjudgeable condition keeps its state and gains `STALE`; a stale ON never turns OFF by age
  alone; `record` reads stale as OFF; only OFF to ON is a firing, so coming back from stale fires nothing.
- **Deadlines** (a hold's end, an input's age bound) are settled by the next frame at the deadline's own time,
  never by a clock, so a live session, a replay at any speed and a read of the recording give the same events. A
  wholly silent bus settles nothing until it speaks; link health reports silence within about a second.
- **Where it runs.** On the worker in the frame decoder, after the computed stage: frame callbacks, decode,
  judgment, recorder, values callbacks, then conditions callbacks. A decode allocates nothing (a prepared plan, a
  fixed event buffer, at most three events a condition a frame). Bounds: 256 KiB a file, 64 conditions, 4 terms
  each. A session decodes every frame while a set is attached. A swap is lock-free for the worker through
  pending and retired slots, with a generation in events and states; `ecuio_session_set_conditions` takes a new set
  between frames and refuses with `ECUIO_ERR_IN_USE` while a recorder is attached.
- **The file.** JSON `havne_conditions` 1, read by the strict signal-file reader (unknown key, wrong type or
  duplicate key refuses, naming line, column and key, never a path; `notes` and `x-` keys ignored), with a JSON
  Schema and a fuzz target. `checks` may set `gap`, `settle` and `rate_drop` once for the file. `above` or `below`
  needs a unit and `clear` on the right side of the level; `sound` or `banner` needs a level. What only a session
  settles is not refused but makes the condition unavailable. No condition ships switched on.
- **Link terms** judge only where the transport publishes link health (`j2534://`, `elm327://`, `socketcan://`);
  on `mock://` and `replay://` they bind `ECUIO_CONDITION_WHY_NO_LINK`. A silent session start reports
  `ECUIO_CONDITION_WHY_NOT_RECEIVED` for a signal it does not get.
- **ABI.** `ecuio/conditions.h`, all additive: `ecuio_condition_set_load` and `_free` (a refusal is
  `ECUIO_ERR_INVALID_ARGUMENT` with words in `ecuio_last_error_detail()`), getters for the set, a condition and a
  term (fixed structs with no pointer, sizes pinned by static asserts on both pointer widths),
  `ecuio_condition_set_resolve` (the bind with no session), `ecuio_session_set_conditions`, a conditions callback
  and queue kind, `ecuio_session_get_condition_states` (published under a lock taken only when one changes),
  `ECUIO_RECORD_ARMED`, and the reader's condition calls. No event is delivered at close.
- **Recording.** A recording of a session with conditions holds `conditions.json`, a header line
  `conditions  conditions.json,<SHA-256>`, `cond  <key>,<on|off>,<flags>,<value>,<term>,<host_us>,<t_us>` lines
  stamped at the event's own time, and `markers.csv` rows for `mark`. Events ride in their frame's record and a
  record that does not fit carries them to the next, counted in `drop` lines (`events_lost`).
- **Replay.** A `replay://` session with the recording's `signals.json` and `conditions.json` attached fires the
  same events at any `speed=`; front ends attach the copy while its hash matches the header unless the user names
  another set. Link terms never fire on a replay. A window begun mid-session replays with every condition OFF and
  stale.
- **Armed recorder.** `ECUIO_RECORD_ARMED` writes nothing until a `record` condition turns ON; the ring is the
  pre-roll, holding records only as old as the longest `before`. Each window is its own folder (a whole recording
  with `trigger` and `condition  <key>,on` header lines), the union of the `record` conditions ON, ending `after`
  seconds past the last turning OFF or stale. An armed recorder that never fired leaves nothing on disk. The
  attach needs a condition that records. Record sessions, a log and armed exclude each other.
- **The focus** never parks a request that carries an attached, enabled condition's input (amends ADR-0056 section
  2); a computed input counts as the signals it reads. Attaching a set that would put more than
  `ECUIO_PROFILE_MAX_REQUESTS` in the rotation is refused with nothing changed.
- **Alerts in the app.** Theme gains warning and danger roles held to the contrast tests, never separated by hue
  alone. A gauge or Live row of an ON alert draws in the level's role. The banner is a band in the page, never a
  `Popup`, shown at least 3 s, danger above warning, with a stale alert's band saying nothing fresh has been
  read. Sound is one short tone per firing on the alarm stream (Android through `ToneGenerator`), one beep for
  warning and two for danger, at most one per condition in 5 s. An alert from a gauge is a copy of the zone's
  level with `clear` 2 % of the range back. DISCLAIMER.md says an alert is an aid and never replaces the car's
  own warnings.
- **Front ends.** `havne-cli`: `stream --conditions` (a `conditions` line, then `condition` lines; the `end` line's
  `conditions_dropped` counts lost changes), `log --conditions [--armed]`, `conditions check <file> [--signals f |
  --profile name | --plugin pkg]`. Python: `ConditionSet`, `session.set_conditions`, events through the pull queue,
  `Recorder(armed=True)`. Neither has color, banner, sound or an editor.

**Why:** One evaluator on the worker gives the app, `havne-cli` and Python identical events and lets a replay be
held to what fired live; settling deadlines at their own frame time is what makes that repeatable. Stale keeps
state with a flag (a third state burdens every consumer; stale-as-OFF re-fires slow alerts). Refused: judging in
each front end, a separate thread, a host-clock tick, conditions as computed signals (a program keeps no state),
an expression inside a term, conditions inside signal files, code in a sandbox, a focus that parks a condition's
inputs, alerts that latch until acknowledged, and an alert bound by reference to a gauge's zone.
