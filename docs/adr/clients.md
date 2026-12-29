# Client decisions

The programs and packages that sit beside the app over the same core: the command-line client, the plugin
framework, the Python bindings and KWP2000 on the K-line as a plan's second protocol.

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

## ADR-0078: KWP2000 on the K-line: a plan's second protocol, and writes behind ADR-0066's gates

**Status:** Accepted as a design; nothing of it is built. Built, it amends ADR-0069 (read only, the source filter), ADR-0066 (the Transport bullet, the flash part's sequence) and ADR-0072 (the erase's decode, the resend after a timeout), and settles the `kwp2000` list ADR-0077 leaves open. Every gate of ADR-0066 and ADR-0072 stands.

**Context:** Engine modules before CAN are read and flashed over one K-line wire in KWP2000 (ISO 14230). Its services are UDS's ancestors: most SIDs are the same and the parameter layouts are not, and every maker bends them, so core cannot infer a shape from a SID. Havne reaches a K-line only through ADR-0069, read only and functional. No capture of a K-line flash is on hand; each rule below is held against the open flashers' code and the commercial tools' manuals (Sources), and a bench module comes before any car.

**Decision:**

- **The lift.** ADR-0069 stays whole for a session with no bound plugin: its read list, its functional headers, its sources `0x10` to `0x17`. A K-line session leaves it only through ADR-0066's gates, in their order: a format 4 plugin whose `protocol` is `kwp2000` attached (refused in words on a CAN link, as a `uds` one is on a K-line), its consent by fingerprint, core's word before the first `27`, a write's confirmation. Then, for that plugin's `target` alone, the transport types what core's KWP ceiling passed, asks by the physical header `8x <address> F1` (the manifest's ECU states `address`, one byte; the three bytes ADR-0069's `?txid=` types) and takes replies only from that source to `F1`, keyed by the address itself. `baud`, `session` and `keepalive_ms` stay refused in the URI: session, rate and timing are the plan's, under its fingerprint. NefMoto, GKFlasher and nisprog each talk to one module by its own header and nothing else on the wire.
- **The ceiling** is a pair of lists of its own (`kwp2_ceiling.h`, `kwp3_ceiling.h`, pinned by `static_assert`), never a widening of the UDS pair. Conversation: `1A`, `21`, `18`, `27` (odd seed, even key), `3E`, and `10` with `81` or the one of `86` and `87` the manifest states. A plan adds `10 85` with at most one rate byte, `23`, `34` to `37`, `31`, `33`, `83` and `11 01`. Core's own: `81`, `82`, the `3E` keep-alive and `83 01`. Never: `14`, `2E`, `30`, `32`, `38`, `3B`, `3D`, a session past `87` (three makers give `89` three meanings) and a maker's own SIDs.
- **The dialect** `kwp2000` picks in the runner, the wire gate and the journal. A routine is `31 <id>` with no sub-function, so `31 01` is routine 01 here and ADR-0072's UDS decode never reads a KWP frame. An erase is `31`, one of the map's erase ids, a 3-byte start, a 3-byte last address and the map's fixed `tail` where it states one (`"erase_record": "start_end"`; the Bosch ME7 form NefMoto sends), naming exactly one chosen sector. Its answer is final, or, where the map says so, asked by `33 <id>` after each answer while the module answers `23` or `21`, to a give-up ceiling: no timer runs an erase. The check is a routine of the same shape carrying the image's sum. `34` is address (3), format (1), size (3), fixed, so a map's ranges fit 24 bits. `74` is one byte and the plan states whether it counts the SID (ME7's does, by NefMoto's code); core sends the lesser of the plan's block and that value, inside what the module's key bytes allow a frame (254 data bytes with a length byte, 62 without). `36` is data alone. A map's identifier is a `1A` option.
- **A `36` is sent once.** With no block counter a lost `76` and a lost `36` look alike, and a resend can land at the next address. ADR-0072's byte-identical resend after a timeout is the `uds` runner's alone. On `kwp2000` a `78` is waited out; any other end of a floor-moving request but its positive answer (a timeout, an NRC, a `21`) ends RECOVERY_NEEDED, the module held. NefMoto, nisprog and GKFlasher resend no block either (GKFlasher's code gives this reason), and a recovery's fresh erase is the one state core can know.
- **Session, rate and timing.** The plan may state a rate byte for `10 85` and the rate it means (the byte is each maker's: BMW's, Siemens' and Bosch's tables differ). Core changes rate only after `50 85` arrives at the old one; a lost answer is tried once at the new rate with `3E`, never replayed at the old (GKFlasher's rule), and silence there ends the run before the floor. A rate the link cannot make within 2% is refused before the request. A plan may lower P3min and P4min by `83 03`; P2max and P3max stay the standard's, so a module left alone is back at its init rate within P3max, which a recovery waits out before its init, and core sends `83 01` before any leave. The keep-alive is core's `3E` at half of P3max (NefMoto's period), only between an answer and the next request; an adapter's own wakeup is off. The plan states the init (fast, or 5-baud with its address and parity) and may state a second for a held module (an ME7's RAM kernel answers the slow one). The leave is `11 01`, the module found again by the init, or none where the plan says the module keeps its kernel until the key goes off (ME7). The close is the ignition-off close with `3E` as its poll and, in this scope, no clear.
- **Transports.** `kline://<port>` drives a K-line cable (an FT232R and a transceiver, sold as KKL): the host makes the init by break timing (25 ms low, 25 ms high; 5 baud a bit at a time, as freediag and NefMoto do), the header and checksum, reads back each byte it sends (one wire: a differing echo is a bus error), holds P1 to P4 and sets the rate and the chip's latency timer. The port layer gains break and latency, an Android stream the same as an op later. It sends nothing, the init included, without a bound and consented `kwp2000` plugin. `elm327://<port>?protocol=kwpfast|kwp5baud` carries the same plans on an STN adapter (an OBDLink MX+): `STPX` for a request past the line buffer, `STIP4 0`, `STPBR` checked by `STPBRR`, `AT SW 00`. A generic ELM327 keeps ADR-0066's rule by length: 7 data bytes carry a `23` dump and a key, never a `36` block, at no rate above 10400. A flash on the STN stays refused until a bench spike shows a 255-byte request over Bluetooth, the rate after `10 85` and a block's time, since no public tool flashes through one. `judge_link` admits a `kwp2000` write on `kline://`, on the simulated module's link and on an STN so proven, a request's fit sized by protocol. J2534's K-line stays out (ADR-0025: its init ioctls have no wire form).
- **Journal, recovery and the model.** The journal's format stands; its reply ID is the module's address and it adds the protocol. A recovery replays the whole entry (the wait, the init, the session and rate, the key, then each journaled sector erased and written), and the held end's words stand (keep the ignition on, recover now): NefMoto and nisprog say the same after a failed write. `FlashSequence.tla` takes the protocol as a constant: under `kwp2000` the module has a cursor and no counter, each side has a rate, and a routine's result may be polled. `NoProtectedWrite`, `WireInMap` and `WrittenIsWhole` hold for both. New: `CursorKnown` (when a `36` goes out, the bytes core holds acknowledged are the module's cursor; mutant resend-after-timeout) and `RateAgreed` (no floor-moving request while the rates differ; mutant switch-before-answer). `FlashRecovery.tla` is unchanged.
- **Before a car,** in order: the simulated K-line module (ADR-0046: KWP framing, both inits, the rate switch, a polled erase, a bootloader that keeps its flash status) with every interrupted flash recovered in CI (before the erase, mid-write, at the check, a lost `76`); then a Bosch ME7 on a bench supply: dumps that agree, an aborted dump, NefMoto's own flash recorded by a second K-line listener and Havne's plan matched to it request for request, then Havne's interrupted flashes recovered over the diagnostic socket; then a car, its own dump written back first. ME7 because NefMoto's source and docs are the fullest open reference to match, it takes both inits and the rate byte, and its boot mode is a documented bench way back.
- **Out of this scope:** authentication by routine (BMW's `31 07` and `31 08`, which the conversation ceiling forbids), an erase done by `34` (Siemens SIMK), a maker's SIDs through a RAM kernel (Nissan), a rate for each service (Subaru), a clear at the close.

**Why:** The plan declares every shape a maker bends and core holds what ADR-0066 gives it (the wire, the ceiling, the keep-alive, the moment of the rate change, the map), so a second protocol adds lists and a decode, not a second set of gates. Refused: widening the UDS lists; a `36` resent after a timeout; rate or session keys in the URI (nobody's word); an adapter's keep-alive beside core's; a flash on a generic ELM327; shapes inferred from a SID.

**Sources:** NefMoto (<https://github.com/NefMoto/NefMotoOpenSource>: `Communication/KWP2000*.cs`, `docs/KWP2000.md`, `docs/user-guide/`); GKFlasher (<https://github.com/Dante383/GKFlasher>: `flasher/ecu.py`, `flasher/memory.py`); nisprog and npkern (<https://github.com/fenugrec/nisprog>, <https://github.com/fenugrec/npkern>); freediag (<https://github.com/fenugrec/freediag>: `scantool/diag_l0_dumb.c`, `diag_l2_iso14230.c`); the OBDLink reference manual (<https://www.obdlink.com/frpm>); the ELM327 data sheet (<https://www.elmelectronics.com/wp-content/uploads/2016/07/ELM327DS.pdf>); the Alientech KESS manual (<https://manualzilla.com/doc/5652746/user-manual>); SAE J2534-1.

**Assumptions:** a module answers `50 85` before it changes rate; one left without requests is back at its init rate within P3max; `7F 33 23` means the routine still runs.

**Note (2026-12-24), the K-line journal and recovery: designed, not built.** This amends the decision's "`FlashRecovery.tla` is unchanged"; every other line of it stands. ADR-0096 below amends this note's format and key (its 2026-12-25 note lists each line) and adds a helper plan's step to the recovery entry (its helper note); its busy end below stands for every run from a journal. **The journal.** Record, states, floor and posts are UDS's; the format stays 1. The head adds `protocol` (`"kwp2000"`; absent reads as `"uds"`, so every older journal still reads), `rx` as the tagged address `0x40000000 | address` (bit 30 lies outside every 29-bit CAN ID, so address `0x10` never shares a file name with reply ID `0x010`), `init` (`"fast"`, `"5baud:<addr>"` or `"held"`, the one that answered), `keybytes` and the agreed `rate`. A mark adds `erase_final` (sectors whose erase got its final `71`, or `73` to a `33` poll) and `last` (the floor-moving request that ended a held run: SID, sector, NRC, `timeout` or `echo`). Only `protocol` and `rx` bind; the rest picks the words and the init order. No cursor is journaled: a recovery never resumes inside a sector. The C ABI's journal info shows the address and its protocol through an appended field, never the tag. **Recovery differs from UDS** in its entry: wait out P3max, then the plan's primary init once, then its held init once if the plan states one (never an init it doesn't state, and only to its address); then one `10 85` with the rate, `27`, and an erase before every `34`, each sector rewritten from its first byte. No floor-moving request is resent: past the floor a timeout, an NRC, `21`, an echo mismatch or an erase poll's give-up ceiling ends RECOVERY_NEEDED. `83 01` goes before any leave; the close re-inits after the `11 01` before its `3E` polls and sends no clear. **A module still busy after a stopped erase.** A recovery whose init, `10 85` or `27` is answered `7F xx 21` or `23` ends before its floor: it sends no `33` (core polls only its own run's pending erase), the journal stays `writing`, the module stays held, and the words ask for an ignition cycle, then a recovery again. **Every ADR-0066 and ADR-0072 gate stands:** the VIN rules for finding a journal (the unread-VIN path is the common case on these links), the map checked at the start, `WireInMap` through the KWP decode, the boot ranges, the floor, cancel only before the first erase offer, identity by the map's `1A` identifier, ADR-0081's label entry and ADR-0085. Added: a recovery, a flash over the part-written module and a file flash over it are refused before any request unless the plan's protocol and address equal the journal's. **The model.** A new `KwpLink.tla` holds operators only (cursor, rate, init, P3max idle, erase poll); `FlashSequence.tla` EXTENDS it with `CONSTANT Protocol`, and the `uds` configs keep their state space. `FlashRecovery.tla` takes `Protocols` and `Busy` constants (`{"uds"}` and FALSE give today's model) and an `IgnitionCycle` action. Every invariant holds on both protocols except the counter, burst and wake ones (replaced by `CursorKnown`, an answered init, or not applicable) and `ClearAfterKeyOff` (becomes `NoClearKwp`). New: `CursorKnown`, `RateAgreed` (the init included), `OpenAfterFinalErase`, `PollOwnErase`, `TimingBackBeforeLeave` and `ProtocolHeld`; `NeverLockedOut` and `RecoveryCompletes` hold with `Busy`. Each new property is first broken by its mutant, and every `uds` mutant still fails. **The runner's hooks** a recovery reads: the run's dialect (resend is its property, never a plan key), the link state (init used, key bytes, each side's rate, timing lowered, last traffic), the gate's cursor and erase state, the entry as data a recovery starts cold, and the journal posts above. The busy end, the poll give-up and an echo mismatch are causes in words; no end constant is added.

**Note (2026-12-25), the journal is format 2 and a K-line module's key is tagged (ADR-0096, designed, not built):** this amends five lines, two of the 2026-12-24 note ("the format stays 1", "absent reads as `uds`") and three of ADR-0078's decision ("keyed by the address itself" in its lift, "The journal's format stands" and "its reply ID is the module's address" in its journal), and every other line of both stands. A `kwp2000` journal is format 2; "The journal's format stands", "the format stays 1" and "absent reads as `uds`" hold for a UDS journal alone, which stays format 1 byte for byte. "Keyed by the address itself" and the journal's "reply ID is the module's address" are keyed by `0x40000000 | address`, the `rx` above. **A write is journaled before it starts, and a recovery reads only what it can read.** The journal is written `writing` before the first erase, so a power loss between that write and the first block leaves a journal the next session finds, and its recovery rewrites each sector from its first byte, as the note says. A recovery, a flash over the part-written module and a file flash over it run only from a journal the core reads whole: format 2 with a `protocol` it knows and a tagged `rx` equal to the module's key, and the plan's protocol and address equal to the journal's. Any other journal refuses `IN_USE` and the module stays held: format 2 read by a core that doesn't know 2 (every shipped core), a format 1 journal that states `kwp2000` or a tagged `rx`, a `protocol` it doesn't know, a journal that doesn't parse, or one whose key is not the module's. A format 1 journal read by format-2 code reads as UDS (no `protocol`, or `uds`) and recovers as the CAN path does. A module whose key can't be made (no address stated, or an answer from any address but the plan's) ends the run before anything is erased and writes no journal. Two modules on one K-line bus have two keys and so two journals: a run sends only to its own address, never reads the other's journal as its own, and leaves the other module held as it was.

## ADR-0096: The K-line dialect in the plan runner, one key for a K-line module, and journal format 2

**Status:** Accepted as a design; nothing of it is built. Built, it amends ADR-0078 ("the journal's format stands", and its 2026-12-24 note's "the format stays 1" and "absent reads as `uds`"), ADR-0077 (a format 4 `target` and the plan keys below), ADR-0088's frame record and `ecuio_frame_t.arbitration_id` (an ID past 29 bits). Every gate of ADR-0066, ADR-0072 and ADR-0078 stands, and so does every other line of that note. ADR-0078's 2026-12-24 and 2026-12-25 notes, ADR-0077's status and ADR-0088's status point here, and their amended lines read with this one: ADR-0078's replies "keyed by the address itself" and the journal's "reply ID is the module's address" are keyed by `0x40000000 | address`; "The journal's format stands" and the note's "the format stays 1" hold for a UDS journal, and a `kwp2000` journal is format 2; the note's "absent reads as `uds`" holds in format 1 alone.

**Context:** ADR-0078 says what a `kwp2000` plan may send and its note designs the journal and the recovery, but not how the runner speaks each step, and three things are left that a later release could not change without a new format number. A frame's ID, a dump's `module.rx`, an `rx_id`, a `calibration.ecu`, a format 4 `target` and a signal file's `ecu.rx` each mean a CAN reply ID, so a K-line address `0x10` would read as CAN ID `0x010` and each format would pick its own key. And every shipped core reads a journal by `find`, skipping keys it doesn't know, so a format 1 journal with `protocol` added reads there as a UDS journal of a module it could then recover in UDS.

**Decision:**

- **The runner's dialect.** The runner stays one: a plan's steps (session, unlock, erase, download, check, leave) are its own, and the dialect, picked once at the start from the bound plugin's `protocol` and never by a plan key, gives each step its request, its answer's decode, its waits and its ends. A `kwp2000` flash runs in this order: the plan's init, made by the transport and judged by core (the key bytes set a frame's size, an answer from any source but the plan's address ends the run); the map's `1A` identifier, IDENTITY_UNMATCHED before anything else; `10 85` with the plan's rate byte, the switch only after `50 85` at the old rate, and ADR-0078's one try at the new rate where that answer is lost; `83 03` where the plan lowers P3min and P4min; core's word, then `27` (odd seed, the guest's key, a zero seed taken as open); the journal written `writing`; then for each sector in the plan's order its erase, its `33` polls where the map says, one `34` for that sector alone, core's own slices of the image as `36`, and `37` only once the bytes acknowledged equal the `34`'s size; the declared check, which always runs (ADR-0085's module routine carrying the image's sum, or a helper CRC core judges), then the read-back by `23` only where the plan names one, in addition to the check and never in its place; `83 01`; the plan's leave; the close. Core holds P3min before a request and P4min between its bytes, waits P2max for an answer, and sends its `3E` only while nothing is asked. A `78` restarts the wait on any request, to a ceiling of time for each step that core caps; passing it is a timeout. Before the floor a `21` is asked again after P3min, a small fixed count, and a timeout or an NRC ends the run with nothing erased. A run from a journal (a recovery, a flash over the part-written module, a file flash over it) asks none of its init, `10 85`, `27` or helper requests again: a `7F xx 21` or `23` to one ends it with the 2026-12-24 note's busy end (no `33`, the journal stays `writing`, the module stays held, the words ask for an ignition cycle, then a recovery again). One timeout is ADR-0078's to judge first: a lost `50 85` is tried once at the new rate with `3E` and never replayed at the old, an answer there is the switch made, and silence there ends the run, the module back at its init rate within P3max. Past the floor ADR-0078's rule is the dialect's: each of `31`, `34`, `36` and `37` goes out once, and any end but its positive answer is RECOVERY_NEEDED. A `33` moves nothing, so a lost answer to one is asked again inside the erase's give-up ceiling; `7F 33 23` or `21` polls on, and any other NRC ends as the erase's own would. Format 4 gains the keys this takes, all additive and under the fingerprint: an ECU's `address`; a plan's init, held init, rate byte and rate, lowered timing, whether `74` counts the SID, and its leave; a map's `erase_record`, `tail` and poll. A strict loader refuses each one it doesn't know.
- **Each write behind the map.** Every request of a `kwp2000` run passes ADR-0072's gate through the KWP decode before it reaches the transport, and a request the decode can't read is refused. A `31` is one of the bound map's erase ids naming exactly one whole sector the plan chose, inside a `flash` range and outside every `boot` one, or the plan's declared check; no other routine id goes out, since a maker's routine can erase what its id doesn't say. A `34` names one sector's bytes end to end, that sector's erase final in this run and nothing written to it since. A `36` carries no address, so the gate holds the cursor: the `34`'s start plus the bytes acknowledged. It is refused with no `34` open, or longer than the `74` allows or than the bytes left, and its data is never a plan's. With each `36` sent once and each `34` one sector wide, the module's cursor never leaves the sector the map named, whatever was lost on the wire. A `23` reads inside the map's ranges, as a dump's does. A refusal here stops the run before the frame goes out, as ADR-0072's mismatch does.
- **One key for a K-line module.** `0x40000000 | address` is the module everywhere a CAN reply ID stands: a frame's ID, the `id` of `frames.csv` and of `havne-cli`'s `frame` line, a dump's `module.rx`, every `rx_id`, a `calibration.ecu`, a format 4 `target`, a signal file's `ecu.rx` as core reads it, and the journal's name. Bit 30 lies outside every CAN ID, so a reader that bounds an ID at `0x1FFFFFFF` refuses one it doesn't know. A frame from the module carries the key; a frame to it carries the key with bit 8 set (`0x40000100 | address`), as a CAN module's request ID differs from its reply ID, and that is its `tx` wherever a format holds one. Bits 9 to 29 are zero and bit 31 is unassigned: a reader refuses an ID that sets either. The tester's address is not kept (ADR-0078's is `F1`), and a frame's data is the payload without the header and the checksum. `ECUIO_FRAME_FLAG_KLINE` (`0x00000800`) is reserved for these frames and set on each; a recording whose flag and tag disagree is refused. ADR-0069's functional frames keep their mapped CAN form: they come from a session with no bound plugin, and one module never has both keys in a session. A manifest and a signal file state `address`, one byte, on a `kwp2000` ECU and never `rx` or `tx`; core makes the key, records hold it, and what a person reads is the address and the protocol. The public header gives the two forms as macros so no caller builds the tag by hand.
- **A K-line key never leaves core as a CAN ID.** Every exporter and scrubber reads `ECUIO_FRAME_FLAG_KLINE` before it reads a frame's ID or payload. A flagged frame is dropped, the export saying how many, or written in a form that is K-line's own; it is never masked to 11 or 29 bits, since `0x40000010` masked is CAN ID `0x010` and bit 30 is SocketCAN's RTR bit. This binds the pcapng and candump writers' SocketCAN record, every other frame export, the ISO-TP and text reassembly an export or a scrub runs by ID (a K-line payload has no PCI byte and is never read as one), and each writer added later; one with no K-line form drops. ADR-0066's capture rule holds on a K-line payload too: the bytes after a `27`'s sub-function are zeroed under `ECUIO_FRAME_FLAG_ACCESS_CUT` in the recorder, the wire log and the surrogate's log, the payload's first byte being the SID since the header is not kept, so the guest's key reaches no `frames.csv`.
- **The journal is format 2.** A `kwp2000` journal writes `havne_journal: 2`; a UDS journal stays format 1, byte for byte. Every shipped core takes any number but 1 as a journal it doesn't read ("the module may be mid-flash"): it holds the module, recovers nothing and removes nothing, so no core that lacks the dialect sends a UDS request over a K-line journal. The reader that knows 2 is strict both ways: format 2 must state a `protocol` it knows and a tagged `rx`, format 1 states no `protocol` or `uds` and no tagged `rx`, and anything else is unread, so a format 1 journal that states `uds` still reads as the CAN path's and one that states `kwp2000` or a tagged `rx` holds the module. A journal is written `writing` before the first erase, so a power loss before the first block leaves one the next session reads; a module whose key can't be made ends the run before an erase and writes none; two modules on one bus have two keys and two journals, and a run reads and sends only its own. This amends the note in two places: its format, and "absent reads as `uds`", which now holds in format 1 alone. A later protocol takes format 2 with its own `protocol` word, refused by a core that doesn't know the word. Refused: a new `state` word or a `protocol` an older core must honor (it skips keys); the tagged file name alone (it keeps a core from finding the file under a CAN module, and nothing from reading one it lists).
- **The model.** No spec changes with this design; these go in with the build, each first broken by its mutant. `FlashSequence.tla` under `kwp2000`: `RoutineNamed` (a `31` on the wire is a map erase id naming one whole chosen sector, or the declared check, or, only before the first erase, the map's declared helper start routine; mutants `plan-routine-unlisted`, and `helper-after-erase` for a helper `34`, `36` or `31` after the first erase) and `CursorInOpen` (when a `36` goes out the module's cursor lies inside the open `34`'s sector, except the helper-RAM `34`'s, which is no sector's and moves no flash cursor, and `OpenAfterFinalErase` counts it as no sector's final erase; mutant `download-spans-sectors`), beside the note's `CursorKnown` and `OpenAfterFinalErase`. `FlashRecovery.tla`: `UnknownFormatHeld` (a core takes no step on a module whose journal's format or protocol it doesn't know: no recovery, no flash over it, no removal; mutant `kwp-journal-format-1`), with a `Knows` constant beside the note's `Protocols`.

**Why:** A K-line module has no block counter and no address in a `36`, so the only proof a write stays in the map is a sector-wide `34`, a cursor core alone moves and a block never sent twice; the gate holds those, and a plan states shapes, never destinations. One key settled before the formats freeze costs one bit; a key for each format would need a new number in each. The format number is the one refusal every shipped core already has. Refused: a second runner (two sets of gates to keep alike); a `34` wider than a sector (a lost answer could leave the cursor in a sector not yet erased); `0x80000000 | target << 8 | source` (the journal's tag is the key, and two tags would split it); the same ID both ways told apart by `ECUIO_FRAME_FLAG_TX_ECHO` (a listener's capture of another tool has no echo). Assumed: a module takes no more bytes than its `34` named, a bootloader's `1A` answer is its own, and a map's `tail` is trusted and opaque, as ADR-0072's erase id is: the gate checks the range a `31` names, and that the routine erases no more than that range is the map author's word, shown by a bench run. **Note (2026-12-25), a helper download to RAM:** a `kwp2000` flash may download a helper to the module's RAM, the one amendment of the gate above that the owner allowed. It excepts two lines of the gate, "a `31` is one of the bound map's erase ids ... or the plan's declared check" and "a `34` names one sector's bytes end to end ... its data is never a plan's", for three requests and no others: (1) a `34` only to a RAM range the map declares as helper RAM, outside every `flash` and `boot` range and every sector, with its `36` data the plugin's helper bytes, held to the SHA-256 the plan states (core sends no byte the plan did not fix, and a mismatch refuses the run before any request); (2) one `31` that starts the helper, only the start routine the map declares for it, under every helper gate of ADR-0072, since it runs the plugin's code where the map cannot bound it (ADR-0072's 2026-12-15 note): its id is none of the map's erase ids and not the plan's check, refused at load; it goes out only while the gate holds a whole helper download, its `37` let out with every byte acknowledged and answered `77`; a `10`, an `11`, a new `34` or the run's session entry voids that download, so a start after one is refused; (3) all of this before the run's first erase, journaled with the run's other fields, so a helper `34`, `36`, `37` or start after that erase is refused, as ADR-0072's 2026-12-14 note withholds them past the floor. A helper CRC the plan declares as its check is no helper request: it is ADR-0085's check, sent once after the last sector, and downloads or starts nothing. **An interrupted helper flash recovers by loading the helper again.** The helper never survives a restart, so a recovery of a helper plan's journal, and a flash or file flash over that module, runs the 2026-12-24 note's entry with the helper's step where ADR-0072's 2026-12-14 note puts it: after `27` and before that run's first erase, the plan's helper is downloaded again to its RAM range, held to the SHA-256 the plan states, and started under every gate above; then each journaled sector is erased and written from its first byte. The journal names the plan, so the helper is the one that began the run (a flash over the module with another plan, per ADR-0066's 2026-12-18 note, brings that plan's helper under the same gates). A helper step that fails or is refused in a recovery is before that run's floor: nothing is erased, the journal stays `writing`, the module stays held, and the words name the step and offer the recovery again (a `21` or `23` takes the busy end, an ignition cycle first), never a dead end. `FlashRecovery.tla` keeps its helper step before each run's erase under `kwp2000`, and mutant `recovery-skips-helper` fails there as it does under `uds`. Every other line of the gate stands unchanged: no flash byte leaves a sector-wide `34`, core alone moves the cursor, no block is sent twice, a `36` is refused with no `34` open or past the bytes left, and a request the decode can't read is refused. The helper's `34` is no sector's, so it is no sector's erase, final or cursor, and a flash sector's `34` still needs its own erase. Every gate of ADR-0066, ADR-0072 and ADR-0078 stands, the journal of format 2 stays strict (an unreadable journal holds the module and refuses `IN_USE`), and nothing in the key or the recovery above gets weaker. The helper's CRC may serve as the plan's declared check only where the plan declares it so; a plan that does not declare it keeps ADR-0085's module routine as the check.

**Note (2026-12-29), what a capture cuts from a K-line frame:** on a frame flagged `ECUIO_FRAME_FLAG_KLINE`, a `36`, a `76` and a `63` keep the service byte alone and the rest is cut under `ECUIO_FRAME_FLAG_ACCESS_CUT`, as the capture rule above cuts a `27`'s. A KWP `36` and `76` have no block counter, so the second byte the shared cut keeps on UDS (`core/src/access_cut.h`, `ecuio_capture_kept`) is firmware on K-line and is never kept. This binds the recorder, the wire log and the surrogate's log with the K-line build; nothing sends a K-line `36` before it.

**Note (2026-12-29), a K-line module in a dump copy:** a copy of a K-line module is `havne_dump: 2`, stating its `protocol`, an identifier's `service` (KWP's one-byte `1A` option beside UDS's two-byte `did`) and KWP's session values; a UDS copy stays format 1, byte for byte. This is the journal's rule above applied to the copy: every shipped core refuses a format it doesn't know as "made by a later Havne", where a format 1 copy with K-line keys would be refused in the wrong words.
