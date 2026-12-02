# Engineering log

History and lessons learned, oldest first. This is the record of how
the project got here. The current state is in
[STATUS.md](../STATUS.md), and the decisions themselves are in
[adr/](adr/README.md).

Until 2026-10-15, STATUS.md also carried the long per-milestone
narratives. The last version with that full text is
`git show 6aaf441:STATUS.md`.

## Milestone timeline

Dates are commit dates.

| Date | Milestone | Commits |
|---|---|---|
| 2026-09-29 | v0.1.0 skeleton: C ABI core, Qt 6 / QML shell, responsive layout | `35ef664` |
| 2026-09-30 | Multi-platform CI with the core test suite; Qt 6.12.0 LTS | `3e78b2b`, `ff4cf0b` |
| 2026-10-04 | Session-scoped callback API, mock transport | `6f2657b`, `e08b455` |
| 2026-10-05 | **v0.2.0**: bridge marshaling, sort proxy, live LogPage (tagged) | `7dbdcec` |
| 2026-10-06 | v0.3.0 Phase 1 (signal decode ABI), Phase 1b (mock signal emission) | `bb8eb4b`, `601b0b6` |
| 2026-10-07 | Phase 2: coalesced LiveView; backpressure corrected | `e0c4c31`, `b47687c` |
| 2026-10-10 | Phase 2 closed: per-signal history ring and strip chart | `a38b896` |
| 2026-10-13 | Phase 3 HARNESS tier: transport vtable, registry discovery, fake DLL, loader, session-integrated J2534 transport | `844f44e`, `1752fc9`, `9b33aeb`, `0fa4883`, `1cc3334` |
| 2026-10-13 | URI query parameters; SettingsPage device picker | `728533e`, `167ac88` |
| 2026-10-14 | Frame ABI redesign, close/destroy split, message-ID decode gate (`feat!`) | `d0fb07e` |
| 2026-10-14 | Phase 3 Parts 1-3: PE architecture annotation, x86 surrogate host, cross-arch verification, PE routing | `16e3aed`, `96acce9`, `5681ca7`, `d98792f` |
| 2026-10-14 | J2534-1 v04.04 types verification and fix | `046b320` |
| 2026-10-15 | Phase 3 Part 4: write/ioctl/filter relay through both backends | `6aaf441` |
| 2026-10-15 | Phase 3 Part 5: transport adoption ([ADR-0012](adr/0012-j2534-transport-adoption.md)) | `161af4a` |
| 2026-10-16 | Issue #22: async bridge connect; surrogate pipe-first startup | `eacf1d0` |
| 2026-10-16 | Issue #22 + IoCtl export-spelling fix; first real-vendor session (VX connect cycle) | `eacf1d0` |
| 2026-10-16 | First formal BENCH session: OBDX Pro VX, quiet bus, filter shape accepted, soak clean | `e60325b` |
| 2026-10-17 | Issue #24: surrogate vendor-call serialization, single disconnect; IoCtl dllexport strip; GetDisconnectCount hook | `1a75862` |
| 2026-10-17 | ADR-0013 slice 1: profile registry, raw profile, bridge decoupling (#21 closed) | `57d7fcf` |
| 2026-10-18 | ADR-0013 slice 2: obd2 signal set, multi-PID scheduler, drain budget (formerly #25) | `8305420` |
| 2026-10-19 | ADR-0013 slice 3: profile-declared channels; bare-URI filter derivation | `c5cc6f7` |
| 2026-10-19 | Win32 surrogate auto-deploy from sibling build-win32 | `c5cc6f7` |
| 2026-10-19 | Single-threaded surrogate, batched `OP_READ`, ring retired ([ADR-0014](adr/0014-single-threaded-surrogate.md)); read-status split in both backends (#11 partial); #17 resolved by removal | `0b43261` |
| 2026-10-19 | Surrogate replies to shutdown (#27); missing exports named again; `REG_EXPAND_SZ` expansion; job assignment checked | `4b1635d` |
| 2026-10-19 | Timeout-tagged read batches delivered (#26); surrogate open path hardened; timestamped, change-only child log; ID-0 presence flags | `37d770d` |
| 2026-10-20 | Link health (#11): growing hard-failure backoff, canonical error code, probe writes in both request modes, spec-mode fake; bridge `linkState` and value freshness; LiveView banner, Home and Settings state, "—" for never-arrived signals | `5924214`, `b100029`, `a7975fe` |
| 2026-10-20 | Scripted mock drive cycle: warm-up, 2nd- and 3rd-gear limiter pulls, quarter-mile run (#9 closed) | `c0b102d` |
| 2026-10-20 | CI on all five targets: Linux full build; Android arm64 and iOS device cross-builds; iOS Simulator launch smoke with screenshots, on pull requests and on request (#3 closed; #30 opened and resolved the same day) | `4dd15ca`, `a430af7`, `923f479`, `f282275`, `4be8ba5`, `a0f5c0f` |
| 2026-10-20 | Code review 2026-10-20 fixes: vendor message counts ignored under hard errors (finding 1), surrogate open diagnostics name the stalled stage (finding 3), `?poll=` outranks the profile's rotation (finding 12), the Log page's ID column binds the real `arbId` role (finding 13) | `6420f09`, `5ec331c`, `90020bd`, `1674f5c` |
| 2026-10-20 | Code review 2026-10-20 follow-up: stale dimming driven by the model's `ageMs` (finding 14); one health machine for reads and writes, with `QT_ERR_REQUEST_FAILED` latched by failed writes, hard read failures first, unmatched frames read as quiet, one quiet debounce that clears the backoff, and backoff growth pinned (findings 4-7, 15, 17) | `7e9bd5e`, `946bdf5` |
| 2026-10-20 | One timestamped session log for the surrogate's client and child (#23 closed); a per-spawn log for a concurrent session (finding 9); `OP_OPEN` tells an exiting child from a blocked vendor; merged via PR #11 | `995519b` |
| 2026-10-20 | UI for `QT_ERR_REQUEST_FAILED` (a `requests` link state); link-state color and label centralized in `Theme`; every test that arms a fake knob clears all of them | `da3aa57`, `3c28b63`, `25d0a6f` |
| 2026-10-20 | Dashboard: analog, ring, digital and bar gauges with shift lights and peak hold, fed by name through `SignalHub`; merged via PR #12 | `40e51ce` |
| 2026-10-21 | Present-tense comment sweep; docs/architecture.md | `4fd6633` |
| 2026-10-21 | `obd2` gains MAF (PID 0x10) and a fourth temperature, first as PID 0x5F, then corrected to engine oil temperature (0x5C); the mock set gains MAF and oil, and its frames become 12-byte CAN FD | `bc1ee8c`, `9b71174` |
| 2026-10-21 | Live: the list scrolls, trace colors key to model rows, and each row's swatch is the legend; LogPage role names pinned | `e119656`, `10bfea6` |
| 2026-10-21 | Windows Qt install: aqtinstall pinned to a master commit, 7-Zip extraction, install root created first (#1 closed) | `51f1b0d`, `94e16a1` |
| 2026-10-21 | Oldest-first log follows the tail; drop reports move to the coalesce tick (#5 and #7 closed) | `523cf28` |
| 2026-10-21 | Dashboard header shows link state through `Theme`; tach red zone from 6800 rpm; chart series palette in `Theme` | `6807e93` |
| 2026-10-21 | The stash conflict committed in `6807e93` resolved (every app build had failed); series palette reordered so red comes last | `55373f4`, `105d3cd` |
| 2026-10-21 | The failure backoff clamped at its 5 s cap (#35 closed) | `d1c20c0` |
| 2026-10-21 | Opt-in per-message payload logging in the surrogate session log | `ac6452d` |
| 2026-10-21 | `?poll=0x00` reads the supported-PIDs bitmap; 29-bit channels connect 29-bit (#34 closed); a wedged surrogate child fails fast | `9c3ef16` |
| 2026-10-21 | Sessions start on the GUI thread, so closing mid-connect leaves nothing running (#32 closed); unsubscribed rows keep updating (#31 closed) | `4a86231` |
| 2026-10-21 | UI/UX review pass: Settings is the only connect flow; Theme palette, mono family and page margin; chart value labels, seconds axis and flat-trace lanes; Log `s.mmm` times, Pause and order toggle; display names, units and decimals from core; merged via PR #16 | `8a5e2b5` |
| 2026-10-21 | `scripts/verify.sh`: both trees, the suite and the cross-arch subset in four lines; a `smoke_only` manual CI run | `3a187c4`, `90e57c6` |
| 2026-10-21 | Request engine design ([ADR-0015](adr/0015-request-engine.md), Proposed) | `ea6e4c9` |
| 2026-10-21 | Disconnect tears down off the GUI thread, with "Disconnecting..." on every connection surface (#33 closed) | `ebfa918` |
| 2026-10-21 | Hygiene pass: a private surrogate pipe passing one inherited handle; UTF-8 paths, UTF-16 at every Windows call; a validator that accepts exactly what the decoder decodes; registry validation and unregister; one URI query grammar; warnings on for every target; prefixed status and ID names; the `Bridge` QML singleton | `cd7ef50` |
| 2026-10-22 | The core's C ABI takes the `ecuio_` prefix; the app keeps the product's name ([ADR-0001](adr/0001-qt-free-core-c-abi.md), appendix of 2026-10-22) | `f07c013` |
| 2026-10-22 | Signal definition layout ([ADR-0016](adr/0016-signal-definition-layout.md)): value kinds and explicit byte order, `double` decode with 16-bit lengths, 3-byte mux keys, a set layout version, zero-checked reserved room, and validation that names the failing element; one Mode-01 key test for enrolment and request routing | `0ae8024`, `6337b6f`, `d809cb7`, `5735dd6` |
| 2026-10-22 | A surrogate built from other shared headers is refused at `OP_OPEN`: a configure-time fingerprint of the two headers (#19 closed) | `c029caa` |
| 2026-10-22 | Vehicle-session prep: each spawn keeps the session log it replaces (the newest 50); the Log table sorts by arrival and starts empty on connect; activity-log lines carry times | `6f84571`, `839b176` |
| 2026-10-22 | Session recording ([ADR-0017](adr/0017-session-recording.md)): every frame, decoded value and activity line per connect; `frames.csv` is the replay format | `f590613` |
| 2026-10-22 | Quiet-bus BENCH run of the vehicle session's URIs with recording on: requests failing and quiet on the VX; its timestamps are microseconds and its empty read is `ERR_BUFFER_EMPTY` ([session sheet](bench-sessions/2026-10-22.md)) | build `0a8beae` |
| 2026-10-22 | First read-only vehicle session: the engine ECU answers the `obd2` scheduler, `?poll=` and the PID bitmaps through the VX; values decode and track the cluster, meeting v0.3.0's tag conditions ([session sheet](bench-sessions/2026-10-22-vehicle.md)) | `9a2c2ee` |
| 2026-10-22 | The Dashboard fits a short, wide window (a wide arrangement), Settings scrolls, and the whole UI zooms (Ctrl + / Ctrl - / Ctrl 0), kept between runs | `0a94049` |
| 2026-10-22 | v0.3.0 released: the version string reads 0.3.0 | tag `v0.3.0` |
| 2026-10-22 | Request-engine groundwork: link health runs through both backends, the fake's control page reaching the surrogate child mid-session | `5961027` |
| 2026-10-22 | Request-engine groundwork: the fake models the OBDX Pro VX (`ECUIO_FAKE_VX`): held reads, `ERR_BUFFER_EMPTY`, TX indications, 4 ms replies, the no-ACK bus | `81798f3` |
| 2026-10-22 | Request-engine groundwork: indications no longer end a read on either backend, and `START_OF_MESSAGE` is skipped (Known Issue #28 closed) | `1f2570b` |
| 2026-10-22 | libFuzzer harnesses for the signal decoder and validators (`fuzz/`), built with MSVC locally or Clang in a CI job that runs each for 60 s | `14a43be` |
| 2026-10-22 | A failed connect says why: four status codes and `ecuio_last_error_detail`, with the vendor's `PassThruGetLastError` text on both backends ([ADR-0018](adr/0018-connect-failure-reporting.md)) | `65bae6d` |
| 2026-10-22 | A session says what it runs on: `ecuio_session_get_info` and the activity log's "Session:" line, with the adapter's battery and versions; the ioctl relay takes a capacity on both backends ([ADR-0019](adr/0019-session-info.md)) | `7263224` |
| 2026-10-22 | J2534 frames carry session time: the host's at the first frame, then the adapter's deltas across its 32-bit wrap (#12 closed) | `b3b1487` |
| 2026-10-22 | QML tests: `test_qml` (Qt Quick Test) runs the pages and the app's window against a real bridge, offscreen, the link-health surfaces through the fake; the `QtTune` module builds as a static library that the app and the tests both link; merged via PR #17 | `7ce28e4`, `1145d11` |
| 2026-10-23 | A contributing guide, the README's feedback section, and the OpenSSF Best Practices badge | `6068885`, `9f8f425`, `c093185` |
| 2026-10-23 | Small fixes: link health counts a write the vendor reports as unsent as failed, and its backoff ends at the first clean read (a silent bus after a hard failure read "Adapter fault" for 26 s); the surrogate child checks `OP_INJECT`'s length and refuses device and channel ops before open and connect; tests for ID 0 and a late `OP_READ` reply; Qt 6.12 required; Known Issue #8 closed | `7eb7af0` |
| 2026-10-23 | The J2534 helpers below the connect path take ADR-0018's codes on both backends: a vendor's refusal, a surrogate that stopped answering and a bad shape no longer read alike ([ADR-0018](adr/0018-connect-failure-reporting.md), appendix) | `76189e7` |
| 2026-10-23 | `ecuio_init` and `ecuio_shutdown` are documented as the optional no-ops they are, and the UI's init-failure paths, which could never run, are gone | `cf03331` |
| 2026-10-23 | The request engine ([ADR-0015](adr/0015-request-engine.md), accepted): requests derive from the defs, Service 01 and 0x22, and follow the replies, one out per channel, with a 100 ms wait and a 20 ms floor; one worker loop for the rotation, `?poll=` and passive receive, each draining what has arrived; registration caps a set at 128 requests; a frame for no channel counts as a quiet read, and a hard failure steps down to requests failing when reads recover (Known Issue #11 closed) | `91e2daa` |
| 2026-10-23 | The PID-support probe ([ADR-0015](adr/0015-request-engine.md) section 4, appendix): each ECU's supported-PID bitmaps before its rotation, requests dropped only on an explicit answer, the walk resumed when the link recovers, `?probe=0`; the activity log names each ECU and what it supports (`ecuio_session_get_channel_support`); create splits the URI query once and refuses unknown keys for every scheme | `fdb12e1`, `7d297b4` |
| 2026-10-23 | A frame carries a whole ISO 15765 message: `ecuio_frame_t` holds 4 KB, both J2534 read paths hand the transport the vendor's message untouched through one copy, a read's reply crosses the surrogate pipe at the length it needs, and `ecuio_profile_lookup` and `ecuio_session_send` take ADR-0018's codes ([ADR-0006](adr/0006-frame-abi-v0.3.md), appendix) | `4d4e13c` |
| 2026-10-23 | Text values: `TEXT` and `HEX` defs read a byte field as ASCII or hex pairs (`ecuio_decode_text`, `byte_length` in the def's reserved room), the signal model carries text rows, LiveView shows them unplotted, and the recorder writes them ([ADR-0016](adr/0016-signal-definition-layout.md) and [ADR-0017](adr/0017-session-recording.md), appendices) | `882b1a3` |
| 2026-10-23 | The `uds-generic` profile ([ADR-0020](adr/0020-uds-generic.md)): `?did=` names the DIDs (an ECU prefix, a type, a range), create builds a set the session owns, single DIDs are polled and ranges scanned once beside the rotation by the request engine, the found ones joining it; the support report and the ECU line carry the scan's counts; the mock answers the DIDs, so a QML test shows a text row; `fuzz_uds_query` | `9107312` |
| 2026-10-23 | Vehicle identification ([ADR-0021](adr/0021-vehicle-identification.md)): every requesting channel asks its ECU the VIN, calibration IDs and identification DIDs once, taking turns with the rotation; the text is formed in core, a report per channel crosses the C ABI, and the bridge logs one line per ECU once complete; `?identify=0`; the fake answers the list with FAKE values | `6107e98` |
| 2026-10-23 | Settings composes the URI: presets and device rows set the base, a profile row (default, `raw`, `uds-generic`) its query and a DID field `did=`, the field left editable and core's refusal shown in the error line; `QmlTest.settings` | `1ab2dd1` |
| 2026-10-23 | Settings' controls share one `idle` state, the device rows among them, so a row click can't rewrite the field under a connect in flight; the QML suite's cleanup waits for such a connect | `e4bb5c8` |
| 2026-10-23 | Settings reads a typed URI back into its choices (`profile=` sets the row, `did=` the DID field, the text left as typed) and composes by merging, so a click keeps every other query key and typed DIDs survive a trip through another profile; one profile list feeds the row, the hint and the composition; the DID field's validator admits the grammar's characters only | `882a674` |
| 2026-10-23 | The quiet banner says to check the ignition: on the first vehicle, ignition off read as quiet, and only the requests-failing banner mentioned it | `66ba702` |
| 2026-10-23 | The strip chart's layout moves out of the Canvas paint handler into the `ChartLayout` singleton, tested on synthetic series; with it, a gap past the stale threshold breaks a trace (the first vehicle's ignition cycle drew as ramps) and each trace's range has a minimum span in displayed digits (fuel level's one-count steps filled the plot) | `0cf2870` |
| 2026-10-23 | The discovery test demands a device where `ECUIO_EXPECT_J2534_DEVICES` says the machine has one; `scripts/verify.sh` sets it on Windows, so the dev machine's installed driver has to be found and the test can't pass vacuously there | `2639b42` |
| 2026-10-25 | The GUI thread's decode cost per frame, measured (`bench_bridge`): about 3 ns a def a frame, so 1000 defs at a full 500 kbit/s classic CAN bus take under 2 % of it; decoding on the worker is about per-sample time on the chart, not CPU ([testing.md](performance.md)) | `d063939`, `dbd672a` |
| 2026-10-26 | The replay transport ([ADR-0023](adr/0023-replay-transport.md)): `replay://` plays a recording's `frames.csv` back on every platform, paced and stamped by the recording's own session time, at a speed or `max`, looping on request; the bridge takes frames from the moment a session starts, says what a replay is and when it ends; a recorded mock session round-trips value for value, and the second vehicle session's engine start is a scrubbed fixture whose replay decodes the sheet's values | `43c4c9e`, `4c75308`, `6c2294d` |
| 2026-10-26 | Decoding on the worker ([ADR-0024](adr/0024-decode-on-the-worker.md)): core decodes each frame in its dispatch and hands a values callback one batch per frame with the frame's time; the bridge stages them from the worker, so a dropped frame keeps its values, and decodes nothing; the chart shows each value at its own time and keeps every window's lowest and highest (ADR-0005's appendix). The vehicle sessions' recordings replay to their own values, 24,632 of them | `ddcf095`, `92a09c3`, `0ea4126`, `e78ea57`, `6e6472a`, `8b3fa60` |
| 2026-10-28 | Android background sessions ([ADR-0029](adr/0029-android-background-sessions.md)): Qt's GUI loop kept running in the background, a `connectedDevice` foreground service with a wake lock while an adapter session is up, one Bluetooth socket connect at a time, and no drawing while the app isn't active (Qt 6.12's Android plugin deadlocked drawing for exposes after destroying the surface as the screen went off); the MX+ on the car held through the screen off with the app in front ([2026-10-28-android-11](bench-sessions/2026-10-28-android-11.md)) | `ee1db00`, `3d5b59f`, `bea2d48` |
| 2026-10-28 | QtTune is renamed Havne ([ADR-0001](adr/0001-qt-free-core-c-abi.md)'s appendix of 2026-10-28): the product's name only where a user or builder sees it (`havne.exe`, the window, the release zip, `HAVNE_*` options, the Android package `io.github.erickramer42.havne` with its version from `project()`), neutral names inside (`SessionBridge`, the `App` QML module, `app_*`); the earlier name's preferences copied once and its recordings folder listed beside the new one, landed first with both names equal | `a4c9ba9`, `a5b689a` |
| 2026-10-29 | v0.3.3 released: the Windows zip and, for the first time, a signed Android APK ([ADR-0030](adr/0030-signed-android-releases.md)); an rc dry run of the release workflow found apksigner 37's changed fingerprint line first, and its APK updated the test phone's local build in place | tag `v0.3.3` (`e9b8768`) |
| 2026-10-29 | v0.3.4's tooling: the simulated CAN bus (`vcan0` and the kernel's `can-isotp`) tested on CI's Linux runner, a C ABI check against the last release (`scripts/abi-check.sh`, libabigail), and a Linux AppImage that runs on Ubuntu, Arch and Kali; merged through the first pull request from `dev` | `e43eb6c`, `74e346c`, `5901d9c`, PR #28 |
| 2026-10-29 | `havne-cli` ([ADR-0031](adr/0031-command-line-client.md)): a second front end over the public headers alone, a session's frames and values as JSON lines; lines formatted on the worker into a ring that drops for a live bus and waits for a replay; golden runs of the program pin what the ABI shows a caller, the vehicle fixture frame for frame; ships beside `havne.exe` | `e8a3449`, `8d6fce1`, `0a30ad2` |
| 2026-10-29 | SocketCAN, listening ([ADR-0032](adr/0032-socketcan-listening.md)): `socketcan://` reads a Linux CAN interface through a `CAN_RAW` socket with the kernel's receive times, CAN FD, error frames and the kernel's drop count, refusing a controller that isn't listen-only; `ecuio/socketcan.h` lists the interfaces for Settings and the CLI; `havne-cli play` drives the mock's car on `vcan0`, so the path runs end to end with no hardware, on CI too | `3d3ca10` |
| 2026-10-29 | Session time counts sleep ([ADR-0033](adr/0033-session-time-counts-sleep.md)): one host clock, `ecuio_clock_us`, for every transport's stamps, the request engine, a recording's `host_us`, a value's age and the CLI, counting the time the machine sleeps on every platform (`CLOCK_BOOTTIME` on Linux and Android, where `steady_clock` stops); the activity log and the CLI say when the machine slept and for how long | `fe37ad4` |
| 2026-10-29 | Debug symbols and probes ([ADR-0034](adr/0034-debug-symbols-and-probes.md)): every MSVC Release build writes PDBs, and the release ships the four executables' PDBs in a zip of their own, each checked against its binary; three USDT probes in core on Linux (a session's start and close, each frame), checked in the ELF notes and fired under `bpftrace` on CI | `75f7daa` |
| 2026-10-30 | Linux downloads, an SBOM and reproducible core packages ([ADR-0035](adr/0035-linux-downloads-sbom-reproducible.md)): core and `havne-cli` as a deb and a tarball with a CMake package and a pkg-config file, `havne-cli`'s debug info split by build ID; CI builds them under `reprotest` and two runners made the same bytes; the release adds them and the AppImage, and one SPDX SBOM built from what each job packed | `3b86431` |
| 2026-10-30 | Reading trouble codes ([ADR-0037](adr/0037-reading-trouble-codes.md)): readiness, the stored, pending and permanent codes and the freeze frame, asked once per ECU after identification through the one-shot slot, one-byte requests matched by their service, the freeze frame decoded by the `obd2` defs; a report per ECU through the C ABI with the codes and monitors named in core; a Diagnostics page, an activity-log line and `havne-cli`'s `diagnostics` line; the simulated car's ECU answers as the fakes' does, byte for byte, so all of it shows with no hardware | `551a7ce`, `3300603`, `8b3f5ef`, `dd98f0c`, `afad366`, `58bff2d` |
| 2026-10-30 | Clearing trouble codes ([ADR-0038](adr/0038-clearing-trouble-codes.md)): Service 04 by one path only, each ECU by its own ID, behind a gate core checks (the report the caller saved, `01 0C` at 0 rpm) and the app completes (the report saved to a file of its own, a confirmation in place); the report read again after it; the simulated car starts every loop with its engine stopped, so a clear runs with no hardware | `f3ae164`, `aa05a64`, `f6419c2`, `4b5f3b6`, `ce6b3c3`, `bd6d612` |
| 2026-10-31 | Every linear Service 01 reading ([ADR-0039](adr/0039-full-service01-coverage.md)): the `obd2` set grows to a def for every linear field of J1979's Service 01 table, checked against the public tables and J1979 itself; its requests run in two rate classes, two fast to one slow, chosen in core; the fakes' ECU answers every linear PID, its bitmaps chained to A0; Live hides what a car's bitmaps leave out; imperial units for the new units | `1516606`, `28b3f8c`, `4ade947`, `d06b849`, `c2b526c`, `99e22cb` |
| 2026-10-31 | An unsigned iOS app for sideloading: each CI run builds `havne-ios-unsigned.ipa`, checked for its Info.plist keys and for holding no signature, for a tester to sign with their own Apple ID ([docs/ios.md](ios.md)) | `86b5b8f` |
| 2026-10-31 | SocketCAN requests ([ADR-0040](adr/0040-socketcan-requests-isotp.md)): ISO-TP in core, pure, with ISO 15765-4's timeouts, shared with ELM327's reassembly and held to the kernel's on `vcan0`; `socketcan://` runs `obd2` and `uds-generic` only through a controller that stops at once on a fault, and sends a second request only once the first came back from the bus | `2e00cb4`, `ae56a0b` |
| 2026-10-31 | Fault injection on a replay ([ADR-0041](adr/0041-replay-fault-injection.md)): `?faults=` drops, loses to an overflow, corrupts, cuts short or holds back a recording's frames, the same from each seed, counted per kind; then the test car's recording answering a requesting session on `vcan0` as the ECU, its replies broken at the ISO-TP level, which found late replies ending packing | `f6b2b60`, `4cb0c42`, `8e70eb1`, `b2c72f1` |
| 2026-10-31 | Reply timing per request ([ADR-0042](adr/0042-reply-timing.md)): each request's outcomes, latency on the host's clock and refresh interval on the frames' own stamps at P50, P99 and P99.9, in `latency.csv` and `havne-cli`'s `timing` lines; `bench_timing` measures each transport against the fakes | `d5b4f4b`, `7c8b618`, `25c53c7` |
| 2026-10-31 | The decode's index: each frame is checked only against the defs its CAN ID and key can match, so the decode's cost doesn't grow with the profile (Known Issue #4 closed); found by bisecting the replay load test's halved rate | `439664a` |
| 2026-10-31 | v0.3.5's review pass and its fixes: SocketCAN's ISO-TP judges a Consecutive Frame's timeout on the kernel's receive time, after the reads, so a held-up worker keeps a reply the bus carried on time; core, not the bridge, decides which signals the ECU doesn't support, which item is the VIN and how many PIDs it supports (`ecuio_session_get_unsupported_signals`, `ecuio_identity_vin`, the support report's counts); the Dashboard finds its signals by core's IDs; the clear's confirmation names the ECUs the clear goes to | `955e15a`, `a6ee64c` |
| 2026-11-01 | v0.3.5 released: trouble codes read and cleared, every linear Service 01 reading with several PIDs per request, SocketCAN requests through ISO-TP, fault injection on a replay, reply timing per request | `5ba2d98` |
| 2026-11-01 | The surrogate holds a 1 ms timer ([ADR-0042](adr/0042-reply-timing.md)'s appendix): a held read ends at its slice, not Windows' 15.6 ms step, so through the fake as the VX a 4 ms reply reads 11.3 ms instead of 16.4; on the test car an A/B of four runs gave 28 % more replies | `a9cb90e` |
| 2026-11-01 | The load test gates on two ratios, the decode's cost against a small set and a looping replay's pace, not the runner's speed; a decode-every-def mutant failed both | `0647fee` |
| 2026-11-01 | Clearing with the engine running, on the caller's word: the confirmation warns and asks once more while the car moves; readiness for this drive cycle (PID 41) | `29e26a7`, `22cc2cd`, `ccdc548` |
| 2026-11-01 | Offline in core, for the app and `havne-cli` alike: the VIN decoded ([ADR-0043](adr/0043-vin-decode.md)), trouble codes named ([ADR-0044](adr/0044-trouble-code-titles.md)) and inspection readiness by 40 CFR 85.2222 ([ADR-0045](adr/0045-inspection-readiness.md)) | `9818043`, `a6755ed`, `47833f8` |
| 2026-11-01 | The simulated ECU as a product ([ADR-0046](adr/0046-simulated-ecu.md)): `havne-cli sim` answers on a virtual CAN bus as the mock's car or as a recording's | `2d2e5da`, `131b185` |
| 2026-11-01 | clang-tidy, tightened and widened: explicit constructors, braces, no C-style casts, over `cli/` and `app/` too | `69629cd`, `ed03db3`, `7ceb564` |
| 2026-11-01 | The phone as a relay ([ADR-0047](adr/0047-adapter-relay.md)) and a faster DID scan (`?scan=first`): on the test car through the MX+, a sweep of the engine ECU's DIDs with the screen off, and the first clears on a car | `6327b1c`, `4c3c556`, `46cdd99` |
| 2026-11-01 | The car runs through the VX: several PIDs per request, more than one ECU, the timer A/B, a key cycle while packing and a DID scan; three faults found and fixed after it (packing after a key cycle, a scanned DID's late reply, a functional request's Flow Control) | `692de9d`, `66b370a`, `4dfd017`, `16af8d2` |
| 2026-11-02 | v0.3.6's review passes and their fixes; the VX re-runs on the test car: the three fixes hold, and the VX answers status 34 while another program has it open | `186d37d`, `f62a2df`, `714d953` |
| 2026-11-02 | v0.3.6 released: car runs through both adapters, trouble-code titles, VIN decode, inspection readiness, the simulated ECU, the phone as a relay, clearing with the engine running | `23a5285` |
| 2026-11-02 | The SocketCAN desk run: a real controller (the Innomaker USB2CAN) listens beside the VX, and a frame no node acknowledges is sent again forever, error-passive and never bus-off, so a requesting session still needs one-shot mode ([2026-11-02-socketcan-desk](bench-sessions/2026-11-02-socketcan-desk.md)) | `75a9f9c`, `8aabf65` |
| 2026-11-02 | Recordings in core ([ADR-0049](adr/0049-recordings-in-core.md), steps 1 and 2): the worker feeds a writer thread through a ring and never blocks; `havne-cli stream --record`; the app records through it, the frames the Log page drops included | `07c6bb8`, `f766b92`, `fe945b0` |
| 2026-11-03 | The recording reader and `havne-cli view` (step 3): one pass on open builds a sparse index and each signal's per-second summaries, so an hour opens in milliseconds; the frames check and `havne-cli info` (step 4) | `1216a7b`, `e2d6077`, `9a20eeb`, `fcf5d10` |
| 2026-11-03 | The Recordings page (step 5): pan, zoom, a cursor, the check's findings, a second run overlaid and aligned, and Mark while recording; one strip chart for Live and the viewer | `60c48aa`, `f6ce7aa`, `4cc80c6`, `347bdb2`, `a309794` |
| 2026-11-03 | Finding a signal among many ([ADR-0050](adr/0050-finding-a-signal.md)): a group per def, one filter for Live and the viewer | `84fa69a`, `6c1b943` |
| 2026-11-03 | A stretch of a recording replayed, the CAN modes shown, the simulated ECU on a desk bus (read by the VX over real wire, [2026-11-03-socketcan-desk-sim](bench-sessions/2026-11-03-socketcan-desk-sim.md)), and stateful fuzzing of the request engine and ISO-TP on a simulated bus | `f7380ec`, `6151c99`, `a78e44e`, `5e7bb12` |
| 2026-11-03 | SocketCAN on the test car, listen-only beside the VX: nothing sent, nothing dropped; the ECU resent an unacknowledged reply until the VX connected, and a segmented reply reaches the worker about 52 ms after its last frame ([2026-11-03-socketcan-car](bench-sessions/2026-11-03-socketcan-car.md)) | `9f89786` |
| 2026-11-04 | v0.4.0 released: recordings in core, the viewer and `havne-cli view` and `info`, finding a signal among many, SocketCAN through a real controller | `706c474` |
| 2026-11-04 | Checks v0.4.0 left: a GCC or Clang warning fails CI, the C ABI's headers checked against the release, a surrogate close that fails unless the child lived, the client's skewed replies | `daa6f5e`, `ade8197`, `ec585a4`, `2a47177` |
| 2026-11-04 | The pages on a phone: denser pages, the chart taking the page, a pinch stepping Live's window, the Dashboard's dials side by side upright, a frame-rate readout, charts that hold still, Log rows copied; run on the test phone | `167af40`, `2ae2f58`, `c11b87e`, `9d2ce04`, `354a4da`, `674bbb2`, `11ed648` |
| 2026-11-04 | One reply on two clocks: two recordings of one bus line up to about 0.3 ms, and the VX's against `candump` on the desk bus to 10.4 ms ([2026-11-04-socketcan-desk-utc](bench-sessions/2026-11-04-socketcan-desk-utc.md)) | `2aaa46a`, `9b883c8` |
| 2026-11-04 | Both ECUs in one session on the test car, through the VX and the MX+, with the recorders in the app, on the phone and in `havne-cli`; it found the MX+'s monitor printing no Consecutive Frames under `AT CFC1`, and the VX's 52 ms in the surrogate's read ([2026-11-04-two-ecu-car](bench-sessions/2026-11-04-two-ecu-car.md)) | `05e49ff`, `fb62532` |
| 2026-11-04 | A listening ELM327 session sends `AT CFC0`, meant to bring the MX+ monitor's Consecutive Frames back; the re-run refuted it | `fdb5672` |
| 2026-11-05 | A J2534 read asks for one message first, ends at its reply and never asks the vendor to wait 0 ms; the review's read fixes after it, and each vendor call's held time in the frame log | `d05e6e1`, `b98240d` |
| 2026-11-05 | The two-ECU car re-run: the VX's 50 ms class gone, the latency per request from 65.5-73.7 ms to 24.6 ms, the 1 ms call for the rest of a batch held about 10 ms; the MX+'s monitor misses every frame within about 1 ms of another, under every setup tried ([2026-11-05-two-ecu-car-rerun](bench-sessions/2026-11-05-two-ecu-car-rerun.md)) | `cb70cf9` |
| 2026-11-05 | A J2534 read answers with its first message, with no call for the rest of a batch; the fake VX holds a short read 10 ms, and the fake MX+ drops the Consecutive Frames under either flow-control setting | `61aa643` |
| 2026-11-05 | On the test car without that call: the latency per request 16.4 ms packed (about 2.5 ms past the bus) and 4.6 ms unpacked, both ECUs about a third of their 2026-11-04 latency, and the app the same ([2026-11-05-two-ecu-car-rerun](bench-sessions/2026-11-05-two-ecu-car-rerun.md), A2-A4) | `fbeb6c9` |
| 2026-11-05 | On the Recordings viewer's maximized chart, the cursor's values fold to a tab, so the plot takes the width | `fb70aae` |
| 2026-11-05 | The viewer's double tap timed by the taps' own stamps, so a second tap that reaches the chart behind its paint (about 370 ms on the test phone) still counts; 10 of 10 on the test phone | `44f1b8e` |
| 2026-11-05 | Linux test platforms: on an x86_64 desktop, the app's suite; on a Raspberry Pi 3 (ARM64), the core's; on both, the simulated bus over `vcan0` and `havne-cli` end to end ([linux.md](linux.md#what-has-run-where)) | `d0d47d6` |
| 2026-11-05 | On a tall page, the viewer's cursor values go in a band below the chart, so the plot keeps the page's width | `4f3b7a5` |
| 2026-11-05 | The viewer's cursor lands on the nearest sample of the first signal plotted, and a dot marks each value's sample: between samples it read the earlier one while the line had moved on, found on the test phone | `5e98a3d` |
| 2026-11-06 | v0.5.0: your own signals (signal files, the app's form with Read once, the OBDb conversion, enumerations and computed signals), plugins' data tier, the simulated ECU's second module, and Linux downloads for 64-bit ARM | `d5210dd` |
| 2026-11-06 | A replay decodes with its recording's own signal file, in the app and `havne-cli`, so a file edited or removed since doesn't change what it shows | `9f66b2f` |
| 2026-11-06 | A signal its module refuses shows as refused, on Live and in `havne-cli`'s `refused` line, from the channels' support reports with no ABI change | `0927e04` |
| 2026-11-06 | A vehicle's signal file saved out of the app (Save a copy), through the desktop's dialog and Android's document picker | `790ba4b` |
| 2026-11-06 | A requesting worker waits out the engine's floor on a high-resolution timer: against the fake, about 21 ms a module from 31; and the charts draw on the GPU, a tap on the test phone's chart about 50 ms from 150 | `ebf9866`, `a448a92` |
| 2026-11-06 | The car run of v0.5.0's own signals through the VX and the MX+ ([2026-11-06-own-signals-car](bench-sessions/2026-11-06-own-signals-car.md)): every feature read passed; the VX's lost second-module replies filed as Known Issue #42, and the phone, vehicle and viewer fixes it found | `4b6e40d`, `f0fb945` |
| 2026-11-06 | v0.5.1's review fixes: the support report lists refusals before the bitmap's drops and the front ends count those past its eight, numbers read as their nearest double, `havne-cli`'s paths as UTF-16 on Windows, a VIN's pick keeping no other vehicle's file, refused rows out of the default plot, and the pace tests on the fakes' own stamps | `b8dfdd0`, `6898b2e`, `1ee8b94` |
| 2026-11-06 | The ELM327 emulator ([ADR-0055](adr/0055-elm327-emulator.md)): `havne-cli sim --elm327` serves the simulated car as an ELM327 adapter on TCP, read by Havne, python-OBD and ELM327 apps, over core's simulated ECU answering with no bus | `7b54f0a`, `1ea44d7` |
| 2026-11-06 | `havne-cli clear` through core's clear gate, the viewer reading a recording's frames through a profile, JSON Schemas for signal files and plugins, an OBDb set imported in Settings, and CI's downloads from the Actions cache | `fbf16be`, `36db852`, `b60100d`, `670686e`, `ad54ccd` |
| 2026-11-06 | Exports and imports scrubbed by construction ([ADR-0054](adr/0054-exports-and-imports.md)): pcapng for Wireshark, candump import, the Log page's filter, By ID view and Export CSV through `ecuio_scrub_frames`, a recording's values as CSV, and a scrubbed copy of a recording's folder | `b4c5bb0`, `2208774`, `1f359fb`, `2b3c144`, `f91c1c0`, `9c5180e`, `10d8f5c` |
| 2026-11-06 | The shared core exporting the C API and nothing else, the pull queue for callers that can't take a callback, and the `havne` Python package over them through ctypes ([ADR-0053](adr/0053-python-bindings.md)) | `bb76988`, `31c9fef`, `66f6ff8`, `8015fd6` |
| 2026-11-07 | A vehicle's baseline recording aligned on its engine start, the health report from a session or a recording in core, `havne-cli health` and the app, the wheel for each platform with the shared core inside, the Python examples, and another logger's CSV imported by a column map | `106e368`, `eeeda26`, `2156fa8`, `fe9357d`, `42f660d`, `c4ba99c`, `ea2292d`, `6c72831`, `39629a4`, `f762678` |
| 2026-11-07 | v0.6.0's review fixes: the scrub reads identification replies in both addressing layouts and CAN FD's forms on any ID, joins segments on any ID, finds a VIN run into other characters by its check digit, and never renames over a name; the exports leave nothing behind out of memory; `havne-cli` fails when its output can't be written; the health report waits for each supported value; the Python package closes what a script drops. Scrubbed exports of every archived car, bench and phone recording hold none of their identity values | `c0cc077`, `9f0da36`, `1a077e9`, `06500d4`, `8c49351`, `ab762e4`, `63cd98f`, `41b77f2`, `c3e89f5`, `8ae67a8`, `02a5f16` |
| 2026-11-08 | The analysis log ([ADR-0056](adr/0056-analysis-log.md)): a running session narrowed to picked signals (`69bd149`), a recorder attached to it (`28b1cbd`), the wide CSV and its estimate (`afa8f7f`), `havne-cli log` (`be31b7d`) and the app's Start log and Stop log (`b11049e`); on the test car over ELM327 on native Linux, the MX+ and the VX measured at 1, 4 and 8 signals ([2026-11-08-linux-car](bench-sessions/2026-11-08-linux-car.md)) |
| 2026-11-08 | Configurable dashboards ([ADR-0057](adr/0057-dashboards.md)): core names a signal file's key and a def's range (`5e57a6e`), the bridge and the hub by reference (`f6f4fbf`), the document's rules (`bd687f5`), the renderer (`0545d98`), edit mode, three more kinds (`4a152e3`), and the Low glare and Night themes with the gauges' roles in `Theme` (`c212e7a`) |
| 2026-11-08 | Settings as a list of pages (`daa57d9`), the phone's tab bar at touch size (`727f6db`), the CSV map guessed from the header and edited in the Import panel (`923930b`), the Log page's ID mask, length and time filters, and the viewer's Frames view (`98c20cb`) |
| 2026-11-12 | v0.7.4's follow-ups: a Dashboard layout exported and loaded, with `havne-cli layout check` reading one corpus with the app ([ADR-0057](adr/0057-dashboards.md)'s appendix on the layout file; `7fc156be`, `092bc6f2`); the viewer's difference trace (`6b42ad61`); the demo car answering OBD-II (`e9ae67ff`); a cancel for the reader's searches in core, `havne-cli view` and Python (`e53d4dab`, `51dfb407`, `90e0e382`); SocketCAN's close waiting for a request still out (`33f3b46c`); a provider's document opened through Android's content resolver and its descriptor kept to the write's close (`ad8f1cd9`, `0db1ac6b`); CI's Qt kits kept as one cached copy each (`1765e312`) |
| 2026-11-13 | The open dialogs through Android's own document picker (`cda389c5`, `d179d85e`, `cfbca201`), a picked document closed before its error is asked (`754ba1eb`), and five more gauge colors with a custom one (`a5065b7a`) |
| 2026-11-11 | The computed grammar ([ADR-0062](adr/0062-computed-grammar.md)): format 2 signal files compile functions, comparisons and a conditional, give a stale input as no value and chain computed signals up to 8 deep (`4f5065bf`, `750be175`) |
| 2026-11-12 | Conditions ([ADR-0063](adr/0063-conditions.md)): the loader and `havne-cli conditions check` (`dea7176f`), signal terms judged in a session (`371320f6`), the focus keeping a condition's signals asked (`a4fa15ad`), and the request budget raised to 1024 (`b6982228`) |
| 2026-11-13 | A recording keeps its session's conditions (`04b07303`, `7a4dfd14`), core wraps a signal file into a plugin (`090dea32`), and the VIN is flagged as soon as it is in (`fc88f87b`) |
| 2026-11-14 | The armed recorder writes a window for each firing (`d2429ae5`), link terms are judged where the transport publishes link health (`80e05d46`), every import is a plugin in one store ([ADR-0064](adr/0064-one-store.md); `4e1882bc`), and the vehicles' signal files move into it at the first start (`3afbe243`) |
| 2026-11-15 | The app's alerts: the Alerts page and a gauge's Alert (`b6d97e63`), the banner and colored values (`53d5e774`, `e4031b57`), Armed (`ea626eec`), the viewer's condition bars (`180422a8`), and the one Signals list (`676fa2de`); the review's fixes merged into `dev` |
| 2026-11-20 | The conversation tier's attempts machine and its store ([ADR-0066](adr/0066-conversation-tier-and-write-gates.md)'s appendix of 2026-11-20): a pure count of failed security-access attempts with the delay across sessions, a store file read and replaced whole, and a harness for its reader, all inert until a module binds (`e0f3acc6`) |
| 2026-11-20 | The long-files wave: test files split by theme with each QML test file one ctest entry (`7f9d974d`, `38fc2046`, `a6a3c043`), `core.cpp` and `test_plugin.cpp` (`08a46bbd`), the longest functions of the recorder, ELM327 worker and CLI (`9a53dfb9`), and three flaky tests made steady (`c1511bd0`) |

## Lessons learned

**2026-10-04: callback API round:** dropped never-implemented registration
handle (pair-identity instead), duplicate registration idempotent-success,
tests assert actual behavior, snapshot-dispatch mandated so callback
reentry can't deadlock. MSVC caught an implicit int to enum conversion
(C2664): three-compiler matrix earns its keep.

**2026-10-05: bridge + log round:** (1) captureless lambdas unsafe as
pair-identity C callbacks needing self-reference: named free functions
only. (2) Thread-identity tests must exercise real execution paths
(session_start), not manual dispatch. (3) Assertions encode contracts,
not timing coincidences. Q_PROPERTY NOTIFY is a promise; skipping emit
leaves QML serving stale values. Windows DLL deployment for test targets
via `$<TARGET_RUNTIME_DLLS>` copy, not PATH injection (semicolon fragility).

**2026-10-06: signals round (Phase 1):** (1) error-code precedence is a
contract: type validation before bit-parameter validation. (2)
zero-initialized PODs mask string-termination test bugs: corrupt the
ENTIRE buffer. Also migrated all suites to `gtest_discover_tests()`
(per-case granularity, free empty-suite detection); DISCOVERY runs the
test binary at BUILD time on Windows, so runtime DLL copying must be
ordered before discovery (we hit exit 0xc0000135 until reordered).

**2026-10-07: emission + coalescing round (Phases 1b/2):** three lessons.
(1) Designated initializers are C++20: MSVC accepts permissively, GCC on
Ubuntu rejects; C++17 code needs plain constructor helpers. (2)
`strncpy_s`/`_TRUNCATE` are MSVC-only Annex K, absent from glibc, so
"fix a warning" edits can compile locally and fail only CI; direction of
travel matters (MSVC-green != portable). Use a small bounded-copy helper.
(3) **Cumulative count is not backpressure**: gating delivery on lifetime
frame count froze the stream permanently at 10k while the model's ring
eviction sat unused. Bound in-flight queue depth, not totals; pair drop
statistics with liveness tests. Also, measuring before optimizing: the
guiNotifyCount instrumentation locked the 20x coalescing-reduction claim
with a baseline number. New-QML-file linker failures (QmlCacheGeneratedCode
unresolved externals) mean stale QML cache: clean reconfigure fixes.

**2026-10-10: strip chart round (Phase 2 close):** (1) The QML paint
code indexed the LAST ELEMENT of a flattened `[ts, val, ...]` array as
the newest timestamp: it's the newest VALUE. Symptom was deliciously
diagnostic: chart fine for ~1.5 s, then stretched/clipped, "recovering"
exactly during RPM rev blips. **47 green GTests were structurally blind to
it**: the bug lived in QML `onPaint` arithmetic, outside every C++
test's reach; the manual smoke tier caught it, which is why that tier
exists. (2) Declared-but-never-emitted signals are latent debt. (3)
Pull-API beats data-roles for Canvas consumers. (4) Timestamp injection
seams make ring tests exact arithmetic instead of timing tolerance.

**2026-10-13: J2534 round (Phase 3, HARNESS tier):** seven lessons,
several of them paid for in build-break debugging. (1) **An
anonymous-namespace definition does not complete a global forward
declaration**: C2027 trap; everything the ABI references by name lives
at file scope, ordered before first use. (2) **Spec-shaped signatures
are load-bearing even against your own fake.** (3) **Calling-convention
mismatches are silent on x64**: function-pointer typedefs must match the
artifact's actual declaration. (4) **CMake literal `$(Configuration)` vs
genex `$<CONFIG>`**: doubled Release/Release output dirs; use genex for
per-config paths. (5) **Identical COMDAT folding in dumpbin** is MSVC
merging byte-identical bodies, not corruption. (6) **Baked absolute
paths via `$<TARGET_FILE:...>` beat cwd/search-order schemes for test
DLLs.** (7) **Exact-count assertions against a deterministic fake are
the harness version of range assertions against physics.**

**2026-10-14: J2534 query-param round (Commit D):** (1) **Write
failure-path assertions against the actual failure path, not the intended
one**: derive each expectation from which layer should reject the input.
(2) **Paired compiler diagnostics fingerprint a lost middle argument**
(code-167 + code-165 on the same token = argument shift). (3) **Existing
green tests can be blind to a regression a new feature introduces in
shared plumbing**: pin the contract you changed, at the point it
changed (`DefaultConnectUsesIso15765At500k`).

**2026-10-14: device picker + real-vendor discovery round (Commit E):**
(1) **The registry spec describes an ideal world; installers live in the
real one**: dual-root sweep. (2) **Green tests can be vacuously green
against machine-dependent data.** (3) **A picker's first real-world duty
is diagnosing its own environment.** (4) **Unverified war stories rot.**

**2026-10-14: F-series (Frame ABI + Lifecycle + Gate):** ABI-breaking frame
redesign, close/destroy split, message-ID decode gate, strict-C ABI
verification. Test count rises 64 to 70. Lessons: (1) ABI breaks require
version-string sync. (2) Poll-until-condition waits eliminate wall-clock
dependence. (3) Shared constants beat comments.

**2026-10-14: surrogate host round (Phase 3 Part 2):** five lessons,
every one paid for in a hang, a ghost theory, or a red test. (1) **A
synchronous pipe handle silently neuters overlapped I/O:** `ConnectNamedPipe`
with an OVERLAPPED struct on a handle created WITHOUT
`FILE_FLAG_OVERLAPPED` *ignores the struct and blocks forever*: the
carefully-built wait/cancel/fail-fast code downstream of it was dead code,
never reached. Symptom: same-arch tests passed (their children connect
instantly) while the dead-DLL test hung forever. The fix is the flag; the
discipline is knowing that every subsequent ReadFile/WriteFile then needs
its own OVERLAPPED: pseudo-sync wrappers with timeouts came free with
the correct fix and closed the wedged-child risk too. (2) **A wait
predicate that doesn't DO the thing can never fire:** the test waited on
`count >= 3` while the drain that increments count ran only *after* the
wait: every run burned the full timeout and then failed. When the
condition is produced by polling, the predicate must drain inside the
loop. (3) **x86 `__stdcall` name decoration breaks `GetProcAddress` by
spec name:** MSVC exports `_PassThruOpen@8` on x86; x64 has one calling
convention so names go undecorated: the same-arch suite passed for
weeks while the cross-arch run failed on export resolution (child exit
code 5). Fix: a linker `.def` file with bare EXPORTS entries, the exact
mechanism real J2534-1 vendors use to publish undecorated names. The
spec mandates undecorated exports precisely because of this trap.
(4) **Instrument BEFORE theorizing:** the hang took three blind fix
attempts (path dialect, missing x86 CRT: both disproven by one
`ls /c/Windows/SysWOW64` and one bare-exe run) before distinct child
exit codes + client-side stage logging turned the next failure into a
one-command diagnosis. Cheap exit codes on every early-return in a child
process are permanent diagnosability, not scaffolding. (5) **MSYS shells
don't translate environment-variable values**: only command arguments
get path mangling; `/e/...` in an env var reaches CreateProcessA
verbatim and fails. Windows-style paths (forward slashes are fine) in
env overrides. Honorable mention: the two failed theories were each
disproved by a single command because the evidence was checkable: the
methodology is the lesson, not the guesses.

**2026-10-14: routing round (Phase 3 Part 3):** (1) **Route at the
lowest complete boundary:** putting the in-proc/surrogate switch inside
`qttune_j2534_open` and forwarding one line per vendor-call helper left
`j2534_transport.cpp` byte-identical: the policy layer is
backend-blind, proven by a session-level lifecycle running over the
surrogate with zero transport changes. A routing decision placed higher
forks every future capability; placed at the loader it is inherited for
free by all of them. (2) **A sniffer's failure mode is a routing
decision:** returning "x86" on unreadable PE would have spawned
surrogate processes for garbage paths; returning "unknown means in-proc"
preserves the honest LoadLibraryEx failure. The docstring said one
thing, the code did another: the routing work surfaced the contract
violation that had been hiding in discovery since Part 1. (3) **Test
hooks need to exist at the boundary under test:** cross-arch routing
tests required `qttune_j2534_inject_test_frame` precisely because an
x64 test process cannot LoadLibrary an x86 fake to reach the shared
queue: the inject hook routes like everything else and closes the gap.

**2026-10-15: ptypes verification round (pre-Part 4):** four lessons.
(1) **No vendor header is the norm, not a red flag**: the SAE
standard is the contract, and the canonical definition is recoverable
from multiple independent public references (FreeSSM header, diamondman
v04.04 header, PEAK manual) that AGREE with each other; verify against
those, not training memory. (2) **A shared-header fake makes spec
divergence structurally invisible:** every consumer compiled from
`j2534_ptypes.h` stays mutually consistent while diverging from every
real device: 77 green tests proved NOTHING here, the reference diff
found three dormant bugs. Of the three, the nastiest was ISO15765=0x05
vs 0x06: connecting with raw CAN's ID half-works, and half-works beats
fails for damage potential. (3) **Constants in a shared header are ABI
across separately built binaries:** fixing CAN_29BIT_ID's value while
one tree was stale produced a cross-process value mismatch: caught
only because one test asserted the extended-frame bit (the version-skew
failure). Since then, response-struct size checks fail loudly on
struct-layout skew, but constant-value skew inside same-sized structs
remains silent (Known Issue #19: rebuild both trees together).
(4) **The spec text reorders priorities:** reading v4.04 revealed ISO
15765 receives NOTHING without a flow-control filter: the planned
"polish" item was actually the prerequisite for the first byte of
live data, which reshaped Part 4's scope before any code was written.

**2026-10-15: WRITE/IOCTL/filter round (Phase 3 Part 4):** five
lessons. (1) **Expand flat wire forms only where pointers are
meaningful:** `SCONFIG_LIST` carries `ConfigPtr`: the surrogate child
materializes the real struct in its own address space, calls the
vendor, and re-flattens the results; pointer-bearing types never cross
the boundary and the in-proc/surrogate signatures stay identical by
construction. The filter triplet got the same treatment for free
because filters are `PASSTHRU_MSG`s, not a bespoke struct: spec-shaped
data wire-translates naturally; bespoke structs don't. (2) **Whitelist
at BOTH ends or the backends disagree:** the first-cut child code
relayed unknown ioctls with NULL payloads "generously" (a vendor
might support them!), which meant the loader seam refused FAST_INIT
while the surrogate would happily pass it to a device. Asymmetric
backend acceptance is a parity bug by definition; the whitelist is now
identical at seam and child, and the parity test drives BOTH.
(3) **Test observability must be architecture-independent:** a
scripted-response fake requires an ARMING hook, and an x64 test
process cannot reach into the x86 child's fake instance to arm one
(the exact gap `OP_INJECT` exists to bridge). The deterministic echo
(byte 0 + 0x40) makes the full request to response loop observable
through the ring from either arch with zero new protocol surface:
design the observable, not the mechanism. (4) **Writing the tests is
the design review:** composing the caller-facing ioctl test exposed a
real overflow the code review missed: the loader handed a small
caller buffer (4-byte VBATT) straight to a client that copies up to
64 wire bytes. The fix (loader-side staging buffer + cap) was forced
by thinking about what a CALLER would look like, not what the plumbing
permitted. Same session: the surrogate's response struct grew a
payload region, and the pipe length checks (designed as optional
insurance in Part 2) became the load-bearing defense against
cross-tree version skew, catching a stale win32 child loudly where
the 046b320 round had silently corrupted. (5) **Numbered-opcode
enums with reserved gaps invite missing identifiers:** the Part 3
header defined opcodes 1,3,4,5,... reserving 2 for CONNECT, and Part
4's client compile failed on `QTTUNE_SUR_OP_CONNECT` undefined while
the header had compiled "fine" for weeks. The compiler is the net
here and it worked, but the lesson stands: reserve slots by defining
them (as an unused-but-named constant), not by skipping numbers.

**2026-10-15: transport adoption round (Phase 3 Part 5):** five
lessons, all paid for in red tests. (1) **Assert the failure reason,
not just the failure:** the coupling-rule test passed vacuously: its
URI was rejected by the strict number parser (bare `0C` isn't hex)
before the coupling rule ever saw it. Green-but-wrong-reason is the
same blindness as vacuous-green. (2) **Appended test code outside the
suite's namespace/ifdef produces identifier soup**: every hook the
new tests resolved needed a typedef at file scope first; the compiler
error that looked like "unidentified parameters" was a scoping bug.
(3) **A rejecting fake must DISCARD, not park:** filter gating that
rejected a non-matching frame while leaving it queued froze the stream
at the pre-mismatch count: head-of-line blocking, same failure class
as the Part 2 wait-predicate bug. Device filter hardware throws frames
away; a fake that models the device must too. (4) **Predict the
symptom before the fix:** when six red tests collapsed to three root
causes, the next failure (0x42 vs 0x02) was pre-announced by reading
which layer the fake's device-model echo had moved through: diagnosed
before running. (5) **Dead locals in tests lie by omission**: an
assigned-never-used `const int n` reads like a dependency of the
assertions below it. Delete them; /W4 on the test targets would have
flagged it. Also: fake conventions (+0x40 on byte 0) must be labeled
as such in tests AND docs, or BENCH inherits them as protocol
expectations.

**2026-10-16: blocked-open round (Issue #22):** four lessons, two
paid for by a real vendor. (1) **Reorder the pipeline so the protocol
names the blocked stage:** the child called `PassThruOpen` before the
pipe connect, so "alive but blocked in vendor open" (adapter absent,
a real OBDX Pro mode) was invisible to the wire and cost the full 8 s
handshake with no diagnosis. Moving the vendor open into the `OP_OPEN`
handler makes pipe-connected prove load+exports and
OP_OPEN-unanswered mean exactly one thing: instrumentation you don't
have to build is diagnostics you always have, and it cost zero
protocol changes. (2) **Environment variables inherit into the child:
that IS a cross-arch test hook:** arming the fake's open-sleep and
shrinking the handshake window via env works from an x64 test against
an x86 child with no protocol surface, where a hook-based arm would
be unreachable (the OP_INJECT gap, solved by not needing it). (3) **A
synchronous vendor call on the GUI thread is a bug regardless of the
vendor's speed:** the picker row clicked straight into `connectSession`;
the fix wasn't making the vendor faster, it was never blocking the UI
thread on DLL code we don't control. (4) **Selection is intent, not
action:** a row click that only fills the URI field can never
accidentally cost 8 seconds. Also observed, the project's first named real-vendor behaviors: the OBDX Pro VX opens with USB power and no vehicle, and the
OBDX Pro VT REFUSES open (status 34) in seconds when its adapter
is absent: the earlier "blocks indefinitely" belief was an
artifact of the old startup order, where block and refuse were
indistinguishable; refuse-at-least-some-vendors is the truth.

**2026-10-16: IoCtl spelling round (first real vendor load):** three
lessons, one paid for with a confabulation. (1) **`GetProcAddress`
string literals are ABI too.** The ptypes round verified structs and
constants against public references, but export NAMES are string
literals at call sites, outside any shared header, so the verification
rigor never touched them. Our unverified `PassThruIoCtl` literal
diverged from the spec's `PassThruIoctl` (J2534-1_0500 section 7.3.19; every
public reference agrees), and the fake exported what the resolver
asked for: 92 green tests certified our own typo until the first
real vendor (OBDX Pro VX) died on it in 16 ms. (2) **Check the
spec before writing the accommodation:** the first fix design had
primary and fallback BACKWARDS: treating the vendor's spelling as
the tolerated divergence. The owner challenged it, one web search
against the spec text reversed the polarity, and the comments now
record real provenance instead of invented hierarchy. A fallback's
order encodes a claim about what's normal; verify the claim. (3)
**Instrument once, harvest repeatedly:** the pipe-first reorder,
honest read-kinds, exit-code grace, and the TEMP child-stderr log
built for the blocked-open mystery each paid off again unprompted:
the export-casing failure named its own cause (exit 5, one line in
the stage log) and the VT refusal arrived as a labeled status code.
Diagnostics that survive their incident are infrastructure.

**2026-10-16: formal BENCH round (first real adapter):** three
lessons, two paid for during pre-flight. (1) **Echo the env before diagnosing 
the code: both pre-flight red herrings were wrong env values (x64-tree fake; nonexistent C: path), and each masqueraded convincingly as a routing regression; the test was right both times.** The cross-arch routing test with unset `QTTUNE_FAKE_DLL` doesn't skip in practice on a machine with the x64 tree built: it fails into the baked x64 path looking exactly like a routing regression ("expected
surrogate, got inproc"), and it took a deliberately-fresh shell to see it. Absent config should be a visible skip, never a silent substitution. (2) **A copied log has provenance too.** Diagnosing the apparent `QT_ERR_LOAD_FAILED`, the `%TEMP%` child log (written `CREATE_ALWAYS` by a prior run) showed a full healthy lifecycle
for a spawn that had never happened. The copy-immediately rule was written for adapter evidence; it governs debugging evidence identically. (3) **Instrument the op that answers your question.** The session's central question (does the VX accept the 8-byte flow-control shape?) could only be answered by inference from
session-start success, because the surrogate traces startup and OP_OPEN and nothing else (now Known Issue #23). A quiet test result is still a result, but a logged vendor status is a fact; the gap between the two is the gap between "passed" and "passed, and here is the vendor's word for it."

**2026-10-17: surrogate serialization round (review finding 2):**
four lessons. (1) **A committed fallback test can certify nothing
while green:** `dllexport` on `PassThruIoctl` leaked the spec
spelling into the legacy fixture through the x64 undecorated export,
so the fallback test resolved primary and never exercised the
fallback: the vacuous-green class F8 was filed against, surviving
inside the F8 fix itself. `dumpbin /exports` on the fixture is one
command and total proof of the export surface; a test's green says
nothing the export table doesn't. (2) **Design the observable before
assuming reachability:** the disconnect-count pin as first imagined
dies on process isolation: an x64 test counting its own module
handle counts a different DLL instance than the child's. The
cross-process pin needs a wire query op (the #23 work); landing
`GetDisconnectCount` now parks the observable where its consumer
will meet it instead of building half of one. (3) **Crash becomes
linger is an upgrade, not a compromise:** holding the vendor lock
across teardown converts `FreeLibrary`-under-a-live-call into a
blocked child reaped by the kill-on-close job: the worst case went
from rare-and-fatal to bounded-and-diagnosable, which is the
correct direction for code you can't control. (4) **Suite green
cannot see child stderr:** the single-disconnect fix's direct
evidence lives only in `%TEMP%\qttune-surrogate.log`: OP_DISCONNECT
present, teardown-disconnect absent after clean closes; a manual
check no automated tier can currently make. The check is cheap;
the discipline is remembering to run it.

**2026-10-17: ADR-0013 slice 1 (profiles):** three lessons. (1) **Presence
and content are separate axes:** the first design registered "raw" as a NULL
signal set and validated profile names with a NULL check, which cannot
distinguish "registered, empty" from "not registered" and would have rejected
the feature's own headline case (`?profile=raw`). The registry lookup returns
a status with an out-param instead; the pin
(ProfileLookupRawReturnsOkWithNullSet) exists so this collapse can't recur.
(2) **Fail-fast placement is testable, not just reviewable:**
UnknownProfileRejectedBeforeDllLoad discriminates QT_ERR_NO_TRANSPORT from
QT_ERR_LOAD_FAILED by pairing a bogus profile with a nonexistent DLL path:
ordering contracts deserve an observable discriminator, not a comment.
(3) **Null isn't an error anymore:** setSignalSet's NULL early-return was
correct when NULL meant "caller bug"; the moment NULL became the raw
profile's legitimate value it became a stale-data bug: a raw session
following a mock session rendered dead mock rows as if live. When a
sentinel becomes valid state, every guard on it is a bug until audited.

**2026-10-19: channel-decl + surrogate auto-deploy round (slice 3):**
four lessons, two paid for by corrupted pastes. (1) **A cache
variable outlives the script that set it:** the poisoned
`QTTUNE_SURROGATE_SOURCE` value (`;CACHE;PATH;` fragments) survived
the corrected CMakeLists because cache entries persist across
reconfigures: the fix and the symptom coexisted, and every rebuild
re-failed identically. Reading the error message's variable *value*
(not just its name) named the failure instantly; `cmake -U VAR` is
the surgical purge and should be muscle memory after any
cache-variable debugging. (2) **Multi-line `set(...)` cache
declarations are paste-fragile:** a line-wrapped docstring lost its
quotes and the `CACHE`/`PATH` keywords became list *values*. Cache
declarations now use short single-line strings: the fragile syntax
was removed, not the pastes promised better. (3) **Paste round-trip
is a lossy channel, in both directions:** placeholder text and a
scrambled quote each shipped to disk on the same file across
sessions; the verify-before-writing rule applies to paste-*out* as
well as paste-in: after the second corruption, the fix was
requesting the file back and diffing before proposing a third edit.
(4) **A fail-late coupling check spends hardware first:** slice 2's
scheduler-needs-filter rule fired at `j2534_start`, after
`PassThruOpen` had already touched the device; deriving channels at
attach moved the check ahead of the open. The slice-2 ORDERING NOTE
predicted exactly this: the obligation was repaid by the slice
that retired it.

**2026-10-19: single-threaded surrogate round (ADR-0014):** four
lessons. (1) **A vendor status is data, not control flow:** the first
cut of the new child exited its loop on any non-success status. The
suite stayed green because the fake answers an empty read with
`STATUS_NOERROR` and `sur_close` returns `QT_OK` whether or not the
child is alive, so a conforming vendor's first quiet-bus
`ERR_TIMEOUT` would have ended every session. Code review caught it,
not the tests. (2) **A rewrite that deletes diagnostics undoes lessons
already paid for:** a misspelled export (`PassThruStopFilter`) failed
eight surrogate tests at exit 5. The child log named the stage
("mandatory export missing") but no longer named the export, because
the same rewrite dropped the per-export list added after the
2026-10-16 dumpbin session (restored the same day). Keep the
diagnostics when restructuring the code around them. (3) **Know the generator before reasoning about
POST_BUILD:** a review claimed the deployed surrogate copy goes stale
when only `surrogate_main.cpp` changes. That holds for Ninja and
Makefiles, but the Visual Studio generator runs POST_BUILD steps on
every build. Building the target twice settled it in a minute.
(4) **A fake that shares the implementer's model certifies it:** the
fake's `ReadMsgs` ignores `NumMsgs` and the timeout and never returns
data with a non-success status, so the batched read's status handling
(#26) is invisible to the suite. The bug was fixed the same day
(`37d770d`) by delivering frames before judging the status. On
2026-10-20 a spec-conformant fake mode (`QTTUNE_FAKE_SPEC_READ_SEMANTICS`)
and `SpecTimeoutReadDeliversPartialBatch` pinned the fix. This is the
same class as the
2026-10-18 framing bug (N1). When code depends on spec semantics, move
the fake toward the spec first.

**2026-10-20: CI matrix round (five targets):** four lessons. (1)
**Kit identifiers drift between Qt releases:** `gcc_64` stopped
resolving for 6.12.0 because the Linux desktop arch is `linux_gcc_64`
since 6.7, and Android kits moved under the `all_os` host. An arch
string that worked for an older Qt is no evidence for a newer one.
(2) **Build-time test discovery makes cross builds build-only:**
`gtest_discover_tests` runs each test binary during the build (the
2026-10-06 lesson), so with tests on, a target the runner can't
execute fails at build time. The mobile jobs set `BUILD_TESTING=OFF`,
which means a green Android or iOS device job proves the code compiles
and packages, and nothing more. (3) **Check what a prebuilt SDK
actually ships before picking a runner:** Qt's iOS simulator
libraries are x86_64 only. On the arm64 `macos-latest` runner the
simulator would need Rosetta and a separate universal iOS platform
download, so the smoke job runs on `macos-15-intel`. That swaps one
cost for a dependency with an announced end date (#29). (4) **A
liveness check is not a rendering check:** the first simulator run
went green with a blank screenshot. "Still running after 15 s" can't
tell an app that draws from one whose window never drew, and the
artifact's 6.8 KB size said as much before anyone opened it. The job
was made on-request only rather than left as a green that claims
more than it proves. The next run carried a home-screen control shot,
two timed shots and `QSG_INFO`. It drew on Metal by 15 s, so the
runner's GPU was cleared. Two layout bugs showed up that no desktop
smoke had caught: the off-center Home status card, and the compact
tab bar's "Setup" for Settings. The blank first frame is put down,
by inference rather than proof, to launching the app on a simulator
still settling after a cold boot. The boot now overlaps the build.
Once there was a real picture, the screenshot proved its worth.

**2026-10-20: code-review fix round (findings 1, 3, 12):** two
lessons. (1) **An error knob that tidies its outputs certifies the
tidy case only:** `QTTUNE_FAKE_READ_STATUS` zeroed the count on every
forced error, so both backends' trust in the vendor's count under a
hard error was invisible. The evidence came from a change-only log
line kept for another reason: the VX's "status 7, written 1" on a
failed write. The fix added the sloppy-vendor knob first
(`QTTUNE_FAKE_UNTOUCHED_COUNT_STATUS`), went red on each backend, then
put one trust rule in the shared header. It is the 2026-10-19 lesson
(4) again, now for error paths: model what a vendor is allowed to do,
not what you'd like it to do. (2) **Put a check where its inputs
exist:** the poll-needs-a-filter rule lived in the URI parser, which
can't see the profile's declared channels. So under `obd2` it refused
`?poll=` without `?filter=`, and with `?filter=` added, the scheduler
(built whatever the URI said) silently overrode `?poll=` anyway.
Deciding the mode and the channel rule at attach, where URI and
profile meet, fixed both, and the check still fires before any DLL
loads.

**2026-10-20: session-log round (`995519b`):** one lesson. **A
liveness snapshot taken right after a pipe breaks races the process
exit.** The finding-3 fix (`5ec331c`) told a blocked vendor from a
dead child by asking whether the child was still alive once
`OP_OPEN` failed. A child that fails to load the DLL closes the pipe
and exits with code 4 or 5, but the check could run between the two,
so a missing DLL was logged as a blocked vendor. The fix classifies
by why the transaction failed instead: only a timeout means
"blocked", and a broken pipe means "exiting", so the client waits
for the exit code and decodes it. When two events always happen in
order, judge by the first one, not by a snapshot taken between them.

**2026-10-21: comment-debt sweep:** two lessons. (1) **A comment that
tells history goes stale the moment the history moves on.** About 150
comments carried change narrative ("used to", "formerly #23", "the old
bug"), closed-issue numbers, or code-review labels ("finding 12",
"W6"). The labels pointed into `Testing/`, which is git-ignored, so
for anyone else they were dead references. A few had also become
wrong. One test still described the retired shared-memory ring, the
protocol header still said read frames were delivered "whatever the
status", and a fake comment said a knob had no tests after three used
it. Every one was rewritten as the present-tense reason the code is
the way it is; the narrative stays in commit messages and here. (2)
**Counts in comments drift.** "The 8-PID set" was wrong as soon as
MAF and TFT were added to it. State the rule ("N PIDs at 100 ms
each"), not today's number.

**2026-10-21: Windows Qt install (Known Issue #1 closed):** two
lessons. (1) **Before calling an archive error a flaky download,
check whether the tool verifies the download.** `win-build`'s one
`Bad7zFile` looked like network noise, and the issue's plan was a
retry-friendly pin. But aqtinstall checks every archive's SHA-256
against Qt's published hash, re-downloading on a mismatch, before it
extracts, so the bytes py7zr rejected were known good and the fault
was py7zr's. That pointed at the real fix: extract with the runner's
7-Zip (`--external 7z`). (2) **A wrapper's dependency pin can be
outvoted by the tool it wraps.** `install-qt-action` pins py7zr 1.1.0
against this very bug, then installs aqtinstall separately so that
aqtinstall "can override py7zr if required". aqtinstall master
requires py7zr 1.1.3 or later, so that pin, and the issue's fallback
of pinning py7zr 1.1.0, could never hold for this job. Unpinned
master also meant each run took whatever aqtinstall and py7zr were
newest; the job now pins aqtinstall to a commit.

**2026-10-21: oil temperature and a committed merge conflict:** two
lessons. (1) **A fake written from the same memory as the def agrees
with it.** `bc1ee8c` added "transmission fluid temperature" as PID
0x5F. SAE J1979 defines 0x5F as the bit-encoded emission-requirements
byte, and transmission temperature isn't a standard Service 01 PID at
all; automakers expose it through Mode 22. The def, the fake's canned
reply and the decode test all came from the same assumption, so the
suite was green, and a vehicle that supports 0x5F would have shown its
enum byte as a temperature. `9b71174` replaced it with engine oil
temperature (0x5C, the same A - 40 shape). It's the J2534 lesson again,
for PIDs: check every def against a public J1979 table, never memory.
(2) **A red build can look partial.** `6807e93` committed a
`git stash pop` conflict in `LiveViewPage.qml`: three marker blocks,
plus stash-side lines outside them that referred to the other side (a
mistyped property, a second `ScrollBar.vertical`, a variable declared
only inside a marker block). qmlcachegen rejects the file, so all five
app builds failed while the two Qt-free jobs passed. The smoke result
in the commit message couldn't have come from the committed tree. Run
`git diff --cached --check` before committing after a merge or stash
pop, and smoke what is being committed. The conflict's two sides were
two answers to the same Live problem; the resolution keeps the
row-keyed colors with `Theme`'s palette and dashes rows past it.

**2026-10-21: hygiene pass (review items H1-H8):** four lessons.
(1) **An ASCII path can't catch an ANSI bug.** Every `*A` call works
for an ASCII path, so the encoding bug survived a suite whose paths
were all ASCII. A non-ASCII test has to use characters outside the
machine's code page: 1252 has `ü`, so a `ü` path proves nothing there.
The new tests use Greek and CJK, and the in-proc one was run once with
`LoadLibraryExA` swapped back in to see it fail. (2) **Accepted lint
noise hides the signal.** The bridge as a context property named like
the module made 103 `[unqualified]` warnings "expected", so nobody read
them. Registered as the `Bridge` singleton, qmllint checks every
binding, and 7 warnings are left to read. (3) **Flip a predicate's
polarity under a new name.** `qttune_def_matches_frame` returned 0 on
a match. Inverting it in place would have compiled in every caller and
quietly reversed each one's check; `qttune_def_applies_to_frame` makes
an old caller fail to link instead. (4) **A cast outside an enum's range is
undefined in C++**, and the sanitizer job would flag it: the
validator's type test stays inside the enum's range rather than
probing with -1.

**2026-10-22: signal definition layout
([ADR-0016](adr/0016-signal-definition-layout.md)):** two lessons.
(1) **One rule, one predicate.** "This def is a Mode-01 PID" was
written twice. The scheduler took a 2-byte key at offset 0 without
checking its `0x41`, and request routing (`rx_for_pid`) took any
muxed def whose key ended in the PID. Nothing failed while every
muxed def was Mode-01, and the first 3-byte `62 <DID>` def, on a
second ECU and listed first, would have pulled a PID's requests to
that ECU. `ecuio_mode01_pid` answers for both now, and the routing
test was run against the old routing first, where it failed with the
requests going to 0x7E1. (2) **A version nobody reads isn't a
version.** The set's `version` was set to 1 or 2 but never checked,
and neither were the def's reserved bytes, so neither could carry a
later change: an old set could hold anything there. `layout_version`
is the set's first member and is checked before anything else, with
3 chosen so neither old value passes, and validation refuses nonzero
reserved bytes, so that room stays usable.

**2026-10-22: vehicle-session prep
([ADR-0017](adr/0017-session-recording.md)):** two lessons.
(1) **Walk the evidence before the scarce event.** Reading the vehicle
run sheet step by step, asking where each piece of evidence would come
from, found three gaps no test covered. Every connect rewrote the
session log the sheet depended on, across about eight connects. The
Log table sorted on the vendor's timestamp, whose unit nobody knew, so
a new phase's rows could sort below the last phase's. And the sheet
timed disconnects from activity-log lines that carried no time. Each
cost minutes at the desk; at the car each would have cost evidence
that takes a second visit to recover. (2) **Hash what must match;
don't number it.** The two build trees needed to agree on their
shared headers. A hand-kept protocol version works only if every
header edit remembers to bump it. A hash of the headers' bytes changes
by itself, and its one cost, that a comment edit also forces both
trees to be rebuilt, is a rule the build already had.

**2026-10-22: quiet-bus BENCH run with frame logging
([session sheet](bench-sessions/2026-10-22.md)):** **a count the code
computed isn't what the vendor returned.** On 2026-10-20 the
surrogate's read summary said "status 0, frames 0", and the session
note took it as the VX's empty-read status, a "third flavor" that
STATUS, testing.md and j2534.md then repeated for two days. The count
was taken after TX indications were dropped. With each message logged
before the filter, every one of those reads held an indication, and
the VX's truly empty read is `ERR_BUFFER_EMPTY`. The same change-only
summary hid two successful writes, so "writes fail after roughly
eight cycles" was really three writes, then one blocked for half a
second. Characterize a vendor from its raw output; a summary shows
only what the code already decided to keep.

**2026-10-22: first vehicle session
([session sheet](bench-sessions/2026-10-22-vehicle.md)):** **a bench
with nothing else on the bus predicts the adapter, not the car.** The
morning's bench run showed what the VX does when nothing acknowledges
its frames, and the run sheet carried that over as the ignition-off
expectation: three writes, then "Requests failing". On the car, the
bus acknowledged every frame with the key off, so writes kept
succeeding and the link went quiet, as designed. The difference
surfaced only because the notes recorded what the screen said beside
the ticked box. An expectation taken from a bench needs the condition it
rests on written beside it ("with nothing on the bus to
acknowledge"), so a different result reads as information, not as a
failure or a pass.

**2026-10-22: request-engine groundwork:** **a fake that never sends
what the device sends can't test the code that handles it.** Known
Issue #28, an in-proc TX indication ending the drain, was found by
reading the loader and stayed open with no test: the fake queued no
indications, so nothing could fail. Once the fake was modeled on the
VX's logged output, with an indication after every write, a test
written against the old loader failed at once: in-proc, all ten
replies landed after the next request. A second test showed what the
unhandled `START_OF_MESSAGE` indication, listed in the same issue,
actually did: it reached the session as an empty frame on both
backends. A fake earns its place
by reproducing a device's recorded behavior; one written from the
spec alone tests the code against the author's assumptions.

**2026-10-22: QML tests:** **a Qt Quick test passes through
warnings, and on Windows it prints nothing without a console.** The
first run of `test_qml` passed every case while LiveView logged
`Unable to assign [undefined] to QColor` on every profile switch: a
delegate being removed read the palette at index -1. Qt Quick Test
doesn't fail on a warning, so the page tests call `failOnWarning` for
the app's QML. The same run had printed nothing under ctest, because
with no console Qt on Windows sends its warnings and the test log to
the debugger; a failure would have shown as an empty log. The harness
forces stderr logging. A new kind of test needs one run that's made to
fail, to show its failures are seen.

**2026-10-23: small fixes:** **a debounce that counts events is
stretched by whatever spaces the events.** Link health reads a bus as
quiet after ten empty reads in a row, and only that debounce cleared
the backoff a hard failure starts. But while the backoff ran, it
spaced the reads too: one per cycle, 100 ms, 200 ms and so on up to
5 s apart. An adapter that came back on a silent bus read "Adapter
fault" for 26.4 s on both backends before it read quiet. Nothing had
timed it, because every recovery test recovered through a reply; it
showed when a test for the silent case was given a 5 s budget and
couldn't pass. Now any read that isn't a hard failure ends the
backoff, since the adapter answered, and a hard read starts it again,
so a dead adapter still isn't probed at the request cadence. A
count-based debounce needs its count checked against the slowest rate
its events can arrive at.

**2026-10-23: the request engine:** **a rewrite can leave a test
passing for the wrong reason.** `VxReplyArrivesInItsOwnRequestsCycle`
was written to catch an in-proc read that stopped at a TX indication:
under the fixed slot, the drain ended at that read and every reply
landed a cycle late. Under the request engine the same broken read
still got each reply in before the next request, because the engine
waits for the reply whatever one read returns. The test passed with
the read-on removed, and each reply would have cost a read slice that
nothing measured. Rerunning the old mutation after the rewrite found
it, and a test at the loader seam now pins the read itself. When the
code around a test changes how a failure shows, rerun the test's
mutation, not only the test.

**2026-10-23: the PID-support probe:** **a reply that doesn't name
its request can only be trusted while the replies are in step.** A
negative reply is `7F`, the service and a code: no PID, no DID. The
request engine correlated it by service alone, which did no harm while
a negative reply only ended a request early. Once the probe dropped
requests on one, a refusal arriving after its own request timed out
would have dropped the next request instead. It turned up while
planning the test for late replies, before that test had run. The
rule now is that a timeout puts the channel out of step
until a positive reply, which does carry the key, and an out-of-step
negative reply drops nothing. Before acting on a reply, check what in
it ties it to the request.

**A fake's default stops being harmless when something reads it.** The
fake's PID 0x00 bitmap was all zeros since the first fake, because
nothing read it but a `?poll=0x00` test that checked only the reply's
shape. Under the probe that bitmap says the fake's ECU supports no PIDs
at all, and every request in every `obd2` test would have been
dropped. The fake's bitmaps now list its canned PIDs, worked out by the
J1979 layout, and a test compares them with bytes written out by hand.

**2026-10-23: whole messages:** **a limit written in three places is
three limits.** The 64-byte write cap lived in the in-proc loader as
the frame's payload size, in the surrogate client as a wire constant,
and in the fake as a literal. Growing the frame moved the first, and
the first full run caught it only because
`HelperFailuresHaveOneCodePerCause` makes the same refusal on both
backends: in-proc took a 65-byte write that the surrogate refused. The
cap is now one named constant, `ECUIO_PT_WRITE_MAX`, read by all
three. A parity test earns its keep on exactly this drift, which each
path's own tests can't see.

**2026-10-23: `uds-generic`:** **fuzz the typed text on the day it is
written.** `fuzz_uds_query` went in with the `?did=` parser and found two
bugs in its first two minutes, before any commit. A range of `0000-FFFF`
expanded all 65536 DIDs through a quadratic duplicate check before the
1024-DID limit was applied, so one URI cost seconds (the harness ran at
134 inputs a second; 19,000 after the limit moved ahead of the
expansion). And an ECU prefix of `8` mapped to a request ID of 0, which
the set validator refuses, so a URI the parser accepted built a set the
session could never use. Neither was in the hand-written cases, because
both inputs are ones nobody would type on purpose.

**2026-10-23: identification:** **a buffer documented as "the first bytes" is a
contract its next reader breaks.** The worker handed the request engine a
six-byte copy of each reply's head, enough for a bitmap and for
correlating any reply, and the engine's comment said as much. Identification
made the engine read a reply's data, so the first HARNESS run showed a VIN
of three right bytes and fourteen of stack garbage, in the unit tests'
blind spot: they call the engine with whole replies. The fix keeps the frame
in the transport and hands the engine a pointer into it, so every consumer
sees the whole payload and no copy is made. The lesson is the order of
work: a seam that truncates needs its limit in the type (a length the
reader checks), not in a comment, or the test that uses the seam end to
end has to run before the one that stubs it is trusted.

**2026-10-24: the frame log's ring:** **a model's rows can read right
while its signals say otherwise.** The frame log became a fixed ring of
plain rows, which took a frame at the 10k cap from 45 us to 2 us (no
view attached). The first ring test read every row back and checked the
order both ways, and a mutation that announced the removal at the
newest end instead of the oldest passed it: `data()` was right, only a
`ListView` would have shown the wrong rows. The test now checks where
each removal and insertion lands. For a hand-written model, the row
signals are part of the contract, and a data-only test can't see them.

**2026-10-24: the mock's physics:** **a simulator checked one signal
at a time can contradict itself in every frame.** The drive cycle's
tests bounded each signal and round-tripped it through the wire, and
all of them passed while the limiter dropped the load to 45 % on each
bounce, so MAF sawed between 137 and 294 g/s though fuel cut leaves
the air flowing, and the warm loop's intake air reached 65 deg C at
163 km/h, 40 deg C over ambient, like a turbo car's. Each value was in range;
together they were no car. The rewrite was driven by checks across
signals at every tick: rpm against wheel speed in gear, MAF against
rpm and load, lambda against fuel cut, speed against the clutch. Those
checks then caught the rewrite's own slips, a clutch dump that stalled
the engine and a shift's last tick with rpm out of step with the
wheels, that no per-signal bound would have flagged. Where a real log
existed (the first vehicle's cold start, idle airflow and load), it
set the numbers; elsewhere the physics does, and the header says which.

**2026-10-24: the mock's clock:** **a simulation stepped by a sleep
runs at the sleep's real length, not its nominal one.** The worker
stepped the drive cycle 50 ms per frame and then slept 50 ms, and
Windows rounds a sleep up to its 15.6 ms timer step, so frames came
62.3 ms apart and the car played at 80 % speed against its own
timestamps: a 5 s limiter hold lasted 6.2 s on the clock, and a drag
run's 0-100 time read slow. The deterministic cycle tests never saw it,
because they step with no clock at all; recording the Dashboard for the
README did, when the 2nd-gear pull arrived seven seconds after the
phase script said it would. The worker now sleeps to a deadline that
advances one interval per tick, and
`CoreTest.MockFramesKeepTheTickInterval` bounds the mean spacing of the
frames' timestamps.

**2026-10-24: the mock's stillness:** **a model that converges exactly
reads as fake however right its physics.** With every signal consistent
at every tick, the drive cycle still looked synthetic on the Dashboard:
the cold fast idle held 1430 rpm for 17 s, the 100 km/h cruise held
2995 rpm and 100 km/h for 10 s, and staging held 815 rpm for 7.7 s,
because the idle controller and the driver's speed hold were exact
loops with nothing to disturb them. The first vehicle's own log showed
the opposite: its fast idle wandered 1,400-1,460 rpm. The other tells
were the hand-offs between phases, where the script, not the car,
moved: the driver pressing the throttle with the clutch in, the blade
snapping shut as the fast idle ended, a lift off the limiter that sat
at 7000 rpm fueled because only the limiter phase knew about the rev
limit. The fixes model what disturbs a real car (a hunting idle, a
driver's foot and eye, a road that isn't flat, the crank reading's
jitter) and give the driver human pedal rates and a lift for every
shift. Every disturbance is deterministic noise, so the tests stay
exact, and `CoreTest.MockDriveCycleReadingsNeverHoldDeadStill` now
fails a reading that holds still or steps between phases.

**2026-10-25: the mock's cold demo:** **check a model against the
window it's watched in, not only the tests' window.** The README's
Dashboard GIF showed coolant and oil under 100 deg F through a
full-throttle pull. The cold start's warm-up rate came from the first
vehicle and was right, but one loop is about two minutes and the GIF
was taken 29 s in, so every frame showed a cold engine. Later loops
already carried the heat over, yet measuring ten of them showed the
model never looked like a hard-driven car either: the radiator held
the coolant at 88-95 deg C even at WOT, and the oil topped out at 104 deg C
while swinging 14 deg C inside one quarter mile, which a 5-6 L sump
can't do. The fix kept the first loop cold and retuned the heat paths:
a radiator that can't keep up at WOT, piston and bearing heat into the
oil, and a sump mass that lets one pull move it only several degrees.
The second loop warms through the thermostat; from the third the
coolant runs 88-102 deg C, and by the fifth the oil has built to
108-117 deg C. `CoreTest.MockDriveCycleLaterLoopsRunAtOperatingTemperature`
pins both loops' character, and the GIF is now a quarter mile on a warm
loop. A review of the first retune found three things the tests hadn't
pinned: the oil's friction heat was added on top of the fuel's heat
rather than taken from it, the weaker radiator had left the fan
(102 deg C) out of reach, so it never ran, and the docs' "from the third
loop" figures came from the sixth. The heat shares, masses and
radiator now sit in named constants, the friction share comes out of
the block's when fueled, the fan cuts in on the quarter mile, and the
test checks the WOT peak, the fan and the first and last loops
separately.

**2026-10-25: the decode-cost benchmark:** **measure before
redesigning on a cost.** Known Issue #4 and the backlog's "Full signal
sets at full rate" assumed the per-frame match against every def on
the GUI thread would limit QtTune as profiles grew, and decoding on the
worker was planned on that ground. `bench_bridge` put the match at
about 3 ns a def a frame: under 2 % of the GUI thread for 1000 defs at a
full classic CAN bus. The change is still worth making, but for the
chart's per-sample time (#10), which a user sees, and an ADR justified
on CPU would have contradicted the number. Two costs stay unmeasured
and may come first at high rates: the worker's 4 KB copy per frame and
the tick's per-row update.

**2026-10-26: the replay transport:** **the first transport that
sends at time zero found a window the others hid.** Both connects
started the session before applying the connect, and the bridge's
callback was gated on the apply, so frames sent in between were
dropped and never counted. The mock's first frame comes a tick in and
J2534's after a request's round trip, so neither lost anything a test
could see. A replay's first frame is due the instant it starts, and at
full speed the whole file can go in that window; the round-trip test
lost it every run. The callback's gate now opens just before the
start. The replay also gave Known Issue #10 its first evidence: the
engine start replayed at 10x showed a Dashboard RPM peak of 1,195
against the recording's 1,261, the peak overwritten within its 100 ms
window.

**2026-10-26: decoding on the worker:** **the same window, a second
counter.** The replay's lesson above fixed the frame gate, but the
dropped-frame count was still zeroed when the connect was applied,
after the worker had started, so a replay at full speed that passed
the in-flight cap in that gap lost its drops from the count. A test
that held the event loop while a replay flooded in found it, at first
as a failure that came and went. Anything a connect resets belongs
before the start, with the gate. And **a benchmark column is cheaper
than a review:** the model's update per tick searched every row for
each value, quadratic in the profile (819 us a tick at 1000 defs),
which no review had flagged; adding the tick to `bench_bridge` to
cite in the ADR showed it the first time it ran. Last, **the comparison
that mattered was already on disk:** the plan was to keep both decode
paths in the app until a car could compare them, but both run the same
core functions on the same bytes; the vehicle sessions' recordings,
replayed through the new path, compared 24,632 values offline, and the
dual path never shipped.

**2026-10-26: one J2534 backend (ADR-0025; `ae1f57e`, `7c224c3`):**
**move the tests' seams before the code they pin.** The in-proc backend stayed alive
less for product reasons than because the suites reached the fake
through it: environment knobs toggled mid-session and hooks that only
an in-process module could see. Once every test read and wrote the
fake's control page (step 1), routing x64 through a surrogate changed
the suites only by halving them (step 2), and deleting the in-proc
calls, a net 367 lines of the loader, left every test's expectation
standing (step 3). The parity suite had been the evidence for the
change: the write cap, the SCONFIG codes and the ioctl cut each
diverged between the backends until a test ran both. The price, 18-28
ms a connect (docs/performance.md, "Connect cost: a surrogate per
session"), is one no user waits on.

**2026-10-26: the Dashboard's peak hold:** **close an issue on the
surface its evidence came from.** Known Issue #10 was opened from the
Dashboard's tach, 1,195 rpm against the recording's 1,261, and closed
when the strip chart kept the peak; the chart was where the fix
landed, so the chart was what its test checked. The gauges still held
each window's newest value, and the Dashboard's only peak test asked
whether a peak existed, not which. A review that went back to the
issue's first evidence found it; the tach now holds the window's
highest, and a test replays the fixture into it.

**2026-10-27: passive listening (ADR-0026's appendix):** **read the
standard before the design leaves draft.** The appendix proposed a
frame flag for "frames were lost before this one" as a new idea. A
check against J2534-1 v05.00 found the same rule already there, the
`BUFFER_OVERFLOW` bit "for the first successfully received message
after the overflow condition has cleared", so the flag took J2534's
name and meaning. The same read showed the J2534 path treating
`ERR_BUFFER_OVERFLOW` as a hard failure and dropping the read's
messages, which the standard says come back with it (review 86): a
deliberate choice, written down in a comment, that no test or bench
session had reason to question.

**2026-10-27: WiFi over TCP (ADR-0026's appendix):** **time the
failure path on each platform before fixing a limit around it.** The
appendix set a 2 s connect limit on the reasoning that, on the
adapter's own network, an answer or a refusal takes milliseconds. A
measurement before the code showed Windows taking 2.05 s to report a
refused loopback connect: it sends the SYN again every 500 ms after a
reset, by default for 2 s. A user typing the wrong port would have
read "no answer, is this computer on the adapter's WiFi?" instead of
"refused". Two SYN retries (`SIO_TCP_INITIAL_RTO`) bring it to about
1 s, and `Elm327TcpTest.NothingListeningIsARefusal` holds it under the
limit on every CI runner.

**2026-10-28: Android background sessions (ADR-0029):** **when a
thread stops and no tool can see it, have the process report its own
stack.** The screen turned off with the app in front stopped the GUI
thread for minutes in some screen-offs and not others. Thread states
showed nothing wrong, `jdb` shows only Java frames (and with it
attached, six screen-offs passed clean), `debuggerd` needs root, and
`simpleperf` couldn't record off-CPU time for another user's process.
A throwaway build with a watchdog did it: the GUI thread beat every
100 ms, and a watchdog thread that found it 2 s stale signaled it, its
handler unwinding its own stack into logcat. The first stalled
screen-off showed the GUI thread waiting on Qt Quick's render thread,
and the render thread waiting in Qt's Android plugin for a surface
Android doesn't make with the screen off. A filter that logged what it
dropped then showed the trigger, exposes while Inactive, arriving on
every screen-off: the intermittency was only in the race that followed,
so the fix could be judged by the trigger it blocked, not by counting
clean runs alone. Two more things the runs taught: the session clock
(`CLOCK_MONOTONIC`) skips the CPU's deep sleep, so a sleep left no gap
on Live or in a recording, and only the activity log's wall-clock
column against its session seconds showed it; and a phone's logcat
rotates in minutes, so evidence from a run away from the computer has
to go to a file.

**2026-10-28: the rename to Havne:** **land a migration before the
change it serves, and format only what the change moved.** The
preferences copy and the second recordings folder went in with the old
and new names still equal, so they were tested, mutation-checked and
committed while doing nothing, and the rename itself was one mechanical
change on top. That change was scripted (token rules, ordered from the
most specific, `QtTuneBridge` before `QtTune`) and dry-run on a copy of
the tree, which caught a comment that named the QML module across a line
break. Two things about formatting a rename: `git clang-format` saw the
moved `sessionbridge.cpp` as a new file and offered to reformat all of
it, and `git diff` limited to the new path can't pair the rename either;
the whole diff's hunks pair it. Of the statements the rename touched,
most were already outside the format, so only the lines it lengthened
past 80 columns and the continuations it shifted by one column were
fixed, keeping the commit a rename.

**2026-10-29: a review pass after ELM327 and Android:** **a fake that
drops an argument it doesn't model can't test what that argument
does.** The fake ELM327 stripped the response-count digit from each
request and answered every reply in full. With the digit sent where
it truncates a reply, the VIN request among them, the VIN still
arrived whole, and only a test pinning the command's text failed. The
datasheet counts the digit in lines, so a real adapter stops after
the first one, and a Service 01 PID whose reply spans frames would be
lost every time. A fake models the device's documented behavior for
every argument it accepts, or refuses the argument, so a test can see
the difference.

**2026-10-29: v0.3.4's tooling:** **count what the contract names,
not what a tool happens to print.** The ABI check's summary counted
`abidw`'s function declarations: 186 locally, 1,619 on CI's runner,
because the two libabigail versions keep different numbers of the
C++ library's declarations in the dump. The check passed either way,
since `abidiff` judges, but a number that moves with the tool says
nothing about the library; the exported `ecuio_` symbols (73) are
what the ABI promises, and the count is those now. And **a script
committed from Windows has no executable bit**: the ABI job's first
run failed with "Permission denied" (126). CI calls every script
through `bash` now, and a new one gets `git update-index --chmod=+x`.

**2026-10-29: the command-line client (ADR-0031):** **a branch the
development compiler never compiles hasn't been checked.** The last
change before the hand-over moved the ring-size knob's read to
`GetEnvironmentVariableA`, and the POSIX branch beside it reused a
name for a pointer; MSVC never saw that branch, GCC refused it, and
CI's first job stopped every other. An edit inside an `#ifdef` is
built on the other side too (the WSL tree takes half a minute) before
it's handed over. **A closed pipe isn't `EPIPE` everywhere:** on
Windows the write fails with `ERROR_NO_DATA`, which the CRT reports as
`EINVAL`; measured, the CLI now matches the Win32 code rather than
the CRT's broad one. **A test of backpressure needs a slow reader.**
The replay's wait was meant to be pinned by a golden run with the ring
shrunk to a few lines, yet a mutant that dropped instead of waiting
passed it: Python drained the pipe as fast as the replay filled the
ring. Reading 4 KB at a time with a pause (`golden.py --slow`) made
the same mutant drop 6,567 frames and fail. A test of a rate-dependent
property is mutation-checked before it's trusted. And **what can't be
sent can sometimes be sent another way:** Ctrl+C can't go to one child
on Windows, but Ctrl+Break can, to a child in its own process group,
through the same handler, so the stop ADR-0031 first left to a check by
hand became a ctest case.

**2026-10-29: SocketCAN, listening (ADR-0032):** **read what the
kernel promises before testing for it.** The overflow test stalled the
worker, flooded the bus, and looked for a flagged frame among those
the socket had held, and found none: the kernel stamps a frame with the
socket's drop count as it queues it, so every frame already in the full
buffer came before the loss, and the flood was over before the worker
read again. The first frame queued after the loss carries it, so the
test sends one more frame once the stall ends. Two smaller lessons from
the same day: **a kernel constant mirrored for portability is checked
against the real one where it exists**, which caught `NLA_TYPE_MASK`
being an `int` complement (-49153, not 0x3FFF) at the first Linux
compile; and **a virtual device's defaults move with the kernel**: WSL's
6.18 creates `vcan0` with CAN XL's MTU (2060), so CAN FD works there
with no setup, while CI sets 72 explicitly rather than trust a default.

**2026-10-29: session time counts sleep (ADR-0033):** **`steady_clock`
promises monotonic, not what happens in a sleep.** MSVC's counts it
(`QueryPerformanceCounter`), and so does libc++'s on Apple
(`CLOCK_MONOTONIC_RAW`); libstdc++ and Android's libc++ use
`CLOCK_MONOTONIC`, which stops. One type, two behaviors, and the phone
run that found it had to compare the activity log's wall clock with its
session seconds to see the 100 s hole. Core now names each platform's
clock outright. A related limit: **a test can't produce what the
runner can't do.** No CI runner or WSL VM can sleep, and on one that
hasn't since it started the clock that counts sleep and the one that
doesn't read the same, so the test that pins the clock can't see the
wrong one there. The rule that matters is tested through a seam (the
bridge's slept count), and the property itself waits for a sleep on
the bench.

**2026-10-30: the Linux packages (ADR-0035):** **a package is tested
the way its users will use it, not the way it was built.** The core
tree and `cmake --install` looked right, and a C++ consumer would have
linked; the first C program built through `find_package` didn't. CMake
picks the linker from the languages a project enables, so a C-only
project links a C++ archive with the C driver and loses the C++
runtime; the package now names it for such a project, as `ecuio.pc`
already did. And **a second machine finds what one machine can't.**
reprotest varies one build's folder, clock and locale, but both of its
builds start from the same checkout. Two CI runners' AppImages differed
in 46 bytes: `rcc` records each embedded file's modification time,
which is when that runner checked the code out. The core packages
embed no file times, and the two runners made the same bytes. Dated
by the commit, `QT_RCC_SOURCE_DATE_OVERRIDE` for `rcc` and
`SOURCE_DATE_EPOCH` for the squashfs, two runners' AppImages matched
too (2026-10-30, `1b457a4`); `rcc`'s alone left the squashfs's times.

**A suite's first run under the sanitizers is a review of its own.** The
SocketCAN bus tests had passed on every run before `core-sanitizers`
brought up `vcan0` (2026-10-30). There UBSan stopped the first case at
the test's own `memcpy` from an empty vector, an RTR frame's: its
`data()` may be null, which `memcpy` mustn't get even for no bytes.
Core was clean.

**2026-10-30: trouble codes (ADR-0037):** **an ABI check compares what
a consumer can reach, and nothing more.** The check linked core's
archive into a shared object exporting every `ecuio_` name,
`internal.h`'s included, though that header is never installed. The
first new query key grew three internal arrays, and the check called
it a break. It exports the public names alone (`66cba07`), and a
public function's changed signature still fails it. And **Qt Quick
Test runs a file's cases by name, not in the order written.** The
bridge keeps the last read after a disconnect, so a case that
disconnected, sorting first, left the empty-state case a read to show;
the empty-state case is named to sort first.

**2026-10-30: clearing trouble codes (ADR-0038):** **a test of what
shows must first be shown.** The Diagnostics page's QML tests made
their page under the `TestCase` item, which isn't visible, so every
`visible` they read was false: their checks that a button was hidden
passed whatever the page did, and the first check that something
appeared failed. The page is made in the test's window now. And **a
bound met by luck moves when anything before it does.** The drive
cycle's limiter-load check held at 95 % only because of where the
sensor noise fell; the engine-off phase shifted every tick by 17 s,
and it read 94.95. Its floor is what the model guarantees, near-WOT
air less the noise, 94 %.

**2026-10-31: full Service 01 coverage (ADR-0039):** **land the
schedule before the data it schedules.** The rate classes went in on
the ten PIDs, with their order tests written out by hand, before the
set grew; the growth then moved only the places where each class
wraps, and the order tests' diffs read as such. The other way round,
one commit would have changed both the order and the set, and a wrong
order would have hidden in it. And **the support report already said
what Live should hide.** The dropped list holds the first eight drops,
which on the grown set is fewer than a car drops; the bitmaps and
`ranges` hold the whole answer, so the bridge reads those.

**2026-10-31: the decode's index:** **a regression under the floor
needs a figure to stand beside.** Growing the `obd2` set to every
Service 01 field halved the replay load test's sustained rate, and
CI's floor (10,000 frames a second, set to catch an order of
magnitude) passed it. It showed only when the benchmark's figures were
set beside v0.3.4's, and a bisect found the commit, alternating the
builds run by run, because back-to-back runs of one build varied by
40 %. And **a test at full speed also tests the speed.** A bridge test
that replayed with faults at `speed=max` and required no frame dropped
at the bridge's gate passed because decoding kept the worker slow; with
the index the worker outran the GUI thread. It runs at 100x, where the
rows it checks don't depend on which thread is faster.

**2026-11-03: recordings in core and the SocketCAN runs:** **a
counter is the adapter's history, not the run's.** The kernel's CAN
error counters count from the adapter's attach, so a run's errors are
the difference between the reads before and after; a desk run's
sheet said every counter read 0, and error-pass read 30, left by the
run the day before. And **a command that reads standard input reads
whatever it's given.** `havne-cli stream --record` takes each line on
standard input as a marker, and the car run's script fed its own
commands on standard input: the listener took the script's last
lines as markers, and they never ran. A script gives such a command
`/dev/null`. And **a count of timer wakes is a property of the
machine.** The recorder's busy wakes, about 57 on the dev machine
against a floor of 30, read 18 on the macOS runner, whose timers fire
late; bounded against the same run's idle wakes, the test holds on
both.

**2026-11-04: the two-ECU car run.** (1) **A fake that answers inside
the first read hides the slow path.** The VX's 52 ms was put down to
the adapter for a day: the fake VX answers 4 ms after a write and the
desk bus's simulated ECU in 1.4 ms, both within the surrogate's first
read, so the re-read with no timeout left never ran off the car. The
surrogate's frame log, with the vendor's own timestamps beside the
host's, showed it in one pass: time an adapter by its own stamps
before calling a delay the adapter's. (2) **A fake that ignores a
setting can't catch a bug the setting causes.** The fake ELM327 parsed
`AT CFC` into an ignored variable, so no test could see an STN's
monitor dropping Consecutive Frames under `AT CFC1`.

**2026-11-05: the re-run.** **A fake built from a fix's premise passes
the fix.** The fake ELM327 dropped the Consecutive Frames under
`AT CFC1` only, because `AT CFC0` was the fix, so the fix passed its
test and failed on the car; the fake VX held only a read asked to
wait 0 ms, so the 1 ms call passed and held 10 ms on the car. A
behavior the fake takes from the fix's own reasoning is a guess until
the adapter shows it, and the run that checks the fix should measure
the guess too: the frame log's held time per vendor call did.

**2026-11-06: v0.5.0's review.** (1) **A parser's edge is settled by a
probe, not a read.** Three independent reads of core's new parsers
listed candidates, and each was kept only once a throwaway test failed
on it at the reviewed commit: a 1 MiB file of numbers with a huge
negative exponent took 13.7 s to parse, a computed signal listed before
its inputs was refused with no word of why, and a name with a line
break made its recording unopenable. (2) **An unseeded fuzzer tests
the first parser it meets.** From nothing, each structured harness
spent CI's 60 s at about the JSON reader's coverage, and one committed
fixture as a seed tripled it; the seeds are built from the fixtures in
each harness's own form, a leading options byte included. (3) **The
run a release names finds what its tests don't.** The done-when run on
the simulated car showed an imported gear as 3, not Drive: every tier
checked that the enum decoded with its label, and none that Live showed
it. (4) **A warning one compiler gives is the gate for all of them.**
An unused private field passed MSVC, GCC and clang-tidy locally and
failed the release PR's macOS, iOS, Android and fuzz builds, where
Clang treats it as an error; a local Clang build with warnings as
errors now runs before the PR.

**2026-11-06: v0.5.1's review.** **A wait proves what it waits for only
if the field can't already read as the answer.** A replay test waited
"until signal A has a value" on the model's value role, which reads 0
before any value, so the wait ended at once; the mock's first frame
usually still landed before the disconnect, and the test failed only
under load, as an empty recording the replay refused. That looked like
the recorder losing frames at its close until a throwaway probe printed
the recording's files: one line of header, and a session connected and
disconnected within a millisecond. The waits read whether a value came.

**2026-11-07: v0.6.0's review.** **A scrub that reads more forms has to
be measured for what it takes, not only for what it finds.** The export's
rule for identification replies on other IDs was widened to read both
ISO-TP addressing layouts and CAN FD's forms, so a manufacturer's reply
would be left out however it was framed, and its tests passed. Run over
every recording on hand before the merge, it left out 2,003 frames that
weren't identification and refused one export: adapters' payloads with
no ISO-TP header, read in the extended layout, and CAN FD frames whose
second byte happened to be a Service 09 reply's. Their bytes became
"identity values", and the check then found them in frames it kept.
Limiting the reads to the forms the standards give on each ID (normal
addressing on ISO 15765-4's IDs, each Single Frame form only at the
frame lengths ISO 15765-2 allows) brought both counts back to zero with
every test still passing. A rule that fails closed can still cost the
user their data; the corpus, not the unit tests, shows how much.

**2026-11-08: a histogram's caller that the first caller never was:** a
log2 bucket search over a 32-bit count has to stop at bit 31. A session
kept connected while one request's answers paused for 36 minutes or more
fed it a value past that, and the worker hung in the search. A histogram
fed from a new caller meets values its first caller never made, so a
search over a bounded type stops at the type's end, not at what the
callers have sent so far.

**2026-11-12: Qt's Android content engine and a name with parentheses:**
Qt 6.12's Android content file engine fails on a document named with
parentheses: `exists()` is false, and a write tries to create it under a
parent it cannot resolve ("Cannot create file, parent doesn't exist or
not a directory"). Encoding the name (`%20`, `%28`, `%29`) did not help;
the descriptor from `ContentResolver.openFileDescriptor` does. The first
repro on the test phone was the default export name twice in a row: the
picker names the second "name (1)". The same fault was why the empty
leftovers stayed, since the empty-at-entry judgment asked `exists()`. A
folder export is the other way round: the resolver opens existing
documents only, so the files of a new folder still go through the
engine, which makes them.

**2026-11-13: the open half of the same fault:** Qt Quick's `FileDialog`
on Android checks an open-mode pick through the engine, which takes a
document named with parentheses for missing; the dialog then refuses the
pick and keeps its previous `selectedFile`, so a page reads the file
picked before, without a word when that one still exists. No read path
can fix it, because the URL never reaches the page. The six open dialogs
ask ACTION_OPEN_DOCUMENT themselves (`startActivityForResult` through
plain JNI, the results through Qt's private activity-result listener; a
helper activity of our own is the fallback if Qt drops that API) and
hand the URI on as it came. The activity result arrives on Android's
main thread, so only the URI is read there (the intent is a local
reference) and the rest is posted on. Qt's JNI calls clear a Java
exception unseen, so the picker is resolved first for its own words,
which needs the manifest's `<queries>` from Android 11, and launched
through plain JNI, whose exception is checked.

**2026-11-13: a ParcelFileDescriptor reads its peer's status once:**
`close()` and `checkError()` each read the peer's status once, without
waiting (AOSP's `readCommStatus` on a non-blocking socket), and
`close()` reads it before it closes the data descriptor. So a writer
sees a provider's refusal only when the provider sent it before the
writer's close; a cloud provider that uploads after the end of input
can't report a failed upload through the descriptor. The order that sees
the most is `close()` (the `dup` first, then the descriptor), then
`checkError()`, which returns the status `close()` read. On the test
phone a save to a cloud provider with the network off read as saved, and
the provider uploaded it once the network was back.

**2026-11-12: a split test file's cases that leaned on each other:**
splitting a long QML test file into shares, every nth case to a process
of its own, put cases in new company. One had passed only because an
earlier case left a session connected; in its share it failed. Each
case sets up what it reads (a `cleanup()` or `init()` that disconnects,
the rows it checks made in the case), and a file with fewer cases than
shares is a configure error, so an empty share can't pass by running
nothing.

**2026-11-12: a close-mid-task case that had nothing to close:** a case
for "a close never waits for a task under way" closed straight after
queuing the task. The close emptied the queue before the pool had
taken the work, so the case passed with nothing running, and two
mutants of the code it guards survived. The case waits until the task
has taken its work (a hold the task reports), then closes.

**2026-11-15: a cost cut is not a crash fix:** a change to the Dashboard's bindings cut the script wrappers that hold a container from 36,092 to 36 a second, and at a 1 ms collector time limit the crash in Qt 6.12's incremental collector came more often, not less. Counts at the default setting didn't tell the two apart; a harness that raised the collector's rate did. Havne has Qt collect in one go (`QV4_GC_TIMELIMIT=0`) and keeps that until a Qt fixes the sweep.

**2026-11-20: equal turns counted turns, not bus time or rows:** the hold's first fairness gave each waiting channel a turn in rotation. A module with more rows then asked each of its signals less often than a module with few, and a long reply cost more bus time than a short one for the same turn. Ranking by the age of each channel's next row made every signal's rate about equal, and on the pacing bench the worst signal moved from the segmented modules to the biggest Single Frame module, so the figure to watch is the worst signal's median, not the totals. A rate class also makes a row's age on purpose (slow rows wait their share): a channel is ranked by its fastest class, never by the row its class turn would send.

**2026-11-30: a second reading checked the wrong thing:** a dump read each range twice and compared the readings. The comparison catches a frame lost or cut, which the transport and a check of each block's counter and length already catch; an error that repeats, such as a wrong address, reads the same twice and passes. It also doubled the time the module spent in its session: on the test car the module stopped answering 97% into the second reading. A commercial datalogger, measured on the same car and adapter, reads once at the same pace per block. A dump now reads once and holds every block to its request.

**2026-11-30: a shared compiler cache handed Ninja another checkout's headers:** twice in a day the main tree kept objects older than a changed core header (a struct field the objects had not seen crashed the ELM327 tests; a changed signature failed the x86 link). Ninja's `deps = msvc` and `.ninja_deps` were in order. The tree's recorded dependencies were not: sccache serves a hit with the `/showIncludes` lines of the checkout that compiled the entry first, so a file built first in a worktree recorded that worktree's headers, and an edit in the main tree matched nothing. `SCCACHE_BASEDIRS`, which lets checkouts share hits, normalizes the cache key and leaves the replayed text alone. `scripts/ninja_deps.py` now sits in front of sccache and rewrites every checkout's root in the compiler's output to the tree's own, and `verify.sh` removes the objects of a tree that already recorded foreign headers and fails if any remain after the build. A header edit now rebuilds its includers in a tree whose objects were all cache hits.
