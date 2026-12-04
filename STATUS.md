# Havne: Project Status

**Version:** v0.9.0 (2026-11-21). **Next:** v0.9.1, a vehicle's plugins read together and the conversation tier. [![CI](https://github.com/erickramer42/havne/actions/workflows/ci.yml/badge.svg)](https://github.com/erickramer42/havne/actions/workflows/ci.yml)

Havne reads a car's ECUs through an OBD-II adapter and shows, records and exports what they say. It runs on Windows, Linux and Android, and builds for macOS and iPhone (launched in CI and on one iPhone), with `havne-cli` and a Python package over the same core. It reads only: nothing it sends changes a module's memory or settings, apart from clearing trouble codes when asked.

This file is the present state: what works, how far it's verified, what's planned and what's known to be wrong. How it fits together: [docs/architecture.md](docs/architecture.md). Why: [docs/adr/](docs/adr/README.md). What each release changed: [CHANGELOG.md](CHANGELOG.md). Safety and legal caveats: [DISCLAIMER.md](DISCLAIMER.md).

## At a glance

| Area | Where it stands | More |
|---|---|---|
| Adapters | ELM327 and STN over USB, WiFi and Bluetooth (Android); J2534 on Windows, 32- and 64-bit drivers each in its own process; SocketCAN on Linux (listening; requests on a virtual bus); the demo car and replays everywhere | [elm327.md](docs/elm327.md), [j2534.md](docs/j2534.md), [linux.md](docs/linux.md) |
| What it reads | Every linear OBD-II PID, packed several to a request; trouble codes, readiness, the freeze frame and clearing; the VIN and module identification; manufacturer DIDs through signal files and plugins, up to 32 modules, 1024 requests for each module and 1024 asked at a time (a set that derives more is asked only what is picked: the ranked signals, the dashboard's gauges, the ticks; the pick does not yet decide which modules are open, so a set past an adapter's filters fails its connect) | [signal-files.md](docs/signal-files.md), [ADR-0052](docs/adr/0052-plugin-framework.md) |
| Your own signals | Signal files with computed signals (functions, comparisons, chains); one plugin store for every import, OBDb sets included, picked per vehicle | [ADR-0062](docs/adr/0062-computed-grammar.md), [ADR-0064](docs/adr/0064-one-store.md) |
| Live and the Dashboard | Live's table and chart with pause; a Dashboard built from eight kinds of gauge, saved per phone and desktop, exported and loaded; Dark, Light and two Night looks | [architecture.md](docs/architecture.md#the-ui-layer) |
| Conditions and alerts | Condition files judged on the frames' own time; a banner, colored values and on Android a tone; armed recording that writes a window when a condition fires | [condition-files.md](docs/condition-files.md), [ADR-0063](docs/adr/0063-conditions.md) |
| Recordings | Every frame and value, with the link's health and reply timing; a viewer with chart panes, cursors, statistics, pulls and cruises, and comparison; CSV, pcapng and folder exports, scrubbed for sharing; CSV and candump imports; a health report | [ADR-0049](docs/adr/0049-recordings-in-core.md), [ADR-0054](docs/adr/0054-exports-and-imports.md) |
| `havne-cli` and Python | Every session, recording, export, condition and plugin command the app has, as JSON lines; Python's `havne` package over the same C ABI, as wheels for Windows, Linux and macOS | [ADR-0031](docs/adr/0031-command-line-client.md), [ADR-0053](docs/adr/0053-python-bindings.md) |
| Platforms | Windows (zip), Linux (AppImage, `.deb` and tarball for x86_64 and 64-bit ARM), Android 12+ (APK); macOS on Apple silicon (a zip; launched in CI, unvalidated on a person's Mac); iOS (an unsigned `.ipa` for sideloading; runs on the Simulator and has launched on one iPhone) | [linux.md](docs/linux.md), [macos.md](docs/macos.md), [ios.md](docs/ios.md), [docs/development.md](docs/development.md) |

**Verified:** 3491 tests on Windows and the cross-arch subset (127) at v0.9.0, CI on Windows, macOS and Linux with sanitizers and fuzzing ([testing.md](docs/testing.md)). On hardware: three adapters (the VX over J2534 and as an ELM327, the MX+ over Bluetooth, a USB2CAN on SocketCAN) and one car; the phone app on one phone. Not yet: 29-bit addressing, a real 64-bit J2534 driver, other vendors and cars ([bench-prep.md](docs/bench-sessions/bench-prep.md)).

**v0.9.0, the latest release:** a profile sized for a whole car (up to 32 modules a session), the viewer's panes chosen by hand, the Dashboard's presets and a plugin's pages, computed signals you write, a hold that stops the VX losing a second module's replies, a module that stops answering no longer slowing the others, and a simulated car of many modules. **Next, v0.9.1:** a vehicle's plugins read together in one session, and the conversation tier (security access, the safety gates and the write mechanics behind them, [ADR-0066](docs/adr/0066-conversation-tier-and-write-gates.md)). [Roadmap](#roadmap).

---

## BENCH prep

The assumptions in the J2534 and ELM327 code that only real hardware
can confirm, each with its evidence, are in
[docs/bench-sessions/bench-prep.md](docs/bench-sessions/bench-prep.md);
every session walks it. Every item is settled for the adapters on
hand but these: 29-bit addressing (#4, the car is 11-bit), what sets
the VX clock's zero (#5), the VX's serial port on Windows without
OBDX's INF (#11), response pending (#17), the VX's WiFi while
its USB port is held (#20, in part), a BLE adapter (#25), a real CAN controller that sends with
one-shot mode (#32), a sleep on a Linux
machine (#27), and a busy bus through the surrogate (#34), and a talk's reply through the VX (#37). Any other adapter starts the list again.

## Known issues and technical debt

These numbers are stable IDs, and code and docs refer to them. When
an issue is resolved it is removed, and its number is not reused.

- **#2. The iOS app is unvalidated, and no tests run on a phone.** CI
   cross-builds an unsigned iOS arm64 device build and, on request,
   launches the app on the Simulator and screenshots it
   (`ios-simulator-smoke`); it has launched on one device (a tester's
   iPhone, sideloaded; no adapter, so no session was tried:
   [2026-11-17-ios](docs/bench-sessions/2026-11-17-ios.md)). Each
   release's `havne-X.Y.Z-ios-arm64-unsigned.ipa`, and each CI run's
   `havne-ios-arm64-unsigned` artifact, can be sideloaded with a
   tester's own Apple ID ([docs/ios.md](docs/ios.md)). The Android app has run on one phone (Android 16) and one
   car, with the MX+ over classic Bluetooth, in the background and with
   the screen off ([2026-10-28-android-11](docs/bench-sessions/2026-10-28-android-11.md),
   [2026-10-29-android](docs/bench-sessions/2026-10-29-android.md));
   no BLE adapter has. Neither platform runs the suite: cross builds
   set `BUILD_TESTING=OFF`, so the phone is checked by its run sheet
   ([android-phone-runsheet.md](docs/bench-sessions/android-phone-runsheet.md)).
   The app needs Android 12 or later; CI uploads the Android build's
   debug APK, and each release carries one signed with the release key
   ([ADR-0030](docs/adr/0030-signed-android-releases.md)).
- **#6. The session API is single-caller by contract.** Each session has
   one caller: the bridge in the app, `havne-cli` in its own process
   ([ADR-0031](docs/adr/0031-command-line-client.md)). Two front ends
   sharing one session would need more.
- **#13. The picker treats one registry entry as one device.** Multiple
    adapters behind one vendor DLL can't be told apart. They would be
    selected through `PassThruOpen`'s `pName` argument, which the
    loader passes as `nullptr`, meaning the default device.
- **#20. Pointer-bearing ioctls (`FAST_INIT`, `FIVE_BAUD_INIT`) are out of
    contract** and refused at both ends. That is fine for ISO 15765,
    since those are ISO 9141/KWP init calls. If a BENCH device needs
    them, give them a dedicated wire form rather than relaxing the
    whitelist.
- **#29. The iOS simulator smoke depends on Intel macOS runners.** Qt
    6.12's iOS simulator libraries are x86_64 only, so
    `ios-simulator-smoke` runs on `macos-15-intel`, where the simulator
    runs natively. GitHub has announced the end of Intel macOS runners
    for Fall 2027. The options after that are an arm64 runner with
    Rosetta plus the universal iOS platform (a large download on every
    run), or Qt's arm64 simulator libraries if Qt ships them. Apple is
    also winding down Rosetta, so the first option has its own end
    date.
- **#41. Through the OBDLink MX+, a listening session hears Single
    Frame replies only.** The MX+'s monitor misses every frame that
    follows another within about 1 ms: another tester's Flow Control
    and the ECU's Consecutive Frames after a First Frame. A multi-frame
    reply never completes, so it is dropped and nothing is delivered for
    it. No setup tried changes that (`AT CAF0` or `CAF1`, `AT CFC0`, with
    or without `AT CRA`, `AT MA` or `STMA`, `STCSEGR1`, `STCMM2`), and the frames
    are on the bus: a SocketCAN listener on the same splitter hears
    them (BENCH prep #19,
    [2026-11-04-two-ecu-car](docs/bench-sessions/2026-11-04-two-ecu-car.md),
    [2026-11-05-two-ecu-car-rerun](docs/bench-sessions/2026-11-05-two-ecu-car-rerun.md),
    [2026-11-11-monitor-car](docs/bench-sessions/2026-11-11-monitor-car.md)).
    A listening session needs no flow control, so its setup still
    turns it off (`AT CFC0`). Untried: `STCMM1`, which acknowledges on
    the bus, and `STM`'s filters. To listen to
    multi-frame replies, use a SocketCAN controller in listen-only mode,
    or the VX in ELM mode, which hears them (BENCH prep #19,
    [2026-11-08-linux-car](docs/bench-sessions/2026-11-08-linux-car.md)).
- **#42. Through the OBDX Pro VX, a second module's reply can be lost
    while the first module's segmented reply comes in.** On the test
    car, a session asking the engine (0x7E8) and a second module
    (0x7E9) lost 22% of the second module's single-frame replies with
    the engine's `obd2` requests packed, and 1.1% with `?pack=0`; nearly
    every lost one was due within 30 ms of a 0x7E8 reply of several
    frames. Each write was accepted and no reply came late; with one DID
    asked of each module, and through the MX+, none was lost
    ([2026-11-06-own-signals-car](docs/bench-sessions/2026-11-06-own-signals-car.md),
    BENCH prep #35). The lost replies are on the bus: a SocketCAN
    listener on the splitter recorded every one, and with one DID on
    each module, the engine's reply segmented, the VX lost about a fifth
    ([2026-11-11-monitor-car](docs/bench-sessions/2026-11-11-monitor-car.md)).
    The request goes out again on its next turn, so a
    signal still updates, less often. For a session that asks two
    modules through the VX, `?pack=0` keeps the losses near 1%. On
    2026-11-18, with the engine's DID asked 84 times a second, the VX
    delivered 55% of the second module's replies (596 of 1,082 on the
    bus), against 76% on 2026-11-11
    ([2026-11-18-pacing-car](docs/bench-sessions/2026-11-18-pacing-car.md)).
    **The hold, confirmed on the car:** with two or more modules
    through the VX, no other module is asked while one module's reply
    comes in segments, and the modules waiting share the bus by signal
    (`?hold=0` switches it off,
    [ADR-0065](docs/adr/0065-car-sized-profile.md)'s appendix). The fake
    DLL and the pacing model show it losing no reply, and on the car
    with the hold on, 0 of 46,005 second-module replies were lost across
    three modules in 5 minutes, against 29-33% with `?hold=0`
    ([2026-11-22-car-gate](docs/bench-sessions/2026-11-22-car-gate.md),
    BENCH prep #35). The VX's firmware 1.1.10.426 loses them too: on a
    desk bus with the simulated car, 25-30% of the second module's
    replies with `?hold=0` and none with the hold
    ([2026-11-28-desk-sim-42](docs/bench-sessions/2026-11-28-desk-sim-42.md)).
    Firmware 1.1.12.447 keeps the loss and makes it rare: on the same
    desk bus, about 1.1% with `?hold=0` (101 of 9,292) and 0 of 11,067
    with the hold; every reply lost still ended under the engine's
    segmented one
    ([2026-12-04-desk-vx-fw447](docs/bench-sessions/2026-12-04-desk-vx-fw447.md)).
    The issue stays open until a car run on 1.1.12.447 (T6, v0.9.2); the
    hold stays on by default, and whether it should once that run is in
    is a v0.9.2 question.
- **#43. On a phone with gesture navigation, leaving the drive view
    takes three back swipes.** The view hides Android's bars, and
    Android spends the first swipe from the edge showing them; the
    second shows Havne's controls, as Back does in the view
    ([ADR-0059](docs/adr/0059-drive-view.md)), and the third leaves.
    With three-button navigation it takes two presses. A tap on the
    gauges, then **Exit drive**, leaves at once in either mode. Checked
    on the test phone (Android 16) with the mock.
- **#50. The macOS app is unvalidated.** CI builds it, signs it ad hoc
   and launches it on a runner (`macos-smoke`: still running after
   30 s, `mock://demo` connected by a synthetic click, with
   screenshots), and each release carries it as a zip
   ([docs/macos.md](docs/macos.md)); no person has run it on a Mac.
   It is not notarized, so the first open goes through Privacy &
   Security > Open Anyway. Intel Macs are not built for. A USB serial
   or WiFi ELM327 is untried on macOS
   ([BENCH prep #41](docs/bench-sessions/bench-prep.md)).

## Roadmap

| Version | Scope | Status |
|---|---|---|
| v0.7.0 | The dashboard and the UI: gauges built by hand from a library, an analysis log and a wide CSV, import in the app, themes for the dark, a phone-first Settings | Released |
| v0.7.1 | A more modern look, phone first: Night as its own control, the S2 look and shared controls, the phone's five tabs, joined panel and drive view, the viewer's Export, the log's minimum time between sweeps and reads in the extended session | Released |
| v0.7.2 | Finishing the Dashboard and signals: the desktop's gauges in the new design, undo in edit mode, a Light look, built-in layouts by what people watch, a signal file's dial range and warning levels, Python's exports and health report | Released |
| v0.7.3 | The analysis viewer: the log's navigation aids, chart panes with two cursors, a recording's statistics, Live's pause, and the phone pass's fixes | Released |
| v0.7.4 | Follow-ups on v0.7.3's theme: a Dashboard layout exported and loaded, more gauge colors, every plugin variant offered for a vehicle, the viewer's difference trace, the demo car under obd2, and Android's own document picker | Released |
| v0.8.0 | Conditions: a condition file judged in a session, alerts in the app (banner, tone, colors, the Alerts page), armed recording, one plugin store for every import, a fuller grammar for computed signals, and a request budget of 1024 | Released |
| v0.9.0 | The whole car's groundwork: a profile sized for every module (up to 32), keys for signals, computed signals, the viewer's and the Dashboard's work (a plugin's pages among it), a hold that stops the VX losing a second module's replies, the simulated ECU answering as a car of many modules, and the conversation tier's sandbox as built and inert | Released |
| v0.9.1 | The whole car's read and the conversation tier: a vehicle's plugins read together in one session (a signal set of your own, an OBDb import and `obd2`), the modules opened by what is picked, sessions a plugin declares, the desktop staying awake while a session is up, and the fixes held over from v0.9.0; a plugin's own conversation with a module (security access to unlock reads among it), built behind safety gates before any write mechanics: gates for an original copy of the calibration, write-flow safety and a legal record; then the write mechanics behind those gates as a declarative UDS plan, proven on the simulated ECU, whether a public build carries them decided once the gates are built | Planned |
| v0.9.2-v0.11.0 | v0.9.2, writes over more transports behind the same gates: a WiFi or Bluetooth network adapter, J2534 on Linux through a library named by path, and DoIP. v0.10.0, discovery: listening to the whole bus, and the rest of a plugin's conversation, with the write sequence a plugin's sandboxed code supplies (ADR-0066 section 3) and a second simulated bootloader, a non-UDS protocol on CAN, to prove it. v0.11.0, the scan tool, the last feature release | Planned |
| 1.0.0 | The finished reader: the features above frozen and hardened, full featured on Windows, Linux and Android | Planned |

Versions follow semantic versioning
([ADR-0048](docs/adr/0048-semantic-versioning.md)): each feature
release raises the minor number; a patch carries fixes and follow-up
work on its minor's theme, and never breaks the C ABI, `havne-cli`'s
schema or a plugin format (ADR-0048's appendix "what a PATCH may
carry"). Earlier releases are in [CHANGELOG.md](CHANGELOG.md). The
planned releases are in order, each with the scope its row names; a
release's detail comes in here when its work starts.

### v0.8.0: conditions

For people who want a log or a warning to start from the car's own state. A feature release: the C ABI grows, append-only (`ecuio/conditions.h`, the plugin wrap calls, `ECUIO_RECORD_ARMED`).
- **Built:**
  - a condition file (`docs/condition-files.md`, [ADR-0063](docs/adr/0063-conditions.md)): signal and link terms judged on the frames' own time, read and checked by `havne-cli conditions check`, `havne.ConditionSet` and the JSON Schema; a recording keeps its conditions and the viewer draws them;
  - alerts in the app: the Alerts page, the banner on every page and in the drive view, colored gauge and Live values, and on Android a tone;
  - an armed recorder that writes a window for each `record` condition (`havne-cli log --armed`, Python's `Recorder(armed=True)`, the app's Armed button);
  - one plugin store: every import is a plugin, with one list and one Import on Settings, Signals, the vehicles' earlier signal files moved at the first start ([ADR-0064](docs/adr/0064-one-store.md)), and `havne-cli plugins wrap`, `put` and `drop`;
  - signal files in format 2: functions, comparisons, `if`, `all`, `any` and chains of computed signals up to 8 deep ([ADR-0062](docs/adr/0062-computed-grammar.md));
  - a request budget of 1024 and a default pick of ranked signals, so an OBDb import of a whole car's set keeps its signals ([ADR-0051](docs/adr/0051-signal-files.md), [ADR-0056](docs/adr/0056-analysis-log.md)).
- **Verified:** the Windows suite and the cross-arch subset on `dev`'s tip; the app on the test phone with the mock (the store's migration, the one list, the looks), not on a car. Conditions have run against the simulated car and recordings only.
- **Left for v0.9.3:** the live checks as terms and `ecuio_recording_evaluate` (ADR-0063).

### v0.9.0: the whole car

A feature release: the C ABI grows, append-only except the recording format and the signal set's layout, which break ([CHANGELOG.md](CHANGELOG.md) "0.9.0" lists each).
- **Built:**
  - a profile sized for a whole car: up to 32 modules a session, a plugin variant's files read together, and a session that asks only the signals picked when a set derives more than 1024 requests ([ADR-0065](docs/adr/0065-car-sized-profile.md));
  - a signal's key, so two signals of one name stay two: recording format 4, `--signal` and the viewer, a vehicle's ticks and Compare's pairs by key, and a validator that takes a repeated name;
  - computed signals written in the signal form, and `havne-cli signals expr`;
  - the conversation tier's first part ([ADR-0066](docs/adr/0066-conversation-tier-and-write-gates.md)): the sandbox that runs a plugin's module, tier 2's service ceiling, a request longer than a frame on SocketCAN and J2534, the key's window between a security-access seed and its key, the simulated ECU's security access (strict, for the tests), the manifest's format 2 read at load, and the count of failed security-access attempts with its store on disk, which keeps a delay across a restart. Core reads such a plugin's manifest and module; no module binds, so such a plugin is data only, and the app's store takes it and shows nothing of the tier;
  - a plugin may carry Dashboard pages (ADR-0052's appendix on pages): core, `plugins check`, the bridge's store entries and the Dashboard's Add page list, which copies a page into the user's book. Replace this page offers presets only;
  - the hold for Known Issue #42 (`?hold=0` switches it off), a scan that asks a lost DID once more, and the surrogate's one-frame read;
  - a module that stops answering is asked one request on a backoff (0.5, 1, 2 and 4 s, then every 5 s) while another module answers, its lists settled unanswered until it answers: one rule for every requesting transport ([ADR-0065](docs/adr/0065-car-sized-profile.md)'s appendix of 2026-11-21);
  - the ELM327 wire log says when the machine slept with a request out, in place of the 5 s quiet line;
  - the simulated car: faults, a pace, a busy module and a shared bus for each module, and `example-car`, a made-up car of 18 modules.
- **Verified:** the Windows suite and the cross-arch subset, and CI's other jobs, against the simulated ECU and the fakes. The pacing model matches the car's runs of 2026-11-18 within 10% (the MX+ within 5%). The release was tagged only once its release candidate had run in the car with every gauge updating at its rate: on the phone with the MX+ (the transmission gauge on the four-channel Dashboard) and on the laptop with the VX and the hold on, with the quiet-module check (a module the car doesn't have, asked beside the engine ECU's signals, is asked after 0.6, 1, 2 and 4 s and then every 5 s, and the engine's signals keep their pace). A module switched off and on again during a session has not been tried on a car.
- **Left:** Narrator's speech on Settings > Signals' variant button (its keys, Narrator's commands and scan mode pass); TalkBack's on the phone, for a mock-only run.

### v0.9.1: the whole car's read and the conversation tier

The conversation tier is v0.9.1's; v0.9.0 ships what is built.
- **Built:** `?session=03` over many modules without keep-alives crowding out data; an export's make check that no longer fails the whole export on a make missing from vPIC's list; keeping the machine awake while a desktop session runs ([ADR-0033](docs/adr/0033-session-time-counts-sleep.md)); under the J2534 hold, a module that answers some rows and never others no longer holding a chosen segmented request for 100 ms on each unanswered row; and on a quiet module, Read again and a clear asked during its 5 s wait.
- **Planned:**
  - reading each module's own codes through UDS 0x19 (built: core, `havne-cli enhanced-codes`, Python's `read_all_module_codes`, and the Codes page's Enhanced codes section; a clear reads its targets fresh after each 04, and the Codes page reads their enhanced codes again), and a general UDS 0x14 clear (built: core, the simulated ECU and `havne-cli clear --uds`, against the simulated ECU only; the Codes page's per-module Clear codes... and Python's `Session.clear_module_codes`; the confirmation's listing of the modules the clear leaves unread is v0.11.0's);
  - the whole car's read: a vehicle's plugins merged into one set, modules opened by what is picked, the bridge and the store for it, a faster default, sessions a plugin declares, and the simulated car's last step;
  - the conversation tier after security access's attempts and their store: a conversation over the ops table, a plugin's module bound to its session, behind the consent gate (built: the fingerprint, the publisher block, the consent store, `havne-cli plugins consent` and `stream --unlock`, the app's consent screen and unlock dialog, Python's `ConsentStore` and `unlock()`);
  - the safety gates (built: gate 1's dump and its file, read once with every block checked, and gate 2's light envelope for a dump), then the flash as the declarative UDS plan (built: sector by sector with a write-ahead journal, judged by a copy that covers its ranges or the person's own restore confirmed, against the simulated ECU only), recovery, restore, and the multi-step plan with its UDS kernel-loader bootloader (built on the simulated ECU: the bootloader's opening, its timings and a plan's closing steps), each step proven on the simulated ECU before a car (the owner's go at each). Front ends (built): `havne-cli dump`, `flash`, `restore` and `recover`; Python's `Session.dump`, `flash`, `restore` and `recover`; the app's Copy memory..., Flash..., Restore... and Recover... on a module's Diagnostics card, a held module's band on every page, a question before a disconnect or quit mid-write, and Settings, Advanced's Backups (verify, export, import and remove a copy). A cancel stops a write only before its first erase in each.
- **The release gate:** the consent gate is in: a conversation-tier plugin is data only until a person has consented to its version, on an ELM327, J2534 or SocketCAN car link (a vcan link asks none), pinned by tests. The running app's consent-then-unlock flow over a plugin that unlocks has not been looked at.

### The iPhone and Mac downloads

Each release from v0.9.1 publishes `havne-X.Y.Z-ios-arm64-unsigned.ipa`
and `havne-X.Y.Z-macos-arm64.zip` with the other downloads
(provenance, the SBOM and the checksums), built by the workflows CI
runs on every commit (`ios-ipa.yml`, `macos-app.yml`). The release
checks read each bundle's version, that the `.ipa` carries no
signature and no provisioning profile, and that the Mac app's
signature is ad hoc with no Team ID and nothing in it links outside
it. The notes' Try it points at [docs/ios.md](docs/ios.md) and
[docs/macos.md](docs/macos.md). The gate for the `.ipa` was a tester's
launch on an iPhone ([2026-11-17-ios](docs/bench-sessions/2026-11-17-ios.md)).
The Mac app has no such run, and is published unvalidated so that
people can file issues on either platform.
- **Left:** a session on an iPhone (`mock://demo`, then a WiFi adapter,
  [BENCH prep #40](docs/bench-sessions/bench-prep.md)) and the first
  launch on a Mac (#41). No Apple Developer account stands behind
  either download: no Developer ID, no notarization, no TestFlight.

### 1.0.0: the finished reader

After v0.11.0 the formats freeze (the C ABI, `havne-cli`'s schema, the
plugin formats, the recording format) and the releases are fixes
alone, as 0.11.x: a second car and testers other than the developer,
every adapter class on a car, the release on a PC without Visual
Studio, Linux on real hardware, accessibility, and
hour-long runs on every transport. 1.0.0 follows once those runs are
filed and the 0.11.x releases have gone a stated stretch with no
high-severity issue: full featured on Windows, Linux and Android, as
much macOS and iOS as is manageable, with a signed Windows executable
and an installer that checks for updates. The write mechanics (security access, a dump, the
flash) come in v0.9.1 behind their gates (ADR-0066); the public write
product (map definitions, editors, tune management) is 2.0.

## Backlog

Work not placed in a release, one line each. An item moves into the
roadmap when it's placed. Defects and debt live under
[Known issues](#known-issues-and-technical-debt). **S** is a day or
less, **M** a few days, **L** a week or more or an ADR first.

### User interface

- **Per-signal unit overrides (S):** one quantity in the other system
  (deg F with km/h); whole-UI units are built
  ([ADR-0022](docs/adr/0022-display-units.md)).
- **In-vehicle displays, Android Auto and CarPlay (L, research
  first):** a native front end over the C ABI, only if a live-gauge
  app qualifies.

### Vehicle coverage

- **A scanned DID answered "response pending" on a real adapter (S):**
  tested against the fake only; needs an ECU that sends it (BENCH prep
  #17).

### Performance

- **`FrameListModel` inserts a row per frame (S):** one
  `beginInsertRows` for each frame of a delivery; a batch insert would
  signal the view once. Measure first
  ([docs/testing.md](docs/performance.md)).
- **Full signal sets at full rate (L):** left is the bridge's 4 KB copy
  per frame ([docs/testing.md](docs/performance.md)).

### Toolchain

- **A Release iOS build may link Qt's `qmltooling` plugins (S):** check
  whether the `.ipa` carries them and, if so, exclude them with
  `qt_import_plugins(havne EXCLUDE_BY_TYPE qmltooling)`; needs a CI run
  and an Apple kit.
- **The next type2-runtime pin (S):** the steps are in
  [docs/packaging.md](docs/packaging.md) ("A new runtime pin"); the
  newer runtime would take the release that unpacks into a 0700 folder.

- **C++20 baseline (M, an ADR first):** `std::span` and `std::format`
  against older toolchains dropping out; low priority.
