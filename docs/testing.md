# Testing

What is tested, how, and what isn't. The table below has a row for each area of the product and a column for each verification tier; the sections after it say what each tier is, list the suites and keep the coverage. The tests are the rows of what is verified, and the performance measurements in [performance.md](performance.md). For build and run commands, see [development.md](development.md#running-tests); for the current test count, [README.md](../README.md).

## Areas against tiers

A mark means the tier runs for that area: `yes` (a few words say where, if it is not everywhere), `-` (the tier could reach the area and doesn't), and `n/a` (the tier doesn't apply by its definition). The tiers are defined in [Verification tiers](#verification-tiers).

| Area | Unit | Bridge | QML | HARNESS | Cross-arch | Fuzzing | Simulator smoke | Manual smoke | BENCH | Vehicle | Details |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Core, the C ABI and the sanitizers | yes | n/a | n/a | n/a | n/a | yes | n/a | n/a | n/a | n/a | [Suites](#suites), [What is verified](#what-is-verified) |
| Mock and replay | yes | yes | yes | n/a | n/a | yes (replay reader) | n/a | yes (`mock://demo`) | n/a | n/a | [What is verified](#what-is-verified) |
| ELM327 | yes (protocol) | yes | yes (URI and Bluetooth picker cases) | yes (every desktop platform) | n/a | yes | n/a | yes (serial-port picker) | yes (VX in ELM mode) | yes (MX+, VX; one car) | [Suites](#suites), [Gaps](#gaps) |
| SocketCAN | yes (no bus) | yes | yes (Settings) | vcan (Linux CI) | n/a | yes | n/a | n/a | yes (desk bus) | yes (listening, one car) | [Suites](#suites), [Gaps](#gaps) |
| J2534 and the surrogate | - | - | yes (Windows, link states) | yes (Windows, x64) | yes (CI and the dev machine) | yes (the pipe's replies) | n/a | yes (link-health recipe) | yes (VX, x86 DLL) | yes (VX, one car) | [Manual smoke](#manual-smoke-link-health-ui), [Gaps](#gaps) |
| Decoding, signal files and plugins | yes | yes | yes | n/a | n/a | yes | n/a | - | - (the bench sessions had no bus) | yes (one car) | [What is verified](#what-is-verified) |
| Request engine and diagnostics (probe, identification, trouble codes, clearing, extended session) | yes | yes | yes (diagnostics page) | yes (the fakes' ECU) | n/a | yes (engine, ISO-TP, replies) | n/a | - | yes | yes (one ECU, or two, per feature) | [Gaps](#gaps) |
| Plugins' operations: a module's memory copied (the file, the plan, the run and its envelope) | yes | - | - | yes (the fakes' ECU; vcan on Linux) | yes (dev machine) | yes (the file, the run's machine) | n/a | - | - | - | The plugin and request-engine suites |
| Recording, exports and imports | yes | yes | yes | n/a | n/a | yes (rows, folders, candump) | n/a | - | yes (recorded on the sessions) | yes (log over ELM327 only) | [What is verified](#what-is-verified) |
| Viewer | yes | yes | yes | n/a | n/a | - | n/a | - | n/a | n/a | [What is verified](#what-is-verified) |
| Live and Dashboard | yes (layout file corpus) | yes | yes | n/a | n/a | - | yes (screenshots) | yes (gauges, strip chart) | n/a | n/a | [Gaps](#gaps) |
| Conditions and alerts | yes | yes | yes | yes (Windows, fake DLL) | n/a | yes (condition files) | n/a | - | - | - | [What is verified](#what-is-verified) |
| `havne-cli` | yes | n/a | n/a | n/a | n/a | - | n/a | n/a | yes (desk-bus sessions) | yes (the sessions ran it) | [Suites](#suites) |
| Python bindings and the wheel | yes (pytest through ctest) | n/a | n/a | n/a | yes (the x86 shared core's exports) | - | n/a | n/a | n/a | n/a | [Suites](#suites), [Gaps](#gaps) |
| Windows, Linux and macOS builds and the release zip | yes | yes | yes | yes | yes (Windows) | n/a | n/a | yes | n/a | n/a | [Coverage](#coverage), [Gaps](#gaps) |
| Android and iOS | - (cross builds set `BUILD_TESTING=OFF`) | - | yes (at a phone's sizes, on the desktop) | n/a | n/a | n/a | yes (iOS, on request) | - | n/a | yes (Android phone, by hand, one car) | [Gaps](#gaps) |

## Gaps

What isn't verified, and why it stays that way. Each line is the gap and the reason. The evidence and dates are in [Gaps in detail](#gaps-in-detail).

**Hardware and vehicles**
- Real hardware has met the adapters on hand and one car: no other vendor's J2534 driver, no second car, no 29-bit addressing, no BLE adapter. They aren't on hand.
- The x64 surrogate has run only against the x64 fake: the one J2534 adapter on hand ships an x86 DLL.
- Each diagnostic feature has met one ECU, or two in one session: identification, trouble codes (none stored), clearing (none stored), the probe, `uds-generic` (default session), the extended session, listening beside another tester (Known Issue #41). The car is one.
- "Response pending" and other refusal codes are tested against the fakes only: the car never sent them.
- A plugin hasn't met a car, and the analysis log has run on a car over ELM327 only, not J2534 or SocketCAN.
- Another vendor's J2534 read and write statuses, and a hard read failure mid-session with the adapter still enumerated, haven't been seen: only the VX is on hand.

**What CI can't run**
- The mobile apps have no automated run on a device or emulator (Known Issue #2): cross builds skip tests; the Android app is checked by its run sheet, the iOS app by the Simulator smoke, which nothing taps through.
- Android's document picker, and a provider that fails only after it holds the whole document, run only on a phone.
- A sleep in session time has run on Android only: no CI runner or WSL VM can sleep.
- The Win32 serial port has no automated test: Windows has no built-in virtual COM pair, so it is checked at BENCH and on the vehicle.
- CI never launches the desktop app, and the QML tests read properties, not pixels: drawing, gauges, layout at each width, focus rings and the GPU backends are manual smoke only.
- The release zip has run on a PC without Visual Studio only on mock data; no adapter has been connected on such a PC.
- ThreadSanitizer, the Python notebook example and Discovery's registry read (it needs elevation) run by hand or not at all: no CI job carries them.

**Test seams and code**
- The surrogate pipe's protections are tested on the pipe alone: nothing connects as another user or looks for a handle leaked to the child.
- A requesting SocketCAN socket's reopen after a link loss is run by no case: taking vcan0 down needs root, which CI's sudo step gives to one named case only.
- A clear's second ask when one module's report moved and the others' didn't (the moved one left out, the rest asked again) has no case: no fake moves one ECU's report alone.
- `info.module_budget` stays the attach's after a J2534 refusal lowers the live budget.
- An armed recording's writer passes module records by, and a window's header names no module state (only the full header does).
- The no-allocation case for workers has no step with a pick change: `ecuio_publish_modules` uses stack arrays only.
- The fake is simpler than J2534: its default read model, no segmented replies, no filter gating.
- The scrub can't see a VIN sent raw in frames that aren't ISO-TP, and can refuse a folder copy whose marker label looks like a VIN.
- The Python declarations' signedness isn't checked: the generated types are held to the headers' sizes and offsets only.
- Warnings fail a build only where `HAVNE_WARNINGS_AS_ERRORS` is set (CI's GCC and Clang jobs): MSVC's never do, and a runner's newer compiler can fail a commit that passed.

## Verification tiers

| Tier | Meaning | Where it runs |
|---|---|---|
| **Unit** | Core, signal and ABI logic with no I/O | CI on all three desktop platforms |
| **Bridge** | Qt bridge and models, headless (`Qt6::Core` only) against the real 50 ms mock worker | CI on Windows, macOS and Linux, and locally |
| **QML** | The app's QML module against a real bridge (Qt Quick Test, `test_qml`), offscreen on the software renderer. Pages are built and bound as in the app, and checked through their properties (color, text, visibility), not their pixels | CI on Windows, macOS and Linux, and locally. The link states past ok need the fake vendor DLL, so they run on Windows only |
| **HARNESS** | The J2534 stack end to end against the in-tree fake vendor DLL; the ELM327 transport against the in-tree fake ELM327, behind its port opener, a loopback socket, an app stream and (Linux, macOS) a pseudo-terminal | J2534: CI on Windows (same-arch, all x64). ELM327: CI on every desktop platform |
| **Cross-arch** | HARNESS with an x64 test process driving an x86 surrogate and an x86 fake | CI's `win-cross` job on Windows, and the dev machine; needs environment variables ([development.md](development.md#running-tests)) |
| **Fuzzing** | libFuzzer harnesses, one for each parser of input from outside and one stateful harness (a requesting session's engine and ISO-TP against an ECU on a simulated bus), all run under ASan (and UBSan with Clang) and checking their contracts on every input. Not ctest cases: a time-bounded fuzzer would make a green suite stop meaning green. [fuzz/README.md](../fuzz/README.md) lists each harness and what it checks | CI `fuzz` job (Linux, Clang), 60 s per harness (the JSON, signal-file, plugin and OBDb harnesses started from the seeds `fuzz/seeds.py` builds from the committed fixtures), crashing inputs uploaded; locally with MSVC's libFuzzer in a tree of its own |
| **Simulator smoke** | The iOS app installs and launches on the iOS Simulator, QML loads, and the app is still running 45 s later. Nothing drives the UI. A pass doesn't prove the app drew anything, so look at the screenshots. | CI on request: a manual run with `ios_smoke` ticked (`smoke_only` instead skips the other platform jobs), or `[ios-smoke]` in the commit message (`ios-simulator-smoke`, Intel macOS runner) |
| **Manual smoke** | Running the app: layout, Dashboard gauges, LiveView, strip chart, Settings picker against the live registry and the machine's serial ports | Dev machine |
| **BENCH** | A real vendor DLL and adapter, no vehicle | Sessions on the laptop, the first complete on 2026-10-16 with a quiet bus; the sheets and what each confirmed are in [bench.md](bench.md) |
| **Vehicle** | A live vehicle session | Sessions on one car, its engine ECU on `0x7E8`, from 2026-10-22; the sheets are in [bench.md](bench.md), and the run sheets are [bench.md](bench.md) and [bench.md](bench.md) |

The smoke tiers earn their place: they have caught bugs no C++ test
could see. A strip-chart indexing bug lived in QML paint code, and the
iOS Simulator's narrow window showed an off-center status card and a
tab bar that named the Settings page "Setup".

`scripts/verify.sh --changed` picks the steps from the paths a branch
changes, and `--suite` runs named suites, to shorten the edit-and-check
loop. Neither counts as verification: the table in
`scripts/verify_scope.py` is conservative, but only the plain
`scripts/verify.sh` runs every tier the change could reach.
`VerifyScopeTest.SelfTest` pins that table. `scripts/docs_only.py`'s
shorter list, which decides that CI runs no tests for a change
([ci.md](ci.md)), has its own `DocsOnlyTest.SelfTest`, which also holds
it inside that table.

## Suites

`ctest -N` lists every case, and each test file names its suite and what it needs. The current total is in [README.md](../README.md).

## Coverage

The README's badge is line coverage measured by OpenCppCoverage over the
whole ctest suite, in CI's `win-coverage` job (three legs, on pushes to
`main` and on manual runs, never pull requests), published
to [Codecov](https://codecov.io/gh/erickramer42/havne) with a per-file
view once all three legs have uploaded. A `main` commit under 90%, or more than 1 point below the commit before, gets a failed Codecov status ([ci.md](ci.md)). `scripts/coverage.sh` runs the same measurement locally
([development.md](development.md#running-tests)).

- **Counted:** the native code in `core/`, `surrogate/` (the x64 child,
  which the surrogate cases spawn) and `app/` (the bridge and the
  recorder). A line counts as covered when any test binary ran it.
- **Not counted:** QML and its JavaScript, which `test_qml` exercises
  but OpenCppCoverage can't see; `app/main.cpp`, which no test links;
  the x86 surrogate, which only the cross-arch run (`win-cross`, no
  coverage tool) loads; and the tests and fake DLLs themselves. There's no
  branch coverage. Two cases are left out of the coverage run (the
  reason is in `scripts/coverage.sh`): they fail under the tool on CI's
  runners and pass natively.
- **What it doesn't show:** a covered line ran, nothing more. The
  real-hardware and vehicle [gaps](#gaps) are outside what any coverage
  number measures. Most uncovered lines are failure branches the fake
  can't provoke: pipe I/O timeouts, a child's startup exit codes, a
  thread that fails to start.

## Performance

The cost per frame by profile size, the load test, a recording's cost, opening and drawing one, reply timing and the connect cost are measurements, not tiers: they are in [performance.md](performance.md).

## What is verified

What each area pins; the tests are the rows:

**Core, the C ABI and the sanitizers.**
Core builds with no Qt (the Ubuntu job's core-only configure, and a configure-time link check) and
runs clean under ASan, UBSan and LeakSanitizer; every public header is valid strict C. Pinned:
callback registration and threads, no allocation per frame in a worker, a frame's decoded batch, the
session's lifecycle and clock, and the bridge's marshaling to the GUI thread (coalescing at 10 Hz,
history, the in-flight cap, the logs, link-state mapping).

**Mock and replay.** The mock's drive cycle, timing and
plausible values, and what the demo sends and says it never sends, are pinned, as is the replay
transport: each recorded row out with its ID, flags and timing, faults, a stretch, a torn last row,
what it refuses at create, a recording changed under it, and the round trip from a recorded mock
session.

**ELM327.** The wire (the datasheet's words, values and commands,
ISO-TP reassembly) is tested with no adapter; a session runs against the fake ELM327 behind the port
opener, a pseudo-terminal, a TCP listener and an app-fed stream. Pinned: requests and replies, link
health, connect refusals, passive listening, the wire log and serial-port discovery.

**SocketCAN.** The transport with no bus (interface names,
filters, netlink and kernel frames, timestamps, the listen-only judgment, ISO-TP) and, on `vcan0`, a
session hearing the bus as it is, an interface going down, requests through core's ISO-TP and the
kernel's, and the simulated car played onto the bus. CAN FD's ESI flag is kept.

**J2534 and the surrogate.** Discovery, the loader,
teardown order, a whole session through the fake DLL, `?baud=`, `?flags=` and 29-bit channels, and
the surrogate's spawn, handshake, relay, routing by architecture, late and skewed replies, refusals
and logs. The link-health states and their banners are pinned on every surface, and the cross-arch
round trip runs on the dev machine. Real-adapter runs are BENCH rows.

**Decoding, signal files and plugins.**
Signal decode and the validator, text and enumerated kinds, computed signals, mux keys, display
strings, precision and units, the profile registry, the `obd2` set and its Service 01 table, signal
files and their schemas, the OBDb import, plugins and the one store, and finding a signal among
many. Decoder and parser fuzzing covers arbitrary defs and payloads.

**Request engine and diagnostics.** The
engine with time passed in and through the workers: rate classes, pacing, several PIDs per request,
`?poll=`, the probe, the DID scan, `uds-generic`, the extended session, reply timing, two ECUs in
one session, identification, trouble codes and their titles, inspection readiness, the simulated ECU
and clearing, with their log lines and pages. The default pick is asked as a focus.

**Recording, exports and imports.** The
recorder, the reader and its frames, the frames check and a vehicle's baseline, the CSV, wide CSV
and folder exports with scrubbing, the health report, candump and CSV imports and a column map
guessed, cancels, and the Recordings page's list, rows and Import. A recording holds every value
core decodes, and Mark and a save through a provider are pinned.

**Viewer.** The viewer's model, its chart (raw rows by the rows a
frame draws, dashed second run, markers, findings, cursor, a label cut that keeps the number whole,
text that fits at 200 to 600 px), statistics and steps, stretches by their rules, Jump and the
Stretches panel, comparisons and two recordings lined up on their UTC starts, the frames table,
cancels, and Export.

**Live and Dashboard.** Live's list, strip chart, trace
styles, pause and the maximized chart; the Dashboard's layout file, gauges, colors, holds and joined
panel; the Activity page's log and Frames view; the drive view and Home; and the look (Theme,
palettes, the type, controls, buttons, zoom, accessibility). The QML tests fail on a binding error.
They read properties, not pixels.

**Conditions and alerts.** Conditions
([ADR-0063](adr/0063-conditions.md)): the loader's every refusal with its line, a focus keeping an
attached condition's signals asked, and a recording's lost condition events counted by the reader,
`view` and `info`, Python and the viewer.

**havne-cli.** The public-headers-only program (ADR-0031): its
lines, ring and exit codes (a usage error exits 2, a missed connect deadline 3, a stop from outside
0), `log`, `stream --record`, `view`, `info`, `signals check`, `plugins`, `diagnostics`, `vin`,
`clear` and `--pick ranked`, paths outside any one code page, and the golden-output comparator.

**Python bindings and the wheel.** The shared
core exports exactly what the public headers declare, in the x64 tree and the x86 one. The pull
queue, the `havne` package (its declarations are the headers', byte for byte), the wheel built and
installed in a fresh venv, the Done-when's script, exports, sizing and the health report, and the
offline lookups, field for field against `havne- cli`.

**Windows, Linux and macOS builds and the release
zip.** The full app builds
and ctest passes on Windows (MSVC 2022), macOS (AppleClang) and Linux (GCC), the last also on bare
metal. Pinned: the Linux AppImage, the core packages and their reproducibility, the SBOM, the
downloads' notices, a release's PDBs, the CLI beside `havne.exe`, and the v0.3.1 release zip as a
user gets it.

**Android and iOS.** The Android APK builds and packages,
and the release's APK is signed or refused. The phone's Bluetooth, background sessions, open dialogs
and small items are pinned as far as the desktop reaches, and every page is checked at a phone's
width and density. The iOS device build compiles, and the app launches on the Simulator and draws.

## Manual smoke: link-health UI

`QmlTest.linkhealth` runs the quiet, fault, requests and
disconnect-reset rows below on every surface, through the x64
surrogate. The recipe covers the rest: the x86 surrogate, the arbId
column, dimming, a slow teardown, and how it all looks. Recipe: run
the app from a shell so the session inherits the knobs at spawn (the
child snapshots the environment, so a knob changed in it mid-session
doesn't reach a running session):

| Goal | Environment | URI | Expected |
|---|---|---|---|
| Quiet banner | `ECUIO_FAKE_READ_STATUS=9` | `j2534://<fake.dll>?profile=raw&filter=0x7E8` | Amber "Vehicle not responding" after ~1.2 s; no frames, empty signal list (raw profile) |
| Fault banner | `ECUIO_FAKE_READ_STATUS=7` | same | Red "Adapter fault" banner with episode count; the knob holds for the session: the child took the environment at spawn |
| Requests banner | `ECUIO_FAKE_WRITE_STATUS=7` | `j2534://<fake.dll>` (bare: the `obd2` rotation keeps writing) | At the first failed write: amber "Requests failing: check the vehicle connection and ignition" on LiveView, "Requests failing" with an amber dot on Home and the Dashboard header, an amber Settings label, and "Link: requests failing (1 episode(s))" in the activity log. **Verified 2026-10-21** (x64 fake): every surface as listed; values stay "—" |
| Frames + arbId column | none | `j2534://<fake.dll>?profile=raw&filter=0x7E8&poll=0x0C` | Frames on LogPage (developer mode, its Frames view) with `0x7E8` in the ID column, DLC 4, payload `41 0C 1F 40` (2000 RPM canned); link ok, no banner. **Verified 2026-10-20** using the Win32-tree fake (`build-win32/tests/Release/fake_j2534.dll`). The session log confirmed it ran through the x86 surrogate, so this row also covers surrogate routing, the strip/stamp path and poll mode in the app. It doesn't exercise `?poll=` outranking a profile's rotation: `raw` has none. |
| Dimming baseline | none | `mock://demo` | Values stream at full opacity, steady ones (IAT) included, because every mock signal arrives every 50 ms. Only a signal that stops arriving dims, 3 s after its last sample. **Verified 2026-10-20:** nothing dims on mock. |
| Disconnect reset | after any of the above | Disconnect | Home dot and Settings label show plain disconnected, not the last session's fault/quiet |
| Slow teardown | `ECUIO_FAKE_DISCONNECT_DELAY_MS=6000` | `j2534://<fake.dll>`, then Disconnect | For the 6 s: "Disconnecting..." on the header pill, the Settings label and button, LiveView's status line and the header button; Connect and the presets disabled; `Disconnecting:` in the activity log. Then "No session", Connect enabled, `Disconnected:` in the log, and a reconnect works. **Verified 2026-10-21** with the x64 fake, and through the x86 surrogate (`-x86` fake, a 20000 ms stall): the session log marked the child unresponsive, `Disconnected:` followed about 6 s after `Disconnecting:`, and the window answered UI Automation throughout |

Every row has passed in the app: the quiet, fault, arbId, dimming and
disconnect rows on 2026-10-20, and the requests and slow-teardown rows
on 2026-10-21, with the quiet, fault and disconnect rows re-run against
the current Home, Settings and Dashboard header. On real hardware the
OBDX Pro VX has shown the fault state
(bench-sessions/2026-10-20.md) and the
requests and quiet states
(bench-sessions/2026-10-22.md).

## Conventions

- **The suite may not grow.** A topic branch merges into `main` only when it adds no test cases and no test lines over its merge base, or cuts as many as it adds (CI's `scope` job; a `test-growth` label on the pull request lets one grow). `scripts/test_size.py measure` prints the measure: cases by a scan of the sources (gtest's `TEST` macros, CMake's `add_test` calls and the functions that wrap them, one case per QML and Python test file, as ctest registers them), test lines (code under `tests/` and `python/tests/`, not its data, fixtures or goldens) and product lines (`core/`, `app/`, `cli/`, `surrogate/`, `python/`, without the generated `_ecuio.py` and the data tables); `--ctest <build>` adds the real count from a built tree's `ctest -N -C Release`, which lists only that platform's cases.
- **Exact counts against the deterministic fake.** It emits only what
  a test injected or what it echoes back, so a fabricated or dropped
  frame fails the test.
- **When you change shared plumbing, pin the contract you changed, at
  the point you changed it.** For example,
  `DefaultConnectUsesIso15765At500k` was added alongside the query
  parameters.

- Wait on a flag that says a value arrived, never on a field that already reads as the answer (a model's value role reads 0 before any value), because the wait ends at once and the test fails only under load.
- Assert why a failure happened, not only that it did, because an input rejected by an earlier layer (a malformed URI before the rule under test) passes for the wrong reason.
- Rerun a test's mutation when the code around it changes how a failure shows, and mutation-check every rate-dependent test (backpressure needs a slow reader), because a fast reader lets a dropping mutant pass.
- A fake models the documented or recorded behavior of every argument it accepts, or refuses the argument, because a fake built from a fix's premise or from the spec alone passes the fix and then fails on the device.
- Qt Quick Test runs a file's cases by name, not in written order, and a page made under the TestCase item is never visible, so each case sets up what it reads and builds its page in the test's window.
- Run a widened scrub or parser rule over every recording on hand before merging, because a rule that fails closed can still drop a user's data in a way no unit test shows.

## Gaps in detail

- **A plugin has not met a car, and the analysis log has run on a car
  over ELM327 only.** Plugins' data tier is checked against the
  simulated car; `havne-cli log` and the app's Start log have read the
  test car through the MX+ and the VX over ELM327, and not through J2534
  or SocketCAN ([ADR-0056](adr/0056-analysis-log.md)'s appendix "the log
  on a car, over ELM327").

- **What the scrub can't see, and what it can refuse.** A scrubbed
  export, the Activity page's Export CSV and the health report find the
  car's identity by the values its identification replies and text
  signals held, and by a VIN's shape. A VIN run together with other
  letters or digits is found only when its check digit holds or vPIC
  lists its maker code, and a VIN sent raw, in frames that aren't
  ISO-TP (a counter byte first, say), isn't found unless one frame
  holds it whole. Text of the VIN alphabet that happens to hold a
  window is masked, and a message holding one is left out. ADR-0054's
  appendix "the C API as built" and its note of 2026-11-22 list these
  limits.

- **The security store's flush and its writers.** No test shows the
  flush reached the disk (a power cut is BENCH-only), no test has two
  processes write one store at once (the merge is shown with a file
  changed between a load and a save), and `open_existing` reads an
  unreachable share by Windows' code with no share in a test. A session's
  use of the store (which thread, the mark before the seed on the wire)
  is not built yet.

- **The notebook doesn't run in CI.** `ExampleTest.notebook` skips in
  every CI job, which carries no scientific stack; it runs locally in
  `build-py-venv`.

- **The app has no Import button.** A CSV or candump import made by
  `havne-cli` or Python is listed once its folder is moved into the
  recordings folder (v0.7.0).

- **The Python declarations' signedness isn't checked.** The generated
  ctypes types are held to the headers' sizes and offsets and to the
  generator's own output, not to each C type's signedness: a `uint32_t`
  mapped to `c_int32` would keep every size and pass.

- **ThreadSanitizer runs only by hand.** CI's sanitizer job runs ASan
  and UBSan. The pull queue's close races are ThreadSanitizer's to
  catch (ASan doesn't see accesses inside glibc's pthread calls); it
  ran in WSL over 30 repeats when the queue was built, and no CI job
  repeats it.

- **A sleep in session time has run on Android only.** No CI runner or
  WSL VM can sleep. The test phone's sleeps counted
  (2026-10-29-android-2);
  a Linux machine's suspend hasn't run, and Windows and Apple rest on
  their documentation (BENCH prep #27).

- **The Win32 serial port has no automated test.** Windows has no
  built-in virtual COM pair, so `elm327_port.cpp`'s Win32 half (the
  `\\.\COMn` open, the DCB, the read timeouts) is verified at BENCH
  and on the vehicle only: the VX's bench session ran through it, a
  cable pull and the reopen included
  (docs/bench-sessions/2026-10-27-elm327-bench-2.md), and the vehicle
  session ran it over a Bluetooth COM port (the MX+) and the VX's USB
  port (docs/bench-sessions/2026-10-27-elm327-vehicle.md). The POSIX half runs
  over a pseudo-terminal in CI ([ADR-0026](adr/0026-elm327-transport.md)
  section 8).
- **The surrogate pipe's protections are tested on the pipe, not
  against another user.** `J2534PipeTest` checks the DACL, the one
  instance, the first-instance flag and remote clients on the pipe each
  session makes, but nothing connects as another user, and nothing looks
  for a handle leaked to the child past the one-handle inheritance list.
- **Discovery's UTF-16 registry read is untested.** The non-ASCII
  tests start from a path; reading one from `FUNCTIONLIBRARY` would
  need an HKLM entry, which needs elevation.
- **The release zip has run on a PC without Visual Studio only on
  mock data.** There, v0.3.1's zip ran `mock://demo`, and frames and
  Live's values arrived. No adapter has been connected on such a PC,
  so neither surrogate has run on one. v0.3.2's zip, which adds the
  x64 surrogate, hasn't run there at all.
  Each surrogate links the C runtime statically, and `stage.ps1`
  checks that every DLL `havne.exe` imports ships in the zip or is
  part of Windows, but both checks run on the dev machine.
- **GCC and Clang warnings fail only CI's compilers.** CI sets
  `HAVNE_WARNINGS_AS_ERRORS`, so a warning in first-party code fails
  the GCC or Clang job that sees it, but each compiler warns about
  different things: a runner image's newer compiler can fail a commit
  that passed before, and the linux skill's WSL tree (a newer GCC and
  Clang than CI's) warns without failing unless the variable is set.
  MSVC's warnings never fail a build; `scripts/verify.sh` counts them
  (0).

- **The x64 surrogate has no real-hardware coverage.** The one J2534
  adapter on hand, the OBDX Pro VX, ships an x86 DLL, so real vendor
  code has run only through the x86 surrogate. The x64 one, which every
  x64 vendor DLL would load in, has met only the x64 fake (in every
  CI run).
- **Real-hardware coverage is two adapters and one vehicle.** The
  quiet-bus BENCH sessions (2026-10-16, 2026-10-20, 2026-10-22,
  2026-10-25) and the J2534 vehicle sessions on one car ran the OBDX
  Pro VX through the surrogate; the ELM327 sessions ran the OBDLink MX+
  and the VX in ELM mode. The car's engine ECU answers on 11-bit
  `0x7E8`, and a second ECU on `0x7E9`
  (2026-11-01-vehicle). Still
  unverified against real hardware: 29-bit addressing, a second car,
  and any other vendor's J2534 statuses (the VX never returned
  `ERR_TIMEOUT`).
- **The request engine has met two ECUs, together in one session.** On
  the car (2026-10-25) it paced Service 01 at about 26 requests a second
  with every reply but one in 7,196 in before the next request, and
  Service 0x22 at about 13. Both of the car's ECUs in one session, a
  DID each, ran through the VX (each ECU's requests waiting only for
  their own replies, about 32 a second each) and through the MX+ (the
  two taking turns, about 19 a second each)
  (2026-11-04-two-ecu-car).
  A "response pending" reply and a late negative reply are tested
  against the fake only: the car sent no `78` and refused only in step.
- **The probe has met one car.** It walked six bitmaps there and
  dropped only `01 5C`, as the first session's bitmaps predicted, and
  a cold connect dropped nothing. A car that refuses the bitmap
  request itself, or answers it with a negative reply, hasn't been
  seen.
- **`uds-generic` has met one car's default sessions.** The scan of
  `F180-F1FF`, three text DIDs, two 1,024-DID blocks through the VX
  (2026-11-02-vehicle) and a
  sweep of the engine ECU's 64,509 remaining DIDs through the MX+
  (2026-11-01-android) ran on
  the car; every refusal was `7F 22 31`. The second ECU refused F190
  the same way, and its scan of `F180-F1FF` and `D800-DFFF` through the
  VX found 16 DIDs, its values named by their `0x7E9` prefix
  (2026-11-04-two-ecu-car).
  Other refusal codes (`11`, `33`) are tested against the fake only.
- **The extended session has met one module.** The test car's engine
  ECU answered `10 03` and read in the session through the VX and the
  MX+ (2026-11-11-ext-session-car).
  Tester present held it through quiet gaps
  (2026-11-11-quiet-session-car),
  but no module's session has been read back and no DID that exists
  only in the extended session has been read. The closes, through both
  adapters, left one `10 01` and one `50 01` each
  (2026-11-18-session-close-car;
  BENCH prep #36 in
  [bench.md](bench.md)).
- **Listening to another tester has met two adapters.** The MX+'s
  `AT MA` beside the VX on a Y-splitter passed the engine ECU's replies,
  each matching the VX's in order and bytes, but printed a multi-frame
  reply's First Frame and none of its Consecutive Frames, under the
  setup's `AT CFC1`
  (2026-11-04-two-ecu-car)
  and under `AT CFC0` and six more setups
  (2026-11-05-two-ecu-car-rerun,
  BENCH prep #19, Known Issue #41). The VX in ELM mode, on USB, heard
  the MX+'s session's replies, every one of 1,258 paired in order by its
  bytes, all 1,195 segmented ones with them
  (2026-11-08-linux-car). The
  fake ELM327 models the MX+'s monitor (`monitor_eats_cfs`: a First Frame
  prints and its Consecutive Frames don't, under either `AT CFC` setting).
- **Identification has met one ECU.** On the car every item settled
  (four Service 09 items and two DIDs answered, seven DIDs refused),
  and its replies of up to 27 bytes arrived whole. An ECU with several
  calibration IDs, or one that leaves an item unanswered while awake,
  hasn't been seen.
- **Trouble codes have met one ECU, with none stored.** Through both
  adapters the test car's empty lists, readiness and freeze-frame
  bitmap read as SAE J1979 says
  (2026-10-31-elm327-vehicle);
  a stored code, a multi-frame list and the freeze frame's values are
  tested against the fakes' ECU and the simulated car only, and a
  second scan tool's reading beside Havne's is BENCH prep #28.
- **Clearing has met one ECU, with no codes stored.** Through the MX+,
  the test car's engine ECU answered `04` with `44` with the engine off
  and running, and the read after showed its readiness monitors
  incomplete
  (2026-11-01-android). A
  stored code erased, a permanent one kept, a clear through the VX and
  a second scan tool's reading are BENCH prep #29's rest; the fakes and
  the simulated car answer `01 0C` and `04` as the code reads SAE
  J1979.
- **Link health is covered against the fake.** The tests above drive
  `ECUIO_FAKE_READ_STATUS`, `ECUIO_FAKE_UNTOUCHED_COUNT_STATUS`,
  `ECUIO_FAKE_WRITE_STATUS` and `ECUIO_FAKE_WRITE_ZERO_COUNT` through
  the worker, in the surrogate. Not
  covered:
  - a hard read failure from real hardware, beyond one. Live runs
    drove every state through the surrogate on the VX: requests
    failing at the bench, ok, quiet and recovery on the vehicle, and
    on 2026-10-25, after the laptop resumed from hibernation, a read
    returning vendor status 27 ("adapter fault", the backoff at its
    cap, a clean disconnect). A failure of that kind mid-session,
    with the adapter still enumerated, hasn't been seen;
  - other vendors' read and write statuses. The VX's are known: an
    empty read returns `ERR_BUFFER_EMPTY` and data comes with
    `NOERROR`, never `ERR_TIMEOUT`; with nothing acknowledging, three
    writes are accepted and the fourth fails `ERR_FAILED`, and on a
    vehicle every write succeeded
    (bench,
    vehicle).
- **The fake's default read model is simpler than J2534's.** By
  default its `ReadMsgs` returns one message per call whatever
  `NumMsgs` and the timeout ask for, and `STATUS_NOERROR` with zero
  messages on an empty queue. The exact-count stream tests are pinned
  to that. Two opt-in modes hold a read until its batch fills or its
  timeout passes: J2534-1's (`ECUIO_FAKE_SPEC_READ_SEMANTICS`) and the
  VX's (`ECUIO_FAKE_VX`), which is the one with `ERR_BUFFER_EMPTY` on
  a worker read. Neither models filter gating. A vendor that leaves
  its outputs untouched on error is modeled
  (`ECUIO_FAKE_UNTOUCHED_COUNT_STATUS`).
- **The fake never segments a reply.** Every reply is one message,
  so a `START_OF_MESSAGE` indication appears only where a test queues
  one by hand.
- **Vendor conformance to J2534-1 v04.04 is known for one vendor.**
  The shared types header is verified against public references, and
  the VX's replies decode, so its struct layout matches. It departs
  from the read rule, though: a short batch comes back with
  `STATUS_NOERROR`, not `ERR_TIMEOUT`. Another vendor can depart
  elsewhere, and only its own device can show it
  ([ADR-0010](adr/0010-j2534-v0404-shared-types.md)).
- **Discovery sees a seeded registry only in CI's coverage job.** On a
  machine with no vendors installed the discovery test checks only the
  shape of an empty result; `scripts/verify.sh` sets
  `ECUIO_EXPECT_J2534_DEVICES=1` on Windows so the dev machine's
  installed driver has to be found. `win-coverage` registers the fake
  DLL in both registry views (`REG_EXPAND_SZ`, an environment-variable
  path) beside three entries discovery must skip (an empty
  `FUNCTIONLIBRARY`, a number, a relative path) and demands it, but a
  test failing under the coverage tool shows only in the job's summary
  line, not as a failed job; `win-build` has no
  vendors and never sees a non-empty result.
- **The mobile apps have no automated run on a device or emulator**
  (Known Issue #2). CI compiles both kits. The simulator smoke shows
  the iOS app starts and draws, but nothing taps through its UI, and
  it skips ordinary pushes. No tests run on either mobile platform,
  because cross builds set `BUILD_TESTING=OFF`. The Android app has
  run only on one phone, by hand
  ([bench.md](bench.md));
  `test_qml` checks Settings and Home at a phone's sizes on the
  desktop. Its Bluetooth (ADR-0028) has run on the phone with no
  adapter and with the MX+ on the car; a BLE adapter has met only the
  picker's made-up services. The background sessions (ADR-0029) held
  on the car, the screen off with the app in front included.
- **Android's documents run only on a phone.** The open dialogs'
  picker (`app/documentpicker.cpp`, Android's ACTION_OPEN_DOCUMENT) and
  a provider's descriptor route (`openPicked` on a `content://` name)
  have no desktop or CI test: on the desktop the six dialogs are Qt's
  FileDialog, and `QmlTest.documentpicker` and each page's case reach
  the routing through `deliver()`, the call the activity result makes.
  The Android run sheet's documents phase
  ([bench.md](bench.md),
  Phase 10) is the check for any change to the picker, `urlwrite.h` or
  the folder export. Run by hand on the test phone (2026-11-13): each
  of the six dialogs with a file named "name (1)", a plain one and a
  cancel; an export to a taken name, which wrote the "(1)" document; a
  folder export; and a save to a cloud provider with the phone
  offline, which read as saved and uploaded once the network was back.
  A provider that fails only after it has the whole document can't
  tell the app, so such a failure is not seen.
- **CI never launches the desktop app itself.** `test_qml` builds the
  app's window and pages from the same QML module, offscreen, on all
  three desktop platforms, but never runs the `havne` executable, and
  nothing looks at a frame. The manual smoke tier covers that, on the
  dev machine.
- **QML tests read properties, not pixels.** They run offscreen on the
  software renderer and check what each item shows: its color, text
  and visibility. The strip chart's layout is arithmetic the tests run
  (`ChartLayout`), but its drawing, the gauges, layout at each
  width, focus rings and the GPU backends are manual smoke only. Off
  Windows there's no fake vendor DLL, so only the disconnected and ok
  link states run there.

- **A request longer than a frame has gaps the cases do not reach.** No
  sanitizer run of the vcan cases happens outside CI. The worker's
  unechoed-frame, halt and reopen ends of a send have no case on a bus
  (the unit pins `socketcan_send_end`). While a long request goes out and
  another channel has a request due, the SocketCAN worker polls with no
  wait until the send ends: correct output, a busy core for up to 750 ms
  of wait frames. SocketCAN times STmin from a Consecutive Frame's write,
  not its echo, so a frame held by arbitration is followed sooner than
  the ECU asked. A talk answered after 5 s or more of `7F xx 78` is
  followed by a session entry, which discards an unlock. J2534's wait for
  a talk's reply must cover the adapter's whole segmented send and the
  reply, and the fake DLL never segments (BENCH prep #37). The fake DLL
  has no security access until the conversation tier's next part.
