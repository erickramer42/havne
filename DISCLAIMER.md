# DISCLAIMER: READ BEFORE USING

**This software may damage your vehicle's control modules.**

Havne is a cross-platform ECU reader and logger in early development.
It reads, and it can clear trouble codes. It can also copy, flash,
restore and recover a module, but only by the plans of a plugin you
imported and consented to, behind its safety gates and confirmations
(see [Plugins](#plugins)); writes have run on one car's engine module,
over one adapter, and nowhere else. A flash, restore or recovery offers
no Cancel once it starts, and a hang-up or window close past its first
erase is held until the write ends. Clearing and writing both change the
car. Errors in
this software, its configuration, a plugin, or your use of them, in
clearing or in writing, may result in:

- Corrupted firmware or calibration ("bricked" modules)
- Engine or transmission damage
- Disabled or degraded safety systems (ABS, TCS, stability control)

**Back up your ECU contents before any session where writes are
possible. Never flash a vehicle with an unstable power supply.**

## Current state

Havne sends diagnostic reads: OBD-II Services 01 ("current data"), 02
("freeze frame data"), 03, 07 and 0A (the stored, pending and
permanent trouble codes) and 09 ("vehicle information"), and UDS
Service 0x22 ("read data by identifier") and each module's own
trouble codes. On cars older than CAN OBD-II it reads over an ELM327
adapter on J1850 PWM or VPW, ISO 9141 or KWP. With a plugin you
consented to, it also unlocks a module and dumps or copies its memory
([ADR-0015](docs/adr/requests.md),
[ADR-0037](docs/adr/diagnostics.md), [ADR-0069](docs/adr/transports.md)).

It can clear trouble codes with OBD-II Service 04 ("clear diagnostic
information") from the Codes page's **Clear codes**, and a module's own
codes with UDS Service 0x14 from that module's **Clear codes...**, each
after a confirmation ([ADR-0038](docs/adr/diagnostics.md)). A plugin's
dump or write can also clear codes at its end, on the module or on every
module (a functional `04` or `14 FF FF FF`), or the codes the run itself
caused. A flash, restore or recovery that ends whole clears the codes it caused by default (`havne-cli --keep-codes` or Python `clear_caused=False` turns that off); a dump clears at its end; no confirmation line names a clear. Before a clear,
Havne saves the report to a file of its own in the recordings folder
and sends nothing if it can't. The confirmation says a clear works best
with the engine off and the ignition on; Havne then asks each ECU its
engine and vehicle speeds and clears at any engine speed, but asks once
more, naming the speed, before clearing one whose vehicle moves. Some
ECUs refuse a clear while the engine runs, and a clear may also reset
other values the manufacturer chose. A clear from a page goes to each ECU by its own
address, never every module at once. On an ECU that obeys, a clear
erases the stored and pending codes and the freeze frame, turns the
check-engine light off and sets the readiness monitors back to
incomplete; permanent codes stay. **Clearing has run on one car, with
no trouble codes stored, through an OBDLink MX+, with the engine
stopped and with it running; erasing a stored code has run only
against Havne's fakes and its simulated vehicle.**

Only when a session's address asks for it (`?session=03`, with the
`uds-generic` profile), or on a module whose plugin declares it and
that you allowed in the consent store, while a signal on it is read,
Havne first asks the ECU to enter the extended diagnostic session (UDS
`10 03`), keeps it there with tester present (`3E 00`) while it reads,
and returns it to the default session (`10 01`) when the reading or the
session ends ([ADR-0060](docs/adr/requests.md),
[ADR-0067](docs/adr/requests.md)). It sends no
write, routine or security-access request in that session. An ECU may
refuse the session (Havne then reads it in the default one), and some
behave differently while a tester holds them in it, so run it parked.
**The session has run on one car's modules, and only as the runs in
[docs/bench.md](docs/bench.md) show.**

It reaches a vehicle through:

- a **J2534 Pass-Thru** adapter, through the vendor's library (a DLL on Windows, a shared library on Linux);
- an **ELM327-compatible** adapter over USB, Bluetooth or WiFi, on
  Windows, Linux and macOS (`elm327://`);
- an **OBDX Pro** through its own frames (`dvi://`), on the same links;
- a **SocketCAN** interface on Linux (`socketcan://`);
- an **Android phone** (Android 12 or later) and a Bluetooth adapter.

Writes go only over J2534, SocketCAN on `vcan`, `mock://` and
`replay://`; any other link refuses a write at its start.

It has been tested against its simulated vehicle and fake adapters, on
the bench with real adapters and no vehicle, and in sessions on
**one** vehicle with **three** adapters (the OBDX Pro VX, as a J2534
adapter and in its ELM327 mode; the OBDLink MX+ over Bluetooth; and an
Innomaker USB2CAN on SocketCAN, listening only, on the OBD splitter),
from a laptop and from an Android phone. `dvi://` has run on one car, on one day
(Linux, one OBDX Pro VX over USB, engine idling, parked, signal reads
only) and otherwise only against a fake adapter: no write, no trouble
codes, no app, no Windows, Android, Bluetooth or WiFi over it. J2534 on
Linux has run only without a vendor's library. It has **not** been validated beyond that:
other vehicles, other adapters, Bluetooth LE adapters, 29-bit CAN
addressing, several ECUs answering at once, the older-car protocols on
a car, a recovery on a car, any write over another adapter, the Mac app
on a Mac and the iOS app past its launch are all untested.
[README.md](README.md) and [docs/bench.md](docs/bench.md) track what is
and isn't verified. Do not rely on its readings for safety-related
decisions.

## Plugins

Anything Havne may write to a vehicle comes from a plugin: a file you
import yourself. Havne ships the mechanics (the transport, the session,
the safety gates, the confirmations) and no vehicle's knowledge: no write
sequence, image or security-access key of any vehicle. **The project
distributes no plugin that writes to a vehicle.** The only one in its
source tree writes to Havne's simulated ECU, which is made up.

A plugin holds what Havne sends for it: its signals, its key
computation, its write plan and its firmware image. A plugin that talks
to a module, declares a session or writes names its publisher, a
contact, its license and its own terms, and Havne shows them word for
word before you consent to that version of the plugin, and again with
each write's warnings. Consent covers one version: a plugin that changes
in any way asks again. Only you give consent, in the app's dialog,
with `havne-cli plugins consent` or with Python's `ConsentStore.give`; no option on a run does it for you.
Havne doesn't check a plugin's signature: a publisher may sign, and you
check it with your own tool before you consent; a signature is not a
sign that a plugin is safe or correct. Havne's own
warnings and the terms in [Warranty and liability](#warranty-and-liability)
apply whatever a plugin's terms say. Havne is provided as is: you decide
whether to use a plugin and to write, and you are responsible for the
result.

## Using it on a vehicle

- **Don't operate the app while driving.** Set up the session before
  you set off, mount the phone or laptop where it can't fall into the
  footwell or under the pedals, and leave anything you need to
  operate to a passenger. Follow your local law on device use behind
  the wheel.
- **Route the adapter and its cable** clear of the pedals, the
  steering column and the driver's knees.
- **Clear codes only once you've read them and mean to.** What a clear
  erases can't be read back; Havne keeps the report in the recordings
  folder, but the car's readiness monitors start over and take some
  driving to complete before an emissions inspection.
- **A session keeps the adapter awake.** While it's connected, Havne
  asks the engine ECU for data continuously, and on Android it keeps
  running in the background and with the screen off. An adapter left
  plugged in, or a session left running with the engine off, drains
  the vehicle's battery. Disconnect when you're done, and unplug an
  adapter that doesn't sleep on its own.
- **Requests are traffic on the vehicle's bus.** They are the
  requests a scan tool sends, paced by the ECU's replies, but any
  device on the diagnostic port carries some risk. A module that
  behaves unusually while Havne is connected is a reason to
  disconnect.

## Your data

A session can read your vehicle's VIN and its ECUs' identifiers
(calibration IDs, serial numbers). Havne shows them in the activity
log, and, when **Record sessions** is on, writes them into the
recording's files on your device (`Documents/Havne/recordings` on a
desktop). An ELM327 session also writes a wire log to the system's
temporary folder. Havne sends nothing over the network except to the
adapter you connect to, and on Android it keeps its files out of the
phone's backup and out of a transfer to a new phone. Before you share
a recording, a log or a
screenshot, see [CONTRIBUTING.md](CONTRIBUTING.md#handling-vehicle-data)
for what to remove.

## Intended purpose

- **Diagnostics:** read and log vehicle data
- **Calibration (a map editor is not built):** a plugin's flash can
  write a calibration file you supply, held to the module's declared
  memory map
- **Research:** understand diagnostic protocol behavior

## Not intended for

- Defeating emissions controls or safety interlocks
- Circumventing manufacturer security in violation of any law,
  license agreement, or regulation
- Road use of modified calibrations where not street-legal

## Regulatory notice

Modifying engine control software may violate:

- US: 40 CFR Part 86 (Clean Air Act prohibitions on emissions
  defeat devices)
- EU: type-approval requirements
- Other jurisdictions: local emissions and vehicle-modification laws

Vehicle modifications may void your powertrain warranty.

## Warranty and liability

THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.
The authors accept no responsibility for vehicle damage, warranty
denials, regulatory violations, or any consequential losses arising
from use of this software. See LICENSE for full terms.

---

By downloading or using this software, you acknowledge that you have
read and understood these warnings.
