# Havne

_From Norwegian *havn*, a harbor or port: Havne reaches a car through its ports. The verb *havne* is to end up somewhere, as in *havne i grøfta*, in the ditch; staying out of it is still your job._

[![CI](https://github.com/erickramer42/havne/actions/workflows/ci.yml/badge.svg)](https://github.com/erickramer42/havne/actions/workflows/ci.yml) [![Coverage](https://codecov.io/gh/erickramer42/havne/graph/badge.svg)](https://codecov.io/gh/erickramer42/havne) [![Release](https://img.shields.io/github/v/release/erickramer42/havne)](https://github.com/erickramer42/havne/releases/latest)
[![OpenSSF Scorecard](https://api.scorecard.dev/projects/github.com/erickramer42/havne/badge)](https://scorecard.dev/viewer/?uri=github.com/erickramer42/havne) [![OpenSSF Best Practices](https://www.bestpractices.dev/projects/15816/badge)](https://www.bestpractices.dev/projects/15816)

Havne reads and logs a car's modules, clears codes and dumps a module's memory, and with your consent flashes and restores a module held to that module's declared memory map, from an app, `havne-cli` or Python. It works through J2534, ELM327 or SocketCAN adapters on Windows, Linux, Android and Apple platforms.

[Download](https://github.com/erickramer42/havne/releases/latest) | [Try it](#try-it)

> [!WARNING]
> **Experimental.** Tested on one car. Read [DISCLAIMER.md](DISCLAIMER.md) before connecting it.

![The Dashboard through a quarter mile](docs/images/dashboard.gif)

*The Dashboard, simulated.*

## Highlights

Engineering:

- **Vendor drivers run out of process.** A crashing J2534 driver ends its surrogate, not the app ([ADR-0025](docs/adr/j2534-backend.md)).
- **Fast paths, measured.** The worker sustains 450,000 to 483,000 frames a second, over 80 times a loaded classic CAN bus; CI gates a floor and two ratios ([load test](docs/performance.md#load-test-the-replay-fixture-through-the-bridge)).
- **Protocol logic with no I/O, fuzzed.** The request engine, ISO-TP and the ELM327 layer take no I/O or clock, so rules are unit tests ([ADR-0015](docs/adr/requests.md)).
- **A stable C ABI.** CI compiles the headers as strict C and compares the ABI with the last release's ([ADR-0001](docs/adr/core.md)).
- **Layering is enforced.** The core never links Qt, and the UI parses no frames ([architecture.md](docs/architecture.md)).
- **Checkable downloads.** Each release carries signed provenance and an SBOM ([ADR-0035](docs/adr/releases.md), [testing.md](docs/testing.md)).

For users:

- **Live data:** a Dashboard of gauges, a table and chart, Night in amber or red, and a phone's drive view ([ADR-0057](docs/adr/app.md), [ADR-0059](docs/adr/app.md)).
- **Diagnose:** stored, pending and permanent codes with titles, readiness and the freeze frame, and every module's own trouble codes; a clear asks first ([ADR-0037](docs/adr/diagnostics.md)).
- **Unlock, flash and restore:** consented, held to each module's declared memory map, with a journal that recovers an unfinished flash from Home; writes have run on one car's engine module over one adapter ([ADR-0066](docs/adr/writes.md), [ADR-0072](docs/adr/flash.md)).
- **Your own signals:** signal files and plugins for Service 01 PIDs and Service 22 DIDs, each refused at load with line and column ([signal-files.md](docs/signal-files.md), [ADR-0051](docs/adr/signal-files.md)).
- **Alerts and armed recording:** a condition file raises an alert band and records around each firing ([condition-files.md](docs/condition-files.md)).
- **Record, review, share:** the Recordings page pans, zooms and overlays runs; exports are scrubbed and searched for the VIN before they are written ([ADR-0049](docs/adr/recordings.md), [ADR-0054](docs/adr/exports.md)).
- **No hardware needed:** a simulated car runs every page, and `havne-cli sim` serves it as an ELM327 adapter ([ADR-0031](docs/adr/clients.md)).

<table>
<tr>
<td><a href="docs/images/phone-drive-view.png"><img src="docs/images/phone-drive-view.png" alt="The phone's drive view in a pull at 6,044 rpm, boost 16.0 psi" width="240"></a></td>
<td><a href="docs/images/phone-codes.png"><img src="docs/images/phone-codes.png" alt="Codes on the test phone: the inspection verdict, the check-engine light, and stored, pending and permanent codes with their titles" width="240"></a></td>
<td><a href="docs/images/phone-dashboard-night.png"><img src="docs/images/phone-dashboard-night.png" alt="The phone layout's Dashboard with Night on in red" width="240"></a></td>
</tr>
</table>

![The Recordings viewer on a minute of the simulated car: rpm, throttle, lambda and boost through two pulls, each marked by a band](docs/images/viewer.png)

Every page, on a desktop and on the phone: [docs/guides/user-guide.md](docs/guides/user-guide.md).

Dark is the default look; Light and Night (amber or red) are chosen in **Settings, Display**. All are
`mock://demo` on the Windows app or the test phone.

- Desktop: Dashboard in [Light](docs/images/desktop-dashboard-light.png), [Night
  amber](docs/images/desktop-dashboard-amber.png) and [Night red](docs/images/desktop-dashboard-red.png); Live in
  [amber](docs/images/desktop-live-amber.png) and [red](docs/images/desktop-live-red.png);
  [Activity](docs/images/desktop-log-activity.png); a [recording](docs/images/viewer.png) and its
  [Conditions](docs/images/desktop-viewer-conditions.png); [link health](docs/images/desktop-link-health.png);
  [Home](docs/images/desktop-home.png).
- Phone: Dashboard in [Dark](docs/images/phone-dashboard-dark.png), [Light](docs/images/phone-dashboard-light.png),
  [amber](docs/images/phone-dashboard-amber.png) and [red](docs/images/phone-dashboard-night.png); Live in
  [Dark](docs/images/phone-live.png), [amber](docs/images/phone-live-amber.png), [red](docs/images/phone-live-red.png) and
  [on its side](docs/images/phone-live-landscape.png); [Codes](docs/images/phone-codes.png),
  [Activity](docs/images/phone-log.png) and [Settings](docs/images/phone-settings-display.png).

## Architecture

Three rules shape it: the core never links Qt, the UI receives final display values so decoding and units have one home, and the C ABI is the boundary. Six transports sit under it, from a simulated car to J2534. [docs/architecture.md](docs/architecture.md) walks through it, a frame's path from transport to screen included.

Where to look in the code:

| File | What it shows |
|---|---|
| [`core/src/request/request_engine.h`](core/src/request/request_engine.h) | Pacing, the probe and the DID scan with no I/O and no clock |
| [`core/src/isotp.h`](core/src/isotp.h) | ISO-TP on classic CAN, shared by ELM327 and SocketCAN; fuzzed |
| [`core/src/transports/j2534_surrogate_client.cpp`](core/src/transports/j2534_surrogate_client.cpp), [`surrogate/surrogate_main.cpp`](surrogate/surrogate_main.cpp) | Both ends of the out-of-process driver host |
| [`core/src/scrub.cpp`](core/src/scrub.cpp) | The scrubbed exports: the check that fails the export rather than write the car's identity |
| [`core/src/queue.cpp`](core/src/queue.cpp) | The pull queue: the worker never waits, the caller reads in batches |
| [`app/bridge/sessionbridge.cpp`](app/bridge/sessionbridge.cpp) | The worker-to-GUI boundary: backpressure and coalescing |

## Try it

Download from the [latest release](https://github.com/erickramer42/havne/releases/latest):

- **Windows 10 or 11 (x64):** unzip and run `havne.exe`. It isn't code-signed, so SmartScreen may ask first (**More info**, then **Run anyway**).
- **Android 12 or later:** open the APK; each release installs over the last.
- **Linux (x86_64, glibc 2.35 or later; 64-bit ARM, glibc 2.39 or later):** make the AppImage executable and run it ([docs/linux.md](docs/linux.md)).
- **macOS (Apple silicon, 14.4 or later) and iPhone (iOS 18 or later):** unnotarized and unsigned builds ([docs/mobile-build.md](docs/mobile-build.md#havne-on-ios-and-macos)).
- **Python 3.11 or later:** `pip install` the wheel, then `python python/examples/read_pids.py mock://demo` from a checkout ([`read_pids.py`](python/examples/read_pids.py)).

Then press **Demo data** on Home and **Connect**; with **Record sessions** on, each run opens afterward on the Recordings page.

From a terminal, `havne-cli` (beside `havne.exe`, or in the `.deb`) streams the simulated car and looks up a code:

```sh
havne-cli stream mock://demo --values --count 4
havne-cli dtc P0420
```

```output
{"type":"start","schema":1,...}
{"type":"session","backend":"mock",...}
{"type":"end","reason":"count","frames":4,...}
{"type":"dtc","code":"P0420","title":"Catalyst System Efficiency Below Threshold Bank 1",...}
```

To build from source you need CMake 3.21+, Qt 6.12 and a C++17 compiler:

<!-- doc-run: skip (builds the whole tree; CI's build jobs run these steps) -->
```sh
cmake -B build -DCMAKE_PREFIX_PATH=<qt-install>/<kit>
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

`-DHAVNE_BUILD_CORE_ONLY=ON` builds the core, `havne-cli` and their tests without Qt; `havne-cli stream mock://demo --values` then streams the simulated car as JSON lines. [docs/development.md](docs/development.md) covers the other platforms.

## Status and roadmap

The goal: Havne reads any car, and writes where the module accepts an owner-authorized tester (secure gateways and SFD cap the rest).

v0.9.3 (2026-12-30) is the latest release. It talks to a car's modules with your consent: every module's own trouble codes, extended sessions, unlock, and a memory copy, flash and restore held to each module's declared memory map (writes have run on one car's engine module over one adapter, and nowhere else). It also reads on-board monitors and more of Service 01, loads format 4 plugins with a key module in the sandbox, reads older cars through an ELM327, reads an OBDX Pro through `dvi://`, loads a J2534 driver on Linux, and recovers an unfinished flash from Home, waiting for the car's VIN first. A write past its first erase holds off a Windows sign-out or shutdown, tested with simulated session ends only.

- **Runs on** Windows, Linux and Android; macOS and iPhone builds launch in CI and on one iPhone, unvalidated on a person's Mac.
- **Verified:** CI on three OSes with sanitizers and fuzzing ([testing.md](docs/testing.md)); on hardware, three adapters, one car, one phone. Not yet: 29-bit addressing, other cars ([bench.md](docs/bench.md)).

| Version | Plan |
|---|---|
| v0.9.4-v0.11.0 | Writes over more transports; discovery of the whole bus; the scan tool |
| 1.0.0 | The finished reader: frozen and hardened, full featured on Windows, Linux and Android |

[CHANGELOG.md](CHANGELOG.md) holds what each release changed.

## Known issues

These numbers are stable IDs that code and docs cite.

- **#13. One device per registry entry.** The picker treats one registry entry as one device; several adapters behind one vendor DLL can't be told apart.
- **#41. The MX+ hears Single Frames only.** A listening session hears no segmented replies; use a SocketCAN controller in listen-only mode, or the VX in ELM mode.
- **#42. The VX loses a second module's replies.** Through the OBDX Pro VX on firmware 1.1.12.447, about 1% are lost during the first's segmented reply with the hold off (`?hold=0`), and on the car two modules' segmented replies lost about 6% of their flow controls; with the hold, on by default, none were lost on the desk or the car ([ADR-0065](docs/adr/app.md), [docs/performance.md](docs/performance.md)).
- **#50. The macOS app is unvalidated.** No person has run it on a Mac, and it is not notarized ([docs/mobile-build.md](docs/mobile-build.md#havne-on-ios-and-macos)).

## Documentation

| Document | What's in it |
|---|---|
| [user-guide.md](docs/guides/user-guide.md), [addresses.md](docs/addresses.md) | Using the app task by task; every address form and option |
| [architecture.md](docs/architecture.md), [docs/adr/](docs/adr/README.md), [roadmap.md](docs/roadmap.md) | How the parts fit and why; the decision records; where Havne is going |
| [testing.md](docs/testing.md), [phone-check.md](docs/phone-check.md), [performance.md](docs/performance.md) | Test tiers and gaps; the phone check before a tag; measured costs |
| [signal-files.md](docs/signal-files.md), [condition-files.md](docs/condition-files.md), [plugins.md](docs/guides/plugins.md) | Writing your own signals, conditions and plugins |
| [reference/cli.md](docs/reference/cli.md), [reference/plugin-manifest.md](docs/reference/plugin-manifest.md) | Generated: every `havne-cli` command and option, every plugin manifest key |
| [j2534.md](docs/j2534.md), [surrogate.md](docs/surrogate.md), [elm327.md](docs/elm327.md), [linux.md](docs/linux.md), [simulator.md](docs/simulator.md) | Each transport and platform; the simulated ECU for your own tests |
| [development.md](docs/development.md), [ci.md](docs/ci.md), [mobile-build.md](docs/mobile-build.md), [packaging.md](docs/packaging.md) | Builds, tests, CI, mobile builds, packages and releases |
| [CONTRIBUTING.md](CONTRIBUTING.md), [SECURITY.md](SECURITY.md) | Where to start; reporting a vulnerability |

## License

MIT; see [LICENSE](LICENSE). Havne uses [Qt](https://www.qt.io) under LGPL-3.0; Qt isn't bundled in this repository. Havne is an independent project, not affiliated with or endorsed by The Qt Company.
