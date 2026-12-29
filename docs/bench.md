# Bench and car runs

Real adapters and buses test what the fakes cannot, because each fake is written from the same assumptions as
the code it tests. This page is the one runsheet for every bench, desk and car run, and the list of
assumptions only real hardware confirms ("BENCH prep", below).

## Purpose and safety

A run answers BENCH prep questions; one that stops early with its evidence beats one that finishes
undocumented. Rules for every run:

- Read [../DISCLAIMER.md](../DISCLAIMER.md). Ask the owner before putting anything on a real bus.
- Reads only on a car: Service 01, the trouble-code reads (02, 03, 07, 0A), Service 09, Service 0x22.
  Clearing codes (Service 04) stays behind the Diagnostics page's confirmation and is not part of a run. Any
  other write needs its gates and the owner's say.
- Parked (Park or neutral, brake set), outdoors or ventilated while the engine idles.
- Battery: ignition on with the engine off for a couple of minutes at most, with lights, blower and radio off and
  doors shut. Never leave the ignition on between connects: start the engine or key off. Under 12.0 V on the
  connector, start the engine first. The laptop runs on its own charged battery, not an inverter.
- Abort on a new warning lamp, a misbehaving gauge, relays clicking repeatedly, a hot adapter or an app crash.
  Order: Disconnect or close the app, unplug the adapter, key off. Write down what happened first.
- Scrub before anything is committed: VINs, calibration IDs, ECU serials (`49 02`, `49 04` and `62 F1 xx`
  replies), adapter serials, Bluetooth and Wi-Fi MACs, account names and local paths become placeholders such
  as `<BT address>` and `<path>`. The car is "the test car" and the phone "the test phone". A recording kept
  as a replay fixture keeps only `frames.csv` minus the rows starting `49 ` or `62 F1`
  ([../CONTRIBUTING.md](../CONTRIBUTING.md#handling-vehicle-data)). Recordings stay out of the repo.

## Procedure

### Pre-flight

- The commit under test is checked out on the machine that goes to the car, tree clean. Build `build-win32`
  before `build` (the app build prints "Deploying Win32 J2534 surrogate next to havne.exe"; without it an x86
  adapter fails with "no surrogate", [development.md](development.md#build-configurations)).
  `scripts/verify.sh` passes ([development.md](development.md#running-tests)).
- The vendor driver is installed (Settings lists the VX twice, as "x86" and as "x64", one per vendor DLL) and the
  vendor app and any other J2534 tool are closed: one process holds a device. Laptop: on battery, sleep never,
  lid does nothing, USB suspend off, updates paused.
- Note the start time so no test run or log pruning deletes the run's logs before they are pulled, and tick
  **Record sessions** before the first connect; it also turns on the surrogate's payload logging
  ([surrogate.md](surrogate.md)). Each connect keeps the previous surrogate log as
  `ecuio-surrogate.<stamp>.log`, the newest 50.
- A reference for values: the gauges, and a second scan tool between connects with Havne disconnected, never
  on the bus together.
- Rehearse once on the x86 fake (`j2534://<path to fake_j2534.dll in build-win32>`) and warm up `havne-cli` after
  a rebuild (`havne-cli devices`, a 5 s stream): antivirus can hold a new surrogate's first connect.

### Run

- Connect through Settings or `havne-cli stream "<uri>" --seconds N < /dev/null`. Link states: no banner
  (ok), amber "Vehicle not responding" (quiet), amber "Requests failing" (writes fail, nothing acknowledges),
  red "Adapter fault" (reads fail). Copy the "Session:" line (adapter, versions, battery), wait for the ECU
  and identity lines, compare values with the gauges, Disconnect and wait for `Disconnected:`.
- URIs: the bare adapter URI (`obd2`); `?profile=raw&filter=0x7E8` (listen only); `?poll=0x0C` (one PID);
  `?profile=uds-generic&did=F180-F1FF` (a DID scan, until the ECU line settles); `?pack=0` (one PID per
  request); `?txid=0x7DF` (functional request).
- Car order: ignition off (30 s); ignition on, engine off (about two minutes, then start on the same
  connect); idle (RPM against the tachometer, 13.4-14.5 V, coolant rising); restart (key off, wait 10 s,
  start: values resume without a reconnect). On a failure copy the activity log whole and stop.

### Post-session

- Disconnect, unplug, key off. Pull the surrogate logs, wire logs (`ecuio-elm327.<stamp>.log`) and recordings
  before `scripts/verify.sh` or any test run: a run spawns dozens of surrogates and the newest-50 cap deletes
  the session's logs. Scrub and leak-check what will be committed.
- File results where the project keeps them: the PR body for the change under test, and the BENCH prep list
  below with each verdict updated in the same PR. A refuted item becomes a fix or a Known Issue; a
  measurement that decides a design goes in a dated note on the ADR.

## J2534 bench (no vehicle)

The VX by USB, nothing else on the bus: the driver loads through the surrogate and accepts the filter.

- `j2534://OBDX Pro - VX`, two minutes: `OP_OPEN`, `OP_CONNECT`, `OP_START_FILTER` return status 0. Three
  writes succeed, then each blocks about 0.5 s and fails with `status 7`, since nothing acknowledges frames
  (#8); "Requests failing" follows within a second, the probe backs off to about 5.6 s, both processes stay
  under 1 % CPU, Disconnect gives one `OP_DISCONNECT`.
- `?profile=raw&filter=0x7E8`, 30 s: no writes, every read `ERR_BUFFER_EMPTY` (16), amber "Vehicle not
  responding" after about 1.2 s. `?poll=0x0C` and the `uds-generic` URIs end in "Requests failing" and each
  leaves one recording folder (`events.log`, `frames.csv`, `signals.csv`) and a session log.

## ELM327 (USB, WiFi, Bluetooth)

Reference: [elm327.md](elm327.md). The wire log holds every command, line and (with Record sessions) request
and reply; it carries identification replies, so scrub it.

- USB (the VX in ELM mode, no bus): a new `COMn` appears in Device Manager and Settings' **Refresh** (#11).
  `elm327://COMn` connects in seconds; copy the "Session:" line (`ELM327 adapter (ELM327 V2.1); ...`, battery
  0.0 V on USB power). Every request answers `NO DATA` and the link goes to amber "Link quiet" (#15). A
  refused connect names the command and the answer: copy it verbatim (#12).
- Cable pulled: connect, wait for "Link quiet", unplug about 10 s, plug in. Red "Adapter fault" within about
  10 s, then quiet again with no reconnect; copy the wire log's `unasked:` lines after the reopen (#16). A
  new `COMn` after replug cannot recover. `?baud=250000` connects and goes quiet.
- WiFi: `elm327://192.168.4.1:23` on the VX's open access point, nothing on its USB port, the VX power-cycled
  since the last USB session or unclean leave. Disconnect in Havne before leaving its network (#20).
- Bluetooth (the MX+, powered only by the OBD connector, so on the car): pair it, open its Outgoing port
  (Windows: More Bluetooth settings, COM Ports), `elm327://COMn`. The phone's Bluetooth is off or the vendor
  app closed: one connection at a time. Havne never writes the STN's parameter 2A; a "set not to wait past 7F
  xx 78" note means another app changed it. A Bluetooth drop (laptop's Bluetooth off 10 s): values dim after
  3 s, red fault within about 10 s, resume without a reconnect (#16).

## The car over J2534

The VX on the OBD port with the VX's driver on the laptop.

- Ignition off, 30 s: writes succeed and nothing answers (quiet after about 1.2 s), or on a fully asleep bus
  writes fail as on the bench; record which. The battery decides whether the next step runs.
- Ignition on, engine off: the first writes are the bitmap requests (`01 00`, `01 20`, ...), then the
  rotation; the ECU line reads `ECU 0x7E8: supports N PIDs; M requests, k dropped`; the identity line follows
  (scrub it). Engine-off values: RPM, speed and load 0, battery 11.8-12.6 V within 0.1 V of the "Session:"
  line. Idle: RPM near 600-900 matching the tachometer, values stay bright.
- Trouble codes at idle (#28): Diagnostics' MIL, stored, pending and permanent codes, readiness and freeze frame,
  then the same from a second tool with Havne disconnected. Never press **Clear codes...**.
- Several PIDs per request (#31), app disconnected: `havne-cli stream "j2534://OBDX Pro - VX" --seconds 60 >
  pack-on.jsonl` and again with `?pack=0`; compare the `timing` lines (packed counts, refresh, latency).
- Restart: the worker backs off from 100 ms to a 5 s cap, so more than about 10 s from restart to the first
  value is a finding; packing resumes (`packed` counts climb).

## The car over ELM327

The MX+ over Bluetooth or the VX in ELM mode by USB, with the same safety.

- Reference first: the VX on the OBD port, ignition off, connect 15 s, copy the battery, unplug. The MX+'s
  reading is held within 0.2 V of it (#13).
- Ignition off, MX+ paired: `elm327://COMn` 30 s, quiet or "Requests failing" on a sleeping bus. Ignition on,
  then start: the ECU line within seconds, reply IDs printed as `7E8` or `07E8` (#14), any `7F xx 78` line
  (#17), PID 0x42 within 0.2 V of the "Session:" battery.
- Rate: `?poll=0x0C` 15 s (replies a second from `frames.csv`); the VX in ELM mode matches (#14).

### The car over dvi://

One run, 2026-12-15, core 0.9.1, on Linux: one OBDX Pro VX over USB, firmware 1.1.12.447, the engine idling, the car
parked and in park. Signal reads only.

- The first connect was refused: `ATZ` answered `STOPPED`, then `DXDP1` answered `?`. The setup now sends `ATZ`
  once more (`dvi_setup.cpp`). The connects after it worked.
- Runs of up to two minutes. One of 120 s on profile `obd2` read 330 values a second with 0 timeouts and 0 dropped
  frames. The pacing rows had 0 timeouts.
- Beside a listen-only capture of the bus, no single-frame reply was lost next to another module's. That is a weak
  test of overlap: the replies it picked were single-frame.
- Not run over `dvi://`: any write, trouble codes, the app, Windows, Android, Bluetooth and WiFi.

## The phone (Android)

The CI APK (`gh run download <run id> -n havne-android-arm64-v8a`; `adb run-as` needs a debug build) with any
previous Havne uninstalled (each CI run signs with a new debug key); see [mobile-build.md](mobile-build.md).
Copy the Activity log after each step.

- Launch and `mock://`: Play Protect may warn (copy it). The five pages open from the tab bar (under 720 px
  wide), landscape and back relays the page, values move, and Home 30 s and screen off 30 s leave it
  connected (#21). With Record sessions on, `mock://demo` 20 s: the "Recording:" line says where files land
  and the recent recordings list replays one (#23).
- The VX's WiFi: mobile data off, join its network (stay on it without internet),
  `elm327://192.168.4.1:23?profile=raw&poll=0x0C` connects, then "Link quiet" (#15). Disconnect before leaving
  the network (#20). With mobile data on, record whether it connects or fails "no answer within 2 s" (#22).
- Files: `adb exec-out run-as <package> cat cache/<log> > <log>` per `ecuio-elm327.*.log` (`adb shell pm list
  packages havne` names the package; `ls -R cache files` lists them).
- Bluetooth on a computer, adapter paired in the system settings (Windows, Linux, macOS): Connection lists it by
  name after Refresh, a connect reaches the ELM327 with no COM port or `rfcomm` bound, a reconnect right after a
  disconnect works, the list stays put while connected, and Bluetooth off says so. Linux needs BlueZ; macOS asks
  once. Desktop BLE is refused.
- Bluetooth, no adapter: Adapter asks for Nearby devices once; paired devices list; **Scan for BLE** runs
  about 8 s; a non-adapter row fills `elm327://bt:<address>` and Connect errors without blocking; Bluetooth
  off then Refresh, and a denied permission, each say what to do (#24).
- The MX+ on the car (car order, through the phone): phone charged, screen on, Do not disturb, laptop
  Bluetooth off. A drop from the quick settings recovers as on the laptop; 20 connect/Disconnect cycles with
  values flowing: no crash, each recording ends `end disconnected`.
- Background: an adapter session shows a foreground notification naming the adapter by its address's last two
  parts only. Home 2 minutes and screen off 5 minutes keep the link with no gap on Live; in `events.log` the
  clock and "+seconds" columns agree within a second (#27); an "Asleep for N s" line means the CPU slept.
- Relay (developer mode, USB debugging, battery saver off): Settings, Adapter, select the MX+, **Relay**;
  `adb forward tcp:35000 tcp:35000`, then `havne-cli stream "elm327://127.0.0.1:35000?poll=0x0C" --seconds
  30`. A second stream fails with exit 3; **Stop relaying** ends the first.
- Documents (after picker or export changes; `mock://` only): export a layout twice under one name (the
  second is "(1)"), open both in each of the six open dialogs, cancel one, and export a recording as a
  folder; no "Cannot set ... doesn't exist" in `adb logcat -d`.

## SocketCAN desk (no car)

Linux only ([linux.md](linux.md)). A USB2CAN (`gs_usb`, `can0`, through `usbipd` into WSL) and the VX on an
OBD Y-splitter with one 120 ohm terminator and no ECU. Take the terminator out before the cable meets a car.
`ip -details link show can0` and `havne-cli devices` list `can0` first.

- Listening (#26): `sudo ip link set can0 up type can bitrate 500000 listen-only on`, then in WSL `candump -t
  A -e can0,0:0,#FFFFFFFF` and `havne-cli stream "socketcan://can0" --seconds 30`, and on Windows `havne-cli
  stream "j2534://OBDX Pro - VX" --seconds 10`. Havne hears the VX's 0x7E0 requests with the kernel's stamps
  and `can0` stays error active with TX 0. At 250000 Havne gets errors, not frames; detaching mid-session
  fails hard and recovers once `can0` is up again.
- Sending (#32): Havne refuses a controller without one-shot mode, so use `can-utils` after `ip link set can0
  up type can bitrate 500000 restart-ms 0 listen-only off`: `cansend can0 7E8#0241000000000000` under
  `candump -t A -e -x can0`. The frame echoes and the VX hears it with its session open; with it closed,
  record the echo against the first `no-acknowledgement-on-tx` error frame and the resends.
- Simulated ECU (#33): `havne-cli sim mock://sim --on can0 --desk-bus --seconds 120` in WSL, then `havne-cli
  stream "j2534://OBDX Pro - VX" --values --seconds 60` on Windows. `can0` stays error-active, `unflowed`
  stays 0, and another node on 0x7E8 (`cansend can0 7E8#0641000000000000`) ends `sim` with `yielded`, exit 1.
- Response pending (#17): `havne-cli sim "mock://sim?values=canned&faults=pending:3" --on can0 --desk-bus
  --seconds 45` answers every third reply as `7F <service> 78` and the reply 300 ms later. Run the VX through
  J2534 (`set ECUIO_SUR_LOG_FRAMES=1`) and in ELM mode (`elm327://COM4?profile=obd2&identify=0&diagnose=0`),
  each against its own `sim` run. Pass: `timeouts` 0 and `latency_max_us` near 300,000; in ELM mode the wire
  log shows whether the reply comes before the prompt or as an `unasked:` line.

## Two-ECU car

The VX (laptop) and the MX+ (test phone) on the test car, optionally the USB2CAN listen-only on the splitter
with its terminator out. Reads only.

- The second ECU's DIDs, engine idling, VX alone, in blocks (a session scans at most 1,024 DIDs): `havne-cli
  stream "j2534://OBDX Pro - VX?profile=uds-generic&scan=first&identify=0&diagnose=0&did=7E9:F180-F1FF"
  --until-scanned --seconds 120 < /dev/null`, then `D800-DBFF` and `DC00-DFFF`. Note each refusal code and
  pick found DIDs that are not identification (F18x are serials).
- Both ECUs in one session: `...&did=<DID>,7E9:<DID>&identify=0&diagnose=0` through the VX and as
  `elm327://bt:<BT address>` through the MX+, two minutes each. Both rows update, the ECU lines name 0x7E8
  and 0x7E9, no rate falls to the 100 ms wait, `havne-cli info "<folder>"` lists no unexplained findings and
  `frames.csv` holds both IDs.
- A second listener (#19): the VX running `obd2` on the splitter, the phone on `elm327://bt:<BT
  address>?profile=raw`, both recording, phone first. The phone hears 0x7E8 replies reassembled and not the
  VX's requests; `ATCFC0` answers `OK` before the first `AT MA` and each First Frame is followed by its
  Consecutive Frames. Pair replies across the recordings (aligned on UTC starts) for the clock difference's
  median and spread.
- The VX's reply latency, with `ECUIO_SUR_LOG_FRAMES=1` exported: `havne-cli stream "j2534://OBDX Pro - VX"
  --seconds 90 < /dev/null`, again with `?pack=0`. A reply about 50 ms after its TX indication in the
  surrogate log means the VX holds a read past its count; no `OP_READ call` lines means the Win32 surrogate
  was not rebuilt and warmed up.

## BENCH prep

Each item is an assumption in the code that only real hardware confirms. Numbers are stable: never renumber
or reuse one; code cites them ("BENCH prep #27"). Every CONFIRMED is for the adapters on hand (the OBDX Pro
VX and the OBDLink MX+); another adapter walks the whole list again. The x64 surrogate with the VX's
`OBDX_J2534_64bit.dll` has run identify and a PID stream on the desk bench (a simulated ECU on the desk
bus), not yet a car.

- **#1** Flow-control filter: bare 4-byte big-endian IDs, no PCI byte. Confirmed for the VX.
- **#2** Request framing `[4-byte tx ID][service][key]` with `ISO15765_FRAME_PAD`. Confirmed for the VX.
- **#3** No checksum byte on ISO 15765-4. Confirmed for the VX.
- **#4** 29-bit addressing (`CAN_29BIT_ID` above 0x7FF). Open: the test car is 11-bit.
- **#5** Timestamps in microseconds, wrap counted against the host clock. Confirmed for the VX; what sets its
  clock's zero is unknown and nothing depends on it.
- **#6** ReadMsgs statuses. Confirmed for the VX, which never returns `ERR_TIMEOUT` or `ERR_BUFFER_OVERFLOW`.
- **#7** Struct layout per J2534-1 v04.04 (ADR-0010). Confirmed for the VX.
- **#8** Vendor ioctl, filter and timeout behavior. Observed for the VX: reads run their full timeout; with
  nothing acknowledging, writes go three deep, then fail until a new connect; after a hibernation reads and
  writes fail with 27 until a new connect.
- **#9** Export names: spec `PassThruIoctl` first, legacy `PassThruIoCtl` second. Resolved: the VX uses the spec
  spelling.
- **#10** Session info (`READ_VBATT`, `PassThruReadVersion`; ADR-0019). Confirmed for the VX: millivolts, 0.0 V
  on USB power, within 0.1 V of PID 0x42 on the car.
- **#11** The VX gets a serial port over USB at 38400 baud (ADR-0026). Confirmed on Windows with the OBDX
  software and on Linux with none; whether it appears on Windows without OBDX's INF is open.
- **#12** The setup's contract commands each answer OK. Confirmed for the VX and the MX+ (STN2255).
- **#13** The readings' forms (`AT I`, `STI`, `STVR` or `AT RV`). Confirmed for both.
- **#14** Frame lines with `AT H1` reassemble and decode as through J2534. Confirmed for both.
- **#15** No bus answers `CAN ERROR`. Refuted for the VX: it answers `NO DATA`, which reads as quiet. Not a
  defect: it cannot tell a missing bus from a silent ECU.
- **#16** A lost link fails reads or writes, or goes silent for 5 s, and reopening on the backoff recovers.
  Confirmed for the VX on USB and the MX+'s Bluetooth.
- **#17** Response pending: an adapter that prints `7F xx 78` goes on listening. Open: the test car sent no 78;
  the simulated ECU's `faults=pending:<n>` on the desk bus is the test.
- **#18** The monitor's start and stop (`AT MA`, one space). Confirmed for the VX, bench and car.
- **#19** Listening hears another tester's replies. Confirmed for Single Frames on the MX+ and for multi-frame
  replies on the VX in ELM mode; refuted for multi-frame replies on the MX+ under every setup tried (First
  Frames print, Consecutive Frames never); only `STCMM1` is untried, and it acknowledges on the bus.
- **#20** The VX over WiFi. Confirmed in part: a session runs and leaving the network recovers on the backoff; an
  unclean leave hangs the VX's network side until a power cycle. WiFi with its USB port held: refuted, one
  link at a time.
- **#21** The Android app runs (ADR-0028). Confirmed; a `mock://` session may pause in the background since only
  an adapter session holds a foreground service (ADR-0029, accepted).
- **#22** `elm327://` over TCP from Android reaches the VX's WiFi. Confirmed on Android 16, mobile data off and
  on.
- **#23** Where an Android app's files land. Confirmed: the app's own storage, readable with `adb run-as`; a
  recording replays through Settings' recent recordings.
- **#24** Bluetooth on Android (permission, paired list, BLE scan, SPP link, reopen on the backoff). Confirmed
  for the MX+ on Android 16, in the background and with the screen off.
- **#25** A BLE adapter's service list finds the ELM327 characteristics. Open: no BLE adapter on hand;
  unit-tested over made-up service lists only.
- **#26** A real CAN controller, listening (ADR-0032). Confirmed for the Innomaker USB2CAN on a desk bus and the
  test car.
- **#27** A sleep counts in session time (ADR-0033). Confirmed on Android and Windows; a Linux suspend is not yet
  run.
- **#28** Trouble codes on a real ECU (ADR-0037). Confirmed for a car with no codes through both adapters. Open:
  a stored code, a multi-frame list, freeze frame values, a second scan tool's reading.
- **#29** Clearing codes on a real ECU. Confirmed for a car with no codes through the MX+ (`04` answered `44`).
  Open: a stored code erased, a permanent one kept, a second tool.
- **#30** The full `obd2` set (ADR-0039). Confirmed for the MX+ except the new values beside a second scan tool,
  which is open.
- **#31** Several PIDs per request. Confirmed for the MX+ and the VX; the fallback on a car that refuses packs is
  open (the test car does not need it).
- **#32** A real CAN controller, sending (ADR-0040). Refuted in part for the USB2CAN: its echo precedes any
  acknowledgement and without one-shot mode resends stop at error-passive, never bus-off, so section 2 keeps
  one-shot required. Confirmed on a bus of two. Open: an adapter with one-shot.
- **#33** The simulated ECU on a desk bus (ADR-0046). Confirmed for the USB2CAN and the VX.
- **#34** A busy bus through the surrogate: a listening session keeps up with a loaded 500 kbit/s bus with no
  `ERR_BUFFER_OVERFLOW`. Open: the fake cannot drive such a bus.
- **#35** Two modules' replies through the VX at once. Refuted on the test car without the hold (Known Issue #42;
  the lost replies are on the bus); with the hold none were lost in 5 minutes.
- **#36** The extended session on a real ECU (ADR-0060). Confirmed: entry, P2 and P2*, reads, tester present in
  quiet gaps, the `10 01` close. Open: the session read back, and a DID that reads only in the extended
  session (none on the test car).
- **#37** A talk's reply through the VX (ADR-0066): an 18-byte or 60-byte request goes out in one
  `PassThruWriteMsgs` and the reply arrives inside the 100 ms wait. Open: the fake DLL never segments.
- **#38** A quiet module on a car (ADR-0065). Confirmed for the backoff and the answering module's pace through
  the VX; the wake and the hold's protection after it are open.
- **#39** A session holds the host awake on its idle timer (ADR-0033). Open on every platform: pinned through
  core's seam, but no runner's idle timer runs and no Modern Standby machine is at hand.
- **#40** The iOS app runs on an iPhone. Confirmed to the launch only (no adapter); the rest is open.
- **#41** The macOS app runs on a Mac. Open: a CI runner launches it and connects `mock://demo`, but no person
  has run it on a Mac.
- **#42** The start's emissions probe through the VX, 11-bit and 29-bit (ADR-0065): which modules answer within
  the wait, whether a masked filter hears every 29-bit module, and the VX's filter count (Havne assumes 10).
  Open: pinned against the fakes only.
