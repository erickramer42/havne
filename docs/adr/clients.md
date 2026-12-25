# Client decisions

The programs and packages that sit beside the app over the same core: the command-line client, the plugin
framework and the Python bindings.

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

## ADR-0086: Python as a library for security research tools

**Status:** Accepted (owner 2026-12-24); nothing of it is built. Built, it amends ADR-0053 ("What is bound"),
adds a consent record kind to ADR-0066 and lets a declaration's `3D` through ADR-0072's map. Amended by ADR-0090.

**Context:** `python/havne` reads DIDs and every module's codes, reads identity, keeps a module awake, unlocks
through a plugin's key module (ADR-0066) and drives the simulated ECU; `python/examples/isotp_fuzz.py` reaches
the bus through its own `CAN_RAW` socket, vcan only. Security research tools need more: a request to any address
pair, a session held open, discovery and the raw bus. Core sends only what a profile, a plugin's conversation or
an operation plan names, and `ecuio_session_send` and `_receive` answer `ECUIO_ERR_NOT_IMPLEMENTED`. Havne gives
the transport, consent, recording and safety; a tool's own logic stays in the tool.

**Decision:**

- **One door for raw requests.** `ecuio_session_request(session, const ecuio_raw_request_t*, uint32_t* out_id)`
  returns at once and `ecuio_session_get_raw_answer(session, id, ecuio_raw_answer_t*)` reads it, as the DID read
  does. The request is POD: `tx_id`, `rx_id`, `flags` (`ECUIO_RAW_REQUEST_EXTENDED` for 29-bit), `timeout_ms`,
  `length`, `payload[ECUIO_RAW_REQUEST_MAX]`, `reserved`. Physical only; a functional ask is discovery's. Core
  runs ISO-TP both ways (flow control, N_Bs, N_Cr), waits out `7F xx 78` on P2*, takes P2 and P2* from the pair's
  last `50 xx` reply, and fills the answer: `state` (`ECUIO_RAW_*`: answered, refused, unanswered, not-allowed,
  denied), `nrc`, `pending_count`, `p2_ms`, `p2star_ms`, `elapsed_us`, `reply_length`, `reply[]`, `flags`,
  `reserved`. Python: `Session.request(tx, rx, payload, timeout=None)` returns an `Answer` tuple.
- **Read-only without consent.** With no declaration applied, core sends `10 01`, `10 03`, `3E 00`, `3E 80`, the
  `19` report sub-functions, `22` and `24`; anything else is `not-allowed` before the wire. The list is
  compile-time (`core/src/raw_ceiling.h`, pinned by `static_assert`), beside ADR-0066's tier ceilings.
- **An ad-hoc conversation is a declaration the person consents to.** A tool hands core a JSON declaration
  (`havne_declaration` 1, `id`, `version`, `publisher` as in format 3, `services` as SIDs with their
  sub-functions, optional `pairs` the requests are held to, `listen`, `can_send`, `overrides`), read by
  ADR-0051's strict parser through `ecuio_declaration_load`. Its fingerprint is the SHA-256 of
  `havne-declaration-fingerprint 1` and a line feed, then core's canonical text of it (keys sorted, hex in upper
  case, no spaces), so any changed SID, pair or override is a new tool. The store gains
  `ECUIO_CONSENT_RECORD_DECLARATION` and `ECUIO_CONSENT_SET_RESEARCH`; `ecuio_consent_store_give_declaration`
  gives it, only from a person's act as ADR-0066 says, and `ecuio_session_apply_declaration` binds it between
  create and start. Core then refuses every request outside the declaration and its ceiling.
- **Seeds and keys stay a key module's** on a car, with core's counter and delay: a declaration naming `27` is
  refused at apply where a link wants consent, so `27` from a tool runs only on `mock://`, `replay://` and `vcan`.
- **Write services through the write gates.** On a car `2E`, `2F`, `31`, `34` to `37`, `3D`, `14`, `11`, `28`, `85`
  and `10 02` go out only under a consented declaration naming them, each through every ADR-0066 write gate: 0 rpm,
  0 km/h, the 11.5 V floor, the run's consent words naming each, the hazard deny-list, and the ignition-off close
  after a run that entered a session to write. ADR-0072 keys on the module: before a pair's first `10 02`, `34` to
  `37`, `3D` or erase-id `31`, core reads each loaded map's identifier; a listed module is held to its map (a
  `flash` or `ram` range, clear of boot), an unlisted one has no writable byte (`denied`). Off a car none applies.
- **Helpers in Python over core's holds.** `with session.enter_session(tx, rx, 0x03):` sends `10 03`, has core hold
  the pair (`ecuio_session_hold`: `3E 80` within S3, P2 and P2* from the reply) and releases it with `10 01`; core
  sends `10 01` to every held pair at close whatever the script does, as ADR-0066 section 2.5 does for a
  conversation. `ecuio_session_get_pair_stats` gives a pair's requests, answers, `78` count and `nrc_counts[256]`;
  Python's `Session.nrc_counts(tx, rx)`.
- **Discovery in core, called from Python.** `ecuio_session_discover(session, const ecuio_discover_t*, &id)` names
  ranges (11-bit `700` to `7FF`, 29-bit `18DAxxF1`) and steps (`3E 00` presence, identification by `22` `F18C`,
  `F190`, `F187` and `F191`, `19 0A`, `24` for named DIDs, the supported-service map); each module found is
  `ecuio_session_get_found(session, index, ecuio_found_module_t*)`. One request in flight, paced by answers; a
  silent address costs one P2. Without consent the service map probes only the read-only list; a consented
  declaration adds its services, a write service by its SID byte alone (refused `7F xx 13` or `11`, changing
  nothing) but `37`, whole as one byte, never. `havne-cli` moves onto the same call; Python's
  `Session.discover(...)` yields each module.
- **A hazard deny-list in data.** A plugin package may carry a file of `kind` `hazards`: entries with an `id`, a
  pair or range, a byte prefix with a mask, and the words why. Core checks every outgoing request and raw frame
  against the hazards of every plugin the session loads, after the ceiling and the declaration and before the
  transport, and answers `denied` with the entry's words; the request log and recording name the entry. The
  mechanism and its format are public; a make's entries stay in that make's private plugin. Only a consented
  declaration lifts an entry, by plugin id and entry id in `overrides`, and its consent shows the entry's words.
- **Raw CAN where the adapter allows.** `ecuio_session_send` is built: a frame to an ID the declaration's `can_send`
  names, refused for the diagnostic ranges (`7DF`, `700` to `7FF`, `18DA`, `18DB`), whose traffic goes through
  `request`; on `vcan` and `mock://` any ID. Receive is a queue kind, `ECUIO_QUEUE_BUS`, every frame on the bus,
  opened only under a declaration with `listen`; its consent line reads "Listening to the whole bus". SocketCAN and
  J2534 carry both; an ELM327 answers `ECUIO_ERR_NOT_SUPPORTED`. Python: `Session.send_frame` and `Session.bus()`.
- **Recording.** Every raw request, discovery step and raw frame is recorded as the session's frames are; the header
  gains `declaration  <id>,<version>,<fingerprint>`.
- **ABI.** Every call, struct, state and flag above is appended; structs are sized with `static_assert` and grow
  through `flags` and `reserved`; Python reaches them through the generated `_ecuio.py`.
- **What the tests prove, sim and vcan only.** On the sim: a segmented request and reply each way, a `78` then the
  answer inside P2*, P2* taken from `50 03`, a held pair still in `10 03` past S3, `10 01` at close after a script
  raised, an undeclared SID and a denied prefix absent from the sim's stats, an override sent only under its
  consent, a `27` declaration refused at apply, a declared write refused at rpm, speed, low voltage or without its
  words, a `34` outside the map and a `10 02` to an unlisted module `denied`, discovery finding the gateway modules.
  On `vcan`: `isotp_fuzz.py` on `send_frame` and `bus()`, bus drops counted. Never seed and key sweeps or write
  fuzzing on a car (vcan only).

**Why:** The checks a research tool needs (a ceiling, a consented scope, a deny-list, a `10 01` at close, the write
gates) belong in core at the wire, where no front end or script can skip them, so a declared write is held as a
plan's is; what the tool does with the answers is its own. A declaration's fingerprint reuses the consent model the
person already knows. Refused: a raw ISO-TP socket handed to Python (no ceiling, no recording), seeds and keys from
the tool on a car (the attempt counter is core's), a declared write past any gate, the deny-list compiled in (a
make's knowledge made public), consent per tool id rather than per fingerprint, and discovery left to the CLI.

**Build order, one PR each:** (1) `request`, its answer and pair stats under the read-only ceiling, and Python's
`request`; (2) holds and `enter_session`; (3) the declaration, its fingerprint, record kind and consent lines,
`havne-cli plugins consent` for a declaration, the `27` refusal and the gates on declared writes; (4) the hazards
file kind and its check, with overrides; (5) discovery, the CLI moved onto it; (6) raw send and the bus queue on
SocketCAN and J2534, with `isotp_fuzz.py` ported.
