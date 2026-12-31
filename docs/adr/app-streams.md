# App-fed streams, the phone relay and the emulator

App-fed Bluetooth streams, the phone relay of a paired adapter and the ELM327 emulator. The transport itself is in
[elm327.md](elm327.md).

## ADR-0028: App-fed streams, the app opens the Bluetooth links core can't, and an `elm327` session runs over them

**Status:** Accepted.

**Context:** Two links do not fit a port core opens itself: classic Bluetooth on Android (an RFCOMM socket
through the Java API; no serial device exists) and Bluetooth LE everywhere (ELM327 text over a GATT service, no
OS port). QtBluetooth reaches both from the app layer; core reaching them would mean four native stacks in a
Qt-free library.

**Decision:**
- `ecuio/stream.h` lets the app stand behind an `elm327` port: `ecuio_stream_register(name, callbacks, &out)`,
  `ecuio_stream_unregister`, and the app's pushes from any thread `ecuio_stream_opened`,
  `ecuio_stream_received(data, len)`, `ecuio_stream_failed(reason)`. `ecuio_stream_callbacks_t` holds `open`,
  `write`, `close` (each returns at once), `user`, `flags` (0) and `reserved[5]` (no padding; 56 bytes at
  8-byte pointers). The header compiles as strict C (`test_c_abi`); statuses are append-only.
- A stream is named `<kind>:<id>`; the app registers one stream per adapter (`bt:<address>` classic,
  `ble:<address>` BLE) and core matches the whole name. A registered name is a port to `elm327://`, keys
  included; an unregistered name is `ECUIO_ERR_LOAD_FAILED`, "no such port". `?serial=` is refused (`BAD_URI`).
- Open: the port's opener calls `open`, then waits up to 10 s for `opened` or `failed` (attach runs on the
  connect thread and a reconnect on the worker, so neither blocks the GUI thread). A session stop ends the wait.
  The `LOAD_FAILED` detail is `failed`'s reason or "the link didn't open within 10 s". A failed, timed-out or
  stopped open is followed by `close`.
- Bytes in: `received` copies into a fixed 64 KB buffer allocated at register, which the worker's reads drain.
  Overflow drops bytes and the next read reports the port failed (lost ELM327 text cannot be resynchronized).
  Bytes received while no session holds the stream or between `close` and `open` are discarded; `open` empties it.
- Bytes out: `write` runs on the writing thread, must not block; the app queues to its own thread and splits to
  the link's size (a BLE write is the ATT MTU less 3). A later write failure is a `failed`.
- Failure and reconnect: `failed` ends the link; the worker's next read or write sees the port failed (a hard
  failure, ADR-0026), and the reopen calls `open` again on the backoff. The app never retries on its own. Core
  calls `close` when the session closes or before a reopen.
- Lifetime: `unregister` is refused with `ECUIO_ERR_INVALID_ARGUMENT` while a session holds the stream (the
  bridge closes the session first); after success no callback runs. Callbacks may run on any core thread and
  must never wait on the unregistering thread. `ecuio_elm327_set_stream_open_ms` sets the 10 s for tests.
- Core's glue is a third opener (`core/src/transports/elm327_stream.{h,cpp}`); the protocol layer, worker, link health and
  wire log run unchanged. The wire log names the link "bt:... (app stream)".
- The app side (`app/btstream.{h,cpp}`, `app/bluetoothdevices.{h,cpp}`, `app/blepicker.{h,cpp}`, built on
  Android and Linux, where QtBluetooth is required): classic Bluetooth is a `QBluetoothSocket` (RFCOMM) to the SPP service
  UUID on a paired adapter (pairing stays in the OS settings). BLE is a `QLowEnergyController` using the first
  match in order: Nordic UART (write `6E400002`, notify `6E400003`), `FFF0` (write `FFF2`, notify `FFF1`),
  `FFE0` (`FFE1` both), else the first service with one notifying and one writable characteristic. The picker is
  a pure function (UNIT-tested); it discovers every service's characteristics first, writes without response
  when allowed, and is up once notifications are on. BLE is verified only against the fake.
- Settings' device list adds the paired classic devices (Android's `getBondedDevices()` through JNI; type LE is
  `ble:`, else `bt:`) and BLE devices from a scan started by a button; rows compose the URI. Android 12 (API 31)
  is the minimum, for `BLUETOOTH_CONNECT` and `BLUETOOTH_SCAN` (`neverForLocation`), asked through
  `QBluetoothPermission` when Adapter first opens or at Refresh, Scan or a `bt:` connect, never at launch. The
  manifest declares `INTERNET` for core's TCP socket.
- The bridge stays QtCore-only: `setStreamPreparer`, pointed at the singleton by `main()`, registers the URI's
  stream on the GUI thread before every connect (one `BtLink` per adapter, kept until the app ends) or fails the
  connect before core is asked. A build without QtBluetooth (iOS) refuses a `bt:` or `ble:` URI with the serial port
  to use instead; a desktop refuses `ble:`. Core's calls are queued to the GUI thread in order and return at once.
- An aborted Android socket is retired, not deleted: Qt's Java reader keeps copying into it until `read()` throws,
  so deleting at once crashed the app on disconnect. The link leaves it until it reports unconnected, or 5 s
  (`app/bluetooth/btretire.h`); one already unconnected goes at once. `BridgeTest.BtRetire*` pins it.
- Bluetooth addresses identify a device like a serial number: they stay on the user's device and committed
  records scrub them.
- Tests: `Elm327StreamTest` (a pump thread plays the app against the fake ELM327), `test_c_abi`, the picker and
  URI rows in `test_bridge`.

**Why:** Pushes keep timing and the buffer in core and the app never blocks. Refused: public port ops with
blocking `read`/`write` (every front end would rewrite the queue and a mistake would hang the worker); the app
connecting first and handing core an open stream (a dropped link needs a second path outside the backoff);
Bluetooth in core (four stacks, one Java-only); a `ble://` scheme (only the port differs); naming by advertised
name (not unique; the address is what the platform reconnects by).

**Note (2026-12-12):** the Windows, macOS and Linux desktops use the same Classic path (`BtLink` over `QBluetoothSocket`),
beside the COM port, `/dev/cu.*` or `/dev/rfcomm0` that still works and `havne-cli` keeps using. QtBluetooth lists no
paired devices (a discovery finds only those in range), so each host's own list is read: BlueZ over D-Bus, Windows'
`BluetoothFindFirstDevice`, macOS' `IOBluetoothDevice pairedDevices` (`app/pairedclassic_*`); LE-only devices are left
out. Bluetooth LE stays Android's, as does the relay (ADR-0047): no desktop BLE adapter is on hand to test, so a desktop
refuses `ble:`. QtBluetooth is required on every app build but iOS, and macOS asks once for the Bluetooth permission.

## ADR-0047: The phone relays a paired Bluetooth adapter to a computer over USB, on its own loopback address, for havne-cli

**Status:** Accepted.

**Context:** Long runs (a DID sweep of every ECU) are `havne-cli`'s work, but the test car's adapter is a
Bluetooth one the desktop cannot reach from where the car is parked. `havne-cli` does not build for Android and
a phone Bluetooth link is the app's own (ADR-0028), so no outside program can open one.

**Decision:**
- `AdapterRelay` (`app/adapterrelay.{h,cpp}`) listens on `127.0.0.1` (port 35000 by default) and passes bytes
  between one TCP client and the adapter's link, reading none. The computer reaches it through
  `adb forward tcp:35000 tcp:35000` and runs `havne-cli stream "elm327://127.0.0.1:35000?profile=..."`. To core
  the phone is a WiFi adapter, so setup, requests, count digit and wire log run on the computer unchanged. The
  phone's own app runs no session while relaying.
- The adapter's link opens when the relay starts and stays open while computers come and go (an RFCOMM connect
  costs seconds). One computer at a time; a second is closed at once. A computer's bytes arriving while the
  adapter opens are held up to 4 KB (`kHeldMax`) and sent in order once open; past that the computer is
  disconnected. The adapter's link dropping ends the computer's, whose core reconnects on its backoff. The
  adapter's bytes with no computer connected are dropped.
- Classic Bluetooth only: `BtRelayAdapter` (`app/btrelay.{h,cpp}`, Android only) is an RFCOMM socket to the SPP
  service, connected by `btconnect.h`'s rules (one connect at a time, ADR-0029) and retired by `btretire.h`. It
  does not reuse the stream link, which is built around core's stream registry. BLE is not relayed.
- Off unless asked and never on a network: a developer-mode control in Settings' Adapter section (the selected
  `elm327://bt:` row, then Relay). It binds the loopback address alone; adb's forward (USB debugging on, the
  computer authorized) is the way in. Another app on the phone could connect to that port, so it starts only by
  hand, takes one client and stops with Stop relaying. Connect is disabled while it runs; it cannot start beside a
  session.
- `AndroidSession` holds ADR-0029's foreground service while a relay runs, so it survives the screen off for the
  hours a sweep takes (battery saver can still stop it; the run sheet says to turn it off).
- `app_ui` and `test_bridge` link Qt Network. `BridgeTest.Relay*` run the relay with a fake adapter and real
  loopback sockets on every desktop platform; the Bluetooth half is compiled by CI and runs only on the phone.

**Why:** Refused: `havne-cli` on Android (reaches WiFi, not Bluetooth, which only an app opens); the desktop's
Bluetooth (out of range); a relay on `0.0.0.0` (an unauthenticated port to a car's bus on the network); a
third-party Bluetooth-to-TCP app (an unknown program between the computer and the car).

## ADR-0055: The ELM327 emulator: `havne-cli sim <uri> --elm327 tcp:<port>` serves the simulated car as an ELM327 adapter on every platform, through an unbound sim in core and the adapter's text in havne-cli

**Status:** Accepted.

**Context:** The simulated ECU answers only on Linux's vcan (ADR-0046); off Linux `ecuio_sim_create` is
`ECUIO_ERR_NO_TRANSPORT`, so on Windows and macOS ELM327 tools (python-OBD, phone apps, Havne's own
`elm327://`) have no car to read without hardware. The test fake `tests/fakes/fake_elm327.h` models the adapter but is
test code answering from the tests' ECU. `havne-cli` includes only public headers (ADR-0031).

**Decision:**
- `ecuio_sim_create_unbound(uri, options, &out)` (`sim.h`) makes the same simulated car with no bus, on every
  platform: the whole URI grammar (`mock://` with `values`, `modules=2`, `profile=`, `vin`, `faults`;
  `replay://` with `loop`, `from`, `to`, `vin`, `faults`) and the same refusals in the same order (BAD_URI,
  UNKNOWN_PROFILE, INVALID_ARGUMENT, LOAD_FAILED). It opens no socket. No option is defined yet; stats,
  `ecuio_sim_set_value` and `ecuio_sim_destroy` work as on a bus; flags stay 0.
- `ecuio_sim_ask(sim, request_id, request, length, time_us, replies, capacity, &count)` takes one whole request
  as a tester sends it. Every ECU that hears that ID (its own request ID, or 0x7DF) answers as on a bus, faults
  and suppressed functional refusals included, each reply an `ecuio_sim_reply_t` (4136 bytes: `reply_id`,
  `flags`, `delay_us`, `length`, `reserved[5]`, `data[4096]`, pinned by static asserts and `test_c_abi.c`) in
  the ECUs' order. `*count` is every reply, the first `capacity` are copied, at most `ECUIO_SIM_MAX_REPLIES`
  (10). An ID no ECU hears gets no reply. A sim on a bus refuses ask (`INVALID_ARGUMENT`): its worker answers
  there and two callers would race over the ECU's state. One caller at a time; stats and `set_value` from any
  thread.
- The caller's clock: `time_us` is the ECU's time (microseconds since create), or `ECUIO_SIM_NOW` (-1) for the
  sim's steady clock. Ask ticks the ECU up to it; an earlier time is taken as the last's. A step over an hour
  steps the drive cycle through the last hour only.
- A fault is a reply's time and a flag: `late` starts 130 ms after the request (`ECUIO_SIM_REPLY_LATE`),
  `pending` is a `7F <service> 78` at once (`ECUIO_SIM_REPLY_PENDING`) and the reply 300 ms later in a second
  entry, `bad_sequence` (`ECUIO_SIM_REPLY_BAD_SEQUENCE`: last Consecutive Frame's number skips one) and
  `stalled` (`ECUIO_SIM_REPLY_STALLED`: last Consecutive Frame 160 ms after the one before) flag a segmented
  reply, `silent` is no entry. Counts are the bus's: a broken reply is not whole, the 78 is not the reply.
- `cli/sim/elm327_emulator.h` is an ELM327 v1.4b as its datasheet describes it and `tests/fakes/fake_elm327.h` models it,
  over public headers only; pure (bytes in, bytes out each due at a time). It keeps the AT settings (echo,
  linefeeds, spaces, headers, DLC digit, responses, protocol, `AT SH`, `AT CRA`/`AT CF`/`AT CM`, `AT ST`),
  answers `ATZ`/`ATWS` with a banner, `ATI`, `AT@1`, `ATRV`, `ATDP`, `ATDPN`, the setup commands of core and
  python-OBD with `OK`, anything else `?`; `ST` commands are `?` (a plain ELM327). A lone CR repeats the last
  command; any byte stops `AT MA` (which hears nothing).
- A request is hex, at most seven bytes, with an optional response-count digit; it goes to `ecuio_sim_ask` on
  `AT SH`'s 11-bit ID (0x7DF default) at the emulator's time, and each reply is framed as an ISO 15765 ECU
  sends it (Single Frame, or First Frame and Consecutive Frames, zero padded) and printed as the settings say.
  The adapter waits `AT ST`'s timeout (4.096 ms a count, 0x32 default) for each next frame, P2* (5 s) after a
  `7F <service> 78`, so a late reply under `AT ST 19` or a stalled last frame is lost as on a real adapter; the
  count digit ends a request after that many frame lines at once; nothing heard is `NO DATA` after the wait.
- The simulated bus is 11-bit CAN at 500 kbaud: protocol 6, or automatic (0), which finds 6. A 29-bit protocol
  hears no ECU (`NO DATA`), 250 kbaud is `CAN ERROR`, earlier protocols print `UNABLE TO CONNECT`.
- `havne-cli sim <uri> --elm327 tcp:[<address>:]<port>` serves the emulator on TCP (`cli/sim/elm327_listener.h`,
  `cli/sim/elm327_lines.h`). It listens on 127.0.0.1 unless the user names an address (`<a.b.c.d>`, `0.0.0.0` for
  every interface: the user's choice of a LAN-reachable listener, off by default). Port 0 takes one the system
  picks and the `elm327` line names it. One host at a time (another is closed at once); each connection is a
  power on, so settings start from defaults. Lines (schema 1): `start`, `elm327` {uri, listen}, `client`
  {event connected|closed|refused, peer}, `sim_stats` every 10 s while counts change, `end` {reason
  interrupted|seconds, counts}. A port that will not listen is an `error` line (LOAD_FAILED, address in the
  detail) and exit 3; a URI core refuses is the bus's `error` line. `--signals` and `--plugin` give the profile
  as for `--on`; `--desk-bus` is for `--on` alone; `--on` with `--elm327` is usage.
- Tests: `SimAskTest`, `CliElm327Test`, `CliElm327RunTest` (every desktop platform, with core's own `elm327://`
  session and python-OBD when installed), `CliUsageTest.EachBadCommandIsRefusedWithItsWords`.
- python-OBD 0.7.3 strips `0`, `1`, `2`, `x` and a backslash from both ends of a text item, so it reads the
  default VIN truncated.

**Why:** The no-car demo is the release's own app against `havne-cli sim mock://demo --elm327 tcp:35000`. The
C ABI grows by two functions, a struct and defines, append-only. Refused: a cli header over `sim.h` alone (it
answers only on a bus); the adapter's text in core (more ABI for one caller; the app connects to adapters and
never serves one, and the Python bindings can call `ecuio_sim_ask` directly); serving `tests/fakes/fake_elm327.h`
(test code and the tests' ECU in front of users); a thread stepping the unbound sim (the caller's clock gives
the same answers every run with no thread).
