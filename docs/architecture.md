# Architecture

A short map of how Havne fits together and why. Each section points to the document that holds the detail.

Havne is an ECU reader and logger. A Qt-free C++17 **core** sits behind a C ABI. It owns sessions, transports and signal decoding. A Qt 6 / QML **front end** turns the core's output into pages. Between them, a single **bridge** object moves data from the core's worker threads onto the GUI thread.

```
 QML pages: Home · Dashboard · Live · Diagnostics · Log · Recordings · Settings
   │  Theme (colors, link-state labels) · SignalHub (signals by ref)
   ▼  properties and list models, GUI thread only
 SessionBridge (app/)          the app's caller of the core
   │  worker → GUI marshaling, 100 ms coalescing, link-health polling
   │                   havne-cli (cli/): a session as JSON lines on
   │                   standard output, the public headers alone (ADR-0031)
   │                   python/havne (the havne package): the shared core
   │                   ecuio through ctypes, a wheel per release (ADR-0053)
   ▼  C ABI: core.h · signals.h · profile.h · j2534.h · serial.h · stream.h
   │         socketcan.h · vin.h · sim.h · recording.h · plugin.h · obdb.h · queue.h
 ecuio-core (core/)           no Qt, ever
   │  sessions + callbacks · profiles + decode · transports · pull queues
   │  recordings, exports, imports, health reports · the simulated ECU
   ├── mock://    worker thread, scripted drive cycle
   ├── replay://  worker thread, a recording's frames.csv at its own pace
   ├── elm327://  worker thread → a serial port (USB, Bluetooth SPP), a
   │              WiFi adapter's TCP socket, or a link the app opens
   │              (Bluetooth on a phone): an ELM327-compatible adapter's
   │              AT commands, one at a time
   ├── dvi://     worker thread → the same port, in OBDX's binary DVI
   │              frames (entered from ELM327 mode): writes framed by the
   │              adapter, replies reassembled in core
   ├── socketcan:// worker thread → a CAN_RAW socket on a Linux CAN
   │              interface: every frame, the kernel's times; requests
   │              through ISO-TP in core
   └── j2534://   worker thread → loader, which picks a surrogate by the
                  DLL's architecture: client ══ named pipe ══
          ├── ecuio-j2534-surrogate.exe      (x86 process, x86 vendor DLLs)
          └── ecuio-j2534-surrogate-x64.exe  (x64 process, x64 vendor DLLs)
```

## Three rules, and why

`scripts/source_rules.py` and the root `CMakeLists.txt`'s Qt-link check enforce the layering; each refusal names where the code goes.

1. **The core never links Qt.** Other front ends (mobile, scripting, another UI toolkit) must be able to drive the same core, and the core must build on a machine with no Qt. CI enforces this twice: a Qt-free job builds the core, and every configure fails if `ecuio-core` links a `Qt*::` target ([ADR-0001](adr/core.md)). `havne-cli` and `app/` reach core only through its public headers, so the UI parses no frames, and transports never include a decoder (nothing in `core/src/transports/` includes a header from `core/src/signal/`).
2. **The UI receives final display values.** Decoding, scaling and units live in the core, so there is one decode path and QML can't drift from it. Transports encode requests; they never decode.
3. **The C ABI is the boundary.** It uses opaque handles, flat `extern "C"` functions and POD structs with `flags`/`reserved` room, and status codes, enum values and wire opcodes are append-only. That keeps foreign-language callers working across versions. Every public name carries the core's own prefix, `ecuio_` or `ECUIO_` (ECU I/O). It names the domain rather than the product, so a product rename leaves the ABI alone. A strict-C compile of every public header pins it. Core also builds as a shared library (`ecuio`, ADR-0053) that exports those functions and nothing else, and a caller that can't take a callback on the worker reads a session through a pull queue (`queue.h`) on a thread of its own. A session has one caller by contract: its API is not safe to call from two threads at once ([ADR-0031](adr/clients.md)).

## Where the code lives

`core/src/` gives each part whose files share a name prefix a folder of its own, and `scripts/source_rules.py` keeps a file with one of those prefixes in its folder:

| Folder | What it holds |
|---|---|
| `transports/` | Each transport's worker and wire: `elm327_`, `dvi_`, `j2534_` (with the surrogate's client), `socketcan_`, `mock_` and `replay_` |
| `request/` | The request engine: pacing, probes, scans, and the requests an operation makes (`request_`) |
| `operation/` | Dumps, flashes and restores: their plans, checks, journal and sink (`operation_`) |
| `signal/` | Decoding: the frame decoder, the def index, computed signals, expressions and signal files |
| `recording/` | The recorder and the recording reader (`recorder`, `recording_`) |
| `plugin/` | Plugins: manifests, merges, conversations and operations (`plugin_`) |
| `sim/` | The simulated ECU (`sim_`) |

The session and the C ABI's entry points (`core*.cpp`), consent, conversations, exports, imports, health and the shared helpers stay at the top. A file includes a header in its own folder by name and any other by its path from `core/src/` (`"request/request_engine.h"`). `cli/` has the same shape by command: `operation/` (dump, dumps, write and the run they share), `view/`, `plugins/`, `check/`, `signals/`, `sim/`, `stream/`, `log/`, `transfer/` and `clear/`, with the shared lines and the smaller commands at the top.

## A frame's journey

| Step | Where | Thread |
|---|---|---|
| 1. The transport produces a frame (the mock's 50 ms tick, a recording's row when its time comes, a J2534 read, an ELM327 reply's lines reassembled, or a SocketCAN read) | `mock_transport.cpp`, `replay_transport.cpp`, `j2534_worker.cpp`, `elm327_worker.cpp`, `socketcan_transport.cpp` | transport worker |
| 2. The session hands it to every registered callback, from a snapshot of the callback list; then it decodes the frame against the profile's set and hands one batch of values, stamped with the frame's time, to each values callback ([ADR-0024](adr/core.md)); a recording session also puts the frame and its values into its recorder's ring, which the recorder's thread writes to the folder ([ADR-0049](adr/recordings.md)); each pull queue a caller opened gets a copy, which the caller reads on its own thread ([ADR-0053](adr/clients.md)); a session with a set of conditions attached judges each batch of values against it, and an armed recorder opens its window from the events ([ADR-0063](adr/conditions.md)) | `ecuio_session_dispatch_callbacks` | transport worker |
| 3. The bridge copies the frame (4120 bytes; its payload is inline) and posts it, unless 1000 frames are already in flight; the batch's values go straight into the bridge's staging, under a lock, so a frame dropped at the cap keeps its values | `SessionBridge::onFrame`, `onValues` | transport worker |
| 4. The frame log gets a row (a ring of the newest 10k plain rows, the hex formatted only when shown) | `handleFrameInternal` | GUI |
| 5. Every 100 ms the staging is swapped out: each signal's window (newest, lowest and highest, at their frames' times) goes into the signal model; link health and the recording's state are polled | coalesce timer | GUI |
| 6. Pages bind to the models: Activity to frames, Live and Dashboard to signals | QML | GUI |

**Why each step is shaped this way:**
- **Snapshot dispatch:** a callback can register or unregister callbacks without deadlocking. A callback must never close or destroy its session, because both join the worker it's running on ([ADR-0002](adr/core.md)). A dispatch already under way can call a callback once more after its unregister returns, so its `user_data` stays valid until close returns (`core.h`).
- **Backpressure:** it bounds frames *in flight*, never a lifetime count, so a fast bus drops frames rather than freezing the stream ([ADR-0003](adr/core.md)). A dropped frame misses the frame log, and its values, staged from the worker, don't. The recording misses neither: core writes it from the worker, before the bridge's callbacks.
- **A plugin's module on the worker:** on a channel a conversation plugin's module is bound to, a requesting worker hands each frame to the module after the engine takes it, before step 2, and steps the module each pass ([ADR-0066](adr/writes.md)). A security access's seed and key reach the module whole and the recording cut (`core/src/access_cut.h`), and so are a memory read's bytes while a dump runs.
- **Decode on the worker:** core runs the match and decode, so every front end gets values without a loop of its own, and the GUI thread's cost per frame doesn't grow with the profile ([ADR-0024](adr/core.md)).
- **Coalescing:** values reach QML at 10 Hz whatever the bus rate, because a bus can outrun the screen ([ADR-0005](adr/core.md)).
- **One clock:** every transport stamps its frames, the request engine schedules, the recorder writes `host_us` and the model ages values on `ecuio_clock_us`, which keeps counting while the machine sleeps (`CLOCK_BOOTTIME` on Linux and Android, where `steady_clock` stops; `ecuio_clock_name()` names it, which `havne-cli stream`'s start line carries). A sleep is then a gap on Live and in a recording, and the bridge logs "Asleep for N s" ([ADR-0033](adr/recordings.md)). Waits stay on `steady_clock`, the only clock the standard's waits take.

## Sessions, profiles and decode

A URI picks the transport, and an optional `?profile=` picks how frames decode.

| URI | Transport | Default profile |
|---|---|---|
| `mock://[label][?profile=…]` | Mock, on every platform | `mock` |
| `replay://<recording folder or frames.csv>[?query]` | Replay, on every platform ([ADR-0023](adr/transports.md)) | `raw` |
| `j2534://[vendor or DLL path][?query]` | J2534: Windows by vendor or path; Linux by an absolute library path, through the surrogate | `obd2` |
| `elm327://<port>[?query]` | An ELM327-compatible adapter on a serial port (`COM5`, `/dev/ttyUSB0`) or at a WiFi adapter's address (`192.168.4.1:23`), on every platform ([ADR-0026](adr/elm327.md)) | `obd2` |
| `dvi://<port>[?query]` | An OBDX Pro's DVI frames on the port `elm327://` takes ([ADR-0074](adr/transports.md)) | `obd2` |
| `socketcan://<ifname>[?query]` | SocketCAN, Linux only ([ADR-0032](adr/socketcan.md), [ADR-0040](adr/socketcan.md)) | `raw` |
| any URI with `?profile=raw` | as above | `raw` (log only, no decode) |
| any URI with `?profile=uds-generic&did=…` | as above | `uds-generic`: the DIDs the URI names, polled or scanned ([ADR-0020](adr/requests.md)) |
| any URI with `?profile=user.<name>` | as above | a signal file's set, the user's own PIDs and DIDs ([ADR-0051](adr/signal-files.md)) |
| any URI with `?profile=plugin.<id>.<variant>` | as above | a plugin variant's set, its files merged ([ADR-0052](adr/clients.md)) |

Every scheme shares one strict query grammar (`core/src/uri_query.h`; every form and default is in [addresses.md](addresses.md)). `ecuio_session_create` splits the query once and refuses any key the scheme's transport doesn't take, before anything attaches. `j2534://`, `elm327://`, `dvi://` and `socketcan://` share the request keys (the values are `core/src/request/request_params.h`) and derive their channels and requests the same way (`core/src/request/request_setup.h`), so a run sheet's query means the same on each.

A **replay** plays a recording's `frames.csv` ([ADR-0017](adr/recordings.md)) back through the frame API, each frame when the recording's own session time over the speed has passed. It holds only what the bridge received, never the requests, so it's passive: no request engine and no link health. Its default profile is `raw`, which can't decode a recording wrongly. A file that changed after create stops playback early with `ECUIO_ERR_RECORDING_CHANGED`, which the link state shows as `stopped`.

A **profile** is a named signal set ([ADR-0013](adr/requests.md)).
- **Signal defs:** each def says where its value sits in a frame (start byte, bit offset and length, value kind, byte order, scale, offset) and which frames it belongs to (message ID plus an optional mux key of up to 3 bytes). The decoder checks the def's kind and byte order before its bit parameters, and computes in `double` ([ADR-0016](adr/signals.md)). A number field reads up to 64 bits (exact through 2^53) and a third byte order reads a big-endian field that starts inside a byte ([ADR-0099](adr/signal-files.md)). A def's name is static; the O2 sensors' bank and sensor names depend on the car's own answer, so a session-time label beside the name is built in the core, the ABI, the Python bindings and the recorder ([ADR-0083](adr/recordings-store.md)).
- **The `obd2` set** also declares its CAN channel (requests to `0x7E0`, replies on `0x7E8`). Its defs carry Service 01 mux keys, so the J2534 and ELM327 transports derive both their receive filter and their requests from the profile; a bare `j2534://` needs no parameters.
- **The `uds-generic` set** is built per session from the URI's `?did=` entries (`core/src/uds_generic.h`) and owned by the session: one def per DID, keyed `62 <DID>`, and one channel per ECU named. Single DIDs are polled; a range is scanned once by the request engine beside the rotation.
- **Signal files** ([ADR-0051](adr/signal-files.md), [signal-files.md](signal-files.md)) are a user's own signals as JSON: core reads one from bytes through a strict parser (`core/src/json.h`), refuses everything it gets wrong with a line and column, and registers it as the profile `user.<name>`. Core never opens a path: the app and `havne-cli` read the file, so a phone's picked file goes through the same load. A recording holds the file it decoded with as `signals.json`, and a replay decodes through that copy when it still matches.
- **Refused signals:** a request a negative reply refuses leaves the rotation and goes into its channel's support report (`ecuio_session_get_channel_support`); core's `ecuio_refused_signals` maps each refusal to the defs that read its reply, `ecuio_refused_unlisted` counts those past a report's list and `ecuio_nrc_name` names the code (`profile.h`), so the app's Live row and `havne-cli`'s `refused` line name the same.
- **Plugins' data tier** ([ADR-0052](adr/clients.md), `plugin.h`): a package of signal files with one manifest. Each variant registers as `plugin.<id>.<variant>`, and a VIN's manufacturer code and model year propose the variants that fit. A plugin can't be freed while a session decodes with one of its sets (`ECUIO_ERR_IN_USE`).
- **Plugins' conversation tier** ([ADR-0066](adr/writes.md)): a format 2 manifest may carry a WebAssembly module. Core checks its shape before a runtime loads it (`wasm_check.h`), runs it in a sandbox (`wasm_sandbox.h`: an instruction budget for each call, a fixed memory counted by core's allocator, no import) and lets what it causes reach the car only through tier 2's ceiling (`tier2_ceiling.h`) and the engine's talk door (`request_talk.h`). A security-access attempts' store (`security_store.h`) keeps the failed attempts and their delay across a restart. A module binds only behind the consent gate (`consent_gate.h`); otherwise such a plugin is data only.
- **Plugins' operation tier: the dump** ([ADR-0066](adr/writes.md) section 4): a format 3 manifest may declare a plan that copies a module's memory. Gate 2's light envelope comes first: consent and the engine off; a plain dump warns on the parked confirmation, the vehicle still and the battery, never stopping for them, while a kernel-assisted dump is write-class: refused without the parked word and stopped while the vehicle moves. The start (`ecuio/operation.h`, `core_operation.cpp`) checks the plan on the caller's thread and hands it to the session's worker, which steps a pure machine (`operation_run.h`) from the conversations' hooks (`request_operation.h`) while the engine holds every other request back. Core makes each request, inside the read ceiling (`tier3_ceiling.h`). The bytes go through a ring to a writer thread (`operation_sink.h`), which seals the copy under its checksum (`ecuio/dump.h`, whose opening comment is the file's specification).
- **Enumerations and computed signals:** an enum def is a raw number with a label from the set's table (`ecuio_enum_label`); a computed def reads no frame and runs a bounded program over up to four other signals, each no older than its age bound, after its frame's own values in the same batch.
- **Registration validates.** Unknown or malformed profile names fail at session create, before any DLL loads. `ecuio_profile_register` runs the set validator, which accepts exactly the defs the decoder can decode, requires reserved bytes to be zero, and rejects duplicate def IDs; a refusal says which check failed and on which def or channel (`ecuio_validation_t`). The built-ins (`mock`, `raw`, `obd2`, `uds-generic`) can't be replaced or unregistered, and the registry keeps the caller's pointer, so a registered set must outlive its sessions (`profile.h`).

**Lifecycle:** `create` resolves the URI and profile and attaches the transport (for J2534, it loads and opens the DLL), so load failures surface there and nothing half-starts; `start` registers the receive filters and starts the worker; `close` stops the worker and tears the transport down, and is safe to call twice; `destroy` frees the session.

**Files that must change together.** Two encode/decode pairs, because a mistake in either half still passes structural validation:
- the mock encoder (`mock_drive_cycle.h`) and the mock defs;
- the `obd2` defs and the fakes' canned replies (`tests/fakes/fake_ecu.h`, the one ECU the fake J2534 DLL and the fake ELM327 both answer from).

Tests round-trip real frames through both pairs.

## J2534

The full reference is [j2534.md](j2534.md); the surrogate has its own, [surrogate.md](surrogate.md).

- **Routing:** the loader reads the DLL's PE header and loads it in a **surrogate**, a separate process of the DLL's architecture that the app talks to over a named pipe: the 32-bit one for an x86 DLL (which can't load into the 64-bit app), the 64-bit one for every other. A vendor DLL that crashes ends its surrogate, not the app. The transport above doesn't know which surrogate it's on ([ADR-0008](adr/j2534.md), [ADR-0025](adr/j2534-backend.md)).
- **The surrogate is single-threaded:** one request in, at most one vendor call, one reply out, so no locks exist. A vendor status is data, never a reason to exit ([ADR-0014](adr/j2534.md)).
- **Startup order is diagnostic:** the child connects the pipe *before* loading the DLL, so a handshake timeout means process startup stalled, an exit code names a failed load, and an unanswered open means a vendor stuck in its own code. One session log holds both the client's and the child's lines, on one clock.
- **The two build trees must match:** a fingerprint of the shared headers, checked at `OP_OPEN`, makes a stale `build-win32` fail at connect instead of misreading constants. The pipe is private: an unguessable name, a first-instance-only create, no remote clients, and a DACL for the current user alone. Paths are UTF-8 across the ABI and UTF-16 at every Windows call.
- **One worker loop** serves the profile's requests, a single `?poll=` PID (which outranks them), or passive listening. The request engine ([ADR-0015](adr/requests.md)) derives the requests from the defs (`41 <PID>` asks for `01 <PID>`, `62 <DID>` for `22 <DID>`), keeps one request out per channel and sends the next when the reply is in. Before a channel's rotation, its probe reads the ECU's supported-PID bitmaps, and a request leaves only when the ECU says it isn't supported, never on silence. Beside the rotation, each channel asks its ECU once what it is ([ADR-0021](adr/diagnostics.md)), then its trouble codes, readiness and freeze frame ([ADR-0037](adr/diagnostics.md)); and, when the user confirms a clear, its engine and vehicle speeds and then `04`, at 0 km/h unless the user confirms once more for a moving vehicle ([ADR-0038](adr/diagnostics.md)).
- **A focus narrows a running session** to picked signals (`ecuio_session_set_focus`, [ADR-0056](adr/app.md) section 2): the rotation on each channel asks only the picks' requests, while the probe, the DID scan, identification and diagnostics go on. It takes effect between two requests and lasts until it changes or ends.
- **The extended session is on request** ([ADR-0060](adr/requests.md)): with `?session=03` on `uds-generic`, each module's `10 03` goes out first, tester present (`3E 00`) fills a quiet gap, and three losses within 60 s fall back to the default session. `10 01`, `10 03` and `3E 00` are all the engine sends beyond the service table, which stays reads only.
- **Teardown order is a hard contract:** join the worker, then stop the filters, disconnect, close and unload. The worker calls vendor code through pointers that dangle once the DLL unmaps.
- **Never trust a vendor's message count under an error status.** Real adapters leave it untouched, so trusting it would replay stale frames as live data (`ecuio_trusted_count` in `j2534_ptypes.h`).

## ELM327

`elm327://` drives an ELM327-compatible adapter over a serial port that core opens itself (`\\.\COMn` on Windows, `termios` elsewhere), a WiFi adapter's TCP socket, or a link the app opens for it. A paired Bluetooth SPP adapter is a serial port on every desktop system, so core never touches a Bluetooth stack; the app opens one itself where it lists adapters ([ADR-0026](adr/elm327.md), [ADR-0028](adr/app-streams.md)). The full reference is [elm327.md](elm327.md).

- **A pure protocol layer** (`core/src/transports/elm327_protocol.h`) turns bytes into lines, parses frame lines, reassembles ISO-TP per CAN ID and formats the commands. It does no I/O and reads no clock, so every rule is a unit test over canned bytes.
- **The setup** sends contract commands, each of which must answer OK or the connect is refused naming the command and its answer. Headers stay on, so core sees every CAN ID and PCI byte. The adapter's memory is never written.
- **The worker** drives the same request engine as J2534's, with one command outstanding for the whole adapter, since an ELM327 takes the next only after its prompt.
- **App-fed streams** (`stream.h`, [ADR-0028](adr/app-streams.md)) are the port for links only the app's framework reaches (classic Bluetooth in the app, Bluetooth LE on Android): the app registers a stream by name (`bt:<address>`), core calls its `open`, `write` and `close`, which return at once, and the app pushes `opened`, the bytes it received and `failed`. Core reopens on the worker's backoff, so the app never reconnects by itself and never blocks core.
- **Discovery** (`ecuio_serial_ports`, `serial.h`) lists the ports the OS knows and opens none: an adapter's commands could disturb whatever else sits on a port, so the user picks it in Settings.
- **A wire log** per connect (`core/src/transports/elm327_log.cpp`, in the temporary directory, the newest 50 kept) is the counterpart of the surrogate's session log.
- **Passive listening:** a session with nothing to ask monitors with `AT MA`, which keeps the receive filter and never acknowledges; `BUFFER FULL` flags the next frame `ECUIO_FRAME_FLAG_OVERFLOW`. A session with no channel is refused at create.

## The simulated ECU

`sim.h` is a car with no car ([ADR-0046](adr/simulator.md)): the mock's drive cycle or canned values, or a recording's replies, with a second module, a signal file's or a plugin's DIDs, and faults on demand. On Linux `havne-cli sim <uri> --on <vcan>` answers requests on a virtual bus as the engine ECU; `havne-cli sim <uri> --elm327 tcp:<port>` serves it as an ELM327 adapter on a TCP port ([ADR-0055](adr/app-streams.md)).

## Link health

The J2534, ELM327 and SocketCAN workers judge every read and write (`core/src/link_health.h`) and publish one state. The bridge polls it on its 100 ms tick and maps it for the UI (`Theme.linkColor`, `Theme.linkLabel`).

| Core code | `linkState` | Means |
|---|---|---|
| `ECUIO_OK` | `ok` | Replies are arriving |
| `ECUIO_ERR_VEHICLE_TIMEOUT` | `quiet` | The adapter answers, but nothing arrives (debounced over ~1 s): no ECU awake on a bus that still acknowledges |
| `ECUIO_ERR_REQUEST_FAILED` | `requests` | Writes fail while reads stay clean: nothing on the bus ACKs (the adapter on no live bus, or a bus fully asleep) |
| `ECUIO_ERR_TRANSPORT_HARD_FAILURE` | `fault` | Reads fail: the adapter isn't answering |
| `ECUIO_ERR_RECORDING_CHANGED` | `stopped` | A replay's file changed after it was opened, so playback stopped early ([ADR-0023](adr/transports.md)) |
| no session | `disconnected` | |

- **Why writes are judged apart from reads:** a quiet bus fails every write while the adapter is fine. Calling that an adapter fault would send the user after the wrong problem.
- **Backoff:** while a failure lasts, probing slows from the request pace to one try per 5 s. Each write is also the recovery probe, so writing never stops. When reads recover but writes don't, the state steps down from `fault` to `requests`.
- **A set too large to ask whole.** A session on it asks nothing until something is picked, and reports no fault for that silence.

## The UI layer

The pages are QML over a thin C++ bridge. None of them parses a frame, converts a unit or picks a precision: core hands over final display values. Each part links to the doc that holds its detail.

- **The bridge** (`SessionBridge`, `app/bridge/sessionbridge.h`) sits between core and QML. Its callbacks run on the worker thread: the frame callback touches only atomics and posts a copy of the frame, and the values and conditions callbacks stage what they get under a short lock, which the 100 ms tick swaps out. Everything else runs on the GUI thread. It links QtCore, Gui and Network (no QML), so `test_bridge` exercises it headless. The bounds and the coalescing: [ADR-0003](adr/core.md), [ADR-0005](adr/core.md); the costs: [performance.md](performance.md).
- **Pages get data through one singleton.** The `App` QML module (the pages, `Theme`, the bridge's registration) builds as the static library `app_ui`, which the app and `test_qml` both link, so the QML tests load the module the app runs. Pages reach the bridge as the `Bridge` singleton, registered in `app/bridge/bridgesingleton.h` so the bridge stays QtCore-only and qmllint checks every binding ([development.md](development.md#everyday-tools)). It exposes a frame model (the newest 10k frames), a signal model (value, `hasValue`, `ageMs`, `decimals`, and a history of each window's lowest, highest and newest values for the charts), the unit system, device discovery and the link state ([Link health](#link-health)). A value never received shows "-", never a made-up 0, and an old one dims ([user-guide.md](guides/user-guide.md#read-live-values)).
- **Display strings come from core:** each def's name, and the unit and decimal places `ecuio_display_convert` gives for the chosen unit system ([ADR-0022](adr/signals.md)), so no page formats a value of its own.
- **Recording and viewing are core's** ([ADR-0017](adr/recordings.md), [ADR-0049](adr/recordings.md)): one folder per connect holds every frame, each decoded value and the activity lines. The worker queues them into a ring and the recorder's thread writes the files, so a slow disk never holds the worker up. Reading, exports, imports, the health report and the analysis log are core's as well, with `havne-cli` and the Recordings page as two front ends ([ADR-0054](adr/exports.md), [ADR-0056](adr/app.md), [the command-line client](development.md#the-command-line-client), [user-guide.md](guides/user-guide.md#view-and-export-a-recording)).
- **Pages and navigation:** Home, Dashboard, Live, Diagnostics, Activity, Recordings and Settings, in one navigation whose form follows the window's height: an icon rail on a desktop or tablet, a tab bar of five on an upright phone, and a menu drawer opened from the header on a short window or a phone on its side ([ADR-0082](adr/app.md), [user-guide.md](guides/user-guide.md)). Settings is the one place a session is connected: it composes the address and core judges it at connect ([user-guide.md](guides/user-guide.md#connect)). The connect lists group, never hide: recent first, the rest under "Other devices"; an opt-in setting reconnects to the last adapter once when Havne opens ([ADR-0097](adr/app.md)). Android's Back takes one route across the pages ([ADR-0059](adr/app.md)).
- **Desktop and phone share the module;** the phone differs in its navigation and the Drive view. The Dashboard's pages are one JSON document per form, and a gauge names its signal by a reference that outlives the profile (`SignalHub`: `id:<n>` for a built-in def, `key:<k>` for a signal file's own) ([ADR-0057](adr/app.md)). `Theme` resolves one of four palettes from the look and Night ([ADR-0058](adr/app.md)), so every page shows a link state the same way.
- **Preferences and vehicles:** Qt's `QSettings` under the product's name, or an ini file under `HAVNE_SETTINGS_DIR` ([development.md](development.md#everyday-tools)). A named vehicle is recognized by a salted hash of its VIN ([ADR-0027](adr/app.md)) and names the plugin variant picked for it. Every import (a plugin, a signal file, an OBDb set) is kept as a plugin in the app's one store, a copy named by its SHA-256 ([plugins.md](guides/plugins.md#share-one), [ADR-0064](adr/recordings-store.md)).
- **On a phone,** a session keeps running in the background ([mobile-build.md](mobile-build.md#the-phone-in-the-background), [ADR-0029](adr/releases.md)), and the phone's Bluetooth reaches core as an app-fed stream ([ELM327](#elm327)).

## How it's verified, and where to find what

The tiers, what each proves and the known gaps are in [testing.md](testing.md); what the stack costs is in [performance.md](performance.md). The fake emits only what a test injected or what it echoes, so J2534 tests assert exact counts; tests against the timed mock assert ranges. The other docs are mapped by the table in [README.md](../README.md#documentation), decisions are in [adr/](adr/README.md), and where the project is going is in [roadmap.md](roadmap.md).
