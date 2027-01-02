# Architecture Decision Records

Each decision is one entry, `ADR-00NN: title`, in the file for its area: its status, the context, the
decision and why. Code cites a decision by its number alone. A decision that changes is rewritten in
place, short; a decision that replaces another marks the old one superseded. Numbers are never reused,
and git keeps every earlier text.

## [app](app.md)

The desktop and phone app: vehicle profiles, dashboards, night and drive views, the analysis log, the navigation.

- Vehicle profiles (0027)
- The analysis log (0056)
- Configurable dashboards (0057)
- Night mode as its own control (0058)
- The drive view (0059)
- A car-sized profile (0065)
- A screen-grab hook for scripted runs (0079)
- One navigation whose form follows the window's height (0082)
- Connecting without hunting: grouped adapters and a reconnect on open (0097)
- Signals back in one step: the gauge, the layout file and the setup file (0105, proposed)

## [clients](clients.md)

The clients over the C ABI: the command-line client, the plugin framework, Python bindings and KWP2000 on the K-line.

- The command-line client (0031)
- The plugin framework (0052)
- Python bindings (0053)
- KWP2000 on the K-line, a plan's second protocol (0078)
- The K-line dialect in the plan runner, one key for a K-line module, journal format 2 (0096)

## [conditions](conditions.md)

Conditions judged in core: alerts, triggered logging, markers and the live checks.

- Conditions (0063)

## [core](core.md)

The Qt-free core and its C ABI: callbacks, backpressure, frame ABI, decoding on the worker, versioning.

- Qt-free core behind a stable C ABI (0001)
- Callback identity by (callback, user_data) pair (0002)
- Backpressure bounds in-flight frames (0003)
- Coalesce signal updates to 10 Hz; pull API for the strip chart (0005)
- Frame ABI v0.3 and the session close/destroy split (0006)
- Decoding on the worker (0024)
- Semantic versioning from v0.4.0 (0048)
- One multi-DID 0x22 read through the request engine (0071)

## [diagnostics](diagnostics.md)

Trouble codes, vehicle identification, readiness, what is decoded on the device and a survey of the diagnostic interface.

- Vehicle identification (0021)
- Reading trouble codes (0037)
- Clearing trouble codes (0038)
- On-board monitor results, Service 06, read only (0084)
- A survey of a car's diagnostic interface, read only (0087)

## [diagnostics-device](diagnostics-device.md)

VIN decode, trouble-code titles and inspection readiness (0043, 0044, 0045), split from diagnostics.

## [elm327](elm327.md)

The ELM327 transport.

- ELM327 transport (0026)

## [app-streams](app-streams.md)

App-fed Bluetooth streams, the phone relay and the adapter emulator, split from elm327.

- App-fed streams (0028)
- The phone relays a paired Bluetooth adapter to a computer over USB (0047)
- The ELM327 emulator (0055)

## [exports](exports.md)

How a recording or a copy is viewed, what leaves the program and what comes in: the viewer, calibration tables, scrubbed exports, PCAP, candump and CSV.

- Exports and imports (0054)
- The viewer's chart in panes (0061)
- Triage after another tool's failed flash, its shared text (0080)
- Calibration tables, read side (0089)
- Editing a calibration: a draft, sealed versions, a compare by bytes, checksums proven on the original (0104)

## [j2534](j2534.md)

J2534 loader routing, the shared types, the vendor-call relay and the surrogate child.

- Host 32-bit J2534 DLLs in an x86 surrogate process (0008)
- Route in-proc vs surrogate at the loader by PE machine type (0009)
- SAE J2534-1 v04.04 is the contract; one shared types header (0010)
- Vendor-call relay (0011)
- J2534 transport adoption (0012)
- Single-threaded surrogate child; reads travel over the pipe (0014)

## [j2534-backend](j2534-backend.md)

The one backend, the Linux loader and the surrogate's token, split from j2534.

- One J2534 backend (0025)
- J2534 on Linux loads a library named by path in a child process (0070)
- The Windows surrogate under a restricted token, low integrity opt-in (0091, proposed)

## [recordings](recordings.md)

Session recordings, the shared writer and reader, and the session clock.

- Session recording (0017)
- Session time counts sleep (0033)
- Recordings in core (0049)

## [recordings-store](recordings-store.md)

The one store, reply timing, session-time labels and the recording container, split from recordings.

- Reply timing per request (0042)
- One store (0064)
- Session-time signal labels (0083)
- The recording container: one indexed, compressed file holding a bus's frames beside their decoded values (0088)

## [releases](releases.md)

Release engineering: signed Android builds, background sessions, symbols, SBOM and reproducible Linux builds.

- Android background sessions (0029)
- Signed Android releases (0030)
- Debug symbols with each release (0034)
- Linux downloads (0035)
- Updates: an opt-in check, provenance before any offer, no installer while unsigned (0093)

## [gates](gates.md)

What CI requires of a pull request: the mutation gate, coverage, ThreadSanitizer, the docs map, the fast lane and the model check of the flash journal and its recovery.

- A changed-line mutation gate on safety pull requests (0073)
- A change updates its docs or CI refuses it (0075)
- A fast required lane and sharded long jobs (0076)
- A model-checked spec of the flash journal and its recovery (0068)

## [requests](requests.md)

The request engine, protocol profiles, session info, declared sessions.

- Protocol profiles (0013)
- Request engine (0015)
- Sessions say what they run on (0019)
- `uds-generic` (0020)
- Reads in the extended session (0060)
- A module's session declared by its signals (0067)

## [research](research.md)

What a security research tool may send through core and the checks core holds at the wire for it.

- Python as a library for security research tools (0086)
- The research library's wire: STmin, functional bursts, sweeps, replay, private bytes (0090)

## [signals](signals.md)

Signal definitions, decoding, units, coverage and computed signals.

- Signal decoding (0004)
- Signal definition layout (0016)
- Display units (0022)
- Full Service 01 coverage in one set (0039)
- Computed signals in format 2 (0062)
- Functions with a past in format 4: prev, rate, smooth and total (0098)

## [signal-files](signal-files.md)

Finding a signal and signal files, split from signals.

- Finding a signal among many (0050)
- Signal files (0051)
- Wide and packed replies: fields to 64 bits, a big-endian bit run, a block of status bits and a record (0099)
- Candidates: an unknown DID's meaning, found from a recording and a signal only once a person accepts it (0100)

## [simulator](simulator.md)

The simulated ECU as a product.

- The simulated ECU as a product (0046)
- ECU definition files for the simulator (0094)

## [transports](transports.md)

Transport selection by URI, connect failures, replay, fault injection and legacy OBD-II.

- Transports selected by URI; failures surface at create (0007)
- Connect failures say why (0018)
- Replay transport (0023)
- Fault injection on a replay (0041)
- Legacy OBD-II through an ELM327 (0069)
- dvi:// enters OBDX's DVI from ELM327 mode on the same byte stream (0074)

## [socketcan](socketcan.md)

SocketCAN listening and requests, split from transports.

- SocketCAN (0032)
- SocketCAN requests (0040)

## [writes](writes.md)

The conversation tier, the write gates and the plugin format that declares a module family.

- The conversation tier and the write gates (0066)
- Plugin format 4 and the plugins folder (0077)
- Tier 2's gateway routes, 2C and 2A, and a functional ask more than one module answers (0095)

## [plugin-sequence](plugin-sequence.md)

A plugin's own write sequence: sandboxed code that orders a flash before the first erase and runs past it only at
steps the manifest declares.

- A write sequence from a plugin's sandboxed code, ordered before the floor and run past it only at declared steps (0102)

## [flash](flash.md)

The flash sequence, its journal and recovery, and actuator tests.

- The flash sequence, the journal and recovery (0066, the flash part)
- A format 4 flash declares its check, and may name a dump plan to read back (0085)
- The module's memory map, an allow-list core holds every write to (0072)
- Recovering a module another tool left part-written (0081)
- Actuator tests, routines and resets: declared by a plugin, held by a keep-alive core withholds (0103)
