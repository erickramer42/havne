# Architecture Decision Records

Each decision is one entry, `ADR-00NN: title`, in the file for its area: its status, the context, the
decision and why. Code cites a decision by its number alone. A decision that changes is rewritten in
place, short; a decision that replaces another marks the old one superseded. Numbers are never reused,
and git keeps every earlier text.

| ADR | Decision | Area |
|---|---|---|
| 0001 | Qt-free core behind a stable C ABI | [core](core.md) |
| 0002 | Callback identity by `(callback, user_data)` pair, snapshot dispatch | [core](core.md) |
| 0003 | Backpressure bounds in-flight frames, not cumulative count | [core](core.md) |
| 0004 | Signal decoding: POD definitions, linear scaling, Intel byte order, message-ID gate | [signals](signals.md) |
| 0005 | Coalesce signal updates to 10 Hz; pull API for the strip chart | [core](core.md) |
| 0006 | Frame ABI v0.3 and the session close/destroy split | [core](core.md) |
| 0007 | Transports selected by URI; failures surface at create | [transports](transports.md) |
| 0008 | Host 32-bit J2534 DLLs in an x86 surrogate process | [j2534](j2534.md) |
| 0009 | Route in-proc vs surrogate at the loader by PE machine type | [j2534](j2534.md) |
| 0010 | SAE J2534-1 v04.04 is the contract; one shared types header | [j2534](j2534.md) |
| 0011 | Vendor-call relay: flat wire forms, identical ioctl whitelist at both ends | [j2534](j2534.md) |
| 0012 | J2534 transport adoption: caller-chosen IDs, transport-driven request loop | [j2534](j2534.md) |
| 0013 | Protocol profiles, selection by URI, capability by probe | [requests](requests.md) |
| 0014 | Single-threaded surrogate child; reads travel over the pipe | [j2534](j2534.md) |
| 0015 | Request engine, correlated, response-paced requests derived from signal definitions | [requests](requests.md) |
| 0016 | Signal definition layout, value kind, byte order, layout version | [signals](signals.md) |
| 0017 | Session recording, one folder per connect, frames.csv as the replay format | [recordings](recordings.md) |
| 0018 | Connect failures say why, status codes and a thread-local detail | [transports](transports.md) |
| 0019 | Sessions say what they run on, an info struct and the activity log's "Session:" line | [requests](requests.md) |
| 0020 | `uds-generic`, DIDs named in the URI, a set built per session, and a scan | [requests](requests.md) |
| 0021 | Vehicle identification, the VIN and the ECU's identifiers, asked once at connect | [diagnostics](diagnostics.md) |
| 0022 | Display units, metric or imperial, converted in core at the edge of the UI | [signals](signals.md) |
| 0023 | Replay transport | [transports](transports.md) |
| 0024 | Decoding on the worker, a values callback delivers each frame's decoded signals | [core](core.md) |
| 0025 | One J2534 backend, every vendor DLL runs in a surrogate process | [j2534](j2534.md) |
| 0026 | ELM327 transport, `elm327://` drives an ELM327-compatible adapter over a serial port, with the request engine | [elm327](elm327.md) |
| 0027 | Vehicle profiles, a named vehicle remembers its connection, its plotted signals and its recordings' name | [app](app.md) |
| 0028 | App-fed streams, the app opens the Bluetooth links core can't, and an `elm327` session runs over them | [elm327](elm327.md) |
| 0029 | Android background sessions, the GUI thread keeps running, a foreground service keeps the process, one Bluetooth connect at a time | [releases](releases.md) |
| 0030 | Signed Android releases, one release key, offline and in a protected environment, its certificate pinned in the repository | [releases](releases.md) |
| 0031 | The command-line client, `havne-cli` streams a session as JSON lines over the C ABI | [clients](clients.md) |
| 0032 | SocketCAN, listening | [transports](transports.md) |
| 0033 | Session time counts sleep, one host clock for core and the app, and a sleep that says so | [recordings](recordings.md) |
| 0034 | Debug symbols with each release, and USDT probes in core | [releases](releases.md) |
| 0035 | Linux downloads, an SBOM with each release, and reproducible Linux builds | [releases](releases.md) |
| 0037 | Reading trouble codes, readiness and the freeze frame, asked at connect | [diagnostics](diagnostics.md) |
| 0038 | Clearing trouble codes, each ECU by its own ID, behind a gate core checks | [diagnostics](diagnostics.md) |
| 0039 | Full Service 01 coverage in one set, paced by rate classes | [signals](signals.md) |
| 0040 | SocketCAN requests: ISO-TP in core, and a controller that sends only after its first request proves the rate | [transports](transports.md) |
| 0041 | Fault injection on a replay | [transports](transports.md) |
| 0042 | Reply timing per request: latency on the host's clock, the refresh interval on the frames' own | [requests](requests.md) |
| 0043 | VIN decode on the device | [diagnostics](diagnostics.md) |
| 0044 | Trouble-code titles on the device | [diagnostics](diagnostics.md) |
| 0045 | Inspection readiness | [diagnostics](diagnostics.md) |
| 0046 | The simulated ECU as a product | [simulator](simulator.md) |
| 0047 | The phone relays a paired Bluetooth adapter to a computer over USB, on its own loopback address, for havne-cli | [elm327](elm327.md) |
| 0048 | Semantic versioning from v0.4.0, with 1.0.0 the finished reader | [core](core.md) |
| 0049 | Recordings in core: a shared writer and an indexed reader | [recordings](recordings.md) |
| 0050 | Finding a signal among many: a group per def, one filter | [signals](signals.md) |
| 0051 | Signal files: a user's own signals as data | [signals](signals.md) |
| 0052 | The plugin framework: one package, three tiers, data first | [clients](clients.md) |
| 0053 | Python bindings: ctypes over the C ABI, a wheel per platform | [clients](clients.md) |
| 0054 | Exports and imports: scrubbed by construction, PCAP out, candump and CSV in | [exports](exports.md) |
| 0055 | The ELM327 emulator: `havne-cli sim <uri> --elm327 tcp:<port>` serves the simulated car as an ELM327 adapter on every platform, through an unbound sim in core and the adapter's text in havne-cli | [elm327](elm327.md) |
| 0056 | The analysis log: picked signals logged at the bus's own pace between Start and Stop, one wide row per sweep | [app](app.md) |
| 0057 | Configurable dashboards: pages of gauges, each bound to a signal by a reference that outlives the profile | [app](app.md) |
| 0058 | Night mode as its own control, with an amber and a red style | [app](app.md) |
| 0059 | The drive view: the phone's Dash with every bar hidden, the screen kept awake, and one route for Back | [app](app.md) |
| 0060 | Reads in the extended session, one built-in step | [requests](requests.md) |
| 0061 | The viewer's chart in panes, two cursors and a span's statistics | [app](app.md) |
| 0062 | Computed signals in format 2: functions, conditionals and chains | [signals](signals.md) |
| 0063 | Conditions: one model in core, stored as data and judged on the worker | [clients](clients.md) |
| 0064 | One store: every import becomes a plugin | [recordings](recordings.md) |
| 0065 | A car-sized profile: a set defines many signals, a session asks few, and a vehicle's plugins are read together | [app](app.md) |
| 0066 | The conversation tier and the write gates | [writes](writes.md) |
| 0067 | A module's session declared by its signals | [requests](requests.md) |
| 0068 | A model-checked spec of the flash journal and its recovery | [flash-model](flash-model.md) |
