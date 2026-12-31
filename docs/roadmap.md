# Roadmap

Where Havne is going, by area. Each item is product direction, not a promise of order or a release. What exists today is in the [README](../README.md) and the [user guide](guides/user-guide.md); why it is built the way it is is in [architecture.md](architecture.md) and the [decision records](adr/README.md).

Havne reads and logs first, and writes only behind safety gates. Anything that reaches a vehicle keeps the rules the current features follow: reads before writes, a confirmation for every clear or write, a protected region core enforces, and a formal specification of each write sequence.

## What Havne is for

The goal: Havne reads any car, and writes where the module accepts an owner-authorized tester (secure gateways and SFD cap the rest).

Havne is a vehicle ECU reader, logger and diagnostic tool. It covers these areas:

- **Vehicle communication:** diagnostic protocols, bus transports and adapters, and simulated vehicles and ECUs for testing.
- **Data acquisition:** logging, recording and replay.
- **Diagnostics:** inspection, health monitoring and repair workflows.
- **Data analysis:** rule-based, model-based and machine-learning analysis.
- **Calibration and tuning:** the safe reading and writing of ECU memory.
- **Visualization:** reporting and export of vehicle data.
- **Vehicle software safety:** formal specification, verification, fuzzing and test methods.
- **Other vehicle systems:** electric, hybrid, marine, powersports and heavy-duty.

## Near term: finishing what the current releases started

### Recovering from a flash another tool left unfinished

Havne recovers only a flash it journaled itself. A module another tool left part-written has no journal, sits in its bootloader and may refuse the plan's session, identity and security steps. The design comes first and stays behind the flash gates: it is proven on a bench module before it touches a vehicle that is not the user's own.

### Conditions

- Live checks as condition terms: gaps, rate drops, an ID never seen and broken ISO-TP on a live session, feeding alerts and armed recording.
- Link-health terms beside signal terms.
- A set of conditions evaluated over a recording in the viewer (the command-line tool's `info --conditions` does it).
- Functions over a signal's history: rate of change, smoothing, a running total and the previous value, in the next signal-file format.
- A sound on the desktop and a background notification on Android.

### The data tier

- Wide and packed replies: a record shape, a field past 32 bits and a signal per status bit.
- One OBDb variant per model-year range.
- The app catching up with the command line: checking plugins, value fixtures for packed replies and managing installed plugins.
- Calibration matching against the calibration an ECU reports.
- Signals back in one step: a gauge that names the plugin it needs and picks it after one question, a layout file that names its plugins, and one setup file that restores dashboards, vehicles, picks and plugins on a fresh install ([ADR-0105](adr/app.md)).

### The app's layout and Live view

- A side menu that wastes less space: a collapsed icon rail with tooltips on the desktop, and a bottom bar or drawer on narrow screens and Android, so Live and the Dashboard get the width back.
- Every screen reviewed at phone sizes: margins and headers that waste space, touch targets under 48 dp, text that wraps or clips, scrolling where none is needed, and a landscape layout that holds up.
- Strip chart panes the user arranges: Live takes the Recordings page's pane model (move a signal to a pane, new panes, a range per pane, saved per vehicle), drag a signal's label between panes by mouse or touch, a pane count the user sets, and paired signals (air-fuel ratio with lambda, short-term with long-term trim, engine speed with load) that join one pane.
- A steadier "now" marker on a slow adapter, value labels that stay put when two traces cross, and a mounted phone's drive view with captions, swatches and lamps sized for glancing.
- Screen-reader support on the signal settings, with Narrator on the desktop and TalkBack on the phone.
- The demo vehicle gains ambient temperature and knock retard.

### For other programs

The line-based stream interface gains a clock anchor on its start line (the UTC time at time zero and the clock it counts on), so another program aligns Havne's lines and a Havne packet capture merges with another capture on one timeline. Bus anomalies (a new ID, a rate change, malformed ISO-TP) arrive as lines of their own, driven by conditions.

The Python package becomes a library for security research tools ([ADR-0086](adr/research.md)): a raw request to any address pair with core's ISO-TP and timing, a declared and consented scope beyond the read-only services, sessions held open with a `10 01` at close, discovery, a hazard deny-list in a plugin's data, and the raw bus where the adapter allows. For bench unlock work it gains functional suppressed requests inside a conversation with core undoing them, a responder sweep, frame replay, each request's timing in the recording, private bytes kept out of shared logs and a hazard net of ISO 14229's own with no plugin loaded ([ADR-0090](adr/research.md)).

## Whole-vehicle discovery

- Finding every module on a vehicle, including modules that do not answer a broadcast, and naming each.
- Manifests of the modules a vehicle model should have, so a missing or silent module shows as a gap.
- A report of how a vehicle's diagnostic interface and gateway respond, writing nothing to a module: which addresses answer, with what timing, and what a gateway refuses ([ADR-0087](adr/exports.md)).
- Finding what an unknown identifier means from the person's own recording: each moving field fitted against known signals, its scale and offset snapped to a plain form, graded in words with the numbers behind it, and written as a signal only when the person accepts it ([ADR-0100](adr/signal-files.md)).

## A full-vehicle scan tool

- Enhanced codes from every module that answers, each with its snapshots and extended data.
- Clearing codes per module, each behind its own confirmation.
- On-board monitor results.
- A before-and-after report for a repair, showing which codes cleared, which monitors completed and whether the vehicle's health moved.
- Shop workflows: a catalog of service functions, guided actuator tests, and transfer of a module's configuration to its replacement.

## Plugins and per-ECU definitions

- Tools that create and package plugins.
- A sandboxed security-access kit, so a seed-and-key routine runs in the plugin sandbox and never as native code.
- Example plugins that dump and flash the simulated ECU over CAN and over K-line.
- Manufacturer plugins that carry their own write sequences.
- A plugin's own write sequence: sandboxed code orders the entry before the first erase and, past it, only computes a declared unlock, field or pick, with packed data made from the file before the erase, a takeover by another plugin's flash and a drill at consent ([ADR-0102](adr/plugin-sequence.md)).
- A plugin's conversation reaching a module behind a gateway, defining its own identifiers (`2C`), asking periodic reads (`2A`) and asking several modules at once on the functional address, each answering on its own channel, all of it still reads only ([ADR-0095](adr/writes.md)).

## K-line and other transports

- A raw K-line transport.
- KWP2000 dumps and flashes with the same journal, recovery and formal specifications CAN has: each write held to the plugin's memory map, and a K-line journal an older Havne refuses to read ([ADR-0096](adr/clients.md)).
- Legacy and other transports beyond the ones that ship today.
- Time-synchronized capture across several interfaces at once, on one timeline.
- High-rate ECU measurement over XCP or CCP, read side only.

## Whole-bus decoding

- A recording as one indexed, compressed file that holds a whole bus's frames beside their decoded values; today's recording folders stay readable ([ADR-0088](adr/recordings-store.md)).
- Signal databases for bus messages.
- CAN FD and 29-bit identifiers.
- Diagnostics over IP.
- Validation of message counters and checksums.
- Recognition of authenticated messages, so a signed message is reported as one rather than as noise.

## Calibration and tuning

The read side comes first. The write side follows behind the same gates as a flash.

### Read side

- A table definition format and a view of a dumped image, with a live cursor at the operating point, drawn only where the running calibration's CVN proves it is the image ([ADR-0089](adr/exports.md)).
- Suggested table corrections from logged data.
- Table usage maps showing where a drive spent its time.
- Ready-made safety alerts for tuned vehicles.
- A harness that tests a calibration change in simulation against recorded drives before it reaches a vehicle.

### Write side

- Map definition import.
- Table and curve editors on a draft in core, with checksum correction only where the definition's declaration holds on the original ([ADR-0104](adr/exports.md)).
- Diff and undo across calibration versions: a compare by bytes, undo in a draft, a revert from the original.
- Version management: sealed, noted versions under each original, and a restore of the original.
- Actuator tests, routines and resets a plugin declares and a person starts, held by a keep-alive core withholds ([ADR-0103](adr/flash.md)).
- Manufacturer plugins that supply the write sequences.

Every write keeps the journaled sequence, recovery after an interruption, protected-region enforcement and the safety gates, and the sequences are specified in TLA+.

## Sensors beyond the ECU

- GPS sources.
- Performance timing (zero to sixty, quarter mile) with error bars on each figure.
- Auxiliary sensors (wideband, temperature and other external devices) recorded beside the ECU's own signals.

## The simulator

- Shared test infrastructure: a clock the test controls, so an hour's scenario runs in seconds and a timing fault lands on the same instant every run.
- A product of its own: an installable simulated J2534 driver, ECU definitions as files (one JSON file per ECU, designed in [ADR-0094](adr/simulator.md)), scripted fault scenarios, and checks of another tool's protocol behavior.
- A test seam that starts the simulated drive cycle at a chosen point.

## Analysis

- Model-based analysis: a powertrain model corrected by live data.
- Virtual sensors for quantities no sensor reports.
- A driving coach built on the model.
- Vehicle health baselining: a baseline per vehicle, with drift detection against known failure signatures.
- Plain-language questions over recordings, answered by a language model that runs locally, so a recording never leaves the machine.
- A trip computer and maintenance reminders.

## Inspection and readiness

- A used-vehicle inspection report: odometer consistency across modules, evidence of recently cleared codes, and a check of the calibration against the reported calibration.
- An emissions readiness guide that leads a driver through the steps that complete each monitor.

## Electric, hybrid and other vehicle types

- Electric and hybrid vehicle data: high-voltage battery state, cell data, battery health and charging sessions.
- Marine engines and vessel buses.
- Powersports and motorcycles.
- Heavy-duty vehicles.
- A training kit for automotive education, built on the simulator.

## In the vehicle, and across vehicles

- An ignition-switched in-vehicle logger that starts and stops with the vehicle.
- A value feed for other applications on the same device.
- Synchronization across vehicles.
- Remote viewing of a live session.
- A session forwarded through a device in the vehicle.
- A shared registry of scrubbed vehicle coverage data, so a user learns what a model is known to answer before connecting.

## Visualization and export

- Video overlays synced to recordings.
- Comparing runs by engine speed or by distance.
- Scatter, surface and spectrum plots.
- Report export.
- Head-up and widget displays.
- Spoken alerts.
- Exports to motorsport analysis, time-series and home-automation tools.
- A browser-based recording viewer.

## Releases and trust

- Signed executables, an installer, and updates that verify provenance before they apply ([ADR-0093](adr/releases.md): the check is off until turned on, and the person installs).
- Provenance and a software bill of materials on every release, as today.

## Safety and verification

- More formal specifications of the write paths, checked in TLA+ alongside the code.
- Fuzzing, ISO-TP conformance and stateful protocol tests that grow with each new protocol.
- Mutation-checked safety tests, so a test that cannot fail is found.

## How the roadmap changes

Direction moves with what the bench and the road show. A feature that needs hardware or a vehicle run waits for one, and every run against a real vehicle starts with reads only. The [changelog](../CHANGELOG.md) records what has shipped.
