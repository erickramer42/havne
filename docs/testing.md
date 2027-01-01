# Testing

What is tested, how, and what isn't. The table below has a row for each area of the product and a column for each verification tier; the sections after it say what each tier is, list the suites and keep the coverage. The tests are the rows of what is verified, and the performance measurements in [performance.md](performance.md). For build and run commands, see [development.md](development.md#running-tests); `ctest -N` gives the current test count.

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

What isn't verified, and why it stays that way. Each line is the gap and the reason. [Gaps in detail](#gaps-in-detail) adds what the lines leave out.

**Hardware and vehicles**
- Real hardware has met the adapters on hand and one car: no other vendor's J2534 driver, no second car, no 29-bit addressing, no BLE adapter. They aren't on hand.
- The x64 surrogate has run against the x64 fake and, on the desk bench, the adapter's 64-bit DLL (j2534.md, bench.md); in a car only x86 has run.
- Each diagnostic feature has met one ECU, or two in one session: identification, trouble codes (none stored), clearing (none stored), the probe, `uds-generic` (default session), the extended session, listening beside another tester (Known Issue #41). The car is one.
- "Response pending" and other refusal codes are tested against the fakes only: the car never sent them.
- A plugin hasn't met a car, and the analysis log has run on a car over ELM327 only, not J2534 or SocketCAN.
- Another vendor's J2534 read and write statuses, and a hard read failure mid-session with the adapter still enumerated, haven't been seen: only the VX is on hand.

**What CI can't run**
- The mobile apps have no automated run on a device or emulator: cross builds skip tests; the Android app is checked by its run sheet, the iOS app by the Simulator smoke, which nothing taps through.
- Android's document picker, and a provider that fails only after it holds the whole document, run only on a phone.
- A sleep in session time has run on Android only: no CI runner or WSL VM can sleep.
- The Win32 serial port has no automated test: Windows has no built-in virtual COM pair, so it is checked at BENCH and on the vehicle.
- CI never launches the desktop app, and the QML tests read properties, not pixels: drawing, gauges, layout at each width, focus rings and the GPU backends are manual smoke only.
- The release zip has run on a PC without Visual Studio only on mock data; no adapter has been connected on such a PC.
- The Python notebook example and Discovery's registry read (it needs elevation) run by hand or not at all: no CI job carries them. 15-minute fuzzing, the property tests at 50 times their rounds (`ECUIO_PROPERTY_SCALE=50`; `tests/property_rounds.h` multiplies a case's own count, capped at 1000) and a 5 % timing-bench check run only in `nightly.yml` (daily, on demand, or when a PR gets the `perf` label, which runs the bench alone).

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
| **Fuzzing** | libFuzzer harnesses, one for each parser of input from outside and a few stateful ones (a requesting session's engine and ISO-TP against an ECU on a simulated bus), under ASan (and UBSan with Clang), each checking its contracts on every input. Not ctest cases: a time-bounded fuzzer would make a green suite stop meaning green. See [Fuzzing](#fuzzing) | CI `fuzz` job (Linux, Clang), 60 s per harness from the seeds `fuzz/seeds.py` builds from the committed fixtures, crashing inputs uploaded; locally with MSVC's libFuzzer in a tree of its own |
| **Simulator smoke** | The iOS app installs and launches on the iOS Simulator, QML loads, and the app is still running 45 s later. Nothing drives the UI. A pass doesn't prove the app drew anything, so look at the screenshots. | CI on request: a manual run with `ios_smoke` ticked (`smoke_only` instead skips the other platform jobs), or `[ios-smoke]` in the commit message (`ios-simulator-smoke`, Intel macOS runner) |
| **Manual smoke** | Running the app: layout, Dashboard gauges, LiveView, strip chart, Settings picker against the live registry and the machine's serial ports | Dev machine |
| **BENCH** | A real vendor DLL and adapter, no vehicle | Sessions on the laptop; the run sheet and what each session confirmed are in [bench.md](bench.md) |
| **Vehicle** | A live vehicle session | Sessions on one car, its engine ECU on `0x7E8`; the run sheet is in [bench.md](bench.md) |

The smoke tiers earn their place: they have caught bugs no C++ test could see, such as a strip-chart indexing bug in QML paint code and a narrow window's off-center status card.

`scripts/verify.sh --changed` picks the steps from the paths a branch changes, and `--suite` runs named suites, to shorten the edit-and-check loop. Neither counts as verification: the table in `scripts/verify_scope.py` is conservative, but only the plain `scripts/verify.sh` runs every tier the change could reach. `VerifyScopeTest.SelfTest` pins that table. `scripts/docs_only.py`'s shorter list, which decides that CI runs no tests for a change ([ci.md](ci.md)), has its own `DocsOnlyTest.SelfTest`, which also holds it inside that table. A change to docs alone runs `DocsOnlyTest.Lint`, its link and anchor check.

## Suites

`ctest -N` lists every case, and each test file names its suite and what it needs.
## Coverage

The README's badge is line coverage measured by OpenCppCoverage over the whole ctest suite, in CI's `win-coverage` job (four legs, on pushes to `main` and on manual runs, never pull requests), published to [Codecov](https://codecov.io/gh/erickramer42/havne) with a per-file view once all four legs have uploaded. Codecov's statuses are informational: a weekly workflow opens or updates one issue while the project's coverage is under the 90% target ([ci.md](ci.md)). `scripts/coverage.sh` runs the same measurement locally ([development.md](development.md#running-tests)). A `safety` or `abi` PR's changed lines are held to 90% by `diff-coverage` (any other ready PR that touches core, cli or surrogate code gets the same measure as a warning, with `mutation-measure` for `core/src` mutants, measuring what the local mutation, sanitizer and coverage steps do), and ThreadSanitizer runs in `core-tsan` ([ci.md](ci.md), ADR-0073).

- **Counted:** the native code in `core/`, `surrogate/` (the x64 child, which the surrogate cases spawn), `cli/` (`havne-cli`, run by the CLI cases) and `app/` (the bridge and the recorder). A line counts as covered when any test binary ran it.
- **Not counted:** QML and its JavaScript, which `test_qml` exercises but OpenCppCoverage can't see; `app/main.cpp`, which no test links; the x86 surrogate, which only the cross-arch run (`win-cross`, no coverage tool) loads; and the tests and fake DLLs themselves. There's no branch coverage. A few cases are left out of the coverage run (the reason is in `scripts/coverage.sh`): they fail under the tool on CI's runners and pass natively.
- **What it doesn't show:** a covered line ran, nothing more. The real-hardware and vehicle [gaps](#gaps) are outside what any coverage number measures. Most uncovered lines are failure branches the fake can't provoke: pipe I/O timeouts, a child's startup exit codes, a thread that fails to start.

## Performance

The cost per frame by profile size, the load test, a recording's cost, opening and drawing one, reply timing and the connect cost are measurements, not tiers: they are in [performance.md](performance.md).

## What is verified

What each area pins; the tests are the rows.

- **Core, the C ABI and the sanitizers.** Core builds with no Qt (the Ubuntu job's core-only configure, and a configure-time link check) and runs clean under ASan, UBSan and LeakSanitizer; every public header is valid strict C. Pinned: callback registration and threads, no allocation per frame in a worker, a frame's decoded batch, the session's lifecycle and clock, and the bridge's marshaling to the GUI thread (coalescing at 10 Hz, history, the in-flight cap, the logs, link-state mapping).
- **Mock and replay.** The mock's drive cycle, timing and values, and the replay transport: each recorded row out with its ID, flags and timing, faults, a stretch, a torn last row, what it refuses at create, a recording changed under it, and the round trip from a recorded mock session.
- **ELM327.** The wire (the datasheet's words, values and commands, ISO-TP reassembly) with no adapter; a session against the fake ELM327 behind the port opener, a pseudo-terminal, a TCP listener and an app-fed stream: requests and replies, link health, connect refusals, passive listening, the wire log and serial-port discovery.
- **SocketCAN.** The transport with no bus (interface names, filters, netlink and kernel frames, timestamps, the listen-only judgment, ISO-TP) and, on `vcan0`, a session hearing the bus, an interface going down, requests through core's ISO-TP and the kernel's, and the simulated car played onto the bus. CAN FD's ESI flag is kept.
- **J2534 and the surrogate.** Discovery, the loader, teardown order, a whole session through the fake DLL, `?baud=`, `?flags=` and 29-bit channels, and the surrogate's spawn, handshake, relay, routing by architecture, late and skewed replies, refusals and logs. The link-health states and banners on every surface; the cross-arch round trip on the dev machine.
- **Decoding, signal files and plugins.** Signal decode and the validator, text and enumerated kinds, computed signals, mux keys, display strings, the profile registry, the `obd2` set, signal files and their schemas, the OBDb import, plugins and the one store, and finding a signal among many.
- **Request engine and diagnostics.** The engine with time passed in and through the workers: rate classes, pacing, several PIDs per request, `?poll=`, the probe, the DID scan, `uds-generic`, the extended session, reply timing, two ECUs in one session, identification, trouble codes, inspection readiness, the simulated ECU and clearing, with their log lines and pages.
- **Recording, exports and imports.** The recorder, the reader and its frames, the frames check, the CSV, wide CSV and folder exports with scrubbing, the health report, candump and CSV imports with a guessed column map, cancels, and the Recordings page.
- **Viewer.** The model and chart (markers, findings, cursor, labels that fit at 200 to 600 px), statistics, stretches by their rules, comparisons of two recordings on their UTC starts, the frames table, cancels and Export.
- **Live and Dashboard.** Live's list, strip chart and pause; the Dashboard's layout file, gauges, colors and holds; the Activity page; Home; and the look (theme, type, controls, zoom, accessibility). A crowded phone layout on `mock://demo?real=1` (gauges its ECU doesn't send, one refused, two gone quiet, long names) is checked on every page, scrolled through so every gauge is seen, in the page and the drive view, at 360x800, 412x915 and sideways: no gauge under the Exit chip or the scroll bar, no note over digits, no text past its cell, every dead gauge says why. The QML tests fail on a binding error.
- **Conditions and alerts** ([ADR-0063](adr/conditions.md)). The loader's every refusal with its line, a focus keeping an attached condition's signals asked, and a recording's lost condition events counted by the reader, `view` and `info`, Python and the viewer.
- **havne-cli** ([ADR-0031](adr/clients.md)). Its lines, ring and exit codes (a usage error exits 2, a missed connect deadline 3, a stop from outside 0), `log`, `stream --record`, `view`, `info`, `signals check`, `plugins`, `diagnostics`, `vin`, `clear`, paths outside any one code page, and the golden-output comparator.
- **Python bindings and the wheel.** The shared core exports exactly what the public headers declare, in the x64 tree and the x86 one; the `havne` package's declarations are the headers' byte for byte; the wheel is built and installed in a fresh venv; offline lookups match `havne-cli` field for field.
- **Builds and the release zip.** The full app builds and ctest passes on Windows (MSVC 2022), macOS (AppleClang) and Linux (GCC). Pinned: the Linux AppImage, the core packages and their reproducibility, the SBOM, the downloads' notices, a release's PDBs, the CLI beside `havne.exe`, and the release zip as a user gets it.
- **Android and iOS.** The APK builds, packages and is signed or refused; the phone's Bluetooth, background sessions and open dialogs are pinned as far as the desktop reaches, and every page is checked at a phone's width and density. Before each tag the rc's APK is also run on the owner's phone over the owner's layout and a real recording, and as an upgrade over the previous release ([Real-use phone check](#real-use-phone-check-before-a-tag)). The iOS device build compiles, and the app launches on the Simulator and draws.

## Manual smoke: link-health UI

`QmlTest.linkhealth` runs the quiet, fault, requests and disconnect-reset rows on every surface, through the x64 surrogate. The recipe covers the rest: the x86 surrogate, the arbId column, dimming, a slow teardown, and how it all looks. Run the app from a shell so the session inherits the knobs at spawn (the child snapshots the environment, so a knob changed mid-session doesn't reach a running session):

| Goal | Environment | URI | Expected |
|---|---|---|---|
| Quiet banner | `ECUIO_FAKE_READ_STATUS=9` | `j2534://<fake.dll>?profile=raw&filter=0x7E8` | Amber "Vehicle not responding" after ~1.2 s; no frames, empty signal list |
| Fault banner | `ECUIO_FAKE_READ_STATUS=7` | same | Red "Adapter fault" banner with episode count |
| Requests banner | `ECUIO_FAKE_WRITE_STATUS=7` | `j2534://<fake.dll>` (bare: the `obd2` rotation keeps writing) | At the first failed write: amber "Requests failing" on LiveView, Home and the Dashboard header, an amber Settings label, and "Link: requests failing (1 episode(s))" in the activity log; values stay "-" |
| Frames + arbId column | none | `j2534://<fake.dll>?profile=raw&filter=0x7E8&poll=0x0C` | Frames on LogPage (developer mode, its Frames view) with `0x7E8` in the ID column, DLC 4, payload `41 0C 1F 40`; link ok, no banner. With the Win32-tree fake (`build-win32/tests/Release/fake_j2534.dll`) it also covers surrogate routing and the strip/stamp path; it doesn't exercise `?poll=` outranking a profile's rotation, which `raw` lacks |
| Dimming baseline | none | `mock://demo` | Values stream at full opacity, steady ones included. Only a signal that stops arriving dims, 3 s after its last sample |
| Disconnect reset | after any of the above | Disconnect | Home dot and Settings label show plain disconnected, not the last session's fault or quiet |
| Slow teardown | `ECUIO_FAKE_DISCONNECT_DELAY_MS=6000` | `j2534://<fake.dll>`, then Disconnect | For the 6 s: "Disconnecting..." on the header pill, the Settings label and button and LiveView; Connect and the presets disabled; `Disconnecting:` in the activity log. Then "No session", Connect enabled, `Disconnected:` in the log, and a reconnect works. Through the x86 surrogate the session log marks the child unresponsive and the window keeps answering |

## Real-use phone check before a tag

`mock://demo` connecting on the release candidate's APK proves the build runs, not that the app holds up on the owner's phone with the owner's own dashboards. Before each tag, on the rc's APK (a person at the phone, the `phone` skill for adb), check a real layout over a real recording, then an upgrade. Nothing from this check is committed: the owner's layout, plugins, recording and screenshots stay in the evidence folder the `phone` skill names, and a screenshot is read there, with its VIN, Bluetooth address and calibration IDs still in it.

**Inputs** (the owner's, kept private). The layout is the phone form's **Export layout** file, its plugins installed under **Settings, Signals**; the recording is one made on a real drive (its Recordings row, or an import of its candump or CSV on a release APK, which can't be read through `run-as`). `tests/fixtures/layouts/crowded-phone.json` over `mock://demo?real=1` ([simulator.md](simulator.md)) is the invented stand-in that `tst_demo_real.qml` checks on every build; this check is the same look at the real thing, so run it only where the owner's files are.

1. **Back up, then install.** The `phone` skill's `install` backs up the app's files first; a release APK has another key than a development build, so the first install is an uninstall, only on the owner's word. Note **Record sessions** and the drive view's `phoneDrive` setting as found, and put them back.
2. **Load the layout.** Copy the layout file to the phone's Downloads, **Dashboard**, edit mode, **Load layout**. Its note names the plugins the phone lacks; import them, and load again until none are missing.
3. **Replay the recording.** Recordings, the recording's **Replay**, not at `speed=max`, so a signal that goes quiet shows it. Let the session run about 10 s before each shot, and shoot again once it ends.
4. **Every page and the drive view.** For each Dashboard page, a screenshot upright (the `phone` skill's `ui shot <file>`), scrolled to the bottom when the page is taller than the screen, and one with the drive view on (bars hidden, gauges in a pull); then the same sideways. Also each other page once (Home, Live, Recordings, Diagnostics, Settings).
5. **Read each screenshot,** by a person or a model given the image and this list, naming the page: a gauge under the Exit chip or scroll bar, one over another or over a note; a name, unit or digit cut off or running out of its cell; a gauge that is dead without a note saying why ("not sent by this ECU", "refused", "not in", "no new data"); a value of `-` or `0` that the recording has a number for; a page that is empty, or one with every gauge dead. Each finding is written down with its shot's name. An overlap, a cut word or a dead gauge with no note blocks the tag; anything else goes in the notes' known issues or waits for the next release.
6. **Upgrade.** From the previous release's published APK (same key as the rc's): install it, load the layout, import the plugins, make one dashboard edit (rename a page), record one session; then install the rc over it (`adb install -r`, no uninstall). Every dashboard page, its edit, the plugins and their picks, the vehicle and the recording are still there, and the layout still reads as in step 4. A phone that asks to uninstall has another key than the release's: stop and say so.
7. **Put it back.** Compare **Record sessions**, `phoneDrive` and the install's backup with what step 1 noted; force-stop the app after any `ui dump`.

The release notes' "What's verified" says whether this ran on the rc's APK, on which Android version, and what it found; never that it ran when it did not.

## Screen grabs

A tree configured with `-DHAVNE_APP_GRAB=ON` (default OFF; no release or packaging build sets it) compiles in the app's grab hook: with `HAVNE_GRAB_DIR` and `HAVNE_GRAB_SCREEN` both set, the app opens that screen (`consent`, `dashboard`, `diagnostics` on `mock://demo`, or `connect`), saves the window at its logical size as `<dir>/<screen>.png` and keeps running. An unknown name logs once and writes nothing. `HAVNE_GRAB_MENU=wide` shoots the menu rail widened and `open` the menu drawer open. The LLMOrc tool `agent_tools ui-run --screen <name>`, which lives outside this repository, sets both variables and collects the file (ADR-0079). `ScreenGrabTest` pins the names and the gate; `ScreenGrabOffTest` pins the default.

## The feature map

`app/feature_map.json` lists every page and every control of the app (`scripts/feature_map.py`). Per control it says its name, its objectName, where it is, and what pressing it does:

- **name**: unique, in the user's words, `<where>: <what>` (`Dashboard page menu: Reset all pages`).
- **in**: the page or place it sits in. A place is a bar, menu, panel, dialog or question, `in` one page or place (or several), opened by the control `via` (an objectName in the map), by a `state` in words, or both. The check refuses a missing or dangling `in` or `via`, a place opened from inside itself, and a place on other pages than the QML reaches the control from (a file's users, up to a page).
- **effect**: `safe` (changes only what the app shows or keeps in its own settings), `connects` (opens, closes or uses the link to an adapter or car, a scan, a read), `writes-module` (a write, clear, unlock or start of one), `deletes-file` (deletes or overwrites a file or saved user data), `leaves-app` (a browser, a file dialog, the system's settings or folder). The effect is of the press itself: a button that only opens a question is `safe`, the question's own button carries the effect. A control without one fails the check, so a new control is never safe by default.

```
python scripts/feature_map.py find <words>     # best matches: name, way there, file:line, objectName, effect
python scripts/feature_map.py coverage         # controls no case in tests/qml or tests/app names
python scripts/feature_map.py update           # after QML changes: add new controls, drop gone ones
python scripts/feature_map.py check            # what CTest runs (FeatureMapTest.Map)
```

A new or changed control: give it an `objectName`, run `update`, then in `app/feature_map.json` set the new entry's `name` (the user's word, after `<where>: `), its `in` (add a place, with `via` or `state`, for a new panel) and its `effect`. `coverage` finds a control no test names (an exact objectName as a quoted string; a name with `*`, such as `alertPick_*`, by its literal parts: the first right after a quote, the others as they stand). `app/feature_map_untested.txt` holds the controls that had no test when the check began: it may only shrink, so a new control needs a case that names it, and a control a test now names has to leave the file (`coverage --shrink` drops those lines and never adds one).

### Driving the app

In a tree built with the grab hook on, `scripts/feature_drive.py` drives the running app by the map's names (ADR-0079): `start` runs it offscreen with its own preferences on `mock://`, `replay://` or the fake J2534 DLL (any other URI is refused, and the driven app refuses every connect or read once to another, typed or pressed), `go <name>` follows the map's way there (a page's rail button, else its drawer button; each place's `via`), `press`, `type <name> <text> [--enter]` (it clears the field first, so `""` empties it), `pick <name> <option>`, `read <name> [text|enabled|checked|visible]`, `wait <name> <condition> --timeout S` (`visible`, `enabled`, `checked`, `!` before one, `text=`, `text~`), `shot [<name>]` (the window or one control), `log` (warnings, QML's among them, and the activity log, in a file) and `stop` (by PID, and only while that PID's start time is the run's). A name is the map's (case aside) or an objectName its key matches; `--text` and `--nth` pick among a key's shown matches. Presses are mouse events through the window, so a covered or disabled control fails as it would for a person. A `writes-module`, `deletes-file` or `leaves-app` control needs `--allow <effect>`, judged on the object really pressed, typed in or picked, however it was found: its own entry where one has its whole objectName, else every entry whose key it matches. Each command prints one JSON line and exits 0 when `ok` is true.

```
python scripts/feature_drive.py start --uri mock://demo
python scripts/feature_drive.py go "Display settings: Larger"
python scripts/feature_drive.py press "Display settings: Larger"
python scripts/feature_drive.py shot "Display settings: Larger"
python scripts/feature_drive.py stop
```

`start --form phone` gives the window the phone form (the tab bar); `start --recording DIR` copies a recording folder into the run's own, never the user's Documents. `file <path>` answers the open file or folder dialog as a pick of a path inside the run's folder or a file under `tests/`. A way there whose opener has several shown matches no label names (recording rows, gauge kinds) takes the first; a page's never does.

`FeatureDriveTest.SelfTest` checks the client's rules in every tree; `FeatureDriveTest.DrivesTheApp` drives the real app, registered only in a tree with the hook on.

### The walk and the main flows

`feature_drive.py walk` (`scripts/feature_walk.py`) starts the app on `mock://demo` in the desktop form (1280x800) and the phone form (412x860), goes to every control of the map by its way there and presses it when it is `safe`; it fails on a crash, a hang, a new warning (QML's among them) or a control it cannot reach. A control it does not press is listed with why, and so is every control of `app/feature_walk_skips.txt`, the controls a fresh `mock://demo` run does not show, each with the state it needs. `--check-skips` tries the listed controls too and, with both forms, fails a line every control of which it reached. It restarts the app for each page and after a failed way there, and shoots each place once per form.

`feature_drive.py flows` runs `app/feature_flows.json`: connect and disconnect, a dashboard edit, Live with a plotted chart, read codes, clear codes on the simulated ECU, record and open the recording, export, import a signal file, settings kept over a restart. Each step uses the map's names and carries `see`, the conditions that must hold after it. The flows check a whole path end to end; what a case in `tests/qml` already pins (the consent screen: `tst_consent.qml`, which needs a conversation plugin with a publisher that no fresh run has) is not repeated. Both commands write `report.json`, the shots and each flow's log under `--out`, print one JSON line and exit 0 when nothing failed.

CI builds no app with the hook, and the walk takes about 6 minutes for both forms, so the nightly workflow's `walk` job runs both and keeps the reports and shots 14 days. By hand, in a tree built with the hook (`agent_tools ui-run --build --cmake-option=-DHAVNE_APP_GRAB=ON`):

```
python scripts/feature_drive.py walk --exe build/app/Release/havne.exe --out <dir>
python scripts/feature_drive.py flows --flow export --out <dir>
```

## Conventions

- **A test earns its place.** Extend an existing case or table first; kill a mutant by an assertion in an existing case; add a case only where none fits. `scripts/test_size.py delta <base> [<head>]` checks a change against that: net test lines (`tests/`, `python/tests/`) against net product lines from the merge base (to `<head>` when given, as CI does; otherwise to the working tree, untracked files that are not ignored counted as added, their cases by name too), renames, data and generated files not counted. Over 0.75 and over 150 net test lines it lists the new cases by name and fails until the pull request body has a line `Tests: <what the new cases pin that no existing case does>`; a change on a safety path, or labeled `safety`, is warned only. The `test-growth` job of `pr-text.yml` runs it, and `verify.sh --changed` runs it first, before the syntax check and the build, as a warning (reading `.dispatch-body.md` if present; a run that cannot measure the change says so and prints no hint). The mutation gate and the coverage floor are separate. CI does not gate the suite's total size; a prune pass (the `prune-tests` skill) holds the test-to-product line ratio at 0.75. `scripts/test_size.py measure` prints the measure: cases by a scan of the sources (gtest's `TEST` macros, CMake's `add_test` calls and the functions that wrap them, one case per QML and Python test file), test lines (code under `tests/` and `python/tests/`, not its data, fixtures or goldens) and product lines (`core/`, `app/`, `cli/`, `surrogate/`, `python/`, without the generated `_ecuio.py` and the data tables); `--ctest <build>` adds the real count from a built tree's `ctest -N -C Release`, which lists only that platform's cases.
- **Exact counts against the deterministic fake.** It emits only what a test injected or what it echoes back, so a fabricated or dropped frame fails the test.
- **When you change shared plumbing, pin the contract you changed, at the point you changed it.**
- Wait on a flag that says a value arrived, never on a field that already reads as the answer (a model's value role reads 0 before any value), because the wait ends at once and the test fails only under load.
- Assert why a failure happened, not only that it did, because an input rejected by an earlier layer (a malformed URI before the rule under test) passes for the wrong reason.
- Rerun a test's mutation when the code around it changes how a failure shows, and mutation-check every rate-dependent test (backpressure needs a slow reader), because a fast reader lets a dropping mutant pass.
- A fake models the documented or recorded behavior of every argument it accepts, or refuses the argument, because a fake built from a fix's premise or from the spec alone passes the fix and then fails on the device.
- Qt Quick Test runs a file's cases by name, not in written order, and a page made under the TestCase item is never visible, so each case sets up what it reads and builds its page in the test's window.
- Run a widened scrub or parser rule over every recording on hand before merging, because a rule that fails closed can still drop a user's data in a way no unit test shows.

## Gaps in detail

What the list above leaves to say:

- **The scrub's limits.** A scrubbed export, the Activity page's Export CSV and the health report find the car's identity by the values its identification replies and text signals held, and by a VIN's shape. A VIN run together with other letters or digits is found only when its check digit holds or vPIC lists its maker code; a VIN sent raw in frames that aren't ISO-TP isn't found unless one frame holds it whole; text of the VIN alphabet that holds a window is masked, and a message holding one is left out ([ADR-0054](adr/exports.md)).
- **The security store.** No test shows the flush reached the disk (a power cut is BENCH-only), none has two processes write one store at once, and `open_existing` reads an unreachable share by Windows' code with no share in a test.
- **The fake J2534 DLL.** By default `ReadMsgs` returns one message per call and `STATUS_NOERROR` with zero messages on an empty queue; the exact-count stream tests rest on that. Opt-in modes (`ECUIO_FAKE_SPEC_READ_SEMANTICS`, `ECUIO_FAKE_VX`) hold a read until its batch fills or times out, and neither models filter gating or segments a reply. Conformance to J2534-1 v04.04 is known for one vendor ([ADR-0010](adr/j2534.md)). `ECUIO_FAKE_KEY_OFF_MS` ends its `10 01` answers, the desk's ignition-off close (`CliDumpTest`, case `dll-keyoff`), and `ECUIO_FAKE_RESET_SILENT_MS` leaves every request unanswered for that long after an `11`, a flash's reset (`CliWriteTest`, case `keyoff`); `ECUIO_FAKE_CLEAR_DELAY_MS` and `ECUIO_FAKE_CLEAR_PENDING` answer its clears late, after a `78` or plainly inside a clear's P2* wait (case `dll-keyoff-slow`). `scripts/closing_capture.py check <candump log>` judges a car's close: the restart close by default, `--close ignition_off` for an ignition-off one. `--since <candump time>` judges one step of a combined log, so an earlier clear-all cannot spoil it, and fails when the window holds no code read from before the run; candump drops about 3% of frames, which the output notes.
- **Listening beside another tester.** The fake ELM327 models the MX+'s monitor, which prints a First Frame and none of its Consecutive Frames (Known Issue #41; no automated case holds it since #294).
- **Discovery's registry.** Only CI's coverage job seeds one: `win-coverage` registers the fake DLL in both registry views beside three entries discovery must skip. Elsewhere `scripts/verify.sh` sets `ECUIO_EXPECT_J2534_DEVICES=1` on Windows so the dev machine's installed driver has to be found.
- **Long requests.** The SocketCAN worker's unechoed-frame, halt and reopen ends of a send have no case on a bus; while a long request goes out and another channel has a request due, it polls with no wait until the send ends; it times STmin from a Consecutive Frame's write, not its echo. J2534's wait for a talk's reply must cover the adapter's whole segmented send, and the fake DLL never segments (BENCH prep #37).
- **Android's documents.** The picker and a provider's descriptor route run only on a phone; the run sheet's documents phase in [bench.md](bench.md) is the check for any change to the picker, `urlwrite.h` or the folder export.

## Fuzzing

Each harness is a `fuzz_*.cpp` in `fuzz/`; its header comment and checks state what its inputs must hold to. CMake and the CI job list them from the files, and the target `fuzzers` builds them all. A harness too long for one file keeps its entry point in its own `.cpp` and the rest in headers beside it, all in one translation unit. They aren't ctest tests. The CI `fuzz` job runs each for 60 s on Linux with Clang from its seeds and the corpus `main`'s runs kept for it, and uploads any crashing input ([ci.md](ci.md)).

`fuzz/seeds.py <folder>` writes into `<folder>/<harness>/` the seeds of every harness it has a builder for, built from the committed fixtures in each harness's own form. A harness with no builder starts from its kept corpus alone. Unseeded, a loader's run barely leaves the JSON reader.

`-DECUIO_BUILD_FUZZERS=ON` instruments `ecuio-core` and the harnesses itself. It needs a tree of its own (`HAVNE_BUILD_CORE_ONLY=ON`, `BUILD_TESTING=OFF`), because nothing but a harness can link the instrumented core. AppleClang ships no libFuzzer and clang-cl links through `link.exe`, so configure refuses both.

```sh
# Windows, MSVC's libFuzzer (Visual Studio 2022 17.0 or later; no UBSan)
cmake -B build-fuzz-msvc -A x64 -DHAVNE_BUILD_CORE_ONLY=ON -DBUILD_TESTING=OFF -DECUIO_BUILD_FUZZERS=ON
cmake --build build-fuzz-msvc --config RelWithDebInfo --target fuzzers
build-fuzz-msvc/fuzz/RelWithDebInfo/fuzz_decode_signal.exe -max_total_time=60

# Linux, Clang (the fuzzer runtimes are in libclang-rt-<major>-dev on Ubuntu)
cmake -B build-fuzz -DCMAKE_BUILD_TYPE=RelWithDebInfo -DHAVNE_BUILD_CORE_ONLY=ON \
  -DBUILD_TESTING=OFF -DECUIO_BUILD_FUZZERS=ON -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build-fuzz --target fuzzers
python3 fuzz/seeds.py corpus
./build-fuzz/fuzz/fuzz_signal_file corpus/fuzz_signal_file -max_total_time=60
```

A crash leaves `crash-<hash>` in the working directory (the CI job uploads its `artifacts/` folder); replay it under the debugger with `fuzz_decode_signal crash-<hash>`. OpenSSF Scorecard's Fuzzing check counts a C++ source that defines `LLVMFuzzerTestOneInput`, so the harnesses on the default branch are what it looks for. The app's store migration (`app/platform/storemigration.cpp`) has no harness, since this tier builds the Qt-free core alone; `BridgeTest.OneStoreMigration*` pin its odd shapes over `tests/data/vehiclebook`.

## Model check: the flash journal in TLA+

`verification/tla/FlashRecovery.tla` models a module's flash, its journal and its recovery, and `FlashSequence.tla` the UDS sequence with the boot ranges, the wire gate and the hardware match ([ADR-0068](adr/gates.md#adr-0068-a-model-checked-spec-of-the-flash-journal-and-its-recovery)); each `X.cfg` checks the safety properties and `XLive.cfg` the liveness. Run them, and every mutant, with `scripts/tla_check.sh` (add `--no-mutants` for the two checks alone). It needs Java 11 or later and fetches tla2tools.jar into `~/.cache/havne-tla` (`HAVNE_TLA_CACHE` moves it). A change to the flash, journal or recovery code in `core/src/` (`operation/operation_flash.h`, `request/request_flash.h`, `operation/operation_journal.cpp`, `core_operation_flash.cpp`, `core_recovery.cpp`) updates the model's matching action. `FlashRecoveryForeign*.cfg` check a design core doesn't build yet, the recovery of a module another tool left part-written ([ADR-0081](adr/flash.md#adr-0081-recovering-a-module-another-tool-left-part-written)).

Each `verification/tla/mutants/*.patch` changes one line of the spec; its first line names the property TLC must then report broken and the configuration it runs under.

| Mutant | Breaks | Under |
|---|---|---|
| `at-hand-by-presence`: FILE_AT_HAND for any file at the path | `FileAtHandAdvisory` | `FlashRecovery` |
| `beside-when-held`: a request beside the close goes out while the module is held | `HeldStaysQuiet` | `FlashSequence` |
| `burst-after-unlock`: a recovery whose bootloader answers its ids sends the burst after the unlock, not first | `RecoveryEnds` | `FlashSequenceLive` |
| `busy-erase-forgets-floor`: an erase answered busy and sent again is forgotten as the floor | `PreFloorClean` | `FlashSequence` |
| `cancel-past-erase`: a cancel is taken after the erase went out | `CancelBeforeFloor` | `FlashSequence` |
| `cancel-past-gate`: a cancel is taken at any gate but a canceled one, not only an open one | `CancelBeforeFloor` | `FlashRecovery` |
| `check-ends-unread`: a passed check ends the run written, with no read-back | `WrittenIsWhole` | `FlashSequence` |
| `check-fail-resumes`: a recovery goes on from a journal that names every sector written, past a failed check | `ResumeSkipsNoCheckedSector` | `FlashRecovery` |
| `checks-after-unlock`: a flash runs its checks after the burst, the entry and the unlock, not first | `UnmatchedFirstSendsNothing` | `FlashSequence` |
| `checks-from-place`: an end judges the erase by where the run stands, not by the erase's positive answer | `EndsTellTruth` | `FlashRecovery` |
| `clear-at-first-answer`: the close goes to the clear at the first answer while it asks for the key-off | `ClearAfterKeyOff` | `FlashSequence` |
| `close-before-burst`: the close runs with no burst sent and nothing written | `CloseNeedsBurst` | `FlashSequence` |
| `close-floor-by-reply`: a close judges the floor by the replies alone, not the request on the wire | `EndsTellTruth` | `FlashRecovery` |
| `close-when-held`: a held run goes on to the wake instead of ending | `HeldStaysQuiet` | `FlashSequence` |
| `confirmed-journal-binds`: a recovery by a confirmed journal skips the id step | `IdSettledBeforeWrite` | `FlashRecoveryForeign` |
| `confirm-over-read`: an id the module answers unlisted falls back to the person's label | `ProtectedButForLabel` | `FlashRecoveryForeignLabel` |
| `confirm-unheld-to-map`: a labeled module settles its id with any label, listed or not | `NoProtectedWrite` | `FlashRecoveryForeign` |
| `confirm-where-read-declared`: a listed id settles without the label being the source | `IdSettledBeforeWrite` | `FlashRecoveryForeign` |
| `end-skips-close`: a run wakes the module only when it wrote, not when it reset or burst | `EveryEndCloses` | `FlashSequenceLive` |
| `erase-before-journal`: a flash goes from its checks to the erase, skipping the journal | `EraseAfterChecks` | `FlashSequence` |
| `erase-id-outside-gate`: a start passes the gate with any routine id | `NoProtectedWrite` | `FlashSequence` |
| `file-reflash-keeps-journal-image`: a restore from a file keeps the journal's old image | `SendsJournaledImages` | `FlashRecovery` |
| `finish-skips-aside-wait`: a flash ends with its burst still queued | `NoBurstAfterEnd` | `FlashSequence` |
| `foreign-entry-needs-no-journal`: a foreign recovery is offered only with no journal at all | `NeverLockedOut` | `FlashRecoveryForeign` |
| `foreign-skips-id`: a foreign recovery starts with no id step | `IdSettledBeforeWrite` | `FlashRecoveryForeign` |
| `foreign-writes-unjournaled`: a foreign recovery writes with its journal not marked writing | `JournalCoversPartWrite` | `FlashRecoveryForeign` |
| `functional-past-other-held`: a first flash starts while another module is part-written | `OtherHeldStaysQuiet` | `FlashSequenceOtherHeld` |
| `gate-reads-plan-address`: the gate checks the plan's address, not the one in the request | `NoProtectedWrite` | `FlashSequence` |
| `gate-skips-boot`: the gate passes an erase of a claimed range outside the map | `NoBootWrite` | `FlashSequence` |
| `gate-skips-counter`: the gate passes a block one past the next unacked one | `NoBlockPastUnacked` | `FlashSequence` |
| `hardware-match-skipped`: a flash passes its checks with any hardware | `EraseAfterChecks` | `FlashSequence` |
| `hash-by-stamp`: a recovery takes the journal's file by its stamp, not its SHA-256 | `WritesJournaledFile` | `FlashRecovery` |
| `held-by-floor`: a flash whose erase went out and was refused is held only past its floor | `JournalCoversPartWrite` | `FlashRecovery` |
| `helper-after-floor`: the helper's download and start pass the gate after the erase | `HelperBeforeFloor` | `FlashSequence` |
| `helper-download-ungated`: the helper downloads to any address | `NoProtectedWrite` | `FlashSequence` |
| `helper-window-by-plan`: the helper downloads to its claim outside the RAM ranges | `NoProtectedWrite` | `FlashSequence` |
| `hold-bit-at-erase-answer`: the hold bit sets at the erase's answer, not as the gate passes | `ClearBitCloseIsClean` | `FlashRecovery` |
| `journal-fail-unexcused`: a recovery goes on over sectors a check compared that the failed journal couldn't record | `ResumeSkipsNoCheckedSector` | `FlashRecovery` |
| `journal-removed-past-floor`: a run that failed after its erase went out removes its journal | `InterruptedRecoverable` | `FlashSequence` |
| `journal-sector-unchecked`: a recovery starts from a journal whose sectors are outside the map | `NoProtectedWrite` | `FlashRecoveryRogueJournal` |
| `journal-wait-forever`: a run waits for a journal writer that failed past the floor | `RunsEnd` | `FlashRecoveryLive` |
| `keyoff-answer-keeps-count`: an answer during the key-off polls keeps the silent count | `KeyOffByRule` | `FlashSequence` |
| `keyoff-silent-from-first`: the key-off polls count silence before the module was ever heard | `KeyOffByRule` | `FlashSequence` |
| `keyoff-start-outlasts-polls`: a starting application leaves as many polls unanswered as a key-off takes | `KeyOffIsReal` | `FlashSequenceStart` |
| `keyoff-two-polls`: two silent polls, not three, are a key-off | `KeyOffIsReal` | `FlashSequence` |
| `last-mark-fail-untold`: a last journal mark that failed leaves no word of it | `PreFloorClean` | `FlashSequence` |
| `map-as-deny-list`: the gate passes any claimed range that is not a declared boot range | `NoProtectedWrite` | `FlashSequenceSplitBoot` |
| `map-skips-erase-unit`: the gate checks an address, not the whole erase unit around it | `NoProtectedWrite` | `FlashSequenceWideUnit` |
| `prefloor-fail-marks-writing`: a run that failed before its erase keeps its journal writing | `PreFloorClean` | `FlashSequence` |
| `read-back-unjudged`: every read-back answers as matching | `WrittenIsWhole` | `FlashSequence` |
| `ready-past-floor`: a flash that failed past its floor marks its journal ready | `JournalCoversPartWrite` | `FlashRecovery` |
| `recovery-needs-the-app`: a recovery starts only on a module whose image is whole | `RecoveryEnds` | `FlashSequenceLive` |
| `recovery-skips-helper`: a recovery starts at the erase, skipping the kernel helper | `RecoveryCompletes` | `FlashRecoveryLiveClean` |
| `reflash-keeps-journal-image`: a flash over a journal keeps the journal's old image | `SendsJournaledImages` | `FlashRecovery` |
| `refusal-acks-block`: a refused block counts as acked, so the resend may skip it | `NoBlockPastUnacked` | `FlashSequence` |
| `reset-before-check`: a run that failed its check is no longer held and resets | `ResetAfterCheck` | `FlashSequence` |
| `reset-when-held`: a held run resets the module | `ResetAfterCheck` | `FlashSequence` |
| `reset-without-entry`: a run that entered nothing of its own sends the reset | `UnmatchedFirstSendsNothing` | `FlashSequence` |
| `retarget-keeps-images`: a recovery by another file keeps the old images in the journal | `SendsJournaledImages` | `FlashRecovery` |
| `return-during-wake`: the return goes out beside the close during the wake | `ReturnAfterWake` | `FlashSequence` |
| `routine-ungated`: the gate passes every routine | `WireInMap` | `FlashSequenceRoutine` |
| `start-before-download`: the helper's start passes the gate before its download | `NoProtectedWrite` | `FlashSequence` |
| `start-id-is-erase`: the erase routine's id counts as a start id | `NoProtectedWrite` | `FlashSequence` |
| `wake-never-gives-up`: the close never gives up on a silent module | `CloseEndsWhenSilent` | `FlashSequenceLive` |

`scripts/tla_check.sh --shard=K/N` deals the checks and mutants among N jobs by its `cost` table (each one's seconds on CI; one not in it counts 3 s), so every one runs in one job; a check that takes 10 s or more on CI gets a row.
