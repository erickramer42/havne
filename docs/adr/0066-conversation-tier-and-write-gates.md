# ADR-0066: The conversation tier and the write gates

- **Status:** Accepted 2026-11-16. This record is v0.9.0's write phase
  ("phase 4" in the planning below), built in steps, each proven on the
  simulated ECU in CI before any car. As of 2026-11-20, step 1 is built
  and inert in v0.9.0 (the sandbox, tier 2's ceiling, manifest format 2,
  the key's window, the attempts' machine and its store: the appendices
  below), with no module bound. The rest is v0.9.1's (the note of
  2026-11-19 under Notes); nothing past step 1 is built.
  The appendix of 2026-11-23 settles the public build, consent and a
  plugin's publisher; the appendix of 2026-11-24 records the consent
  gate as built, and no signature is read.
- **Date:** 2026-11-16.
- **Builds on:** [ADR-0001](0001-qt-free-core-c-abi.md) (the Qt-free
  core, the C ABI as the boundary);
  [ADR-0013](0013-protocol-profiles.md) (profiles chosen by the URI,
  the URI as complete provenance, "what you connect to is a decision");
  [ADR-0015](0015-request-engine.md) (the request engine, its
  compile-time service allow-list);
  [ADR-0025](0025-one-j2534-backend.md) (one J2534 backend, the vendor
  DLL in a per-architecture surrogate, phase 4's Windows write
  transport);
  [ADR-0038](0038-clearing-trouble-codes.md) (the gate pattern for a
  change to the car: the report saved first, a confirmation that names
  what changes, a path that always works);
  [ADR-0041](0041-replay-fault-injection.md) (a recording as an ECU,
  faults at the ISO-TP level);
  [ADR-0046](0046-simulated-ecu.md) (the simulated ECU, its fault
  model); [ADR-0049](0049-recordings-in-core.md) (recordings, the
  folder core names); [ADR-0051](0051-signal-files.md) (signal files,
  the data tier's format); [ADR-0052](0052-plugin-framework.md) (the
  plugin framework, section 6's conversation tier and section 7's
  writes tier, bounded there and designed here);
  [ADR-0060](0060-extended-session-reads.md) (session control, the
  built-in session step); [ADR-0064](0064-one-store.md) (one store, the
  `lineage` carried into every import); [ADR-0065](0065-car-sized-profile.md) (the
  car-sized profile and sessions as data, the base the programming
  session builds on).
- **Amends, each by a dated note when built:** ADR-0052 section 6 (the
  runtime chosen, the guest ABI built, and the trust model settled: no
  signature is required to run a plugin); ADR-0052 sections 1 and 7, the
  write-signature rule reversed (they required a tier-3 plugin to be
  signed; section 2.4 drops it, for the reason 2.4 gives); ADR-0052
  section 7 (the writes tier takes its first steps in v0.9.0, behind a
  manifest and the gates, rather than waiting whole for 2.0, with whether
  a public build carries them left open); ADR-0048 item 4 (2.0 stays the
  public write product; the write mechanics start in v0.9.0 behind the
  gates, proven on the simulated ECU, which the major-number rule did not
  foresee); ADR-0046 (the simulated ECU gains security access, a readable
  memory region, a programming session and writable flash, and flash
  faults); ADR-0060 (the programming session as a sessions-as-data step
  on the module a write plugin drives); DISCLAIMER.md and STATUS.md (gate
  3's per-feature record, the write path's "Current state", and the
  roadmap line that writes are 2.0), changed in the same docs commit.
- **Leads to:** the rest of the conversation tier in v0.10.0 (gateway
  routing, dynamically defined DIDs, periodic reads, designed against
  the discovery capture); the mobile, WiFi and Linux write paths as later
  transport back ends behind this engine (section 7.2), with DoIP/ENET
  (ISO 13400) for newer vehicles, each placed in STATUS.md's roadmap as
  the owner schedules it; the public write product past 2.0 (map
  definitions, editors, diff and undo, tune management), which this
  record does not build.

## Context

[ADR-0052](0052-plugin-framework.md) set three tiers of plugin and
left two of them bounded but unbuilt. Its section 6 designed the
conversation tier (tier 2): code in a WebAssembly sandbox that opens a
module's doors (extended session, tester present, security access) and
reads, under a compile-time service ceiling that never allows a write.
It fixed the boundary and left the runtime, the guest ABI and the trust
model to the build. Its section 7 bounded the writes tier (tier 3): a
declarative operation plan core runs, with the plugin computing only a
value or a key, gated like a clear, with a backup first and a journal.
It placed the whole writes tier at 2.0.

v0.9.0 takes the first steps of both. The order is read first, then
write, in one phase, with the safety gates built before the write:

- Tier 2's first slice: the sandbox runtime, the guest ABI, security
  access (27) as the first conversation.
- Gate 1, the original copy (and the standalone dump): read the
  calibration as it stands into an immutable, versioned,
  checksum-addressed file, read back and compared. It is the recommended
  restore, offered before a flash, and a first-class operation on its
  own, not forced before a write (section 4.5).
- Gate 2, the write flow's safety: the envelope every write runs
  inside (voltage with a floor, a do-not-power-off state, the
  keep-alive core owns, a recovery story, an abort that works up to the
  point of no return, a dry run first).
- Gate 3, the legal and safety record: DISCLAIMER and the docs naming
  emissions law, ABS, TCS and stability-control exposure, and warranty,
  per feature.
- The flash mechanics: the programming session, the transfer and
  routine services, run from a plan behind the manifest and the gates,
  on J2534 only.

The forces any answer must keep, from the ADRs above:

- **Core never links Qt, and the C ABI is the boundary** (ADR-0001). A
  plugin is something core loads; the runtime and the operation machinery
  are core's, Qt-free, on every platform.
- **Every platform, iOS included** (ADR-0052's Context): iOS loads no
  native code at run time. A code plugin's logic must run without
  compiling to native on the device.
- **The request engine sends only what a compile-time list allows**
  (ADR-0015, ADR-0052 section 6). A plugin cannot widen that list.
- **The URI is complete provenance** (ADR-0013). A recording says what
  decoded it; a write session says what wrote.
- **Nothing on the network** (ADR-0052 section 10). A plugin is a file
  the user brings; there is no index, store or download.
- **A change to the car is gated** (ADR-0038): the report saved first,
  a confirmation that names what changes, a path that always works.

Everything below is exercised against the simulated ECU, whose
challenge, seed and key, bootloader and flash memory are fictional. No
real seed or key, no real vehicle's identifiers, appear here or in the
repository; committed text and fixtures say `<DID>`.

## Decision

The thesis that holds the phase together: **tier 2 opens doors and
reads; tier 3 runs write and transfer plans; core owns the wire for
both.** Tier 2 carries the conversation, tier 3 carries the transfer.
The sections below build tier 2's first slice, then set where the write
path lives (section 3's decision), then the three gates, then the flash,
in that order, with a sequencing section last.

### 1. The spine: tier 2 never sends a write, an unlock never widens the ceiling

This record's write phase grows tier 2 into a conversation tier able to
carry a flash. Read against ADR-0052 that has one firm reading, and the
whole phase rests on it:

- **Tier 2 never sends a write or a transfer.** ADR-0052 section 6's
  ceiling is a compile-time allow-list: a tier-2 plugin's WASM code may
  cause core to send `10 03`, `3E`, `27`, `22`, `2C`, `2A` and `19`, and
  never `23`, `2E`, `2F`, `31`, `34` to `37`, `3D`, `14`, `04`, `11`,
  `28`, `85` or `10 02`, whatever its manifest says. **The ceiling is
  checked at the sub-function level where a service's sub-functions split
  read from write:** `10 03` is allowed but `10 02` is not, and `2C 01`
  (defineByIdentifier) and `2C 03` (clear) are allowed but `2C 02`
  (defineByMemoryAddress) is not, since `2C 02` followed by `22` would
  read arbitrary memory from tier 2 and skip gate 1. The same
  `static_assert` pins the sub-function split. `2A` is in the ceiling but
  phase 4 enrols no periodic read (those are v0.10.0's), so nothing sends
  it yet; an unsolicited periodic reply would break the engine's one
  outstanding request per channel. A tier-2 plugin opens doors (the
  session, security access) and reads; it cannot reach a transfer service
  or read memory this way.
- **The transfer and programming services are tier 3, run through
  core.** Phase 4's tier-3 service list, pinned by its own
  `static_assert` beside tier 2's: `10 01`/`10 02`/`10 03` (session),
  `27` (unlock), `23` and `35`/`36`/`37` (read and upload), `34` and
  `36`/`37` (download), `2E` (a fingerprint or write-by-id before the
  erase), `31` (routines: erase, check), `3E` and `11 01` (keep-alive and
  reset). The pre-programming step some modules need (`85` to stop code
  setting, `28` to quiet normal messages, often to the functional
  address) is not in phase 4; a module that requires it waits for the
  plugin-supplied sequence (section 3). Core runs the list from a
  declarative plan (ADR-0052 section 7), with plugin code computing only
  a value or a key; a later step lets a plugin supply the sequence as
  sandboxed code, still emitting each request through core under the
  write ceiling. Either way the plugin never touches the wire, and tier 2
  never reaches a transfer service.
- **The original-copy read is a tier-3 read operation.** It uses `23`
  or the `35`/`36`/`37` upload sequence, none of which tier 2 may send.
  It writes nothing to memory, but it is not free of ECU state: it holds
  a core-owned session and its `27` unlock, and a plan that reads only in
  the programming session enters `10 02` (which stops the application on
  many modules), so the dump carries its own session handling (section
  4.5), not tier 2's. It rides the same directional transfer machinery a
  flash uses, so it is core's.
- **An unlock never widens the service ceiling.** Security access
  changes the ECU's state, but core's per-tier service list is
  independent of unlock state. Unlocking a programming level from tier 2
  still cannot send a write: the ceiling is checked at compile time per
  tier, not per unlock.

So the dependency order inside phase 4 is: tier 2 (the sandbox, `27`)
first, because the unlock gates the reads; then the transfer machinery
and gate 1 (the original copy) built on it; then gates 2 and 3; then
the flash, the download direction added to the same machinery, reusing
tier 2's `27` and the gates.

### 2. Tier 2's first slice: the conversation tier built

ADR-0052 section 6 designed the boundary (the sandbox, the service
ceiling, the `ecuio_plugin_conversation_ops` table) and left the
runtime, the guest ABI, the trust model and the first conversation to
the build. This section builds them.

#### 2.1 The runtime: WAMR, interpreter only, metering on

**The runtime is WAMR (the WebAssembly Micro Runtime), in interpreter
mode, with instruction metering on.** ADR-0052 section 6 named the
criteria: size on a phone, license, and maintenance. Metering is the
fourth, and it decides.

| Criterion | wasm3 | WAMR |
|---|---|---|
| Metering | None of its own; core would hand-roll an instruction counter or a wall-clock guard | Built in (`WAMR_BUILD_INSTRUCTION_METERING`): core sets a per-call budget |
| Maintenance | Minimal by the maintainer's own note; last release 2021 | A Bytecode Alliance project, actively maintained |
| License | MIT | Apache-2.0 with the LLVM exception |
| Size | Smaller | A small interpreter, both modes modest beside Qt |
| iOS and Android | Pure interpreter | Pure interpreter in classic or fast mode; AOT and JIT off |

Metering is decisive because ADR-0052 section 6 requires core to meter a
plugin's instructions per call so it cannot stall the worker. WAMR
provides it; wasm3 would need a hand-rolled guard core maintains.

- **The interpreter is why WASM is the sandbox at all.** The iOS rule
  (ADR-0052 section 1: iOS loads no native code at run time) is met
  because the interpreter is native code compiled into the app, and the
  plugin's WASM is bytecode the interpreter reads, never compiled to
  native on the device. **AOT and JIT are off on every platform,** not
  iOS alone, so one mode is tested everywhere.
- **Classic or fast interpreter, to confirm at the build.** Metering may
  be built for the classic interpreter only (to confirm against WAMR at
  the pinned tag); if it is, classic is fixed and the size question is a
  check, not a choice. Where both support metering, the pick is the fast
  interpreter if its size holds under the phone budget, else classic. The
  measurement needs no car and runs on the test phone and in the iOS
  Simulator.
- **WAMR is vendored at a pinned tag** under `third_party/`, a pin core
  controls and audits, its build flags set in Havne's CMake:
  interpreter on, AOT and JIT off, a minimal libc, metering on.
- **A caveat carried from WAMR's tracker:** an open issue reports
  metering state corruption on resumed execution. Havne meters per call
  and never resumes a call mid-instruction, so it is outside this path;
  the build confirms it before relying on the counter.

#### 2.2 The guest ABI over the ops table

ADR-0052 section 6's `ecuio_plugin_conversation_ops` (`begin`,
`next_request`, `accept`, `end`) is the host-side vtable core calls. The
build adds the guest side.

- **The module exports the four entry points,** matching the table, so
  the host code reads the same on both sides. The host calls each under
  a fresh instruction budget.
- **The module imports nothing that reaches outside the sandbox:** no
  clock, no file, no socket, no thread (ADR-0052 section 6). Requests
  and replies pass as offsets and lengths into the guest's own linear
  memory; the host reads and writes that memory, the guest never reads
  the host's. A tiny import surface (a log hook in a developer build, a
  bounded memory-grow) keeps the attack surface small.
- **Every PDU the guest asks to send is checked twice** before it
  reaches the wire: against the manifest's declared `services`, and
  against the compile-time ceiling (section 1). A `static_assert` pins
  the ceiling as the request engine's lists are pinned. The engine's
  request today is 3 bytes; each transport's send path grows to carry a
  whole PDU for the conversation tier (step 1's work on J2534 and
  SocketCAN, bounded at 7 bytes on ELM327, section 4.2).
- **The per-call instruction budget and the linear-memory cap** are
  bounded in core. A compile-time default budget, generous enough for a
  key computation and a small state machine, is overridable down by the
  manifest but never up. The linear memory has a fixed cap (1 MiB) a
  plugin declares within. A call that passes its budget is a plugin
  fault: the conversation ends for that module; core keeps the session it
  owns (the keep-alive is core's, section 2.5) and the built-in read step
  takes the module over, and the Log says so.
- **One sandbox instance per open module** (per `ecu`), so two modules'
  conversations never share memory or budget, matching the engine's
  one-outstanding-per-channel and sized from the open modules
  (ADR-0065 section 5).

#### 2.3 Security access (27) as the first conversation

Core owns the wire; the plugin owns only the key. Shipping the key
computation as a vendor-supplied script the tool runs is established
practice on production ECUs, so the plugin-computes-the-key shape is not
novel.

1. Core sends `27 <odd sub>` (request seed) for the level the manifest
   names. The ECU answers `67 <odd sub> <seed>`.
2. Core hands the seed to the plugin's `accept`. The plugin computes the
   key in the sandbox and returns the key bytes only; core builds the
   `27 <even sub> <key>` PDU with the sub-function that pairs with the
   seed it sent. Core refuses any `27` the guest tries to send from
   `next_request`, so the plugin cannot request a seed of its own, unlock
   a level other than the one asked, or send a `27` outside the one slot
   after a seed.
3. Core sends it. `67 <even sub>` unlocks; `7F 27 35` (invalidKey),
   `7F 27 36` (exceededNumberOfAttempts) and `7F 27 37`
   (requiredTimeDelayNotExpired) do not.

- **Core owns the attempt counter and the delay, never the plugin.** On
  `7F 27 36` or `37`, core refuses to send another `27` until the delay
  passes; the plugin cannot drive core past the lockout by asking again.
  This is the lockout the roadmap means by "honors the lockout delay":
  it lives in core, outside the untrusted code. `7F 27 37` carries no
  delay value to read, so core waits the manifest's declared delay, else
  a conservative built-in minimum, and never retries faster than that.
- **Core never retries a failed unlock on its own.** Some ECUs lock out
  for a long time, or permanently, after only a few wrong keys, so a
  burnt attempt is expensive. After any negative response to `27`
  (invalidKey, exceededNumberOfAttempts, requiredTimeDelayNotExpired),
  core stops and waits for the user to ask for another attempt; it never
  loops on its own. The delay pacing above governs when a
  user-requested retry may go, not whether core retries by itself.
- **The first `27` to a module needs the user's word.** Because any
  third-party plugin computes the key (section 2.4) and a wrong key can
  cost a long or permanent lockout, `27` is a state change with a cost
  the rest of tier 2 does not carry. So the first unlock attempt on a
  module waits for an explicit action: the front end names the plugin and
  the level and that a wrong key counts toward a lockout, and the user
  confirms (the app a dialog, `havne-cli` a flag, as ADR-0038 has it).
  Core cannot see the confirmation (ADR-0038 section 2); what core
  enforces is that it sends no `27` until the front end's call says so,
  and it shows the module's failed-attempt count, which it keeps across
  Havne sessions and app starts because the module's own counter does.
  "Session" here is the diagnostic session: an unlock lost when the
  session changes is asked for again, and needs the user's word again.
- **Which levels tier 2 may unlock** are named in the manifest as
  sub-function pairs; core allows only `27` within the tier-2 ceiling.
  Because the ceiling is independent of unlock state (section 1),
  unlocking a programming level from tier 2 still cannot send a write.
- **The seed-to-key window and the power-on delay.** Where an ECU
  enforces a seed-to-key window, the key must follow the seed inside it
  or the seed is reset; core bounds the plugin's `accept`-to-key time by
  the instruction budget and a wall-clock guard inside that window. On an
  overrun the seed has lapsed, so core sends no key at all (a late key
  would only be rejected and burn an attempt); a fresh seed is requested
  before another try. Some ECUs also require a minimum delay from
  power-on before the first seed request: core waits it out rather than
  racing the first `27`. Neither bound is the server response timer (P2
  or P2*).

#### 2.4 The trust model: the sandbox is the protection, not a signature

A tier-2 or tier-3 plugin runs code, so the question ADR-0052 section 6
left ("signing is decided with the tier") is settled here. The decision:
**a public build runs any third-party plugin, code plugins included,
with no signing requirement and no restriction to the repository's
example.** That is the point of an open, third-party plugin setup. The
protection is containment, not provenance, in four layers:

- **The sandbox:** the WASM interpreter with instruction metering and a
  bounded linear memory, and nothing reachable but the ops table (no
  clock, file, socket or thread). A plugin cannot do anything the host
  does not hand it, and cannot stall the worker.
- **The manifest's declared services under core's ceiling:** a plugin
  declares the services it sends; core checks every PDU against that
  declaration and against the compile-time ceiling, so a tier-2 plugin
  can send no write however it is written.
- **The user sees a plugin's allowed services before a session**
  (section 5, gate 2's preview), from the manifest, so what a plugin may
  send is visible before it runs.
- **The gates for any write** (sections 4 to 6): a transfer runs only as
  a tier-3 operation, behind the original copy, the safety envelope and
  the confirmation.

Where plugins load is unchanged from ADR-0052 section 4: the app loads
an imported plugin from its own data folder, `havne-cli` takes explicit
paths, and there is no search path or environment variable, so nothing
loads that the user did not name. A code plugin imported as a packed
file runs the same way on a phone: the sandbox contains it on every
platform. The one carve-out from ADR-0052 section 6 stands: **native
(non-WASM) modules remain developer-only;** a release build runs WASM
plugins only.

**Ed25519 is not adopted in phase 4.** A signature over the plugin's
canonical bytes, as a trust gate, is not load-bearing with no signing
requirement to run: it would add
a public-key primitive to the Qt-free core (a new dependency and attack
surface) for an informational display alone. Provenance is already
carried without it: ADR-0052's `source` block (the author and license,
copied into every recording) and ADR-0064's `lineage` (the signal file a
plugin descends from). A signing-for-provenance feature, or a trust
store, can return in a later ADR if one is wanted; it is not built here
and is never a precondition to run a plugin. So core gains one new
dependency in phase 4 (WAMR), not two.

#### 2.5 The relation to the built-in session step

ADR-0060 built `?session=03` as a fixed step and said a module that
loads a conversation plugin does not run the built-in step on that
module. The keep-alive and the session's close are core's on every
module, by ADR-0060's rules: a guest has no clock and cannot time `3E`
against S3, so the plugin's `begin` asks for the session it needs and
core enters it, keeps it alive with `3E`, and returns the module to the
default session with `10 01` at the close (both are core's, like the
attempt counter, not the plugin's to send, and ADR-0060 section 2 and
DISCLAIMER already require the return). So 2.5 needs no special case for
a write: every tier-3 operation, read or write, holds one core-owned
session, entered first and unlocked inside it. After a plugin fault core
keeps the session and says so, rather than leaving it to a module with no
driver. Sessions as data is specified here (ADR-0065 section 6 only
reserves the room for it); ADR-0060 section 3's built-in step still
refuses `10 02` for its own use.

#### 2.6 License

Havne is MIT. WAMR is Apache-2.0 with the LLVM exception, permissive and
inbound-compatible with an MIT project as a vendored dependency carrying
its own notice. Leaving out Ed25519 removes the one other inbound
license a signing dependency would have added.

#### 2.7 What the simulated ECU gains

This extends ADR-0046's engine node and is faults-free; the faults come
with the flash (section 7).

- A security-access level: `27 01` returns a fixed, fictional seed;
  `27 02` expects a key from a documented, clearly fictional transform
  (no real algorithm) and answers `67 02` or `7F 27 35`.
- A lockout: after a set number of wrong keys, `7F 27 36`, then
  `7F 27 37` until a fictional delay passes. The counter and delay are
  the simulator's, so a session's lockout handling is tested with no
  car.
- A DID the simulator answers only after the unlock (`7F 22 33`,
  securityAccessDenied, before it), so an example plugin "unlocks the
  simulated ECU's gated DID."

#### 2.8 The package: carrying code and an image

ADR-0052 section 2's package is JSON with each data file inlined, every
file an ADR-0051 signal file of at most 1 MiB, the package at most 16
MiB, and `tiers` only `["data"]`. A code plugin and a write plugin need
more, decided here:

- **The manifest's format number rises** (format 2), and `tiers` gains
  `"conversation"` and `"write"`. A format-1 reader refuses a format-2
  package whole, rather than load part of it.
- **A binary file (a `.wasm` module, a firmware image) is carried** as a
  `files` entry with a `kind` (`wasm`, `image`), its bytes base64-encoded
  and its SHA-256 recorded. The `.wasm` keeps the 1 MiB signal-file
  bound; an image is bounded by the package's 16 MiB.
- **The manifest keys the new tiers need:** the declared `services` (with
  sub-functions), the security levels and their key lengths, the voltage
  floor, the operation plans (the dump, the flash, the restore), and each
  plan's declared ranges, `dfi`, point of no return and recovery.
  `plugins check` lists the declared services (ADR-0052 section 6) and
  the plans.
- **The schema and its version are pinned,** and the manifest's format
  number is the single gate: a reader that does not know format 2 loads
  nothing from the package.

### 3. Where the write path lives

**The decision: Havne owns the wire and every gate; the plugin supplies
the car-specific write sequence (option 4 below).** The declarative UDS
plan is built first; the sandboxed-code sequence (emitted through core,
under a manifest write ceiling the user sees, with the point of no
return marked) comes later, with a second simulated bootloader to prove
it. Whether a public release compiles the write services out (option 3)
stays open; where the write path lives does not.

The choice turned on three things pulling different ways: where the
safety gates are enforced, whether one transfer engine can cover real
vehicles, and the project's legal and distribution exposure. The
subsections below set out that reasoning: the options weighed, and what
option 4 costs. What follows is engineering considerations, not legal
advice.

#### 3.1 How far a fixed transfer sequence reaches

A fixed UDS engine is `10 02`, `34`/`36`/`37`, a `31` erase and check,
`11` reset. On a modern UDS module that is the whole shape. It does not
cover every vehicle a plugin might target, and the older the vehicle the
less it covers:

- **KWP2000 (ISO 14230):** service numbers close to UDS's but a
  different session model and timing rules; a flash built to UDS's
  sequencing and timers does not drive it unchanged.
- **K-line and older diagnostic buses:** a different line protocol under
  the services, not CAN ISO-TP, so the wire core owns is not the same
  wire.
- **Manufacturer bootloaders:** a module may drop into a bootloader with
  its own services, or a raw-CAN protocol with its own request and ack
  framing that is not UDS at all.
- **Different block and checksum schemes:** block length, addressing and
  the end-of-transfer checksum vary; erase may be an explicit routine
  (`31`) on one module and implicit in the download on another.
- **A kernel loader and a two-stage download:** a protected module may
  accept a flash only through a small kernel uploaded to RAM first (an
  encrypted `34` to RAM, started by a routine), the payload then sent
  through that kernel; a single download does not reach it (section 7.4).
- **Calibration and older transports:** some modules are written over a
  calibration protocol (CCP or XCP) rather than UDS, or over an older
  manufacturer transport, each with its own framing and flow.

So a single fixed sequence in core either stays UDS-only (and a non-UDS
or older vehicle needs core changed, not a plugin) or grows into a
multi-protocol engine core maintains and must test without those
vehicles on hand. Only car-confirmed generic facts inform this; no
vehicle's private sequence appears here or in the repository.

#### 3.2 The options

1. **Mechanics and gates in core, vehicle-specifics in the plugin.**
   Core carries the transfer engine, the wire, the envelope
   and every gate; the plugin carries the key, the plan's parameters and
   the image. Safety is strongest: every write PDU is core's, checked
   against the ceiling and metered, and the abort line is core's.
   Architecture is cleanest: one engine, Qt-free, on every platform
   including iOS. The cost is reach: the engine is UDS-shaped, so a
   non-UDS or older vehicle needs core extended rather than a new
   plugin. Legally, the public release ships the write engine itself.
2. **The write path in the plugin.** A plugin carries its own transfer
   code and drives the write sequence itself. This reaches any protocol
   the plugin's author can write, and the plugin, not the project,
   authors a vehicle's write. But if the plugin owns the wire, the
   service ceiling, the metering, the keep-alive, the voltage floor and
   the abort boundary are no longer core's to enforce: the gates become
   advice, not a fence, and the most dangerous service sits behind the
   least enforcement. On iOS the plugin's code still cannot be native,
   so it has to run in the sandbox anyway, which means core still
   mediates the wire, which is option 4, not this. Taken literally (the
   plugin on the transport) this is the least safe option and the
   hardest to test uniformly.
3. **Mechanics and gates in core, compiled out of a public release.**
   Option 1's code behind a build option, so a public release build
   carries no write or transfer services and only a build the user makes
   themselves enables them; the plugin stays as in option 1. This is
   orthogonal to where the code lives: it answers the distribution
   question (what the public release ships), not the reach question
   (older vehicles), and it composes with option 1 or option 4. It is
   the existing open item "whether a public build carries the write
   services at all" ("What stays open").
4. **Core owns the envelope and the wire; the plugin supplies the
   transfer sequence.** Core keeps the transport and the wire (its own
   ISO-TP over raw CAN, or whole PDUs through an adapter that frames it),
   the voltage floor, the keep-alive, the original copy, the
   journal, the logging, the confirmation and the abort boundary. The
   plugin supplies the sequence: declaratively where the plan can
   express it (the UDS case of option 1 is exactly this plan), or as
   sandboxed code that emits each request through core one at a time,
   under a write ceiling the manifest declares and the user sees before
   the session. The plugin never touches the wire; every PDU still
   passes core's check, metering and log. The plan must mark its point
   of no return (the erase or its equivalent) so core can still draw the
   abort line. This reaches non-UDS and older protocols (the sequence is
   the plugin's) while keeping core as the single enforcement point (the
   wire is core's). It is the generalization of option 1: option 1 is
   option 4 restricted to one declarative UDS plan.

#### 3.3 What option 4 costs, and what it needs from the simulator

Moving the sequence to the plugin costs core some of what it can check
statically. With a fixed UDS engine, core knows each service's meaning:
this `31` is the erase, that `34` sets the block length. With the
sequence supplied by the plugin, core no longer knows the semantics; it
knows only what the plan and manifest declare. So:

- The write ceiling is coarser: it must allow the union of transfer and
  write services a bootloader might use, so it guards "a write happens
  only in a tier-3 write session, behind the gates, declared in the
  manifest and shown to the user," not "only these exact services in
  this order."
- Core leans on the plan's declared markers rather than on understanding
  the protocol, but it does not trust the mark blind: for the declarative
  UDS plan core sets a floor of its own, the point of no return being the
  earlier of the declared mark and the first `31`, `34`, `2E` or `3D`
  sent in the programming session (a mark can only move it earlier). The
  simulator adapts to the plan, so it cannot catch a real module's
  mismark; core's floor is what guards the abort line.
- What core enforces regardless: every PDU through core's check, metering
  and log; the verified covering copy first; the voltage floor and the
  do-not-power-off state; the keep-alive; the journal; the request log;
  and the abort line drawn at core's point of no return (above). The
  write confirmation and the services preview are the front end's word,
  not core's (section 2.4, and ADR-0038 section 2: core cannot see a
  confirmation). These are the gates, and they hold in option 4 as in
  option 1.

To test option 4's generality, the simulated ECU must model more than
the one UDS bootloader of section 7: at least a second, non-UDS
bootloader shape (a KWP2000-style session, or a raw-CAN block protocol
with its own framing, a different block and checksum scheme, and erase
implicit rather than an explicit routine), so the sequence-from-plugin
path is proven against more than one protocol in CI. That is fixture
cost beyond this record's single UDS bootloader, and it is the price of
proving reach without a car.

#### 3.4 The decision and what it rests on

**Option 4 is chosen, with the declarative UDS plan built first and the
sandboxed-code sequence later.** The enforcement sits architecturally in
Havne (the wire, the gates, the abort line stay core's), while the
vehicle-specific sequence lives with the plugin that authors it, which
also answers the reach problem older vehicles raise. The declarative UDS
plan is option 4's simplest expression and the only shape the first
simulated bootloader needs; the sandboxed-code sequence path follows when
a non-UDS vehicle is the target and a second simulated bootloader exists
to prove it (section 3.3). Option 2 (the plugin on the wire) was
rejected: it trades away the enforcement that makes any of this safe, and
on iOS it collapses into option 4 anyway. Option 3 (a build-time
compile-out of the write services) is orthogonal and stays open for the
public release (see "What stays open").

Until the sandboxed-code path is built, the body below describes the
declarative UDS mechanics (option 4's first case); the flash section
generalizes to a plugin-supplied sequence without changing the gates, and
the simulator grows the second bootloader shape (section 3.3).

### 4. Gate 1: the ECU dump and the original copy

Gate 1 reads the calibration as it stands into an immutable, versioned,
checksum-addressed file, read back and compared before anything else, so
a later step can show against it. The dump is the recommended restore but
not forced before a write (section 4.5); writing a copy back is a
separate operation and the plan's claim (section 7.3), not something gate
1 guarantees. Gate 1 introduces tier 3's operation shape, in its read
direction.

**The same read is a first-class operation on its own: a dump (read and
save the ECU, no write).** It is the first tier-3 operation to ship
(sequencing step 2, before the flash exists at all), started from the app
or `havne-cli` with no flash planned (section 4.5). Like the flash, it
needs a successful security-access unlock first: core reads no memory
until the plugin's key draws a `67` positive response (a confirmed
`27`/`67` chain, section 2.3). It runs under gate 2's lighter read
envelope (section 5): the voltage shown and the floor honored, but no
do-not-power-off state and no charger demand. When a write follows, the
saved read is also the restore; when none does, it is simply a saved
dump. The `backups/` folder holds the file either way (its format section
4.2, its retention and privacy section 4.4).

#### 4.1 The operation plan (tier 3's shape, introduced here)

ADR-0052 section 7 fixes an operation as a named plan: parameters,
preconditions, the reads that back up what changes, the steps, the
read-back, the undo. Core runs the plan; in phase 4's declarative form
plugin code computes only a value or a key (a plugin-supplied sequence
comes later, section 3). Gate 1 is the first and simplest: its steps are
a read, its undo is empty (a read changes nothing), and its read-back is
a second read whose SHA-256 core compares with the first (a read never
sends a `31`, section 4.2). Introducing the shape here, where the first
operation needs it, keeps it concrete rather than an abstract framework
with no operation to apply it to.

#### 4.2 The read itself

- **Which service reads the memory:** core supports both `23`
  (ReadMemoryByAddress) and the `35`/`36`/`37` upload sequence, the plan
  naming which and the address range or region. The simulated ECU
  answers both, so both are exercised. The upload sequence shares the
  transfer machinery the flash extends, so building it here is not
  wasted.
- **The dump's transport reach, and the ELM327 bound.** A read is not
  Windows-only the way a write is: `23` and the `35`/`36`/`37` upload run
  on J2534, SocketCAN and ELM327, so a dump can run on the phone, Linux
  and macOS. But ELM327 carries a request of at most 7 bytes
  (`core/src/elm327_transport.cpp`), so a `23` with a 4-byte address and
  a 2-byte size (8 bytes), an `35` with its format bytes, or a `27` whose
  key runs over 5 bytes do not fit it; those need SocketCAN or J2534.
  Core refuses up front from the manifest's declared lengths, before any
  seed is asked. The confirmed `27`/`67` unlock is required before any
  read (the intro). A large upload over a slow adapter is slow, not
  blocked. On a transport with no voltage source (SocketCAN), the dump
  runs anyway with a line that the voltage cannot be read; `mock://` asks
  nothing (ADR-0060 section 1), so no dump runs on it.
- **What the file holds, and how it is addressed:** a new file type in a
  `backups/` folder beside recordings (ADR-0049's folder), named by the
  SHA-256 of its raw bytes (checksum-addressed), holding the raw bytes,
  the address map read, the plugin id and version, the transport and
  adapter, a timestamp, and the ECU's identifiers (on the device;
  committed fixtures and this text say `<DID>`). Immutable: written once,
  never edited; a new read is a new file with its own checksum.
- **The read-back compare:** a read never sends a `31` (a routine id is
  the manufacturer's, so core cannot tell a checksum routine from an
  erase; every `31` is write-class, section 7). Core instead reads the
  range a second time and refuses to call the copy good unless the two
  passes' SHA-256 match, so a truncated or corrupted read is caught
  before it is trusted as the restore.

#### 4.3 What the simulated ECU gains

- A fictional memory region of a fixed size, readable by `23` and
  uploadable by `35`/`36`/`37`, but only after the security-access unlock
  (before it, `7F 23 33` / `7F 35 33`, securityAccessDenied), so the
  dump's required unlock is exercised with no car.
- A second region the simulator answers only inside the programming
  session (`10 02`), so the dump's session handling (a plan that must
  enter `10 02` to read) is exercised with no car.

#### 4.4 Keeping the restore: retention, export and privacy

The original copy holds the ECU's identifiers (on the device; `<DID>` in
committed text and fixtures) and is a restore the user may rely on, so
its handling is stricter than a recording's:

- **Never pruned, and never deleted without asking.** Unlike recordings
  and the surrogate log, the `backups/` originals are not aged out; core
  removes one only when the user asks, and confirms before it does.
- **Scrubbed before it leaves the device.** An export runs the identity
  scrub Havne applies before evidence is shared: it covers the file's
  metadata, the identifiers Havne recorded beside the bytes. The raw
  calibration bytes themselves may still hold identity or security data
  (a VIN, immobilizer data) that no metadata scrub reaches, so core says
  so at the export, and the raw bytes go only where the user chooses.
- **The restore tension on Android.** Android excludes the app's data
  from its automatic backup, so an original kept only in app data is lost
  if the app or the device is. The user can export the copy to keep the
  restore off the phone, but a restore has to match the same ECU, so the
  identifiers it needs to target that ECU are exactly what the scrub
  would remove. Core states that trade at the export (a working restore
  keeps the identity; a shareable export is scrubbed and is not one) and
  lets the user choose, rather than choosing for them. The export is
  always the user's action, never automatic.

#### 4.5 Running the dump, and the flash's dependence on it

- **Entry points:** the dump is started from the app (a read-and-save
  action on a connected ECU) and from `havne-cli` (a dump subcommand
  naming the plugin and the region), on its own, with no flash planned.
  Both go through the same tier-3 read operation and the same confirmed
  `27`/`67` unlock.
- **It survives option 3.** A dump is a read, so a build with the write
  services compiled out (option 3, section 3.2) still carries it: the
  compile-out removes the memory-writing services (`34`, the download
  direction of `36`/`37`, every `31`, `2E`, `3D`) but keeps the session
  services (`10 01`/`10 02`/`10 03`, `11 01` to leave a programming
  session), the upload direction and `23` for a read, so an ECU that
  answers reads only inside `10 02` can still be dumped and left cleanly.
  A read-only build can dump and unlock but not flash.
- **At a flash, core checks for a restore but does not force a dump.** A
  dump can take minutes, so it is the recommended path, not a
  precondition. At a flash core looks in `backups/` for a verified copy
  of this ECU, matched on the hardware identifiers and on the software and
  calibration ids (the CALID and CVN, or the UDS software-number DIDs,
  said as `<DID>`), core adding its own identification read (ADR-0021) so
  the match does not rest on the plugin's DID choice alone, current (a
  copy whose ids differ from the ECU now is stale, another tool may have
  flashed it since) and covering every range the plan erases or downloads
  (H3; a copy of a small range does not cover a flash that erases a large
  one). What a routine erases beyond the declared ranges, core cannot
  see; that is the plugin's claim, shown with the recovery declaration.
  - If such a copy exists, it is the restore.
  - If none does, the front end says so plainly, and the user either
    starts a dump first (offered, one action) or confirms they hold their
    own restore file. Naming that file is optional; if named, core checks
    its size and its coverage of the plan's ranges where it can. The flash
    then goes on, and the journal and request log note "no verified dump,
    the user's own restore" or the named file's SHA-256.

  Havne keeps no stock-image database and fetches nothing from a network
  (ADR-0052 section 10), so unlike a curated cloud service that
  regenerates a stock image from the ECU's ids, holding a restore is the
  user's own responsibility: Havne makes the dump easy and recommends it,
  and records which restore a write ran against.

### 5. Gate 2: the write flow's safety

The envelope every write runs inside. Nothing here is specific to the
flash; it wraps any tier-3 write.

- **Battery voltage throughout, with a floor that stops the start.**
  J2534's `READ_VBATT` during a flash (J2534 is phase 4's write
  transport, section 7.2), ELM327's `ATRV` where a pre-write read uses
  it.
  SocketCAN and the mock have no voltage source and carry no flash in
  phase 4. A configurable floor with a safe engine-off default: core
  refuses to start below it and shows the voltage the whole time. The
  manifest may raise the floor, never lower it.
- **A do-not-power-off state** core raises for the duration and the UI
  shows unmistakably.
- **Preconditions checked:** engine off, key on, a charger advised; the
  plan names them, core checks what it can read.
- **The keep-alive (`3E`) owned by core through the whole write
  operation,** from before its first request until after the `11` reset,
  so the session never lapses. Core owns `3E` on every module (section
  2.5), so a write operation's one core-owned session, the `27` unlock
  included, is never handed to or from the plugin, and the S3 timer is
  never missed.
- **A recovery story stated before the write starts:** how the
  bootloader is re-entered if the transfer fails, shown to the user
  before the first byte. Recovery is the governing safety net where power
  or connection cannot be guaranteed (section 7.2): core refuses a plan
  that declares no recovery path, shows the declaration to the user as
  the plugin's claim (beside the services preview), and the dry run
  exercises it against the simulator. Core checks the declaration for
  presence and shape; it cannot itself prove the bootloader survives.
- **A transfer resumable or recoverable, and a wedged write never
  silent:** a stalled transfer surfaces rather than hanging quietly.
- **An abort that always works up to the point of no return.** Core sets
  the point of no return itself for the declarative UDS plan: the earlier
  of the plan's declared mark and the first `31`, `34`, `2E` or `3D` in
  the programming session (a mark can only move it earlier, section 3.3),
  so a mismarked plan cannot push the boundary past the first write.
  Before it, abort is one action and always available: core stops, sends
  the plan's declared way out (`10 01` or a reset) and journals the stop.
  After it the module is committed and stopping can brick it, so the only
  paths are completing or re-flashing, named as recovery, not abort. For
  the UDS plan the erase precedes the download (section 7), so the
  boundary falls early and the long block transfer runs entirely in the
  recovery-only regime, which is why the recovery story, not the abort,
  covers it. Core refuses to start a plan that declares no point of no
  return.

**What core does when a step fails,** before and after the point of no
return (the rule: before it core stops cleanly; after it core never
stops by itself, it warns, journals and goes on or hands the user the
recovery):

| Failure | Before the point of no return | After it |
|---|---|---|
| Voltage under the floor | stop, way out, journal | warn, hold the power-off lock up, go on |
| `36` refused (`71`, `72`, `73`) | retry the same block a bounded number, then stop | retry the same block a bounded number, then hand the recovery |
| `78` (response pending) repeating | wait, bounded | wait, unbounded (the module is working) |
| the surrogate child gone, or the link lost | stop, way out, journal | journal where it stopped, hand the recovery |

The dry run exercises each row against the simulator (section 7.1).

Plus what makes live testing safer:

- **A dry run against the simulated ECU, required before a real write.**
  Core requires a dry run to have passed for a plan before it will write
  to a car, and checks the record it left (the plugin's id and version
  and the plan's and image's SHA-256) against what is about to run. The
  dry run is a developer's and CI's step too: `havne-cli plugins check`
  runs it for a write plugin. Where the simulated ECU lives is settled in
  section 7.1 (one model reached through `ecuio_sim_ask`: the fake J2534
  DLL on Windows, `vcan` on Linux, in-process where neither bus is
  present), so the dry run runs on the platform that writes. Two things a real plan carries will
  not match the simulator, so its dry-run mode adapts:
  - **Security access:** a real key answers the vehicle's algorithm, not
    the simulator's fictional transform, so a real plan's `27 02` would
    fail. The dry run grants the unlock as a stub (the simulator accepts
    the write session without checking the key). The example plugin,
    whose key matches the documented fictional transform, runs its `27`
    in full, so the unlock path is still exercised in CI.
  - **The memory map, block sizes and routine ids:** a real plan names
    that car's addresses, block length and routine ids, which the
    simulator's fixed region does not hold. The dry-run mode adopts the
    address range, `maxNumberOfBlockLength` and routine ids the plan
    declares, so the real plan's framing and point-of-no-return floor
    drive the exchange.
  What the dry run proves for a real plan: its sequencing and block
  counting, the covering-copy check, the point-of-no-return floor, the
  journal and the request log, end to end. What it does not prove: the
  real key, that the real ECU accepts the image (its own checksum or
  signature check), that the bytes land, and the voltage floor (the fake
  DLL's `READ_VBATT` proves that, not the dry run). Those are a car's, at
  the user's parked run.
- **The plugin's operation shown before a session,** from the manifest:
  each service named in words (not a bare number), and for a write the
  ranges it erases and writes, the image's size and SHA-256, the declared
  point of no return and the recovery declaration, which is what ADR-0052
  section 7 asks the confirmation to name. This is the front end's word,
  not core's (section 2.4).
- **A permanent request log for a write session, beside the original
  copy and the journal.** Writes are J2534 only in phase 4 (section 7.2),
  and the surrogate's `%TEMP%` log records request and reply payloads
  only when `ECUIO_SUR_LOG_FRAMES` is set, and keeps a bounded number of
  sessions. Neither the opt-in nor the pruning is good enough for a
  write's record. So a write session writes its own request log into the
  `backups/` folder beside the original copy and the journal (section 4):
  every request and reply in full, except the `27` seeds and keys and the
  `36` payloads, which are recorded as a length and a SHA-256 (the key
  algorithm is a secret, ADR-0052 section 10, and a `36` payload is the
  dump's identity data again). A recording or wire log of a tier-2
  session that captured `27` bytes is covered by the same scrub (section
  4.4).

Gate 2 applies in full to a flash. For gate 1's read, which draws little
current and changes nothing, the envelope is lighter: the read shows
voltage and honors the floor (a dropout mid-upload still wants catching)
but does not raise the do-not-power-off state or demand the charger. The
full envelope is the write's.

The fake J2534 DLL gains a settable `READ_VBATT`, so the floor, the
dropout and the voltage display are tested with no hardware.

### 6. Gate 3: the legal and safety record

- **The per-feature disclosure rule:** every write operation's
  confirmation names its legal and safety exposure in the operation's
  own words, so the record is a line the user sees at the point of
  action, not one global paragraph.
- **DISCLAIMER's "Current state"** gains the write path's shape once it
  is built: what services, that the transport is J2534 only in phase 4,
  that a dump is taken first, written as the present state.
- **A `docs/write-safety.md`** that collects the gates, the recovery
  story and the regulatory notice in one place the confirmations cite.

Gate 3 is a short section rather than an ADR of its own because this
record folds the whole phase into one ADR; DISCLAIMER's change and the
per-feature rule have their home here. No simulated-ECU change.

**Note (2026-12-04): gate 3 is met by DISCLAIMER and each write's basic
warnings.** There is no `docs/write-safety.md`, and the gate 3 draft
proposals that sought one are dropped. A plugin's legal notices are its
publisher's; keeping them out of Havne is what the plugin system is for.
The content of a write and its regulatory standing are the user's. Basic
notices are enough: a write can leave the vehicle inoperable, and you
answer for what you write. DISCLAIMER.md says both, and each write's
confirmation carries them at the point of action.

### 7. The flash mechanics

Built only after gates 1 to 3. The flash is a tier-3 operation. Phase 4
builds it as a declarative plan core runs, the plugin's code computing
only a value or a key (the seed and key are tier 2's; the flash plan may
compute a checksum or a block parameter); the plugin-supplied sequence
(section 3) is a later step and still emits every request through core.
That tier-3 code runs in the same
metered WAMR sandbox as tier 2's, under the same per-call instruction
budget and linear-memory cap (sections 2.1, 2.2): a checksum or block
value is computed in the sandbox and returned to core, never put on the
wire by the plugin. A calibration image can be several MiB, past the
1 MiB linear cap, so a checksum over the whole image is not held in the
sandbox at once: core computes the standard checksums itself (CRC-16,
CRC-32, a running sum), the plugin naming which; a plan that needs a
nonstandard checksum has core feed the image to the guest in bounded
chunks over repeated calls, each under its own budget.

- **The restore check, not a forced dump.** The rule is 4.5's: core looks
  in `backups/` for a verified, current copy of this ECU (hardware and
  software ids, core's identification read added) covering every range
  this flash erases or downloads. If one exists it is the restore; if none
  does, the user starts a dump (recommended, one action) or confirms their
  own restore file, and the record notes which.
- **The service sequence,** the programming step of ISO 14229's sequence
  (not the whole of it: phase 4 has no pre-programming step, so no `85`
  to stop code setting and no `28` to quiet normal messages; a module
  that needs them waits for the plugin-supplied sequence, section 3).
  Each step is allowed only through the manifest and behind the gates:
  the programming session (`10 02`, entered as a session, specified in
  2.5), security access (`27`, section 2.3), an optional fingerprint
  (`2E`) where the module requires one before the erase, the erase
  routine (`31` routine `FF00`, ISO's erase id; a module's id may
  differ), `34` (request download), `36` (transfer data, block by block
  with a wrapping sequence counter, the block length from `34`'s reply),
  `37` (transfer exit), the check routine (`31` routine `FF01`, ISO's
  check programming dependencies; a module's id may differ), `11 01`
  (reset). The erase precedes the download, so the whole transfer runs
  past the point of no return (the abort boundary, section 5). Core owns
  the block counter, the keep-alive, the P2/P2* timing and the sequence;
  it owns the ISO-TP framing itself only where the link is raw CAN, and
  over J2534's ISO15765 channel or DoIP the adapter frames ISO-TP while
  core drives whole PDUs (section 7.2).
- **The transport:** J2534 only in phase 4 (the OBDX Pro VX), the first
  transport to meet the write capability contract and be car-proven
  (section 7.2). A generic ELM327 is refused (it cannot send a
  multi-frame request and hides errors behind its text protocol); a real
  controller over SocketCAN carries no flash in phase 4 (no voltage
  source, no car-proven path), though a `vcan` write to the simulated ECU
  is allowed for CI (section 7.1). Because J2534 is Windows-only
  (ADR-0025's surrogate), **real writes are Windows-only in phase 4:** the
  phone, Linux and macOS read and unlock (tier 2) but write no car in
  phase 4. The mobile, WiFi and Linux write paths come as later transport
  back ends behind the same engine and gates (section 7.2).
- **Verification:** the `31` check routine; a read-back can be
  byte-compared to the written image only when both are the same
  representation (a plaintext `dfi=00` write), since a read-back is
  plaintext and a transformed or encrypted image is not. Otherwise the
  `31` check is the verification (section 7.4).
- **Where the firmware image comes from:** the plugin's data files for a
  flash, or a `backups/` copy or the user's own file for a restore
  (section 7.3), in the `dfi` the plan declares (section 7.4), bounded as
  a plugin's data is (ADR-0052 section 2). The repository's example
  flashes the simulated ECU's fictional plaintext region with a fictional
  image; a real vehicle's image rides its own private plugin or the
  user's file, never in the repository.
- **How the plan expresses the transfer:** a small declarative shape in
  the manifest, enough for the simulated ECU's one region, extended
  later: the region, the block length source, the `dfi` (`00` in phase
  4), the routine ids and the point of no return. It need not cover every
  vehicle's layout in phase 4.
- **The journal** (ADR-0052 section 7): a step-by-step journal written
  beside the original copy, so a flash that stops leaves a record of
  where it stopped. Its unfinished entry pins the copy taken before that
  write (section 7.3).

The sequence above is ISO 14229's programming step, which the simulated
ECU models. No specific vehicle is confirmed to follow it: a real module
may need a pre-programming step, erase implicitly, use different routine
ids, or diverge from UDS entirely (section 3.1), and that unknown is why
the sequence is proven against the simulator first and why the plugin
supplies the order the car actually needs (section 3). A car confirms the
real shape only when the user runs it.

#### 7.1 What the simulated ECU gains, and where it lives for a write

A fictional bootloader and writable flash memory, with faults and
recovery, all in CI. One ECU model serves every transport: the security
access, memory region, bootloader and faults live in core's simulated
ECU (ADR-0046), transport-independent, reached through `ecuio_sim_ask`
on an unbound sim (`ecuio_sim_create_unbound`, which answers with no bus,
worker or socket and runs on every platform). The transports differ only
in how a request reaches that model:

- **On Windows, the fake J2534 DLL routes to the sim.** It embeds an
  unbound sim and forwards each request to `ecuio_sim_ask`, so the J2534
  write path, whole PDUs through the surrogate, runs in CI on both
  architectures without a car. `tests/fake_ecu.h` keeps its existing
  answers for the current J2534 tests and delegates the new write
  services (security access, memory, bootloader) to the sim, so there is
  one ECU model, not two.
- **On Linux, a `vcan` write to the sim is allowed** (the interface check
  ADR-0046 section 2 already makes), so the same flash runs over
  SocketCAN against the bound sim; a real controller stays refused.
- **Where neither bus is present, `ecuio_sim_ask` is called in-process**
  for the dry run, so every platform can dry-run a plan.

The bootloader and faults the one model answers:

- A programming session (`10 02`) the engine node enters, with state
  distinct from the extended session.
- Writable flash the `34`/`36`/`37` download sequence fills, behind a
  security-access unlock and the programming session, with a
  `maxNumberOfBlockLength` stated in `34`'s reply.
- A dry-run mode that adopts the address range and
  `maxNumberOfBlockLength` a plan declares and stubs the security unlock,
  so a real plugin's plan runs end to end in CI with no car (section 5).
- A `31` erase routine (clears the region) and a `31` check routine
  (validates it), each with a fictional timing.
- Faults, as ADR-0041 and ADR-0046's fault model adds them, per module
  and periodic: power lost mid-transfer (the transfer abandoned), an
  NRC 78 storm (`7F 36 78` repeated), timeouts, a block refused (`71`,
  `72`, `73`), a checksum refused (`7F 31 ...` on the check), and
  `requiredTimeDelay` on security, so each row of the failure table
  (section 5) is exercised. And the recovery: a flash interrupted past
  the erase, then restored from the copy (section 7.3), the bootloader
  re-entered after a failed flash, all with no car.

#### 7.2 The transport capability contract, and the path to mobile and Linux writes

Phase 4 proves writes on the OBDX Pro VX over J2534 on Windows, because
that transport gives the voltage read and the ISO-TP timing a flash needs
and it is the first to be car-proven. That is a starting point, not a
ceiling: a main goal of the project is mobile writes (a phone flashing a
car over a wireless adapter, as established tuning apps do for one make)
and writes on Linux. The write engine is built transport-agnostic to
reach them: core owns the wire, the gates and the recovery; the plugin
supplies the sequence (option 4); the transport is a replaceable back
end.

A transport is **write-qualified** when it provides:

- **Whole-PDU link delivery:** the link carries whole UDS requests and
  replies of any length up to the plan's block size, with standard
  ISO-TP timing, errors reported, and no silent retries or reordering.
  Core's own ISO-TP over raw CAN meets it; so does an adapter that frames
  ISO-TP itself (J2534's ISO15765 channel, DoIP). A generic ELM327 fails
  it: it cannot send a multi-frame request and hides errors behind its
  text protocol. This is why a mobile write path needs a qualified
  adapter, not any dongle; a wireless adapter will most likely frame
  ISO-TP in its own firmware (WiFi and Bluetooth jitter make host-side
  N_Bs/STmin timing hard), which is fine under this condition.
- **A voltage reading, or a procedure fallback:** where the transport or
  vehicle exposes voltage, core enforces the floor (section 5); where it
  cannot, core requires the user to confirm a stable supply (a charger)
  and leans on recovery. The power risk scales with the write's length
  and the adapter's speed, so a slow adapter raises the bar.
- **A declared, recoverable failure path for the ECU.** This is the
  governing rule off the bench: a write over a transport that cannot
  guarantee power or connection (mobile above all) is allowed only when
  the plan declares a recoverable interruption (the bootloader survives,
  a re-flash fixes it). Core checks the declaration for presence and
  shape, shows it to the user as the plugin's claim, and the dry run
  exercises it; it cannot itself prove the bootloader survives. Recovery,
  declared and previewed, not prevention, is the safety net where voltage
  and connection cannot be guaranteed.
- **Car-proven status,** earned per transport over time, the VX over
  J2534 first.

The paths this opens, as later releases (the roadmap places them, as
device testing allows), each a transport back end behind the same engine
and gates:

- **A wireless network adapter over WiFi (or Bluetooth):** the phone or
  desktop talks sockets to a smart adapter whose firmware bridges to the
  car, so no operating-system driver is needed and the same path runs on
  Android, Linux, macOS and Windows. A USB-cable adapter instead needs an
  OS driver per platform, the harder, platform-locked route, so the
  wireless adapter is preferred for mobile. macOS and iOS follow when
  device testing permits (iOS has run only on the Simulator).
- **Linux:** reached by the same wireless adapter, and by the planned
  by-path Linux J2534 driver (`j2534:///path/lib.so`, roadmap), which the
  transport-agnostic engine uses with no change.
- **DoIP/ENET (ISO 13400):** a link layer of its own (roadmap), needed
  for newer vehicles that reprogram over Ethernet rather than CAN. Core
  drives DoIP's whole PDUs over the link as it drives them over CAN; the
  capability contract and the gates are unchanged.

None of these is built in phase 4. The point here is that the write
engine does not bake in J2534 or Windows, so each transport is added
behind the gates once it meets the contract and is proven, without
reopening the write path. Havne meets by rule what a curated single-make
service meets by curation: it ships no stock-image database and no
network (ADR-0052 section 10), so a restore is the user's own to hold
(the dump is recommended, not forced, section 4.5), and recovery is a
declared, previewed and dry-run-exercised path rather than a disclaimer.

#### 7.3 Restore and recovery, as operations of their own

The flash is not the only write operation. Two more share its gates:

- **Restore** writes back an image the user picks, a `backups/` copy
  (named by its SHA-256) or the user's own file, not the plugin's data,
  in the `dfi` the plan declares (section 7.4). A plaintext dump
  (`dfi=00`) round-trips as read; a module that takes its image
  transformed (compressed, encrypted, re-checksummed) needs an image
  already in that form, which Havne does not produce (section 7.4). The
  confirmation says which. Writing a copy back is the plan's claim,
  exercised on the simulator (section 7.1), not a guarantee core makes.
- **Recovery re-flash** completes or re-sends an image after a flash
  stopped past the point of no return. After such a stop the module's
  software ids differ from the copy's or cannot be read, so the "current
  dump" rule (section 4.5) would call the good copy stale; while the
  journal's entry is unfinished core skips that match, matches on the
  hardware ids and the journal, and never files a fresh dump of that
  module as an original. The image it writes is the pinned pre-write
  copy.

Both run under the full write envelope, the covering-copy check and the
write confirmation, exactly as the flash does.

#### 7.4 Three artifacts: the dump, the on-wire image, and a distributable file

A dump is not always a flashable file. Three representations a protected
module's flow keeps apart, and so does this record:

- **The dump** is the plaintext bytes read off the ECU (section 4), a
  record and a tune's input. It is the restore's content, not a
  self-sufficient restore: putting it back needs a plan (the sequence,
  any kernel-loader step, the checksum routine), so a bare dump with no
  matching plan cannot be flashed.
- **The on-wire image** is what a write actually sends, in the format the
  plan's `34` declares through its `dfi` (dataFormatIdentifier: the
  compression and encryption nibbles). For `dfi=00` (plaintext,
  uncompressed) a dump round-trips, so a dump is a restore when a plan
  carries the sequence; for any other `dfi` the image must already be in
  that form, and the module's bootloader undoes it.
- **A distributable file** (a tuner's, often an encrypted container) is a
  different representation again, produced by a process outside Havne.

So **Havne writes the plaintext image a plan or the user supplies, in the
`dfi` the plan declares; it does not decrypt or produce a protected
vendor format.** Transforming a dump into a distributable file, or
decrypting one, is the vendor's or tuner's, not core's: core flashes an
image it is given, it is not a tool for forging or cracking a protected
format. The flash plan declares the `dfi` and core sends the image as is.

Phase 4's simulator and example stay single-download plaintext
(`dfi=00`): one payload to one region, which proves the session, unlock,
download, checksum and reset without a kernel loader. The two-stage
kernel-loader shape (an encrypted kernel uploaded to RAM and started,
then the payload) is a real protected-module pattern (section 3.1) that
the single-download plan does not cover; it rides the plugin-supplied
sequence (section 3), with its own simulated bootloader (section 3.3),
not phase 4.

### 8. The simulated ECU, consolidated

One list, since the simulator work spans the sections and is what lets
every rule run in CI with no car:

1. **Security access (section 2):** a fictional seed on `27 01`, a key
   checked against a fictional transform on `27 02`, a lockout (`36`
   then `37` for a delay), a DID gated behind the unlock.
2. **A readable memory region (section 4):** readable by `23` and by
   the `35`/`36`/`37` upload sequence behind the security-access unlock,
   plus a second region answered only in `10 02`, so the user-facing dump
   and its session handling are exercised in CI.
3. **A programming session and writable flash (section 7):** `10 02`,
   the `34`/`36`/`37` download sequence behind the unlock and the
   session, a `31` erase and a `31` check, `11 01` reset, and a dry-run
   mode that adopts a plan's region, block size and routine ids (section
   5), single-download plaintext (`dfi=00`, section 7.4). It is one
   model, reached through `ecuio_sim_ask`: behind the fake
   J2534 DLL on Windows, on `vcan` on Linux, in-process for the dry run
   (section 7.1).
4. **Flash faults and recovery (section 7):** power lost, NRC 78 storms,
   timeouts, a refused block or checksum, a flash interrupted past the
   erase then restored from the copy, the bootloader re-entered.
5. **The fake J2534 DLL (section 5):** a settable `READ_VBATT` for the
   voltage floor, the dropout and the display.
6. **The example plugins:** a car-sized example set already exists from
   ADR-0065; phase 4 adds an example conversation plugin that unlocks
   the simulated ECU's gated DID, and an example write operation that
   flashes the simulated region, both running in CI.

The abstraction's seam is `ecuio_sim_ask` on an unbound sim: the write
services are built once in core's sim, and both transports route to them,
rather than a second ECU modeled in `tests/fake_ecu.h`. Its cost is the
routing (the fake J2534 DLL embeds the unbound sim and forwards each
request) and keeping `ecuio_sim_ask`'s no-bus clock, which ticks per call
(ADR-0046), in step through a multi-frame write.

### 9. Sequencing

Core first, each a branch with the cross-arch suite, as ADR-0065's steps
run. The order follows the dependency in section 1:

1. Tier 2's first slice: WAMR vendored into `third_party/` (which the
   build creates) and wired into the Win32 tree and the warnings-as-errors
   builds, with its SBOM and `THIRD_PARTY_NOTICES.txt` entries; the guest
   ABI, the metering, the trust model, the manifest format 2 and `plugins
   check`; `27`; the simulated seed, key and lockout; a fuzz target for
   the module boundary (as `fuzz_plugin_manifest` is for the manifest);
   how the example's `.wasm` is produced in CI (a toolchain, or a
   committed binary rebuilt and compared); the example conversation plugin
   unlocking the gated DID in CI.
2. Gate 1: the operation-plan shape, the read-transfer machinery, the
   original-copy file and its read-back, the simulated memory region.
   The standalone dump (read and save, no write) ships at this step.
3. Gates 2 and 3: the safety envelope and the legal record, with the
   fake DLL's `READ_VBATT` for the voltage floor.
4. The flash mechanics and the dry run: the download sequence, the erase
   and check, the reset, the one simulated ECU reached through
   `ecuio_sim_ask` (behind the fake J2534 DLL on Windows, on `vcan` on
   Linux), the simulated bootloader and its faults, the dry-run mode, and
   the example write and restore operations in CI.

The car runs (the programming session entered and left with no write,
then a restore of the verified copy as the first flash, section 7.3,
confirmed by a read) are the user's: parked, through a private plugin,
taken only when the user runs them. This record does not build them.

## What stays open

- **Whether a public build carries the write services at all** (option
  3, section 3.2). Where the write path lives is decided (option 4,
  section 3). Whether a public release build enables the tier-3 write and
  flash operations, or compiles them out until a build the user makes, is
  the roadmap's call once the gates are built and tested. Running a
  tier-2 code plugin in a public build is already settled (yes, section
  2.4). This record leaves only the compile-out open.
- **Classic or fast interpreter** (section 2.1): fixed to classic if
  metering is classic-only at the pinned tag (to confirm at the build),
  else measured on the test phone and in the iOS Simulator under the
  phone size budget, no car needed.
- **The exact instruction budget and the delay floor's value**
  (sections 2.2, 2.3): tuned to the simulated key computation and a
  conservative UDS default; the shape (overridable down, never up) is
  fixed here.

## Alternatives considered

- **Five ADRs, one per gate.** One ADR each for tier 2, the three gates
  and the flash. One ADR instead, since these sections share one thesis
  (section 1) and one simulated-ECU contract (section 8); splitting them
  would repeat the spine five times.
- **A signing requirement for a write plugin** (ADR-0052 sections 1 and
  7 required one). Reversed here: a signature guards provenance, not
  safety, and a plugin's danger is bounded by what core lets it send, not
  by who wrote it. The sandbox, the service ceiling and the gates contain
  any plugin, and requiring a signature would defeat the open,
  third-party setup the owner chose. Provenance rides `source` and
  `lineage` without it.
- **One abstract tier-3 framework ADR before the gates.** An
  operation-plan ADR with no operation in it ages badly and forces the
  reader to hold the shape with nothing to apply it to. The shape is
  introduced in gate 1 (section 4.1), where the first operation needs it.
- **wasm3 for the sandbox.** Smaller, but no built-in metering (core
  would hand-roll the instruction guard ADR-0052 section 6 requires) and
  minimal maintenance. WAMR's interpreter meets the iOS rule just as
  wasm3 does and brings metering.
- **A native-code sandbox (a shared library) for tier 2.** Fast on the
  desktop, impossible on iOS, and a buggy module takes the process down.
  Kept for developer builds only, as ADR-0052 has it.
- **Tier 2 carries the flash** (one loose reading of the goal).
  Rejected: tier 2 carries the conversation, tier 3 the transfer
  (section 1). A tier that could send a transfer would put the most
  dangerous service behind the least enforcement.
- **A generic ELM327 for writes.** Refused: it cannot send a multi-frame
  request and hides errors behind its text protocol (section 7.2). J2534
  (the VX) is phase 4's qualified transport, and a qualified network
  adapter can qualify later; a generic ELM327 does not.
- **Folding gate 1 into the flash.** Gate 1 is a read that runs on the
  car once tier 2 unlocks it, before any write exists; it ships and is
  exercised first. Kept as its own section, built and run ahead of the
  write path.

## Consequences

- A third-party code plugin runs on every platform in a public build,
  contained by the sandbox, the service ceiling and the gates, with no
  signing gate: the open plugin setup is real, not example-only.
- Core gains one new dependency in phase 4 (WAMR), not two; Ed25519 is
  dropped, and provenance rides the existing `source` and `lineage`.
- ADR-0052's write-signature requirement (sections 1 and 7) is reversed
  and ADR-0048 item 4 clarified: the write mechanics start in v0.9.0
  behind the gates, proven on the simulated ECU; 2.0 stays the public
  write product. STATUS.md and DISCLAIMER.md change in the same docs
  commit.
- Tier 2 can never send a write, by a compile-time ceiling that is
  independent of unlock state; the most dangerous services run only
  through core's wire, write ceiling and gates (phase 4 from a
  declarative plan; a plugin-supplied sequence later, still through
  core).
- A flash checks `backups/` for a verified, covering copy (matched on
  hardware and software ids) and uses it as the restore; if none exists
  the user dumps first (recommended, one action) or confirms their own
  restore file, and the record notes which. The dump is a first-class
  standalone operation, started on its own from the app or `havne-cli`
  behind a confirmed `27`/`67` unlock, and the recommended path, not a
  forced one. Writing a copy back is a restore operation of its own
  (section 7.3) and the plan's claim, not a guarantee.
- A dump is the restore's content, not a flashable file by itself: core
  writes a plaintext image over the declared `dfi` and does not decrypt
  or produce a protected vendor format (section 7.4), so a restore needs
  both the bytes and a plan, and a transformed image is the user's to
  supply.
- Every write runs inside the safety envelope; an abort is guaranteed up
  to core's point of no return (the earlier of the plan's mark and the
  first write-class service) and named as recovery after it. What core
  enforces and what is the front end's word are split out (sections 2.4,
  3.3).
- Writes are Windows-only in phase 4 (J2534 only), so the phone, Linux
  and macOS read and unlock but do not write. The tier-2 conversation and
  the original-copy read are the cross-platform part, and that read is
  also a standalone dump (read and save the ECU, no write). The write
  engine is transport-agnostic, so the mobile, WiFi and Linux write paths
  follow as later transport back ends behind the same gates (section
  7.2), DoIP/ENET included for newer vehicles.
- The legal and safety exposure is named per feature, at the point of
  action, with one `docs/write-safety.md` to cite.
    (Note 2026-12-04: no `docs/write-safety.md` exists; DISCLAIMER.md is the
    document to cite, see section 6.)
- Whether a public build carries the write services is left to the
  roadmap once the gates are built, and is stated so rather than decided
  early.
- Everything runs on the simulated ECU in CI before any car, on the
  platform that writes: one transport-independent model (ADR-0046,
  reached through `ecuio_sim_ask`) answers behind the fake J2534 DLL on
  Windows and on `vcan` on Linux (section 7.1), so the seed and key, the
  lockout, the read, the flash, its faults and the restore are all
  fictional and exercised with no hardware.
- The cost: the simulated ECU grows a security challenge, a programming
  session, writable flash and a fault-and-recovery model, which is a
  large fixture to build and maintain; and the write path is complex
  even behind the gates, so the phase is long and sequenced strictly.

## Notes

- **2026-11-17, the block length from `34`'s reply (section 7).**
  `maxNumberOfBlockLength` in the `0x74` reply counts the `0x36` service
  id and the block-sequence-counter byte, so usable transfer data per
  block is that value minus 2, not the whole value. Each `0x36` block is
  sized to the reply value minus 2 and the simulated ECU states the reply
  the same way, so a plan that reads the field as a raw data size does not
  overrun by two bytes. From ISO 14229 and a real-vehicle capture (reply
  1026, 1024 bytes of data).
- **2026-11-19, the cut: v0.9.0 and v0.9.1.** v0.9.0 ships tier 2 through
  commit 10a (and 10b, if it is handed over before the release's review
  pass) as built and inert: the format accepts a conversation part, core
  reads and checks its module, and no module binds before commit 11, so a
  conversation-tier plugin is data only in v0.9.0 (a test pins it). Commit
  11 on (10c, 11, 12), part C's front ends and the consent gate, gates 1 to
  3, the flash mechanics, the multi-step plan, the second simulated
  bootloader and the car's unlock and flash tests are v0.9.1's. Where this
  record says v0.9.0 carries them or checks that the consent gate is in,
  read v0.9.1.
- **2026-11-28, the sandboxed-code sequence moves to v0.10.0.** The
  write path's sandboxed-code sequence (section 3, option 4's second
  case) and the second, non-UDS simulated bootloader that proves it
  (section 3.3) are v0.10.0's, with the rest of a plugin's conversation.
  v0.9.1 carries the declarative UDS plan (section 3.4) behind gates 1 to
  3, with its multi-step form and the UDS kernel-loader bootloader that
  proves it (the appendix of 2026-11-18, items 1 to 3). Where this record
  places the sandboxed-code sequence or section 3.3's bootloader in
  v0.9.1, read v0.10.0.

### Step 1 as built: the runtime and the sandbox (2026-11-17)

What step 1 built, and what building it found that sections 2.1 and 2.2
don't say:

1. **The classic interpreter, not the fast one.** At WAMR 2.4.5 the fast
   interpreter's switch dispatch (the one MSVC builds) never checks the
   instruction limit (upstream issue 5140, fixed after the tag). The
   classic interpreter checks it at every instruction under either
   dispatch, and labels-as-values is off so every compiler builds the
   dispatch MSVC builds: the metering tested on Windows is the phone's.
   `WamrBuildTest.TheLimitCountsEveryInstruction` pins that ten more turns
   of a loop cost exactly ten turns' instructions.
2. **Instantiate runs guest code with no limit** (upstream issue 4047): a
   start function, and the exports `__post_instantiate`,
   `__wasm_call_ctors` and `_initialize`. Core's check
   (`core/src/wasm_check.h`) refuses a module that has any of them before
   the runtime sees a byte.
   `WamrBuildTest.AStartFunctionRunsAtInstantiateBeforeAnyLimitIsSet` pins
   the behavior the check exists for.
3. **A call that doesn't return ends the instance.** After a spent budget
   or any trap the instance is never called again (calling one again after
   a limit trap is upstream issue 4410).
4. **A module's memory is one fixed size:** its maximum equal to its
   minimum, 1 to 16 pages. This is inside section 2.2's "a fixed cap (1
   MiB) a plugin declares within" and stricter than its "bounded
   memory-grow": every allocation is at attach and none on the worker,
   `memory.grow` answers -1 and the call goes on, and allowing a grow
   later admits more modules without breaking one. A plugin links with
   `--initial-memory` equal to `--max-memory`; the refusal says so with
   the pages it found.
5. **Each instance has a module of its own.** The plugin's bytes are read
   and checked once; the runtime's load repeats for each ECU the plugin
   opens. Two instances then share no runtime state by construction (with
   the thread manager off, nothing upstream tests two threads calling
   instances of one module). Sharing a module later is internal: no ABI
   and no plugin changes.

   > **Amended 2026-11-22:** a module is loaded once for a session's
   > plugin and each ECU is an instance of it (`load_module`, then
   > `make_instance` for each). The instances share the loaded code and
   > nothing else: each has its own memory, globals, table and stacks
   > (`SandboxTest.TwoInstancesOfOneModuleShareNoMemoryOrGlobal`). One
   > module's instances are called from one thread between them (the
   > session's worker), and none is made or freed while another of its
   > module is being called. Instances of two modules may be called from
   > two threads at once.

6. **No `memory` export is required, and exported `malloc` and `free` are
   not refused.** The host reads the memory through the instance. WAMR
   runs a module's exported `malloc` and `free` (with no limit) only when
   the host asks it to allocate in the guest, which core never does: there
   is no app heap and no libc.
   `SandboxTest.AnExportedMallocAndFreeAreNeverRun` attaches a module
   whose two never return.
7. **The module's memory comes through core's allocator.** As upstream
   builds it, WAMR maps a module's memory itself, past the embedder's
   allocator, so neither of core's bounds would count it.
   `WASM_MEM_ALLOC_WITH_USAGE` routes it through the allocator; WAMR then
   leaves it as the allocator gave it, so core zeroes it (a block the heap
   used before would show a guest the host's bytes).
   `WamrBuildTest.AModulesMemoryComesFromTheAllocatorAsGiven`,
   `SandboxTest.AnInstancesMemoryStartsZeroed`.
8. **The bounds, measured.** Making one instance may take 8 MiB from the
   allocator and every instance alive 64 MiB together. An instance of a
   one-page module takes about 136 KB on x64 and 134 KB on x86 (its page,
   its 64 KiB stack and about 4 KB of the runtime's), a 16-page one about
   1.12 MB on either. Each function a module defines costs the runtime
   about 149 bytes on x64 and 101 on x86, so the 8 MiB bound admits a
   module of about 55,000 functions on a 64-bit build and about 80,000 on
   a 32-bit one: what a making costs differs by pointer width. A session's
   32 ECUs of 16 pages each fit the 64 MiB.

   > **Amended 2026-11-22:** the bound is split, so that a module and an
   > instance for each of a session's 32 ECUs fit the 64 MiB with 4 MiB
   > left (`wasm_sandbox.cpp` asserts it): loading a module may take 4
   > MiB (`MODULE_BYTES_MAX`) and making one instance of it 1.75 MiB
   > (`INSTANCE_BYTES_MAX`). Measured 2026-11-22, MSVC Release: a load
   > costs about 101 bytes for each function on x64 and 73 on x86; an
   > instance about 48 and 28 more beside its pages, its stack and the
   > runtime's share (135,000 bytes in all at one page on x64, 1,118,040
   > at 16). The most functions a module may hold are 35,416 at one page
   > and 14,936 at 16 on x64, 57,440 and 25,669 on x86
   > (`SandboxTest.ThirtyTwoInstancesOfTheModuleWithTheMostFunctionsAnswer`
   > finds them by bisection): an instance's bound, not the load's, caps
   > a module of many pages. A module past them is OUT_OF_MEMORY at its
   > load or at its first instance. A table's elements cost each
   > instance too. The 64 MiB is the process's, not a session's: a
   > second session's plugin past what is left is OUT_OF_MEMORY at its
   > attach.

9. **Nothing a module does prints.** WAMR writes its warnings to standard
   output whatever `WASM_ENABLE_LOG` says (to the system log on Android),
   so core sets its log level to fatal at the runtime's start, and the
   runtime's words in a refusal are made printable ASCII.
   `SandboxTest.NothingAModuleDoesPrints`.
10. **Building it.** WAMR's headers mark its API `dllexport` on MSVC,
    which would export `wasm_runtime_*` from every program and library
    that links core: its objects are compiled with `/U_MSC_BUILD` and an
    embedding source defines `WASM_RUNTIME_API_EXTERN=`. Hardware bound
    checks are off (they install signal and exception handlers in the host
    process). Two headers of the AOT side are vendored because a kept
    source includes them; no AOT source is. On Android the port writes
    through the system log, so core links `log` there.
11. **Size.** WAMR's objects for arm64 (NDK 27.3 Clang, as
    `third_party/wamr.cmake` builds them) hold 133,500 bytes of code at
    `-O3` and 112,860 at `-Os`; linked with unused sections dropped into a
    program that loads, instantiates and calls a module, 97,454. Against
    the 300 KiB budget for `libhavne.so`. The runtime's own change to the
    library is nothing: no code reaches the sandbox yet, so the linker
    takes none of it. The APK's before and after is recorded in
    `docs/performance.md` when a front end reaches the sandbox.

12. **UBSan's alignment check is left out for WAMR's objects, and only
    that check, only there.** Under Clang's UndefinedBehaviorSanitizer the
    classic interpreter fails at `wasm_interp_classic.c:6835`, "member
    access within misaligned address ... for type 'WASMBranchBlock', which
    requires 8 byte alignment": a frame's label stack, which holds
    pointers, starts where its operand stack of 4-byte cells ends, so on a
    64-bit build it sits 4 bytes off whenever the frame's cell count is
    odd. In a sanitizer build 12 of the 32 sandbox cases failed on it and
    the fuzzer stopped at its first input. The pick:
    `-fno-sanitize=alignment` on WAMR's objects alone
    (`third_party/wamr.cmake`, and again in `fuzz/CMakeLists.txt` after
    its `-fsanitize=undefined`), which is the setting of WAMR's own UBSan
    build (`build-scripts/config_common.cmake` at the tag:
    `-fsanitize=undefined -fno-sanitize-recover=all
    -fno-sanitize=alignment`); core's own code keeps the check, and every
    other UBSan check and AddressSanitizer stay on WAMR's. With it, under
    Clang ASan and UBSan in WSL on 2026-11-17: the sandbox suites 32/32,
    and `fuzz_wasm_module` 14.1 million runs in 301 s with nothing found
    (two more rounds of 301 s the same day, 16.1 and 13.5 million runs,
    the same), so alignment is the only finding in upstream's code. The
    flag sits on the object library `ecuio-wamr` and on no other target:
    in the sanitizer tree and the fuzz tree, 35 objects carry it (WAMR's
    34 sources and `third_party/wamr_port.c`, three empty stubs) and no
    object of `ecuio-core` does. The alternative not taken: carrying
    upstream's open pull request 5062 ("classic-interp: align branch
    control stack") as a patch, an unmerged change to the interpreter's
    frame layout. **This holds only while every target is x86, x64 or
    64-bit ARM,** which all take an unaligned access: Android is arm64-v8a
    alone and there is no 32-bit ARM build. A 32-bit ARM target needs
    upstream's fix, or that patch, first. The flag goes when a WAMR
    release carries the fix (the note is in `third_party/README.md`, where
    the next pin move will meet it).

13. **GCC's AddressSanitizer and WAMR's stack check.** WAMR finds how much
    native stack is left by comparing the address of a local with the
    thread's stack boundary (`wasm_runtime_detect_native_stack_overflow`).
    GCC's ASan keeps an address-taken local in a fake stack on the heap,
    to catch its use after a return, so under it every call into a module
    ended as "native stack overflow": CI's `core-sanitizers` job (GCC,
    Debug, ASan and UBSan) failed 19 sandbox cases on the first commits
    while a Clang ASan and UBSan run passed all of them, since Clang's
    ASan leaves that local on the real stack. The fix is a build setting,
    `--param=asan-use-after-return=0` on WAMR's objects for GCC alone
    (`third_party/wamr.cmake`); Havne's own code keeps the detection, and
    nothing ships with ASan. Evidence (2026-11-17, WSL, GCC 15.2, CI's
    flags): the committed tree 18 of 32 failing, the same tree with the
    setting 32/32.

14. **The allocator judges a size before it adds its head.** On a core
    with 32-bit sizes `n + 16` wrapped: WAMR's loader asks for
    `sizeof(WASMFunction) + local_count` bytes for a function, up to just
    under 2^32, and zeroes what it gets, so a module of about 40 bytes
    that declares that many locals got a block of a few bytes and 4 GiB of
    zeroes over the heap. `take()` refuses any size past
    `RUNTIME_BYTES_MAX` first.
    `SandboxTest.AFunctionDeclaringFourGibOfLocalsIsOutOfMemory` tries the
    last 1,024 local counts (which one lands on the wrap depends on the
    runtime's own record); without the guard the x86 core's run of it dies
    with a heap corruption (0xc0000374). On a 64-bit core the guard
    changes nothing, so its mutant is judged on the x86 core.

15. **The check bounds its own work and the loader's.** A count in a
    module is the module's claim: the walk to a function's type stops
    where the section ends (a function section claiming 2^32 entries cost
    over four thousand million steps on the caller's thread). A wanted
    name may be exported once (a second is refused, so a name exported a
    hundred thousand times is judged once). A module states at most 1,024
    function types (`TYPES_MAX`): WAMR compares each type with every one
    before it, and about 80,000 distinct types fit in 1 MiB.

16. **An export name holding a NUL is refused.** WAMR looks an export up
    by its name as a C string, so `__post_instantiate\0x` would pass the
    reserved-name refusal and match the lookup. WAMR itself refuses such a
    name today; the check no longer leans on that.

17. **A want is held to what a call carries.** `make_instance` answers
    `ECUIO_ERR_INVALID_ARGUMENT` for a wanted type that isn't i32
    parameters (at most four) and no result or one i32: WAMR writes a
    call's results over its argument cells, as many as the type has, and
    the call passes four cells. The host chooses its wants, so this was
    latent.

18. **A budget bounds work, not only instructions.** WAMR's metering takes
    one unit off the limit for each instruction it dispatches, and in the
    classic interpreter one instruction can do far more than its dispatch.
    Every such place in `wasm_interp_call_func_bytecode` that Havne's
    switches compile in (no bulk memory, reference types, GC or
    exceptions):
    - `if`, and a branch to a block whose end isn't in the block address
      cache, scan the block's code for its end
      (`wasm_loader_find_block_addr`). The cache has 64 sets of two; three
      blocks whose addresses agree mod 64 miss on every turn of a loop.
    - a `br_table` with a depth past 255 (`EXT_OP_BR_TABLE_CACHE`) walks a
      list holding one record for each such `br_table` in the module.
    - a call zeroes the callee's locals and copies its parameters; a
      branch or a return copies the values it carries (multi-value: up to
      the stack's size).

    Measured before the patch (2026-11-17, x64 MSVC Release, the default
    budget of 1,000,000): a plain loop 2.7 to 4.2 ms; three `if`s each
    skipping 339,963 bytes of code 101 s; the same through `br` out of a
    `block` 77 s; a loop calling a function of 8,000 locals 0.08 to 0.14
    s.

    `third_party/wamr-patches/0001-meter-work-beyond-dispatch.patch` adds
    `CHARGE_INSTRUCTIONS(n)`, which takes n more units off the limit: one
    for each byte scanned and each record walked, one for each 16 stack
    cells zeroed or copied. The count stops at zero, where WAMR's own
    check raises "instruction limit exceeded" at that instruction's end.
    The patch is in one file, about 45 lines, all under
    `WASM_ENABLE_INSTRUCTION_METERING`, and written so it could be offered
    upstream (not offered upstream).

    Measured after it (same machine, the default budget): a plain loop 3.9
    ms on x64 and 11.1 ms on the x86 core; the largest scanner the check
    admits 1.5 ms; calls with 1,000 or 8,000 locals under 1 ms (1.4 ms on
    x86); 3,000 cached `br_table`s 2.2 ms (2.9 ms). No unit costs more
    than a plain instruction, so a call takes no longer than a loop of its
    budget's instructions.

    What a call is charged is the same on every machine: the cache lives
    in the exec env (`WASMExecEnv::block_addr_cache`), each instance has
    its own, and its set is the code address mod 64, so two blocks share a
    set exactly when their offsets in the module agree mod 64, wherever
    the module's bytes sit. No alignment of the module's bytes is needed.
    The pins show it: `SandboxTest`'s cases compare the least budget a
    module's call returns under with that of the same module less the work
    (a block of n more bytes costs n more; 8,000 locals 500 more; and so
    on), the same numbers on x64, x86 and Linux.

19. **A function's code is at most 64 KiB** (`BODY_MAX_BYTES`, read from
    the code section's sizes, never from an instruction): the most one
    instruction can make the runtime scan, a second line behind the
    charge. The module that ran 101 s is refused by it (its function is 1
    MiB).

20. **The vendored folder is changed only by numbered patches, and every
    build checks it.** `third_party/wamr.sha256` lists each file's
    SHA-256; `scripts/vendor_wamr.sh` writes it with the folder, and
    `VendoredTest.WamrIsItsListedBytes` compares the two with no network.
    The patched file carries a line saying it is changed (Apache-2.0
    section 4b), and the notices and the SBOM's component say WAMR's
    source is modified by the patches in `third_party/wamr-patches`. A
    lesson from the first patch: on Windows `git apply` outside a
    repository follows `core.autocrlf` and wrote the patched file as CRLF;
    the script passes `-c core.autocrlf=false` to the apply as it does to
    the clone.

21. **A branch is charged only for a block it scans.**
    `wasm_loader_find_block_addr` answers from the block address cache
    when the block is there, and scans only on a miss. The patch's first
    form charged the block's bytes at every branch to a block whose end
    wasn't known when it was entered, hit or miss: a function that calls
    itself inside a block enters the block at every level before any level
    leaves it, so each level's branch paid the bytes though only the
    deepest scanned. The patch reads the block's cache set first (both
    places) and charges a miss.
    `SandboxTest.ABranchToABlockAlreadyFoundCostsNothing` pins it at 10
    levels: 1,000 more bytes in the block cost 1,000 more units, once,
    with the block at an even and an odd address and in its set's first
    and second place.

22. **The metering is tied to the switches it relies on.** Patch 0001
    charges the work of the instructions `third_party/wamr.cmake` builds.
    Bulk memory (`memory.fill`, `memory.copy`, `memory.init`), reference
    types (the table instructions), tail calls, exception handling and GC
    add instructions that do work a module sizes and that nothing charges.
    `third_party/wamr_port.c` (Havne's file in WAMR's target) reads WAMR's
    `config.h` and fails the build with an `#error` when metering is on
    beside any of them, so turning one on needs its charges first.
    `SandboxTest.AnInstructionTheBudgetCantCountIsRefused` shows the
    runtime refusing `memory.fill`, `memory.copy`, `ref.null` and
    `return_call`. Shown by hand (2026-11-17, WSL, Clang): each of the
    five switches set to 1 stops the build at the `#error`; with the
    `#error` taken out, the case fails for bulk memory, reference types
    and tail calls, and exception handling and GC don't compile from the
    kept sources at all.

23. **The longest single step is a `br_table`'s walk, and the making bound
    caps it.** The budget is read between instructions, so a call runs
    past it by one instruction's work at most. The longest such is the
    walk of the `br_table` cache list (one record for each `br_table` in
    the module with a depth past 255; a new record goes to the head, so
    the first one loaded is found last). How many records a module can
    hold is capped by what an instance's making may take (8 MiB), not by
    the check. Measured 2026-11-17, MSVC Release, one call whose
    `br_table` is the last record: x64, 180,000 records load (200,000 is
    out of memory) and the walk takes 0.52 ms; the x86 core, 220,000 load
    (250,000 is out of memory), 0.63 ms. Under a millisecond, so the check
    takes no cap on them. The phone's figure is owed when a front end reaches the sandbox.

    > **Amended 2026-11-22:** the records are the loaded module's, so a
    > module's load bound caps them (4 MiB, item 8's note), not an
    > instance's making. The figures above were measured under the
    > single 8 MiB bound, which held more: they stand as an upper bound.

24. **`git apply` inside a work tree skips paths outside it, with exit
    0.** `scripts/vendor_wamr.sh` clones into a temp folder; with `TMPDIR`
    under a checkout, the apply took the patch as that repository's,
    patched nothing and reported success (`--check` then failed on the
    diff, and a write would have vendored WAMR unpatched while the hash
    list was rewritten to match). The apply runs under
    `GIT_CEILING_DIRECTORIES`, and after each patch a reverse dry run
    (`apply --check -R`) proves it took. Each half was shown alone: with
    the ceiling the patch applies; with the ceiling taken out the dry run
    stops the script.

25. **The ceiling as built** (`core/src/tier2_ceiling.h`). Section 1 lists
    the services; the build fixes what it left open. Security access
    admits sub-functions 01 to 7E, less 5F and 60 (ISO 26021's end-of-life
    activation of pyrotechnic devices, no reader's business), and never
    one with bit 7, which suppresses the positive reply core counts an
    attempt by. `3E` is 00 only, for the same reason: core reads the reply
    to know the session stands. `19`, `22` and `2A` take any second byte.
    The default session's `10 01` is outside the ceiling though core sends
    it at a close: the close and the keep-alive are the engine's own
    requests (ADR-0060), built by core for itself, and the ceiling is what
    a plugin's code may cause. A plugin's own request (`next_request`) is
    narrower than the ceiling: `19`, `22`, `2C 01` and `2C 03`.

26. **The simulated ECU's security access as built**
    (`core/src/sim_security.h`). Section 2.7 asks for a level; the build
    has two, 01 with 4 bytes and 03 with 16, so that a key's request
    longer than one CAN frame exists to test the multi-frame send (section
    2.4) with no car. The transform is the seed's bytes in reverse, each
    XORed with a letter of "HAVNE". The lockout is the third wrong key
    (`7F 27 36`), the delay 10 s on the ECU's clock (`7F 27 37` to every
    27 with a level of the ECU's), and after it the count stands one short
    of the lockout, so one more wrong key locks again and only a right key
    zeroes it; the two levels share one count. The unlock belongs to the
    session: `10 03` entered anew, `10 01` and S3's lapse each lock, while
    the count and a delay outlast them. The gated DID is D210. The
    refusals follow ISO 14229-1's general order (the service in the active
    session before the request's length), and only the seed asked for last
    is out. The fakes' ECU answers from the same header, with a knob for
    the delay.

27. **The talk as built** (`core/src/request_talk.h`, section 2.4). A talk
    is one request of 1 to 60 bytes (what one J2534 write holds after its
    CAN ID) with an echo length of 1 to 3, sent through the request
    engine's one-shot, one at a time for each channel. The offer copies
    the request into the talk's state, so the bytes the door judged are
    the bytes a transport sends. The engine's door refuses anything
    outside tier 2's ceiling whatever the caller checked. A talk ends
    once: answered, refused (with the code), unanswered or unsent, where
    unsent means not confirmed on the bus, whole or part. Core never
    sends it again, since a key must not go out twice for one seed; a
    session lost under it ends it refused. Offered first it goes ahead of
    the keep-alive and every list, behind only a due session entry, so
    nothing comes between a seed and its key; otherwise it takes turns
    with the DID scan. SocketCAN segments it (First Frame, Flow Control,
    Consecutive Frames at the ECU's pace, each after its echo, nothing
    else sent meanwhile; N_Bs 75 ms); a J2534 adapter is handed it whole;
    an ELM327 sends a single frame, so there a talk is 7 bytes at most and
    a longer one is refused as too long before anything is typed. Until
    the conversation tier exists the only caller is a test seam.

    > **Amended 2026-11-22:** the door holds a plain talk to the guest's
    > own list (`19`, `22` and `2C` inside the ceiling), so a plain
    > `10 03`, `3E 00` or `2A` is refused: the session and its
    > keep-alive are core's own step. A seed or a key is judged by the
    > whole ceiling, then by its kind (`ecuio_talk_inside_ceiling`,
    > `request_talk.h`).

28. **Format 2 and the conversation tier at load as built** (section 2.8,
    `plugin.h`; `core/src/plugin_conversation.cpp`, `core/src/base64.h`,
    `core/src/guest_abi.h`). A manifest starts with `"havne_plugin"` 1 or
    2. Format 2 adds the tier: `"tiers"` lists `"data"` always and
    `"conversation"` exactly when the manifest has the `"conversation"`
    group. The group's keys and bounds are judged at load: `ecus` (each
    once), `services` (each inside the ceiling, `sub` required exactly for
    10, 27, 2C and 3E), `security` (levels odd and inside the ceiling's 27
    range, each once, `delay_ms` 1,000 to 3,600,000 and left out 10,000),
    `budget` (left out, the most).
    - **One addition to the ABI:**
      `ecuio_plugin_conversation_ecu(plugin, index, ecuio_plugin_conversation_ecu_t* out)`,
      since `ecuio_plugin_conversation_t` has `ecu_count` and nothing else
      lists the ECUs. The struct is sized (64 bytes: `struct_size`,
      `rx_id`, `tx_id`, `id[32]`, `flags`, `reserved[4]`), so a front end
      names a module by the manifest's id and a later field needs no new
      getter.
    - **The service and level getters fill sized structs too:**
      `ecuio_plugin_service_t` (32 bytes: `struct_size`, `sid`,
      `sub_count`, `subs[14]`, `flags`, `reserved[2]`) and
      `ecuio_plugin_security_level_t` (40 bytes: `struct_size`, `rx_id`,
      `level`, `seed_bytes`, `key_bytes`, `reserved0`, `delay_ms`,
      `key_window_ms`, `flags`, `reserved[4]`), so a service that
      outgrows 14 sub-functions or a level that gains a field needs no
      new getter. Each getter builds a fresh struct field by field, so a
      field the loader keeps beside its own data can't reach a caller
      unasked. `havne-cli`'s conversation line names a security level's
      ECU by its manifest id (`"ecu": "pcm"`), which joins
      `security[].ecu` to `ecus[].id`.
    - The module is checked at load (its SHA-256, then its shape by
      `check_module`), not first at connect; instantiating stays attach's.
    - A packed binary file is `{"kind": "wasm", "base64": ...}`: RFC 4648,
      padded, no white space, unused bits zero, so a module has one text.
      In a folder the module is a file, read as bytes and counted into the
      package's 16 MiB.
    - `key_window_ms` reads 50 to 4,000: a second under S3 (5 s), past
      which a key would find the session gone. The hold between a seed and
      its key is the conversation's, not the loader's.
    - `ecuio_plugin_put_variant` and `_drop_variant` refuse a plugin with
      the tier: a module is changed in its folder and packed again.
    - The getters answer INVALID_ARGUMENT for a plugin without the tier;
      a caller reads `ecuio_plugin_info`'s `tiers` first.
    - The schema says the same (`schema/plugin-manifest.schema.json`:
      `havne_plugin` 1 or 2, `$defs` `binaryFile`, `conversation`, `code`,
      `service`, `securityLevel`), with one verdict from schema and loader
      over every file and case of `tests/schema_fixtures.py`.
    - The app's store takes a packed plugin with the tier and shows
      nothing of it; no module binds before the consent gate of the
      conversation tier's front end, and the v0.9.0 release checks that
      gate is in.
29. **The key's window as built** (`core/src/request_talk.h`). Between a
    security-access seed and its key the engine sends nothing else to that
    ECU, and nothing to a functional address while any ECU's window is
    open. A talk is offered as one of three kinds, judged at the engine's
    door: plain, a seed (with the time its key may take, 50 ms to 4 s) or a
    key. The window opens when the seed's first frame is on the bus, to S3
    less a second (4 s) from that write; the seed's positive reply brings
    its end forward to the reply plus the seed's own time; a seed refused,
    unanswered or unsent opens none. It ends when the key is sent (or its
    write fails), when the session is entered again or lost, when the link
    is not OK, when its time passes, and when the caller ends it (a seed of
    all zeroes). A key offered outside a window is refused; one offered in
    time whose window ends before its turn settles unsent. The key goes
    ahead of everything.
    - **A key is its seed's:** `27` with the seed's sub-function plus one,
      while that seed's window is open.
    - **Stricter than the plan approved on 2026-11-18:** a plain talk is
      never a `27`; the door takes a `27` only as a seed or a key, so a
      lapsed seed gets no key whatever its caller calls a request.
    - **Also at the door:** a reply must echo at least its service's own
      bytes (`22` three, `2A` one, the rest two), so a read can't be
      answered by another DID's reply; a functional channel takes no seed,
      no key and no request longer than a frame.
    - **No seed while a functional channel was asked into a session.**
      Another channel's window would hold the functional channel's
      keep-alive, a long one past S3, and the `10 03` that follows returns
      every module that hears it to a new session, the unlocked one too.
      The one way to such a session is `uds-generic` with `did=7E7:...` (a
      reply ID of 7E7 gives the request ID 0x7DF) and `?session=03`.
    - **A key under the hold and on an ELM327:** on J2534 with two or more
      modules a key waits one exchange at most, for a segmented reply
      already on the bus (Known Issue #42's hold), and on an ELM327 for the
      exchange under way; a key window shorter than that exchange (about
      100 ms on a slow module) can still lapse, and a lapsed key is settled
      unsent at its window's end and never written, counting nothing.
    - **SocketCAN's long request and link health:** no Flow Control within
      N_Bs counts as a request unanswered, an overflow or a Flow Control
      that can't be followed as nothing, and only a refused write or an
      unechoed frame as a failed write
      ([ADR-0040](0040-socketcan-requests-isotp.md)'s appendix of
      2026-11-19).
    - **The simulated ECU's strict mode:** off by default; with it a key
      that doesn't directly follow its seed answers `7F 27 24` (ISO 14229-1
      allows a server that), and a functional request spends a strict node's
      seed too. Test-only (`ecuio_sim_test_set_strict`).
    - **Moved to commit 11:** a session whose only work is a conversation
      (attach counts a bound module as asking).

### Step 1, the attempts' machine and its store as built (2026-11-20)

Both are built and inert: nothing calls them until a module binds
(`core/src/security_access.h`, `core/src/security_store.{h,cpp}`).

> **Amended 2026-11-20:** a key whose window ends before its turn, offered
> in time, settles `lapsed`, an end of its own: it never touched the bus,
> so the attempts' machine counts nothing for it. `unsent` means only a
> failed write. The appendix of 2026-11-17 above says "unsent" for both.

- **The pending mark is on the disk before the seed is asked,** not
  between the seed and the key. A flush on a slow disk takes tens of
  milliseconds and a manifest's key window can be 50 ms, so no file write
  may sit inside a window. A crash between the seed and the key counts
  one failed attempt though no key was sent: the safe direction, since
  the next ask waits one delay. The mark is `pending_utc`, the second the
  attempt began (0: none), and a read dates the counted failure's delay
  from it.
- **Every end of an offered key but its positive reply counts one failed
  attempt:** a refusal of any code, no answer, and a failed write. `7F 27
  36` to a seed starts the delay as `37` does.
- **The delay across sessions** is rebuilt from the store's UTC second and
  is never over one whole delay, so a clock set back costs one delay at
  most. A clock set forward ends it, and no core rule stops that on the
  user's own machine.
- **An entry is one vehicle's:** its key is (vehicle, address, level),
  with the vehicle 64 bits of the SHA-256 of an identity the host gives.
  A module's count lives in the car, so an address and level alone would
  share one count across cars. The text is always hashed, so core never
  judges whether it is personal. The hash is no secret (a VIN can be
  found by trying each), which bears on the identity's source.
- **The store holds 256 entries in 64 KiB:** the longest 1,024 would not
  fit.
- **A store that doesn't read is refused, never taken as empty,** and its
  words say that removing the file forgets the counts. So is one that
  can't be opened: only "no such file" is an empty store.
- **One owner for a path, and a second writer is merged:** a save that
  finds the file changed keeps every entry there and the larger of each
  number. A right key's zero can be lost to the file's older count, the
  safe side. No lock is held between the read and the replace.
- **The store is the first file core renames over an existing one**
  (`ecuio_files::replace_with`): the partial is flushed to the disk, then
  replaced, and a failure at any step leaves the old file whole.
- **Moved to commit 11:** which thread loads and saves the store, the
  identity's source, one store for a path in the process, and a lock file
  across processes.

### Appendix: the write plan's shape beyond one download (2026-11-18)

Section 3.4 builds the declarative UDS plan first and leaves the
two-stage kernel-loader shape (section 3.1's last item, section 7.4) to
the sandboxed-code sequence. A protected module of that shape needs no
sandboxed code when its transfer has no data-dependent control flow:
fixed blobs, fixed routine arguments, the key computed once by the tier 2
`27` conversation (section 2.3), a check inside the ECU. That is a static
list of steps, which the declarative plan can carry.

1. **A multi-step declarative plan, in v0.9.0.** The plan grows from one
   download to an ordered list of steps, each a kind: download
   (`34`/`36`/`37`), upload (`35`/`36`/`37`), routine (`31`), reset
   (`11`). Each step carries its `dfi`, its region, the block length from
   `34`'s or `35`'s reply, and a routine's arguments. Each blob is pinned
   by its SHA-256 in the manifest, as section 2.8 pins the module. The
   only value computed at run time is the `27` key. The step count is
   bounded.
   - Core's point-of-no-return floor is unchanged (section 3.3): the
     earlier of the plan's mark and the first `31`, `34`, `2E` or `3D` in
     the programming session. A kernel-to-RAM `34` is therefore past it:
     conservative for a stage that writes only RAM, but core can't tell
     RAM from flash, and a mark only moves the line earlier.
   - **Sequencing:** an increment of its own after section 9's step 4 (the
     single-download flash and the dry run), before the sandboxed-code
     sequence. The minimal flash proves the envelope before the plan's
     shape grows.
2. **A kernel-assisted read is write-class.** Section 4.2 holds: a read
   never sends a `31`, and a `34` is a download. A dump that needs a `34`
   to a RAM region and a `31` to start a loader before its
   `35`/`36`/`37` runs under the write ceiling, behind gate 2's envelope
   (the voltage floor, do-not-power-off, the keep-alive, the
   point-of-no-return floor at its first `34`) and gate 3. It still
   writes the original-copy file of section 4 (checksum-addressed, read
   twice and compared), and it remains the lowest-risk write-class step on
   a car, since it writes no flash. Gate 1's bare read (`23`, or
   `35`/`36`/`37` with no `34` or `31`) stays the standalone dump. For a
   target that answers no bare read, the kernel-assisted dump is the
   original-copy path, and that target's first car step waits for gates 2
   and 3 and for the multi-step plan.
3. **A second UDS simulated bootloader.** A UDS two-stage kernel-loader
   bootloader on the one simulated ECU model (sections 7.1 and 8): a blob
   accepted into a RAM region, a routine that starts it, then the main
   download or upload through it, and a check inside the ECU. It proves
   items 1 and 2 in CI with no car. It adds to section 3.3's non-UDS
   bootloader and doesn't replace it: that one proves the sandboxed
   path's reach beyond UDS.
4. **A functional programming session, as declared, previewed steps.**
   Three captured commercial tool sessions (generic) open programming
   with a functional `10 02` with the suppress-positive-response bit
   (`10 82`), then a physical `10 02` to the target. During the transfer
   the tool keeps every module in the programming session itself: a
   functional suppressed `3E 80` throughout and the functional `10 82`
   sent again, never a physical or unsuppressed tester-present. The close
   is a functional suppressed hard reset (`11 81`): every module reboots,
   and no `10 01` is sent. No `28` and no `85` appears. Whether a
   physical `10 02` and a physical keep-alive to the target alone suffice
   is untested; only a car run settles it.
   - A plan may declare **functional, suppressed** steps of three kinds,
     and no other: the programming session (`10 82`), its keep-alive
     (`3E 80`, sent and re-sent by core on the plan's declared period),
     and the close (`11 81`). Each is shown in the preview before the
     session in plain words ("opens a programming session on every module
     on the bus and keeps it open; resets every module at the end"). A
     plan drops what a car run shows the target doesn't need.
   - Appendix note 25's suppress-bit bar holds for every physical
     request: core reads the replies of a physical `27` and `3E`. A
     functional request expects no reply by construction, so the
     carve-out is exactly these three, functional and suppressed only. A
     suppressed `3E` to the target alone stays refused.
   - It is a new request class: requests to modules outside the
     manifest's ECUs, whose replies core never sees. So, beyond section
     3.3's gates:
     - gate 2's preconditions (parked, engine off, key on) are checked
       before the first functional step;
     - **the end is core's, and depends on the point of no return.**
       Before it (a cancel, the voltage floor, a refused unlock), core
       stops the functional keep-alive and sends a functional suppressed
       `10 81`, so every module returns to its default session without a
       reboot; one that misses it falls back at S3. After it, a
       functional end reaches the target too, so core sends none while
       the target holds a partly written image: the functional keep-alive
       goes on while the plan's recovery runs, and the end follows once
       recovery has finished or been given up. At a normal close, the
       plan's declared close (`11 81`), else the functional `10 81`. Like
       the keep-alive, the end is never the plan's to skip;
     - **replies to a functional request are logged and shown, never a
       stop:** a module outside the manifest that answers negatively (a
       "conditions not correct", say) is listed in the session's lines
       and the journal; only the target's own refusal stops the plan;
     - **other adapters on the port:** the preview warns, it doesn't
       block: "Only this adapter should talk on the bus: disconnect
       others, or leave them unconnected to any app or listening only."
       Core can't detect another tester, and a listening adapter doesn't
       disturb a transfer;
     - **after the close,** the plan reads the fault codes, since
       rebooting every module commonly leaves lost-communication codes,
       and offers the clear the app already has;
     - **no functional keep-alive unless the plan declares one.** Without
       it the other modules fall back to their default session at S3
       (about 5 s) by themselves: the framework's default. A target whose
       tool holds them declares it;
     - the dry run on the simulated car with several modules (ADR-0065
       step 6) receives each functional request, its keep-alive and its
       reset;
     - each functional request is in the wire log and the journal.
   - Section 1's spine is unchanged: tier 2 can't send any of these; only
     a tier-3 plan through core can.
   - The pre-programming unit section 1 defers (`28`, `85`) stays
     deferred. The evidence doesn't use it.
5. **The car runs before any write,** parked, no write: (a) a passive
   probe of a bare `23` or `35` of the calibration after `27`; (b)
   whether a physical `10 02` and a physical keep-alive to the target
   alone hold the session with the other modules quiet enough; then (c)
   the broadcast open plus the target, held 30 s, closed with a
   functional `10 81` (no reboot), the cluster watched and the fault
   codes read after; (d) the same closed with `11 81`, to see what the
   reboot leaves. Only then any write, following the captured sequence.

### Step 1, the conversation bound to a session as built (2026-11-22)

A plugin's module now talks to a session's modules, behind the test
door (`ecuio_test_conversation_binding`, `core/src/consent_gate.h`)
until the consent record answers `ecuio_plugin_code_may_run`.

- **The part travels with its set.** Register keeps a plugin's
  conversation part under its signal set (`core/src/conversation_registry.h`)
  and free forgets it; create takes its set's part, and the consent it
  finds then: consent is a create-time fact. A session created without
  it is the plugin's data tier alone, its worker unchanged.
- **The bind is at start** (`core/src/conversation_bind.{h,cpp}`): one
  loaded module for each session, one instance for each channel whose
  request and response IDs are one of the part's ECUs, on a requesting
  transport (never `mock://` or `replay://`). Each instance's ABI and
  exchange buffer are judged; a failure refuses the start in words
  (LOAD_FAILED) or as OUT_OF_MEMORY, and gives the named store back for
  the next start. Item 8 of the appendix of 2026-11-17 says a second
  session's plugin past what is left is refused at its attach: it is
  refused at its start, where the bind is.
- **The worker drives it** (`core/src/request_conversation.h`, the same
  calls in the ELM327, J2534 and SocketCAN workers): each frame on a
  bound channel goes to its module after the engine takes it, each pass
  steps every module (begin, the caller's word, its request, the settle,
  the report), the next event counts a word waiting, and a bound module
  makes the session one that asks. A bound channel takes no built-in
  session step: the module's begin names its session. At close each
  module's end comes while its session stands, before the engine's
  `10 01`.
- **The store is written off the worker.** The worker posts a settle to
  a box of its own; the store owner's thread (`core/src/security_store_owner.h`)
  saves it within 50 ms. The caller's unlock saves the pending mark
  before the word reaches the worker. A close after the seed was asked
  and before the key's answer leaves the mark: the next load counts it
  as one failed attempt, the safe direction.
- **The public calls** (`core.h`): `ecuio_session_get_channel_conversation`,
  `ecuio_session_security_store` (before start; the module's key is its
  serial, `22 F18C`, else the car's VIN, else the host's label) and
  `ecuio_session_security_unlock`, each under one mutex for the whole
  call, refused SESSION_CLOSED after close. ECUIO_ERR_TOO_SOON has two
  causes, told apart by the time left: a delay after a refused key (a
  seed's `7F 27 36` or `37` starts one too) reports its time left above
  0; the module's identity still being read reports 0.
- **A recording says which module talked:** the header's
  `conversation  <id>,<version>,<module SHA-256>,<response IDs bound>`
  line, the reader's `ECUIO_RECORDING_INFO_CONVERSATION`, kept by the
  folder export.
- **Seeds and keys stay out of every capture** (`core/src/access_cut.h`),
  as section 5's request log has them: a `27` or `67` on a bound channel
  is recorded with its bytes after the sub-function zeroed
  (`ECUIO_FRAME_FLAG_ACCESS_CUT`) and an events.log `cut` line with their
  length and SHA-256; the ELM327 wire log writes a `27` command's key and
  every line of its reply as their length and SHA-256; the J2534
  surrogate's session log zeroes them by service in the messages it
  sees whole, with the same words. A seed of 4 bytes can be found again
  from its SHA-256 by trying every value: the hash ties a capture to the
  request log, it doesn't hide a short seed.
- `ConversationSessionTest`, `CoreConversationTest`, `AccessCutTest`
  (test_core), `Elm327ConversationTest`, `J2534ConversationTest`
  (cross-arch too), `fuzz_guest` (a module's bytes bound and stepped
  against the simulated ECU).

**Note (2026-11-30): an unlock brings back every module's rows refused
33.** When a bound module goes from no level open to one (a `67`, or a
seed of zeroes), core puts every channel's rows refused `33` back in the
rotation, and a `33` to a request sent before that unlock is asked once
more in place of a drop. A row refused again after its next send drops
until the next unlock, so the re-ask never loops; a failed attempt, and
another level of a module already open, bring nothing back. A
gateway's unlock opens the modules behind it, whose rows sit on
channels of their own ([ADR-0046](0046-simulated-ecu.md)'s appendix of
2026-11-27). A row brought back inside a focus's sweep counts as asked
once. `ConversationTest.TwoModulesConversationsShareOnlyTheRejoin`,
`ConversationSessionTest.AGatewaysUnlockBringsBackTheModuleBehindIt`,
`RequestEngineTest.APickDroppedInASweepStillLeavesTheRestAsked`.

**Note (2026-12-05): an unlock's refusal carries its own reason.** A
host that words the no-name refusal its own way (the app names the
picked vehicle, not the CLI's label) can't learn the cause from a read
after the call: a link recovery may ask `22 F18C` or `09 02` again in
between and move the module's identity. So `ecuio_session_security_unlock_ex`
fills an `ecuio_unlock_answer_t` as it refuses, its flags'
`ECUIO_UNLOCK_REFUSED_NO_NAME` set by core's judge at that moment, and
`ecuio_session_security_unlock` stays as it was, the same call without
the answer. Additive: a new function, struct and flag. The report's
no-name flag, added and dropped within the same unreleased change, is
not part of any release, so its removal breaks nothing.
`BridgeTest.AnUnlocksWordsFollowItsRefusalNotTheIdentityAfter`.

### Appendix: the public build, consent and the plugin's publisher (2026-11-23)

This settles the first item of "What stays open" and sets what a plugin
that writes must say about itself. Like section 3, it is engineering
considerations, not legal advice. Where sections 3, 3.4 and 4.5, "What
stays open" and the Consequences leave the compile-out open, and where
section 2.4 drops a signature altogether, read this appendix.

1. **A public build carries the write and flash services, behind
   consent.** Option 3 (section 3.2) is not taken: a release build holds
   tier 3's operations, the dump, the flash and the restore, with the
   gates of sections 4 to 6, and no release compiles them out. Core ships
   mechanics and no vehicle knowledge: no write plan, image or key of its
   own. So nothing writes to a car unless the user installs a plugin that
   carries the plan and gives it consent (item 3). Section 4.5's "It
   survives option 3" describes a build that is not made.
2. **A plugin's manifest names its publisher.** A plugin that declares a
   session, the conversation tier or an operation names its publisher, a
   contact, its license and its own terms, in manifest format 3. Core shows them word for word: at
   consent, and in each write's confirmation beside the write's exposure
   lines (section 6's per-feature rule). Havne's own lines come first and
   are the same for every plugin; the plugin's terms follow them and
   change none of them.
   - **Word for word** means the text the manifest holds, shown whole, as
     plain text: never markup, never a link followed or an image fetched
     (ADR-0052 section 10), never shortened. A name is at most 127 bytes,
     a contact 255, a license 63 and the terms 64 KiB, all UTF-8.
   - **What a plugin declares is its publisher's claim**, shown as
     theirs: its plan, its image, its key computation, its declared
     ranges, recovery and point of no return. What core enforces
     regardless is section 3.3's list. Havne is provided as is: the user
     decides whether to write and is responsible for the result.
3. **Consent is given to one version of a plugin, by its fingerprint, and
   asked again when the plugin changes.** The fingerprint is a
   SHA-256 over the plugin's contents (the manifest without its
   signature, then each file's path and SHA-256 in path order, so a
   folder and its packed file agree) and the signing key's fingerprint,
   where there is one. A changed byte anywhere (the manifest, the terms,
   a module, a plan, an image), or a different key, is a new plugin to
   consent to, whatever its `version` says.
   - **What core enforces:** no conversation module binds to a session and
     no tier-3 operation starts until the front end's call names the
     fingerprint of the plugin the session holds, and core refuses a
     fingerprint that isn't that plugin's. As for a clear (ADR-0038
     section 2), core cannot see the user's confirmation; it enforces
     that nothing binds or starts without the call. The in-process
     simulator, `mock://` and a virtual CAN interface need no consent
    .
   - **Where the record lives:** a consent store core reads and writes, at
     a path the host gives, holding for each consent the plugin's id and
     version, its contents' hash and its key's fingerprint apart, the
     publisher's name, the terms' SHA-256 and the UTC second it was given
    . It holds nothing about a vehicle. The app and `havne-cli` use
     one store by default, so one consent covers both.
   - **Only a person gives consent**: in the app's dialog, or with
     `havne-cli plugins consent --give <fingerprint>` after
     `plugins terms` has printed the terms. Every other run (a stream, a
     log, a session, the dump, the flash, the restore) only reads the
     store and refuses without a record; no option on a run gives
     consent, and no per-run flag names a fingerprint. This is Havne's
     policy for its own front ends, not something core proves: core cannot
     see who called the store's public `give`. Python's store gives
     consent only as the same named act, with the terms shown first, never
     silently.
   - **Consent has three classes**, set by the most a plugin
     declares: a session declaration (lighter, asked when the plugin is
     picked), the conversation tier, and operations (a read class and a
     write class, derived by core from the plan's steps). One consent
     covers the plugin's version for every class it declares; the words
     shown differ by class.
   - **Consent is not a write's confirmation.** It is asked once for each
     version of the plugin; section 2.3's first `27` to a module and each
     write's confirmation (section 5's preview, gate 3's lines) are still
     asked at the point of action, and a write's confirmation binds the
     fingerprint. Consent does not lapse when Havne's own words change:
     those are shown in full at every write.
   - **Without consent** the plugin's data tier loads and decodes as any
     data plugin's does. A session declaration is inert, and the
     conversation and operation tiers stay data only.
   - **The record of a write says what consented to it**: the
     journal and the request log of a write session, and a recording's
     header when a module was bound, carry one line,
     `consent  <fingerprint>,<UTC second>`, in the same form in each, as
     ADR-0013 has a recording say what decoded it.
4. **A publisher may sign a plugin; the signature is provenance, never a
   condition to run.** Section 2.4's trust model stands: the sandbox, the
   ceilings and the gates are the protection, and an unsigned plugin runs
   as a signed one does. Section 2.4's "Ed25519 is not adopted" is
   amended: a signature is allowed, for provenance only, as section 2.4
   allowed.
   - **What consent shows:** "not signed", or the signing key's
     fingerprint, and on a later version whether the same key signed the
     version consented to before, including "same contents, now signed by
     a different key". There is no trust store, no list of known
     publishers and no network lookup: a signature proves the package is
     unchanged since someone holding that key signed it, not who that is.
   - **A signature that does not verify refuses the package whole**, as a
     module whose SHA-256 differs from its manifest's is refused (section
     2.8).
   - **Core gains one dependency for it:** an Ed25519 verification,
     Qt-free and vendored at a pinned tag, with its SBOM and
     `THIRD_PARTY_NOTICES.txt` entries; section 2.6's license note gains
     its license. Core verifies and never signs; signing is the
     publisher's, with tools of their own.
5. **DISCLAIMER.md states the user's part:** Havne ships the
   mechanics and no vehicle knowledge, the project distributes no plugin
   that writes to a vehicle, Havne is provided as is, and the user
   decides whether to write and is responsible for the result. The
   repository's example write operation (section 8 item 6) writes only
   the simulated ECU, and its plan declares the simulated ECU's made-up
   identifiers as a precondition, so on a real module it stops at core's
   identification read before its first write.

### Appendix: the consent gate as built (2026-11-24)

The appendix of 2026-11-23 says what consent is. This one records what
core, `havne-cli`, the app and Python do, and amends that appendix in one
place: **no signature is read** (item 4 of it, and the key in item 3's
fingerprint, are not built).

- **No signature, for want of a dependency worth its protection.** Checking
  an Ed25519 signature needs a library in core, and the sandbox, the
  ceilings and the gates (section 2.4) are the protection whether a plugin
  is signed or not. A manifest with a `signature` key is refused in words:
  "Havne doesn't check signatures: check the publisher's signature
  yourself, then remove the key". A publisher who signs publishes a
  detached signature over the package file or its fingerprint with a tool
  of their own, and the user checks it before consenting. `plugins check`
  and `plugins terms` print the whole fingerprint for it. A consent record
  holds no key, and the version-change screen has no key line.
- **The fingerprint's form.** `SHA-256("havne-plugin-fingerprint 1\n"` then
  the manifest without its `files` and `fixtures` keys, as core writes it
  back, then each file in byte order of its path: the path, a line feed and
  the SHA-256 of its bytes). `fixtures` is left out beside `files` because
  a packed file can't carry it, so a folder and its packed file have one
  fingerprint. White space inside a JSON file doesn't change it; every
  value and every byte of a module does. `ecuio_plugin_fingerprint` gives
  it, 32 bytes.
- **The publisher block** (manifest format 3, `ECUIO_PLUGIN_FORMAT_MAX` 3):
  required with the conversation tier, refused in formats 1 and 2, optional
  on a format 3 data plugin. A name is 1 to 127 bytes, a contact 1 to 255,
  a license 1 to 63 and the terms 1 byte to 64 KiB, UTF-8 with no control
  character (the terms keep line feeds and tabs) and no character that
  shows as nothing or moves the text around it. `ecuio_plugin_publisher`
  gives the three short texts and the terms' SHA-256; `ecuio_plugin_terms`
  gives the terms whole or not at all, never cut. A format 2 plugin with the
  tier still loads and reads as data; it names no publisher, so no consent
  can be given to it and its module binds only behind the test door.
- **The store** (`ecuio_consent_store_*`, in `plugin.h` beside the plugin
  calls it takes): a JSON file the host names, written as the security
  store is (a file beside it, flushed, then put over it, under a lock, one
  owner for a path in a process). One record per fingerprint: the plugin's
  id and version, the fingerprint, the terms' SHA-256, the publisher's name
  and the UTC second, up to 256 records and 192 KiB. `give` makes the record
  from the plugin and keeps the first second of a fingerprint given twice;
  a file another program changed is read again before each call and merged
  at a save. Only "no such file" is an empty store: a file that doesn't read
  is `ECUIO_ERR_LOAD_FAILED` in words that name no path. `latest` gives the
  newest record of a plugin id, for a version change's screen.
- **The call.** `ecuio_session_apply_consent(session, store, fingerprint)`,
  between create and start: core checks the fingerprint is the session's
  plugin's and that the store holds its record, keeps the fingerprint and
  the record's second, and sets the session's requests flag where the part
  would talk. It refuses a plugin with no publisher (`ECUIO_ERR_CONSENT_REQUIRED`,
  new, 23), another plugin's fingerprint, a started session and a recorder
  attached. It proves nothing about who gave the record: `give` is public.
  A consent lives in the session and never outlives it in core; the store
  is the front ends' memory.
- **What binds, and where.** A module binds when a consent is applied, on a
  SocketCAN link whose driver is `vcan`, or behind the test door. `mock://`
  and `replay://` bind no module. ELM327 over TCP to `havne-cli sim` and the
  fake J2534 driver need a record, as an adapter does. The unlock on a
  channel that would talk with no consent answers `ECUIO_ERR_CONSENT_REQUIRED`
  in words; on a format 2 part it keeps its refusal. An ELM327 session whose
  setup was passive sets the adapter up again at start when the consent
  made it ask.
- **The lines.** One table in core, `ecuio_consent_line(set, index, &line)`,
  by class: the conversation set (Havne's five lines, "not a confirmation",
  engine state, lockout) and the read set, which holds the conversation set's
  and adds emissions, warranty, copying data and copyright. The write
  class is refused until the write path adds its lines. A line holds
  pointers to static text, the one public struct whose size follows the
  pointer width.
- **What a record leaves behind.** A recording's header carries one line,
  `consent  <64 hex>,<UTC second>`, after the `conversation` line, only
  with a consent applied and a part that talks. The ELM327 wire log and the
  J2534 session log say `consent applied  <id> <version>  <16 hex>` at
  start, or `consent withheld  <id> <version>` where a part did not bind for
  want of one.
- **`havne-cli`.** `plugins terms` prints the whole fingerprint and the
  terms; `plugins consent` gives (`--give <fingerprint>`, after the terms),
  lists and withdraws, in `--consent-store` (default the app's `consent.json`,
  `HAVNE_SETTINGS_DIR` first). `stream` and `log` only read the store: with
  no record the run refuses in words on standard error (the first 16 digits
  of the fingerprint), exit 2, nothing on standard output and no connection;
  a store that doesn't read is exit 3. The store is asked for `elm327://` and
  `j2534://` only: no public call tells vcan from a car's CAN link before
  create, so a SocketCAN session opens none and core judges the link at
  attach. `stream --unlock <ecu>:<level>` (optionally with `--security-store` and
  `--vehicle`) gives the word once, when the module's conversation is
  talking, and never again; the `conversation` and `unlock` lines say how
  core took it.
- **The app.** `ConsentFlow` (`Bridge.consent`) asks between connect and
  start, on `elm327://` and `j2534://`: a card on a wide window, a page on a
  narrow one (a phone's), both showing core's lines, the publisher block, the
  terms in a plain focusable area and the first 16 digits of the fingerprint
  (all 64 on request). Neither button is the primary one. Decline, Escape or
  the page's back arrow, or 120 s of no answer
  starts the session as data only and is remembered for the run; Allow gives
  from the store's copy on the worker thread and applies. Settings'
  Signals page lists each plugin's state and the records, with Withdraw. The
  Diagnostics page's Unlock... gives the word the row's report showed.
- **Python.** `ConsentStore`, `consent_lines`, `Plugin.fingerprint`,
  `.publisher` and `.terms`, and a session's `security_store`,
  `apply_consent`, `conversation` and `unlock`. `give` takes the terms the
  person was shown and refuses any other text, so a script gives consent as
  a named act. An unlock refused for time is `TooSoon`, with the wait.

- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_plugin_fingerprint`, `ecuio_plugin_publisher`, `ecuio_plugin_terms`, the consent store's calls, `ecuio_consent_line`, `ecuio_session_apply_consent` and their structs | Additive | New names only; each struct takes the caller's `struct_size` and keeps `reserved` room; `ecuio_consent_line_t` holds pointers to static text |
  | `ECUIO_ERR_CONSENT_REQUIRED` (23) | Additive | Appended to the status codes |
  | `ECUIO_PLUGIN_FORMAT_MAX` 2 to 3 | Constant change | The newest manifest format this core reads; one line in `abi/api_changes.txt` |

### Gate 1 as built: the dump and its file (2026-11-26)

What step 2 built of section 4, and where it departs from sections 2.8
and 4. Built: a copy's file and the calls that read, check, list, export,
bring back and remove one (`ecuio/dump.h`); the manifest's operation tier
(`ecuio/plugin.h`); the run of a dump in a session (`ecuio/operation.h`);
and the simulated ECU's memory. Not built here: gate 2's checks before a
run, a read in the programming session, and any front end's way to start
a dump.

- **No start outside the tests' door.** `ecuio_session_operation_start`
  answers `ECUIO_ERR_NOT_IMPLEMENTED` ("a run needs the write flow's checks
  before it, which this Havne has not got") unless the conversation tier's
  test door is open. Every dump waits for gate 2's light envelope (the
  engine off, the speeds read before the step, the parked confirmation,
  the battery's floor read through the run), because entering a session
  can stop a module's work. A copy's record has room for those readings
  (`volts_mv`, `volts_min_mv`, `rpm`, `kmh`, `parked_tick`), which a run
  leaves out until the checks exist. So `havne-cli` and the app have no
  dump command.
  *Note, 2026-11-27:* gate 2's light envelope is built and the door is
  gone; see the appendix "Gate 2's light envelope as built" below.
- **A copy's name holds the SHA-256 of the whole file,** not of the image
  alone as section 4.2 says: `<yyyymmdd>-<tx>-<64 hex>.havnedump`, with no
  VIN and no vehicle name. The hash seals the record beside the bytes, and
  `sha256sum` checks a copy with no Havne. The header holds the image's and
  the record's SHA-256, so a file under another name still verifies. The
  format is specified in `core/include/ecuio/dump.h`'s opening comment.
- **A file exists under its name only after four compares:** the second
  reading against the first, byte for byte; that compare made against the
  bytes read back from the flushed file, not against memory; the whole
  file read back and held to the checksums of what was written; and the
  module's identification DIDs before the first reading and after the
  second. A difference ends the dump with nothing kept, and the state
  names the step and the offset. There is no third reading and no resume.
- **Each range is read twice back to back,** inside one unlock for each
  session the plan reads in, not the whole image twice.
  *Note, 2026-11-30:* a dump reads each range once and checks every
  block; see the appendix "A dump reads once" below.
- **The plan names its read:** a `read` step is service 23 and an `upload`
  step is 35, 36 and 37. Core never tries one after the other is refused.
  A manifest's step names the `extended` session alone; `programming` is a
  later step's. A plugin's own block read waits for the plugin-supplied
  sequence (section 3.4).
- **The manifest's tier word is `operation`,** not `write` as section 2.8
  says, and core derives a plan's class from its steps: only `read` and
  `upload` steps make it read-class. A manifest can't call a write a read,
  and consent shows a plan's own exposure.
- **The requests are core's own, inside a read ceiling.** Tier 3's read
  ceiling (`core/src/tier3_ceiling.h`) is services 23, 35, 36 and 37 and
  nothing of tier 2's. The engine's talk door takes one only as a talk of
  kind `read`, which only a run offers; a plugin's code asking for one of
  those services is a fault, as before.
- **A run holds the session.** While one is under way an open module is
  sent the run's requests and its session's keep-alive, a module closing
  or visiting nothing, and the plugin's code is asked for no request. The
  readings, the scan, identification and a clear go on once the run's last
  request has gone. One run for a session at a time (`ECUIO_ERR_IN_USE`).
- **A dump may carry its unlock:** the start's `ECUIO_OPERATION_MAY_UNLOCK`
  is the front end's word that the user confirmed, with the count of
  attempts (`unlock_sessions`, one for each session the plan reads in) and
  the lockout risk in the one confirmation. Core saves the attempt's mark
  in the store before the run is handed to the worker, makes the attempt
  under section 2.3's rules once the session is entered, and never
  retries a refused key. A level found open costs no attempt.
- **The copy is written off the worker.** The worker hands each chunk to a
  ring and a writer thread; it reads the writer's word before each
  request, so a difference or a failed write ends the run at the next
  request, not at the byte. An end is told only once the unfinished file
  is gone, a cancel and a close included; a close joins the writer before
  it tells the end, so a seal under way runs to its end and the end told
  is what the folder holds.
- **A dump's bytes are kept out of every capture as it is written:** a
  `63`'s data after its service and a `76`'s after its block counter are
  zeroes in a recording's frames (flagged `ECUIO_FRAME_FLAG_ACCESS_CUT`)
  and in the J2534 session log, with their length in the text; the ELM327
  wire log writes each line of a 23's or a 36's reply as its length. None
  names a SHA-256, as a seed's and a key's lines do: a chunk of a few
  bytes is found from its hash by trying every value, and a run of such
  chunks is the image. A recording takes an
  `operation` line when a run starts and when it ends
  (`dump,<plan's id>,<reply ID>,<image bytes>,<end>`), never the copy's
  name: the name is a fingerprint of the module's contents, and recordings
  get shared. Lines that find the recorder's ring full are carried in
  their order, a start ahead of its end, and written at the close if they
  never fit.
- **An export has two forms:** the file itself (the only one that is still
  a copy), and the raw image as one `.bin` for each range, its start
  address in the name. A file brought back is filed under the name core
  makes from its record and checksum. A copy stays until the user removes
  it, by the one call that deletes.
- **The simulated memory** is one pure header (`core/src/sim_memory.h`)
  that the simulated ECU and the fakes' ECU both answer from
  ([ADR-0046](0046-simulated-ecu.md)'s appendix of 2026-11-26).

- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio/dump.h`: `ecuio_dump_open`, `_close`, `_get_info`, `_get_range`, `_get_ident`, `_get_calibration`, `_read`, `_verify`, `_list`, `_export`, `_import`, `_remove` and their structs | Additive | A new header; each struct takes the caller's `struct_size` and keeps `reserved` room |
  | `ecuio/plugin.h`: `ECUIO_PLUGIN_TIER_OPERATION`, `ecuio_plugin_operation_count`, `ecuio_plugin_operation`, `ecuio_plugin_operation_step` and their structs | Additive | New names only |
  | `ecuio/operation.h`: `ecuio_session_operation_start`, `_cancel`, `ecuio_session_get_operation`, `ecuio_operation_request_t`, `ecuio_operation_state_t` | Additive | A new header; the copy's folder is the start's argument, so neither struct holds a pointer |
  | `ECUIO_FRAME_FLAG_ACCESS_CUT` also on a memory read's `63` and `76` | Additive | The value and its meaning for a security access stand |

### Appendix: one consent model across transports (2026-11-26)

This amends the appendix of 2026-11-24 in two bullets: the store is
asked on SocketCAN too, and a SocketCAN car link refuses in words as
ELM327 and J2534 do.

- **The getter.** `ecuio_session_wants_consent(session, &out)` (`plugin.h`)
  sets `out` to 1 while a module of the session's plugin would bind but
  for a consent, else 0, judged at the call on any transport: a part with
  a publisher, no consent applied, no `vcan` link and no test door, on a
  module the session's tables hold. `mock://` and `replay://` answer 0. A
  closed session is `ECUIO_ERR_SESSION_CLOSED`. Python's
  `Session.wants_consent` reads it.
- **SocketCAN.** Only core tells a `vcan` link from a car's `can` link,
  at attach, so both front ends ask the getter after create. `havne-cli`
  arms the check before create on `socketcan://` and opens no store;
  after create, when the getter says 1, it finds and applies a record, or
  refuses in words on standard error with nothing on standard output
  (exit 2; a store that doesn't read exit 3). The app's `needFor` counts
  `socketcan://` with `elm327://` and `j2534://`, and the connect thread's
  `applyFound` opens the store and shows the consent screen only when the
  getter says 1, on every transport. A `vcan` link reads no store and
  shows no screen.
- **The trade-off.** ELM327 and J2534 refuse before create, so a refused
  run takes no connection. A SocketCAN refusal comes after create: the
  socket is open and attach's own functional `01 00` probe has gone out on
  the bus. The plugin's code never runs, since nothing binds before start.
  Judging the link before create would need a second public call for the
  link's driver, which a front end would then have to keep in step with
  core's judgment; one getter after create keeps the judgment in core.
- **The tests' car link.** `vcan0` stands in for a car's link two ways:
  `ecuio_socketcan_test_vcan_as_can` (`internal.h`) for core's and the
  app's cases, and `ECUIO_SOCKETCAN_TEST_VCAN_AS_CAN=1`, read at attach,
  for a `havne-cli` child. Either can only make a `vcan` link ask consent,
  never skip one.

- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_session_wants_consent` | Additive | A new name; `out` is a `uint32_t` |

### Gate 2's light envelope as built (2026-11-27)

What step 3 built of section 5 for a dump, and where it departs from
sections 4 and 5. Built: the checks before a run, the battery read through
it, a programming plan's session, and the run's lines in the recording and
the transports' logs. The write's rules are in core and are reached only
by a test-only seam until a write step exists.

- **A dump stops on five things:** the engine running, the vehicle moving,
  the module not answering, no consent and no parked confirmation
  (`ECUIO_OPERATION_PARKED`, which every run needs). In its first phase
  (`ECUIO_OPERATION_PHASE_PRECONDITIONS`, the default session) the run asks
  `01 0C` and `01 0D` of the engine module, then of the target, and nothing
  else is sent when one ends it (`ECUIO_OPERATION_END_ENGINE_RUNNING`,
  `_MOVING`); a speed left unanswered goes on under the parked
  confirmation. The start's checks need no test door: `judge_gates`
  holds the envelope, and the door that kept every front end from starting
  a run is gone. A front end that offers a dump still has to ask for the
  parked confirmation as the person's word.
- **Low voltage never stops a dump or a kernel read.** Section 5's light
  read said it honors the floor; as built it warns. A start under
  11.8 V (`kDumpWarnLowMv`) raises `ECUIO_OPERATION_CHECK_VOLTS_LOW`; a
  reading under 11.0 V (`kDumpSagMv`) during the run raises
  `ECUIO_OPERATION_CHECK_VOLTS_SAG` once ("the car may not start") and the
  read goes on. Over 15.0 V (`kVoltsWarnHighMv`) warns; a kernel read is
  never refused for a high supply either.
- **The battery is read between requests,** every 2 s while the run goes
  on (`kVoltsEveryUs`): `READ_VBATT` on J2534, `ATRV` or `STVR` on ELM327,
  else the engine module's `01 42` when it lists it supported
  (`ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU`); with none the run goes on.
  The state holds `volts_mv`, `volts_min_mv`, `rpm` and `kmh`, and a copy's
  record holds them (`volts_mv`, `volts_min_mv`, `rpm`, `kmh`, `parked_tick`
  in `ecuio/dump.h`).
- **A write is judged once, at its start** (reached only by a test-only
  seam, as no write step exists): refused under 11.5 V
  (`kWriteStartFloorMv`, `ECUIO_OPERATION_END_VOLTAGE_LOW`, also for no
  reading) or over 16.0 V (`kWriteRefuseHighMv`, `_VOLTAGE_HIGH`), warned
  from 11.5 to 12.0 V (`kWriteWarnMv`), and refused without
  `ECUIO_OPERATION_BATTERY_SUPPORT`. The host's battery stops a write only
  under 10%; it warns a dump (`ECUIO_OPERATION_CHECK_ON_BATTERY`,
  `_NOT_HELD_AWAKE`).
- **A plan's steps may name `programming`** (section 4's "later step",
  `ECUIO_STEP_SESSION_PROGRAMMING`). One session for a plan; a plan that
  mixes `extended` and `programming` is refused at the manifest. Core
  enters `10 02` as a talk of kind `session` (the services check allows
  `10 02`, `10 01` and `11 01` for a run's own session and nothing else),
  unlocks in it, reads, and leaves however the run ends: the manifest's
  `leave` is `default` (`10 01`) or `reset` (`11 01`), and an extended
  plan stays as it was (`ecuio_plugin_operation_t.leave`, 0). No `10 03`
  goes before the `10 02`, so a module that enters programming only from
  extended refuses it. A programming entry refused ends the run with
  nothing read; a module answering that it left the session ends it too.
- **The simulated ECU** reads its code region only in its programming
  session ([ADR-0046](0046-simulated-ecu.md)), so a plan that skips the
  entry is refused as a real module would.
- **The run's lines.** A recording's `events.log` takes an `envelope` line
  at the checks' end (`<reply ID>,<mV>,<rpm>,<km/h>,<checks>`, `-` for
  what was not read), which a scrubbed copy keeps. The surrogate's session
  log and the ELM327 wire log say `run envelope` at the same point and
  `run battery` once, at the first reading under 11.0 V. A kernel read's
  sag warns as a dump's.
- **`havne-cli plugins check`** gives an operation line a `leave` key
  (`default`, `reset` or null) and lists services `10` for a plan read in
  the programming session and `11` for one that leaves by a reset.
- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ECUIO_OPERATION_CHECK_VOLTS_SAG` (0x100) | Additive | A new bit in the state's `checks` |
  | `ECUIO_OPERATION_PARKED`, `_BATTERY_SUPPORT`, the state's `volts_mv`, `volts_min_mv`, `checks`, `waiting_ms`, `rpm`, `kmh`, and the ends `ECUIO_OPERATION_END_ENGINE_RUNNING`, `_MOVING`, `_VOLTAGE_LOW`, `_VOLTAGE_HIGH` | Additive | Names and fields of the checks, in `operation.h`; the state's size stands and `reserved` shrinks |
  | `ECUIO_OPERATION_LEAVE_DEFAULT` (1), `_LEAVE_RESET` (2) and `ecuio_plugin_operation_t.leave` | Additive | `plugin.h`; `leave` takes a word of `reserved`, the struct's size stands |
  | `ECUIO_OPERATION_END_VOLTAGE_LOW`'s meaning | Meaning change | A write's battery under 11.5 V at its start, or no reading, not "fell under the run's floor"; the value stands and no #define changes, so no line in `abi/api_changes.txt` |

### The write's lines as built (2026-11-28)

Gate 3's lines for the write class, in the one table the appendix of
2026-11-24 put in core, and the lines each confirmation shows.

- **Consent.** `ecuio_consent_line` answers `ECUIO_CONSENT_SET_WRITE`:
  Havne's lines and "not a confirmation", the write class's exposure lines in
  full (`emissions`, `stability`, `restraints`, `bricked`, `warranty`),
  `engine-state`, `lockout`, `copyright` and `own-risk`, which ends the list
  before the publisher block. A set of several classes shows each line once,
  in the table's order. `ecuio_plugin_consent_set` gives a plugin's set:
  the conversation class with the tier, the read and write classes by its
  plans', so every front end asks one rule.
- **The `emissions` line names no law.** It says a change can take the
  vehicle outside the emissions rules it was approved under, that Havne
  can't tell whether it does, and that the legal consequences of changing a
  vehicle's software are the user's. Gate 3's draft named statutes and an
  agency; the committed text names none.
- **Each confirmation's lines** come from `ecuio_confirm_line(confirm,
  index, &line)`, from a second table in core: an unlock, a dump, a flash, a
  restore of the module's own copy, a restore of another image and a
  recovery. A line with `ECUIO_CONSENT_LINE_ACTION` is shown in full, any
  other by its heading. The action lines come first (`engine-state`,
  `lockout`, `lockout-count` with the run's attempts and the module's
  failures filled in, then the power, point-of-no-return, simulator and
  restore limits, `recovery` at a recovery and `monitors` last), then the
  exposure headings, then `own-risk`, which a front end shows with the
  terms. `road-use` is left out of a restore of the module's own copy and
  `copyright` out of every confirmation (it shows at consent and at an
  export or share). `ECUIO_CONFIRM_REPEAT`, with a flash only, gives the
  action lines alone, for the same image again in the same run.
- **The lines state what core does.** `power` says a reading too low, too
  high or missing stops the start, without the thresholds, and
  `dry-run-limits` says what a run on the simulated ECU proves, since no dry
  run is required yet.
- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_confirm_line`, `ECUIO_CONFIRM_*` and `ecuio_plugin_consent_set` | Additive | New names; the line is `ecuio_consent_line_t` |
  | `ECUIO_CONSENT_SET_WRITE` answered | Additive | A set the call refused now gives lines |
  | `ECUIO_CONSENT_TEXT_VERSION` 1 to 2 | Additive | The text changed; the name is new since v0.9.0, so no line in `abi/api_changes.txt` |

### A consent's record of its words as built (2026-11-28)

A record says which words it was given to, so new words or a plugin that
now writes ask the person again.

- **The record.** A give keeps `ECUIO_CONSENT_TEXT_VERSION` and the plugin's
  set (`ecuio_plugin_consent_set`) in the record's `text_version` and `set`,
  and the store's entry carries both keys or neither: a record an earlier
  core wrote still reads, with `text_version` 0. An own file's record keeps
  the conversation class.
- **Asking again.** `ecuio_consent_again(record, set, &why)` answers 0 when
  the record covers the set at this core's words, else the line saying why:
  `again-text` for a record made before the fields or given to older words,
  `again-writes`, `again-reads` or `again-talks` for a set narrower than
  the plugin's plans now need (a set's reason before the words'). Apply
  refuses such a record with `ECUIO_ERR_CONSENT_REQUIRED` and that line in
  its words; a declaring part's record is judged by its words alone. A
  give over a record that asks again replaces it, its second the new one;
  a current record keeps its first second. A save's merge takes the file's
  copy of a record both hold unless this store gave it again.
- **The front ends say why.** `stream` and `log` stop with exit 2 and the
  line on stderr, the app's consent screen shows it above Havne's lines,
  and Python's `ConsentStore.asks_again(plugin)` gives it.
- **The words come from core.** The consent's title and its Allow line
  (`ecuio_consent_title`, by the set's widest class), the placeholders'
  fill (`ecuio_consent_fill`: `{name}`, `{version}`, `[K]`, `[N]`) and a
  line by its id (`ecuio_consent_line_of`) are core's, so the three front
  ends show one text. A SHA-256 of every line pins the words beside
  `ECUIO_CONSENT_TEXT_VERSION`'s value.
- **A set core can't word is refused.** `ecuio_plugin_consent_set` refuses a
  plan of a class it has no lines for, and the app refuses the connect, as
  the CLI does, rather than show the conversation lines alone.
- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_consent_record_t`'s `text_version` and `set` | Additive | Two of its reserved words; the size stays 416 |
  | `ecuio_consent_again`, `ecuio_consent_line_of`, `ecuio_consent_title`, `ecuio_consent_fill`, `ECUIO_CONSENT_PART_*` | Additive | New names |
  | `ECUIO_CONSENT_LINE_TITLE_*`, `_ALLOW_*`, `_AGAIN_*` (29 to 38) | Additive | Lines in no set |
  | `ecuio_plugin_consent_set` refuses a plan of an unknown class | Behavior | Two classes exist, so no plugin today is refused |

### A programming plan's opening as built (2026-11-29)

A module's bootloader takes the programming session on its own terms: a
sustained functional `10 82`, a switch during which it hears nothing, a
delay before its first seed, and busy answers while it works. The plan
names the timings; each is a floor or a ceiling, and the module's answers
drive the run within them.

- **The session is the run's from its start.** A plan whose first session
  is programming takes the target's session at the arm: the engine neither
  keeps nor enters it until the run's `10 02` is answered, and under the
  hold no session is entered but the run's own. A conversation's request
  offered and not yet out is withdrawn when the hold starts.
- **The burst and the floors.** The kernel's `10 82` takes `every_ms` with
  `for_ms`. The plan's `settle_ms` follows the last `10 82`,
  `unlock_pause_ms` precedes the seed and `step_pause_ms` follows the
  unlock's answer.
- **The entry.** The `10 02` is sent again each time its wait runs out
  unanswered, until its answer, a refusal or `entry_wait_ms`; with none
  named it is sent once. A `50 02`'s P2* sets the run's later pending
  waits. An entry refused or unanswered ends the run (`refused`,
  `no_answer`) and the plan's leave still goes: a `27` never goes into a
  session the module has not confirmed.
- **The ceiling.** `retry_ms`, else the `50 02`'s P2*, else the engine's
  pending wait, bounds two retries counted from the first busy answer. A
  run request answered `7F xx 21` (a `36` too: 21 means the module did not
  process it) is sent again as it was after a gap, a flash's block with
  its counter unchanged, and each busy episode has a ceiling of its own.
  A seed answered `7F 27 37` or `7F 27 21` counts nothing, so the word is
  given again: after a 21 once the gap has passed, after a 37 once the
  level's delay ends, or after P2* where it runs none. A key answered 21
  is a failed attempt and is never sent again. A cancel stops the run
  inside a floor: the leave goes at once.
- **One mark covers a seed's retries.** The store's mark is saved before
  the first seed, and the worker cannot write the store. While the run's
  word is out the channel's settle is held, so a seed's uncounted end
  reaches the store once, with the word's last end; a crash in the retries
  counts one attempt. A run that ends with its word out lets the hold go,
  so the attempt's own end settles the mark.
- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_plugin_operation_timing_t` and `ecuio_plugin_operation_timing` | Additive | A sized struct of its own, 48 bytes, `struct_size` first, growing into its `reserved` words |
  | `ecuio_plugin_operation_kernel_t`'s `quiet_every_ms` and `quiet_for_ms` | Additive | Two of its reserved words; the size stays the same |
  | The manifest's `entry_wait_ms`, `settle_ms`, `unlock_pause_ms`, `step_pause_ms`, `retry_ms` and the `10 82`'s `every_ms`/`for_ms` | Additive | A manifest without them reads as before |

### Appendix: a plan's closing steps (2026-11-29)

A module's own tools end a programming read by finishing it: a routine
the bootloader runs before the session is left, then a clear of the codes
the other modules logged while it was silent. A plan may declare those
steps; core sends them, and nothing a plugin's code asks for.

- **The ceiling.** A plan may declare closing steps, sent once when its
  run ends, saved or not, inside its gates. A closing step is one of
  three: `31 01` and a routine's two bytes with no option record, never
  `FF00` or `FF01` (the erase and the check a flash declares), physical,
  in the run's session, before its leave; `04` and `14 FF FF FF`
  (functional or physical, after the leave). A read plan thus never sends
  an erase under a dump's confirmation. Every step fits one frame
  (`ECUIO_PLUGIN_CLOSING_REQUEST_MAX`, 4 bytes), an ELM327's too. None
  goes to a module held part-written, a recovery's that ended held
  included, and none past a request that could not be sent; answers are
  logged, never judged, so a closing step answered `7F xx 7E` loses no
  session and no saved copy. The operation's hold stands until the last
  step has gone, so nothing else takes the channel between them, and each
  run starts its steps from the first. A clear sent to every module is
  refused at the start while any module of the session is part-written.
  `ecuio_tier3_closing_allowed` holds it, with its `static_assert`, and is
  judged again at the functional request: it shares nothing with tier 2
  or the read ceiling.
- **The order.** At most `ECUIO_PLUGIN_MAX_CLOSING_STEPS` steps, the routines
  before the clears. A routine goes only from the session the run entered
  (a programming run's answered `10 02`, an extended run's entered
  session); a run that never entered it skips the routine and still sends
  its clears after the leave. Each step writes a `run closing` line to the
  transport's log: its bytes and its answer, or why it was skipped.
- **The clear's confirmation.** A plan with a `04` or a `14` refuses its
  start without `ECUIO_OPERATION_MAY_CLEAR`, whatever its kind. Its
  confirmation shows `ECUIO_CONFIRM_CLEAR` (the module) or
  `ECUIO_CONFIRM_CLEAR_EVERY` (a functional clear, which wins when both are
  declared) as one action line. A plan with a routine adds
  `ECUIO_CONFIRM_ROUTINE`'s line: a front end names the routine's number
  from `ecuio_plugin_operation_closing`, since a line's text is fixed.
  The consent text's version follows only the lines a consent shows: a
  confirmation's own lines ask nobody again.
  A functional clear needs an adapter that sends one: an ELM327 run
  refuses it at the start.
- **The ABI.**

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_plugin_operation_t`'s `closing_count` | Additive | One of its reserved words; the size stays 160 |
  | `ecuio_plugin_operation_closing_t` and `ecuio_plugin_operation_closing` | Additive | 40 bytes, `struct_size` first, a getter by index |
  | `ECUIO_PLUGIN_MAX_CLOSING_STEPS`, `ECUIO_PLUGIN_CLOSING_REQUEST_MAX`, `ECUIO_OPERATION_CLOSING_FUNCTIONAL`, `ECUIO_OPERATION_MAY_CLEAR` | Additive | New names |
  | `ECUIO_CONFIRM_CLEAR`, `_CLEAR_EVERY`, `_ROUTINE`, `ECUIO_CONSENT_LINE_CLEAR_MODULE`, `_CLEAR_EVERY`, `_CLOSING_ROUTINE` | Additive | Confirmation flags and lines in no set; `ECUIO_CONSENT_TEXT_VERSION` stays 2 |

**Note (2026-11-29): each module's clear, the settle and modules never read.**
A programming burst leaves the modules beside the target with their own
lost-communication codes, and a functional `04` doesn't reach a module that
answers only UDS. A car's own tools close by clearing each module
physically, one after another, in the default session. So:

- **Each module's clear.** A closing step `{"request": "14 FF FF FF",
  "modules": "all"}` (physical only, at most one in a plan) goes to every
  module the session holds (`ecuio_session_get_module`'s list, the
  variant's `ecus` and any emissions module the attach probe found),
  functional channels left out, the plan's own module in its place, one at
  a time. A module not open is opened by a visit held for the clear alone
  (no identification, no read), which closes after it; with no filter free
  in `kClosingVisitUs` (2 s) it is logged "skipped: no filter was free to
  open it". A `7F 14 78` is waited out under the run's pending ceiling.
  Each module writes `run closing  <rx>  14 FF FF FF  <answer>`; a
  refusal, a silence or an unsent clear stops none of the others, and a
  part-written module is skipped alone. Every end runs it, as the other
  clears.
- **The settle.** A plan's `closing_settle_ms` (0 to 60,000, only with
  `closing`) holds the clears until that long after the run's last
  functional `3E` (or its leave, with none). From the leave to the last
  closing step the engine sends nothing but the closing's own requests:
  no keep-alive, no entry, no talk, on any module (`closing_quiet`); a
  session that lapses meanwhile is entered again after it. A cancel in the
  settle still clears.
- **Modules never read.** An ECU's `"reads": false` (`ECUIO_CHANNEL_NO_READS`,
  `ECUIO_MODULE_NO_READS`) keeps it out of the reads: no RANGE, no READ, no
  identification, no diagnostics; a signal reading it is refused at the
  load. Such a module hears only a functional request until a visit or the
  closing opens it, so a plan can list a car's modules for the closing
  alone.
- **Its confirmation.** `ECUIO_CONFIRM_CLEAR_MODULES` (0x1000) and its line
  `ECUIO_CONSENT_LINE_CLEAR_MODULES` (42), shown after the functional
  clear's, in no set; it covers the module's own clear, whose line it
  replaces. `ECUIO_OPERATION_MAY_CLEAR` confirms it.
  `ecuio_plugin_operation_confirm` gives a plan's closing bits (the
  routine's and the clears'), the one rule `judge_closing` holds.

  | Change | ABI | Notes |
  |---|---|---|
  | `ECUIO_OPERATION_CLOSING_MODULES` | Additive | A closing step's flag |
  | `ecuio_plugin_operation_timing_t`'s `closing_settle_ms` | Additive | One of its reserved words, at 28; the size stays 48 |
  | `ECUIO_CONFIRM_CLEAR_MODULES`, `ECUIO_CONSENT_LINE_CLEAR_MODULES` | Additive | A confirmation flag and a line in no set; `ECUIO_CONSENT_TEXT_VERSION` stays 2 |
  | `ECUIO_CHANNEL_NO_READS`, `ECUIO_MODULE_NO_READS` | Additive | A channel's and a module's flag; a channel's other bits stay refused |
  | `ecuio_plugin_operation_confirm` | Additive | The `ECUIO_CONFIRM_*` bits a plan's closing adds to its run's confirmation, so a front end lists its lines with `ecuio_confirm_line` and no table of its own |

**Note (2026-11-30): the closing advances on each module's answers.**
The settle copied one tool's observed gap between its last `3E 80` and
its first clear. What it covers: the modules a burst's `10 82` holds in a
session return to the default session as their S3 runs out once the
functional `3E 80` stops, restart, and their traffic resumes. On the test
car a clear sent to a module still held in its session did nothing, and a
recovery there waited 16.0 s from its last `3E 80` before it cleared each
of the 15 modules its burst reached. A module slower than the settle was
cleared too early, and a code set again after its clear stayed. A probe
(`3E`, `22`) to a module still in its session restarts its S3 and keeps it
there; a `10 01` ends the session itself. So:

- **The wake.** The functional `3E 80` stops at the leave. Each module of
  the closing (every module for a modules clear, else the run's own) that
  a burst may hold in a session (the modules beside the run's after a
  plan's `10 82`; the run's own after a reset leave or a leave unanswered)
  is asked a physical `10 01`, again every 0.5 s while it goes unanswered
  or unsent. Any answer (`50 01`, or a refusal other than `78`) shows the
  module out of its session and running: it is cleared with no S3 wait.
  The clears start once every module answered, at the ceiling, or at a
  cancel.
- **A module that never answered** is cleared no sooner than 16 s after
  the last functional `3E 80` (or the leave, with none), the S3 the test
  car showed, whatever the ceiling.
- **The clears and the read-backs.** A modules clear clears each module
  (`14 FF FF FF`, a `78` waited out), then reads it back with `19 02 AF`
  at least 1 s after its clear's answer, and again at least 1 s after
  that: two read-backs in a row with no code end it clean, since a
  lost-communication code can set seconds after the bus resumes. A code
  back is cleared again. A clear refused busy (`7F 14 21`, `22`) is asked
  again 0.5 s later; one unanswered or unsent too, an unsent one counting
  no clear. At most three clears are sent. A read-back refused or
  unanswered, or a module no filter opens for it, ends the module "not
  read back", never the run. `"reads": false` keeps a module out of the
  session's reads, not out of the closing's read-back. Modules take
  turns, one request at a time, each at its own floor.
- **The ceiling.** `closing_settle_ms` keeps its name, offset and range
  and is one ceiling from the leave (0 is 30,000 ms, where it was no
  settle): past it nothing more is waited for (no `10 01`, no clear asked
  again after a silence, an unsent send or a busy refusal), and each
  module still takes its one clear and the read-backs and clears its
  answers call for, within three clears and two clean reads 1 s apart. A
  closing lasts at most the longer of the ceiling and the 16 s floor,
  plus about 3 s for each module. One module that never answers holds
  the wake to the ceiling; the others are cleared and read back after it.
- **The report.** Each module writes one line, `run closing  <rx>  14 FF
  FF FF  <end>`: `clean after N clears`, `no codes read back, clear
  refused XX`, `codes left: U0121-87 ...`, `never answered`, `cleared,
  not read back` or `refused XX, not read back`; a part-written module
  and one no filter opens for its clear keep their skip lines. The run's
  end words add "the closing: codes left on <rx>, ...; never answered:
  <rx>, ...; not read back: <rx>, ..." for the modules so ended; the
  run's end is unchanged. The app's end note and `havne-cli`'s `dump`
  line carry the words, and `havne-cli` writes them to standard error
  after a kept copy or a whole write.
- **Unchanged.** From the leave to the closing's end nothing else goes to
  any module (`closing_quiet`); the closing sends no `10 03`, `22`,
  `11 01` or `3E`; every end runs it; the confirmation and its lines stay
  (`10 01` and `19 02` write nothing).

  | Change | ABI | Notes |
  |---|---|---|
  | `closing_settle_ms` | Meaning | One ceiling on the closing's waits, no longer a fixed wait; 0 is 30,000 ms |

**Note (2026-11-30): a functional `14` is each module's clear.**
A clear sent to a module still held in its session does nothing (the note
above), and a functional `14 FF FF FF` reaches every module at once, with
no wake and no read-back. A `14` therefore goes physical only:

- **The step.** A closing step `{"request": "14 FF FF FF", "functional":
  true}` runs as the modules clear: each module woken, cleared physically
  and read back, with that note's lines and end words. It meets a
  functional clear's gates first: the run's module held, any module
  part-written, or a step before it unsent skips it whole, with its skip
  line. Beside a modules step it adds nothing: each module is cleared
  once.
- **Its confirmation** is `ECUIO_CONFIRM_CLEAR_MODULES`, not
  `_CLEAR_EVERY`, so an ELM327 run takes it and a part-written module
  refuses no start (the run skips the step). A functional `04` keeps
  `ECUIO_CONFIRM_CLEAR_EVERY` and its refusals.
- **Its readback.** `ecuio_plugin_operation_closing` gives such a step
  `ECUIO_OPERATION_CLOSING_FUNCTIONAL` and `_MODULES` both; `plugins
  check` prints `"functional":true,"modules":true`.

  | Change | ABI | Notes |
  |---|---|---|
  | A functional `14 FF FF FF` closing step | Meaning | Each module's physical clear and read-back; its confirmation is `ECUIO_CONFIRM_CLEAR_MODULES` and its flags add `ECUIO_OPERATION_CLOSING_MODULES` |

**Note (2026-11-30): the closing paced by answers.**
A dump on the test car ended with codes left on one module and four
modules that never answered the closing, and modules logged their codes
again after it. A commercial datalogger's read close of the same car,
seen in a passive capture, ends clean: after the routine it asks the
read module `10 01` every 0.5 s until `50 01` (the module was silent
about 6.6 s), sends the functional `04`, waits about 2 s, then clears
one module at a time, each `14` only after the previous module's `54`,
a `7F 14 78` waited out. So:

- **The run's own module is polled back** with `10 01` every 0.5 s until
  it answers, whatever its leave: an answered `10 01` leave no longer
  counts as its wake, since a routine can restart the module after it.
  The modules beside it are woken as before.
- **A floor of 2 s after a functional `04`** before the first `14`, so
  the modules' traffic resumes before their codes are cleared.
- **The clears first, one module at a time.** Each module's `14` goes
  only once the module before it ended its clear: answered, refused, its
  `78` waited out, or unanswered. A busy refusal, a silence or an unsent
  send is asked again 0.5 s later before the next module's; at most three
  clears and three unsent sends. A module not yet begun waits its own
  floor (a silent module's 16 s) without holding the others. Past the
  ceiling a busy module is still asked again (it answers); a silent or
  unsent one is not.
- **Then the read-backs, in module order.** Once every module's first
  clear has ended (a silent module's late clear too), each module is read
  back in turn, twice at least 1 s apart; a code back is cleared again and
  read before the next module. With no read-back between the clears,
  16 modules' clears take a few seconds and fit the ceiling after a 6.6 s
  wake and the 2 s floor.
- **The order.** A plan lists a functional `04` before each module's
  clear; the manifest refuses it after (the floor follows the `04`).
- **The hold after the closing** (`closing_hold_ms`, 0 to 60,000, 0 by
  default, a programming plan with a closing only): the run's module is
  asked `10 01` every 0.5 s for that long after the closing's last step,
  before the session's reads go on, so no poll restarts on a module still
  settling. It is outside the ceiling, ends at a cancel or after an
  unsent closing step, and writes one line, `run closing  <rx>  10 01
  held N ms, A of B answered`.
- **Unchanged.** `closing_settle_ms` is still the one ceiling from the
  leave (0 is 30,000 ms); the wake, the floor and the clears sit inside
  it. The 16 s floor, the part-written and unsent gates and the closing's
  lines stay. A modules clear takes the wake, the 2 s floor, the clears
  one after another, then about 1 s of read-backs for each module.
- **Proposed, not built:** a physical `04` before a module's `14`, gated
  on its `44`, as the capture shows for the transmission module alone.

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_plugin_operation_timing_t`'s `closing_hold_ms` | Additive | One of its reserved words, at 32; the size stays 48 |
  | The closing's order | Meaning | The run's own module polled back before any clear, 2 s after a functional `04`, every module's clear in turn, then the read-backs |
  | A functional `04` after a modules clear | Meaning | A manifest listing it is refused at the load |

**Note (2026-12-01): the modules beside the run's are left to S3, and read before the clear.**
Two dumps on a vehicle ended with chassis codes that no clear in the
closing took (an ABS code still failing 38 s after its clear) and an
engine code that took an engine-running clear. Both closings asked every
module beside the run's a physical `10 01` within half a second of the
routine, while the run's module restarted out of its bootloader for about
6.6 s: the chassis was back in its default session, monitoring a silent
powertrain. A passive capture of a commercial datalogger's close of the
same vehicle asks those modules nothing: they leave the burst's session
by S3, after the run's module is back. So:

- **The modules beside the run's go passive.** A module a burst's `10 82`
  may hold gets no `10 01`; it returns by S3 after the last functional
  `3E 80` (`kClosingS3FloorUs`, 16 s, that vehicle's).
- **The run's module is polled to the floor.** Its `10 01` goes every
  0.5 s until it answers and the floor has passed, so a restart after an
  early `50 01` is seen; the ceiling (`closing_settle_ms`) ends the poll,
  and a cancel ends it once the module has answered.
- **A run's module that never came back stops the closing.** If its last
  `10 01` is unanswered at the ceiling, no read and no clear goes to any
  module: one line, `run closing  <rx>  10 01  never came back: nothing
  read or cleared: <rx> ...`, names the modules left as they were, and
  the run's end words say "the closing: <rx> never came back, so no module
  was read or cleared: turn the ignition off and on, then clear the
  codes".
- **No clear before the floor.** With a burst in the plan the first clear
  step (a functional `04` or a `14`) waits for the later of the run's
  module's answer and the floor, a cancel included; each `14` then goes
  after the previous module's `54`, as before.
- **Read before the clear.** Once the wake ends, every module the closing
  clears (every module for a modules step or a functional clear, else the
  run's own) is asked `19 02 AF` once, in module order, before any clear;
  each writes `run closing  <rx>  19 02 AF  before the clear:
  <codes>|no codes|refused XX|unanswered|unsent|not opened|skipped`. An
  unsent read goes again 0.5 s later, three at most. A cancel, a ceiling
  that passes during the reads, or 10 s of reads (`kClosingLookBudgetUs`)
  skips the rest, never the clears; a ceiling already past when the reads
  begin (one under the 16 s floor) doesn't. A car run thus says which
  codes were there before the closing touched them. Nothing is judged on
  it.
- **SocketCAN** writes the run's lines to standard error (`socketcan: run
  closing ...`), as it does the probe's: it keeps no session log.
- **The transport's run lines** hold `2 * ECUIO_MAX_CHANNELS + 8`, room
  for the read and the clear of every module.
- **The bench** (`tests/session_operation_support.h`) holds each module
  beside in the burst's session until its S3 (16 s) or a `10 01`;
  `restart_ms` keeps the run's module silent from the leave, and
  `beside_live_in_silence` is the fault: a module back in default while
  the run's module is silent. The old order (a `10 01` beside at once)
  trips it; the passive close doesn't, unless the restart outlasts the
  S3, which no tester request can prevent.
- **Not proven by the sim:** that the codes go. Only real modules show
  it; the next vehicle run's `19 02`s before the clear say whether a code
  predates the closing.

  | Change | ABI | Notes |
  |---|---|---|
  | The closing's order | Meaning | No `10 01` beside the run's module; the run's module polled to the 16 s floor; no clear before it with a burst; a `19 02 AF` to every closing module before any clear; nothing read or cleared when the run's module never came back |
  | `ecuio_run_lines::kMost` | Internal | `2 * ECUIO_MAX_CHANNELS + 8` |

**Note (2026-12-03): the codes a run caused.**
Every dump and flash reads each module's codes (`19 02 AF`) before its
first request and again after its closing. A code new afterwards was the
run's, and two decisions settle what happens to it:

- **A whole clear, after the codes are recorded.** A module with a new
  code gets `14 FF FF FF`, the clear this appendix already allows, then a
  read back; never a `14` naming the code. Before the clear every code the
  module reported goes into the run's code list
  (`ecuio_session_get_operation_code`) with its status byte, the earlier
  ones as `ECUIO_OPERATION_CODE_STORED`; a module whose codes don't all
  fit is not cleared. The list, not the run's text lines, is the record:
  havne-cli writes each entry as a `caused` line, the app logs each at the
  run's end and Python's `Operation.codes()` returns them. A recording takes
  a second `envelope` line at the run's end once the codes set any of its
  checks, since the first is written before they are known; a reader
  takes the last one before the run's end line. A module the plan's
  closing cleared is not cleared again; a module whose clear is refused
  or never goes out keeps its code, reported as left. `04` is not used
  here. The clear goes in the pass of the read it follows; when anything
  delays it (another module's request, a busy answer, a later pass) the
  module is read again first, and a read that changed leaves it
  uncleared. What the clear and the read after it leave each code is one
  table, `kCodesVerdicts` in `request_operation_codes.h` (below).
  A caused-codes read's `59 02` reply whose records
  don't end on a 4-byte boundary is no read (the plan's own closing read
  takes it); ISO-TP gives the whole length, so
  one cut at a boundary can't be told from a shorter reply. Every record
  a caused-codes read returns is kept whatever its status, and only one
  whose status matches the default mask counts as caused, so `14 FF FF
  FF` erases nothing unrecorded.
- **A consent of its own.** `ECUIO_OPERATION_MAY_CLEAR_CAUSED` alone
  allows that clear; `ECUIO_OPERATION_MAY_CLEAR` stays the plan's closing
  clear and implies nothing more. Without it a new code is reported with
  no consent to clear. The app's run question, havne-cli's `--clear-caused`
  and Python's `clear_caused` set it; its confirmation line is
  `ECUIO_CONSENT_LINE_CLEAR_CAUSED` under `ECUIO_CONFIRM_CLEAR_CAUSED`.
- **What a run keeps.** 16 codes a read and 64 caused codes a run. A
  module is cleared only when every code it reported was recorded: a read
  past 16 reports its module as not judged and its new codes as left, and
  codes past 64 are counted in the end's words, set the caused and left
  checks and leave their module uncleared; a silence or a not-judged
  entry past 64 sets the unread check.
- **One table judges a cleared module.** A row is how the module's clear
  ended: none (a delayed clear's read again, before any clear went),
  whole (`54`), busy (`7F 14 21` or `22`), unanswered, unsent (the write
  not confirmed on the bus), refused (any other `7F 14`), withdrawn (taken
  back before the bus). Busy, unanswered and unsent may have reached the
  module, and a later refused or withdrawn clear keeps that row. A column
  is the read after it against the read before the clear: unchanged
  (the same codes in any order), changed, over (more than 16 codes) or
  unread (no whole code list after its asks). Between tries an unchanged
  read sends the clear again; any other read, and the read after the
  last try, is judged by the table. A clear that never went out between
  its read and its last try is judged unread, with a line saying so.

  | Clear | Unchanged | Changed | Over | Unread |
  |---|---|---|---|---|
  | none | left | left | left | left |
  | whole | left | seen | hidden | unknown |
  | busy | left | unknown | unknown | unknown |
  | unanswered | left | unknown | unknown | unknown |
  | unsent | left | unknown | unknown | unknown |
  | refused | left | left | left | left |
  | withdrawn | left | left | left | left |

  | Verdict | A caused code | An earlier code |
  |---|---|---|
  | left | `LEFT`, no flag | `STORED`, no flag |
  | seen | read back: `LEFT`, no flag; gone: `CLEARED` with `MODULE_CLEARED` | read back: no flag; gone: `MODULE_CLEARED` |
  | hidden | among the 16 read: `LEFT`, no flag; else `LEFT` with `CLEAR_UNKNOWN` | among the 16 read: no flag; else `CLEAR_UNKNOWN` |
  | unknown | `LEFT` with `CLEAR_UNKNOWN` | `STORED` with `CLEAR_UNKNOWN` |

  | Change | ABI | Notes |
  |---|---|---|
  | `ECUIO_OPERATION_MAY_CLEAR_CAUSED` | Additive | 0x80, a new request flag |
  | `ECUIO_OPERATION_CHECK_CODES_CAUSED`, `_LEFT`, `_UNREAD`, `ECUIO_OPERATION_CODE_*` (`_STORED` among them), `ecuio_operation_code_t`, `ecuio_session_get_operation_code`, the state's `codes` | Additive | New names; `codes` takes the state's `reserved0` byte, and `ecuio_operation_code_t` is 32 bytes with each code's `status`; `ECUIO_OPERATION_CODE_CLEAR_UNKNOWN` is 0x2 |
  | `ECUIO_CONFIRM_CLEAR_CAUSED`, `ECUIO_CONSENT_LINE_CLEAR_CAUSED` | Additive | A confirmation line in no set; `ECUIO_CONSENT_TEXT_VERSION` stays 2 |

**Note (2026-12-03): a routine can be the leave, and back means gone, then back.**
A third dump on the test car, closed as the notes above say, left two
engine codes no clear took and chassis codes that returned after their
clears; every one was already stored at the read before the clear. Its
capture corrects the 2026-12-01 note's premise: the run's module never
restarted. In a commercial datalogger's read close of the same car the
module answers `10 01` for 2.1 s after the closing routine's answer, is
then silent for 7.1 s, and no code is left. In ours it answered 32 of 33
polls over 16 s: `50 01` 2 ms after the leave, the next poll dropped,
then every poll from 0.6 s on. Its `50 01` reads the same before and
after a restart, so an answer showed nothing. Two differences on the
wire can explain it, and a capture at the diagnostic connector, which
carries no broadcast frames, cannot tell them apart:

- **The leave came at once, twice.** The `10 01` leave went 7 to 11 ms
  after the routine's answer (the datalogger's first: 84 ms) and the
  wake's first poll 8 to 13 ms after that. The module left its
  bootloader the short way, and the restart the routine asks for never
  came. A run that ended with the leave alone, no routine sent, left the
  same codes.
- **The keep-alive ran to the routine.** The functional `3E 80` went
  until 1 ms before the routine (the datalogger's last: 6.3 s before, at
  the transfer's end), so every module beside was still held in the
  burst's session when the run's module came back. This dump, the first
  to ask the modules beside nothing, alone added an immobilizer code and
  two more chassis codes.

So:

- **A routine can be the leave.** `"leave": "routine"`
  (`ECUIO_OPERATION_LEAVE_ROUTINE`, 3) is for a programming plan whose
  closing has exactly one routine and no flash. The routine's positive
  answer is the leave: nothing more goes to the module then, no `10 01`
  and no poll at once. A routine refused, unanswered or unsent is followed by
  the `10 01` leave, and the first answer then wakes it, as after a
  `default` leave. The `default` and `reset` leaves still follow a
  routine at once. A kernel read that lists identifiers is refused the
  routine leave: they are read again right after the leave, which is
  when the module restarts.
- **Back means gone, then back.** After a routine leave the run's module
  is asked `10 01` every 0.5 s, first 0.5 s after the routine's answer,
  and is back only at an answer that follows two unanswered polls in a
  row (an unsent poll ends the row, as an answer does): one lost poll is
  no restart, and the third dump's module dropped
  exactly one. One that never drops out by the ceiling didn't restart:
  its line is `run closing  <rx>  10 01  answered <n> of <m> polls: it
  didn't restart` (`<m>` the polls that went out, an unsent one not
  counted), the end words say "the closing: <rx> didn't restart:
  turn the ignition off and on" (short, so the modules named after it
  fit the view's 160 bytes), and the run carries `ECUIO_OPERATION_CHECK_NOT_RESTARTED`.
  The read before the clear and the clears still go: the module is up,
  and the read says what the run left. Core judges by the polls alone,
  with no clock; the capture's pass list also asks where the silence
  begins. The wait is the routine leave's own, with or
  without a clear in the closing, and the run's hold stands through it.
  A cancel stops the run's work and sends the routine and the leave at
  once, then waits for the restart as a whole run does, to the same
  ceiling: the wait ends on the module's answer after it dropped out,
  not on a timer, and a module that never drops out by the ceiling
  didn't restart, canceled or not (owner's decision, 2026-12-04).
- **No module is held while the run's module restarts.** With a routine
  leave the functional keep-alive ends with the plan's last transfer
  block, before the transfer's exit, and the routine goes no sooner than
  S3 (5 s, ISO 14229's) after the last functional request was written,
  the burst's `10 82` or a keep-alive. The engine's own `3E 00` keeps
  the run's module in its session through the wait; on the test car the
  exit's pending answers cover it. Only a whole run waits: a cancel, or
  any end but a complete one, sends the routine at once. With a routine
  leave the 16 s floor counts from that last functional request too, as
  the first 2026-11-30 note says, not from the leave; a routine refused
  or unanswered, whose `10 01` leave goes instead, counts it from that
  leave, as a default leave does.
- **The modules beside return at the restart.** On the test car the
  engine module sets codes when its application runs more than about
  2.5 s while the modules beside stay silent, and those leave the
  burst's session only 16 s after the last functional request. The
  commercial datalogger's timing makes that expiry fall on the restart;
  ours takes the restart itself as the event. After a routine leave,
  once the run's module is back (its answer after the polls it
  left unanswered), each module beside is asked one physical `10 01`
  at once, in module order, ahead of the next poll; one line says it: `run closing  <rx>  10 01  restarted: <n> of
  <m> modules beside answered in <ms> ms` (`<m>` those whose `10 01` was
  sent, not one left unopened or unsent). Nothing goes to them before
  that answer, so none is back in default while the run's module is
  silent (the 2026-12-01 fault). Physical, as the second dump's
  `10 01`s to each module beside were answered on the wire; a functional
  `10 01` is unproven there. No clock decides it: a module that never
  drops out or the ceiling sends none, and the modules beside leave by
  S3 as before. A cancel returns them at the restart too, never
  before (owner's decision, 2026-12-04): the engine module sets codes
  when the modules beside stay silent more than about 2.5 s after its
  restart, so a cancel must still return them, but one returned while
  it is silent is the 2026-12-01 note's fault (the modules beside back
  in default, monitoring a silent powertrain, ended two dumps with
  chassis and engine codes no clear took). A default or reset leave has
  no restart to wait for, so its modules beside, whole run or canceled,
  leave by S3. The open modules go first; each
  closed one goes as its visit opens, and a visit never holds back the
  run's module's polls; the run doesn't end while a return is owed. Only a run whose burst's `10 82` went out sends
  them: with no burst, no session of theirs is the run's to end (a
  declared or a conversation's, its unlock included). For the same
  reason a module beside that the engine holds in its own declared or
  conversation session gets none, and the line counts only the modules
  asked.
- **Silent before is not the closing's.** A module that left the read
  before the run unanswered, and that nothing in the closing heard, ends
  `silent before the run`, outside "never answered", the end words and
  the run's checks. One the read before the clear hears is still "never
  answered" when its clear is.
- **Unchanged.** The modules beside stay passive until the restart; the read before the
  clear, the functional `04`, its 2 s floor, one `14` at a time, the
  read-backs, the hold, and the stop when the run's module never came
  back.
- **The bench** gives the run's module the restart seen on the wire:
  after the routine's answer it answers on, drops out, and returns. Its
  faults: a module that never restarts; one that restarts the short way
  at a `10 01` soon after the routine's answer; a module beside that
  stores a code when the run's module returns while the burst's session
  still holds it; and a module beside still held 2.5 s after the run's
  module returns. The close as it was trips each.
- **Not proven by the sim:** that the module restarts and no code is
  set. The next dump's capture passes when the last functional `3E 80`
  is at least 5 s before the routine; one `10 01` goes every 0.5 s, none
  within 0.5 s of the routine's answer; the run's module leaves polls
  unanswered from about 2 s after the routine, then answers; every
  module beside answers a `10 01` within 2.5 s of that answer; the read
  after the run shows no code on any module heard before it; and no
  engine was started. If the module still answers throughout, the end
  says so, and the next step is no `10 01` until S3 after the routine.

  | Change | ABI | Notes |
  |---|---|---|
  | `ECUIO_OPERATION_LEAVE_ROUTINE` (3), `"leave": "routine"` | Additive | `plugin.h`; refused on a flash, an extended plan, a closing with no routine or more than one, and a kernel read with identifiers |
  | `ECUIO_OPERATION_CHECK_NOT_RESTARTED` | Additive | `operation.h`, the next free check bit |
  | The functional keep-alive with a routine leave | Meaning | Ends with the last transfer block; the routine waits S3 after the last functional request |
  | The 16 s floor's start with a routine leave | Meaning | The last functional request, where it was the leave |
  | The modules beside at the restart | Meaning | One physical `10 01` each at the run's module's answer after a routine leave's restart |
  | `never answered` in the closing | Meaning | Not said of a module silent before the run; its line is `silent before the run` |

### Appendix: a dump reads once (2026-11-30)

The second reading doubled the module's exposure to a long transfer and
caught only what the transport already catches: a frame lost or cut. An
error that repeats (a wrong address, another region) reads the same
twice and passes it. A commercial datalogger, measured on the same car
and adapter, reads once, at the same block length and the same pace per
block (154 ms against Havne's 151 ms).

- **One reading for each range.** The second reading and its compare go.
  A copy still exists under its name only after three checks: every
  block held to its request, the whole file read back and held to the
  checksums of what was written, and the module's identification DIDs
  read before the reading and after it. There is still no third reading
  and no resume; a re-read against the module is a later, explicit
  verify.
- **Every block is held to its request.** A `76`'s counter is the `36`'s
  (from 01, wrapping FF to 00), its data exactly the block the `75`
  named (that length less the service and the counter; the last block
  the range's remainder), a `63` exactly the chunk asked, the range's
  total the plan's, and the `37` answered `77`. The block length is the
  `75`'s, never a fixed one. The first miss ends the dump with nothing
  kept, `BAD_REPLY`, and the words name the block's offset in its range,
  the step and the check ("the block at offset 1024 of "high" came back
  with counter 3, not 2").
- **The functional keep-alive waits for a block's reply.** A `3E 80` due
  while the run's request is out waits for its answer, a quarter of its
  period at most, then goes ahead of the next request. On the test car
  its gaps reached 4.1 s (31 over 2 s in one dump) while blocks streamed
  in back to back, and the modules a burst holds keep their sessions by
  it alone. Its period
  stays its own (each one due a period after the last was due), and a
  pending reply's wait still takes it.
- **What a run shows.** `bytes_total` is the image's size and
  `bytes_done` counts each byte once; `pass` is 1 while a range is read.
  `ECUIO_OPERATION_PHASE_COMPARING` and `ECUIO_OPERATION_END_DIFFER` stay
  defined and are never given. A copy's record says `"passes": 1`; a
  copy read twice (`"passes": 2`) still reads.

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_operation_state_t`'s `bytes_total`, `bytes_done`, `pass` | Meaning | The image once, not twice; `pass` is 1 or 0 |
  | `ECUIO_OPERATION_PHASE_COMPARING`, `ECUIO_OPERATION_END_DIFFER`, `differ_offset` | Meaning | Never given; the values stay |
  | A copy's `"passes"` | Format | 1 written; 1 or 2 read |

### Appendix: a module's begin before its first request (2026-11-30)

Each worker sent its first request before its first pass stepped the
bound modules, so a gated DID went out in the default session ahead of
the begin's `10 03`. A module that serves the DID only in the extended
session refuses it `7F 22 31`, and with the probe on that refusal drops
the row for good: only a `33` rejoins, and only after an unlock.

- **Each bound module is begun before the worker's loop**, beside the
  undoing of a built-in session step on its channel. A begin answering
  3 puts the channel's `10 03` ahead of every row; one answering 0
  leaves the rows to the default session, as the module chose.
- **No row waits on a timer.** The entry's answer releases the rows, as
  it does for the URI's session; a refused entry reads on in default, as
  ADR-0060 says.
- **A `31` is asked again once.** A module that left its session
  unnoticed (S3 run out on its side, a reset), or whose first `10 03`
  went unanswered, refuses a session-gated DID `31`, where a `7E` or
  `7F` would have said the session. So on a conversation's channel a
  row that has answered before and is refused `31` in its session, or
  any row refused `31` after an unanswered entry, sends the `10 03`
  again and the row after it; only a second `31` drops the row. A row
  that never answered in the session may simply lack the DID, and
  entering again would lock a level opened meanwhile, so its `31` drops
  it as before. The row asks so once until it answers, so it never
  loops, and no such entry counts toward ADR-0060's abandon.

### Appendix: a merged set carries its plugin's conversation (2026-11-30)

A whole-car read is a read together (ADR-0065 step 7) with session-gated
DIDs behind an unlock. Core kept a plugin's conversation part only under
the sets `ecuio_plugin_register` registers, so a merged set registered
under its own name had none: its session bound no module's code and an
unlock had nothing to ask through.

- **`ecuio_plugin_register_merged(plugin, merged, name)`** registers a
  merged set as `ecuio_profile_register` does and keeps the plugin's part
  under its set, the part the plugin's own variants share. Refused with
  INVALID_ARGUMENT: a file that isn't a merged set (a plugin's own variant
  registers through `ecuio_plugin_register`), and a merged set that holds
  none of the plugin's variants (a part naming its id, version and
  variant, and its fingerprint when the part carries one). Refused with
  IN_USE: a set that carries another plugin's part already, so one set
  never changes whose code it runs. Binding is unchanged: a module
  channel binds when the part names an ECU by both of its IDs.
- **One lock.** The name is judged first; the part is kept and the name
  registered under the registry's lock, and an unregister judges whether
  another name still holds the set under that lock too, so a register
  racing an unregister never leaves a name without its part.
- **The part is forgotten** when no name holds the set any longer (an
  unregister, or a name registered again to another set) and when the
  merged file is freed, besides the plugin's free. A session holds its
  own copy from create, and the merged set's part outlives the plugin's
  free.
- **`havne-cli stream --together ... --plugin <pkg> --unlock <ecu>:<level>`**
  registers the merge through it with the `--plugin` whose code talks to
  that ECU, and that plugin's consent is judged as for `--plugin` alone,
  before any connection. Two such plugins are usage naming both packages,
  and so is a `--together` list that names none of that plugin's
  variants (`obd2` alone among them).

  | Change | ABI | Notes |
  |---|---|---|
  | `ecuio_plugin_register_merged` | Additive | A new name |
  | `ecuio_profile_register`, `ecuio_profile_unregister`, `ecuio_signal_file_free` | Meaning | Each forgets a conversation part kept under a set no name holds any longer |

### Appendix: a copy checked by havne-cli (2026-12-01)

Gate 1 compares clean car dumps with a reference copy, and the laptop
runs the CLI, so `havne-cli` checks a sealed copy as the app's Backups
and Python do, through the public dump calls alone.

- **`havne-cli dumps verify <file> [<file>...]`** opens each file
  (`ecuio_dump_open`), reads its info and ranges, and verifies it
  (`ecuio_dump_verify`, Ctrl+C asked between pieces). One `copy` line a
  file: `path`, `ok`, `words` (core's, null when it verifies), `name`
  (the name core gives it, also for a sound file under another name),
  `sha256` (that name's whole-file hash), and for a file that opens
  `rx`, `tx`, `utc`, `bytes`, `image_sha256`, `ranges` (`name`,
  `address`, `bytes`), `plugin` and `operation`.
- **Two or more files** add a `compare` line: `files`, `verified`,
  `distinct` (the different files among the verified copies, by the
  whole file's SHA-256), `contents` (the different contents among them)
  and `identical`, true only when every copy verifies and all hold one
  image SHA-256 read from the same module (`rx`, `tx`) and addresses;
  the plugin and its plan may differ. Two copies of one read differ in
  their record (the time, the battery), so the whole file's hash can't
  judge them; the image's can. A file given twice, or a byte copy of
  one, is one read: `distinct` counts it once and a stderr line says
  so, since gate 1 needs reads made apart.
- **Exit 0** when every copy verifies, whether or not they are
  identical; 3 when any doesn't, with a stderr line naming it. No ABI
  change: everything it shows is in `ecuio_dump_info_t` and
  `ecuio_dump_range_t`.

Note of 2026-12-01: the cases this record names were folded into fewer
cases, each old case a block of the new one under its own trace:
`WamrBuildTest.AStartFunctionRunsAtInstantiateBeforeAnyLimitIsSet` is
part of `WamrBuildTest.TheLimitCountsEveryInstruction`;
`WamrBuildTest.AModulesMemoryComesFromTheAllocatorAsGiven` is part of
`WamrBuildTest.TheLimitCountsEveryInstruction`;
`SandboxTest.NothingAModuleDoesPrints` is part of
`SandboxTest.AnExportedMallocAndFreeAreNeverRun`;
`SandboxTest.AnInstructionTheBudgetCantCountIsRefused` is part of
`SandboxTest.ABranchToABlockAlreadyFoundCostsNothing`.

Note of 2026-12-04: facts of the operation engine that no other part of
this record states:

- A run's stage (idle, armed, running, ended) says who owns it: the start
  writes it while idle or ended, the worker from armed to ended, and only
  the cancel flag crosses. The next start or the close joins the dump's
  sink, never the worker.
- The worker never waits, allocates or touches a file for a dump: bytes go
  to the sink's ring and the writer thread writes and seals. The seal's
  steps are shared (`dump_handle.h`), so no case on a working disk tells a
  flush made from one left out; the `kSink*` seams are the proof.
- Every end but SAVED leaves the folder empty, and the close joins the
  writer before it tells the end, so SAVED means the folder holds the copy.
  Nothing replaces an existing copy. The record's calibration ids and the
  ECU's and adapter's names stay unfilled rather than guessed.
- The stop for low supply before the first erase is unpinned: the bench's
  battery reads come on a timer the short pre-erase window does not reach.
- `ecuio_session_operation_cancel_clean` acts only while the run's gate is
  open and is refused IN_USE once the first floor-moving request was
  offered; one compare-exchange settles a race with the first erase.
- A file that cannot be held to the module's ids is written on any link
  with `ECUIO_OPERATION_CHECK_IDENT_UNCHECKED`.
- After a `10 82` went on the wire the closing holds quiet to the S3 floor
  (`closing_burst_held`), counted from the stamped leave, never from an
  unset one. A module beside the run's gets its `10 01` only once the
  run's module answers again (`closing_return`), so none is back in
  default while the run's module is silent. A run that ends with its key
  word out lets the hold go (`drop_word`).

### Appendix: a flash journal is its module's (2026-12-03)

A journal is kept for a module's reply ID in the backups folder
(`<reply ID>.havnejournal`, format 1). It records the file being flashed
and how far the write got, and it keeps the module's last whole flash
through every later start. It is bound to no car.

- **The file being flashed** is named by what it is: the plan's images
  by each one's SHA-256, a copy by its name in the folder, a raw file by
  its SHA-256 and, in a `"path"` member, the path it was named by. A
  flash on the person's own restore file records that file's path the
  same way. The path stays in the journal: no report, word or log line
  carries it.
- **After a failed flash the module stays held** in that session and in
  every later one that names the folder, and the person is never held to
  the file that failed, since it may be the reason. A recovery takes:
  - the journal's own file again, over the sectors the journal names
    (those not yet written where the plan is overwrite-safe). The report's
    `ECUIO_RECOVERY_FILE_AT_HAND` is set only as a session starts: the
    plan's images are at hand while the plugin is the journal's, and a
    copy in the folder while its size and last write match the ones the
    journal's `"file"` member took before the flash read it, so a start
    reads no image. A raw file is never looked up at a start: its path
    may name another host by any form (a share, a mapped drive, a network
    mount, a link to one), none of which a check can tell without asking
    that host, so a journal can't make a connect reach another host; it
    is read when a recovery asks. A report made during a session never
    sets it. The
    recovery itself reads and hashes the file; a restore with RECOVER,
    RAW_IMAGE and an empty image takes the raw file at the journaled path,
    and is refused when the file is gone or its SHA-256 changed. Another
    file holding the same images (a copy of a raw file's bytes) goes over
    the same sectors, and the journal names it from then on;
  - the copy or the own restore file the flash pinned, over every sector
    the journal names;
  - any other flashable file: the plan's images where the journal is a
    restore's, another copy from the folder (an earlier version, a dump),
    or a raw file the person picks. It is written over every sector of
    the plan, because the journal's sector list fits only the image it
    was chosen for, and the journal names the new file from then on.

  Until its first erase goes out, a recovery leaves the journal as it
  found it with the attempt counted: one that ends before then (an
  unlock refused, a cancel or a close) still names the file that failed
  and how far it got, and its report says what a connect's would,
  `ECUIO_RECOVERY_FILE_AT_HAND` aside. Once an erase has gone out, the
  recovery's own journal stays whether the erase was answered, refused
  or not answered, since a module may erase and still refuse; the run's
  end and the close decide this by one rule.
- **What guards the file picked:** the plugin and the plan are the
  journal's; a raw file holds the plan's ranges exactly; a copy is this
  module's and this plugin's, verifies, and is refused when a hardware id
  in its record differs from the one the journal read from the module. A
  file that can't be held to those ids (a raw file, a copy that shares
  none) is written on any bus, a car's included, with
  `ECUIO_OPERATION_CHECK_IDENT_UNCHECKED` set: the recovery's
  confirmation is the person's. The run itself still holds the
  bootloader's hardware ids to the journal's before it writes.
- **A held module is asked nothing**, its VIN included: after a failed
  flash it answers as a bootloader only.
- **The last whole flash** lives in the journal itself: a `done`
  journal's `ended`, and in every journal written after it a `"flashed"`
  member that carries the second on. It never moves back: a `done`
  journal's second counts only when it is later than the one carried. A
  start refuses a copy read before it. A journal that carries one is never removed: a start that fails
  before its floor, a refused attempt mark and a close before the floor
  leave it `ready`. A journal with none is removed there, as nothing
  began.
- **One claim a module:** `<reply ID>.havnejournal.lock` is taken before
  the journal is read, and the judgment and the first write happen under
  it, the journal's raw file opened by its path included, so no journal another process wrote in between is written over. A
  new flash's `ready` never goes over a journal the claim found
  unfinished or unreadable, and only the writer that wrote a journal
  under its claim removes it. The writer's thread starts before its
  first write, so a start that can't have one leaves the journal as it
  was. A start that fails after the claim lets it go, out of memory
  included, and leaves the journal as a refusal would.
- **The optional copy and the own-restore confirmation** are as before:
  a flash with no copy needs `ECUIO_OPERATION_OWN_RESTORE` and waits for
  no dump.

Dated note, 2026-12-03: a journal bound to the car (a number made from
its VIN in the file's name, a hold judged again once the VIN was read)
was built first and dropped before it merged. One backups folder serves
every car, so a journal can hold the module at the same reply ID in
another car; the person recovers it or moves the journal out of the
folder. The flash file usually is the restore, or enough of one, so the
weight went to recording that file and to recovering with any file.

Dated note, 2026-12-05: a first flash whose erase went out and was
refused is no longer a clean abort. Once the adapter has taken an erase
the module may have erased and still refused, so the flash ends
RECOVERY_NEEDED, the module is held and sent no leave, and the journal
stays writing for a recovery, as a recovery's own journal already did.
The run's end, its report and the close judge this by one rule: the
floor, or an erase gone out. An erase the adapter never took (a link
lost) still ends with nothing written and its journal `ready`.

Dated note, 2026-12-05: a flash and a restore write every sector of the
plan, and the copy is only the restore the module can go back to. The
delta path (writing the sectors that differ from a copy) is cut: it
needed the copy to equal what the module holds now, which no check in
Havne could know after a dealer update, another tool or another device.
With it go the last-flash time (`"flashed"` in the journal) and the
journal that was never removed for it, the software-id "current" check
of section 4.5 (never built; the hardware ids still judge a copy and a
recovery), and `current_utf8` of `ecuio_session_operation_restore`,
which stays in the call and is refused `ECUIO_ERR_NOT_IMPLEMENTED` when
given. A flash that may become a delta again does so as an opt-in with a
read-back check.

The journal names its car and module: the VIN the session read and, when
the module answers `22 F18C` with a value other than all zero bytes, that
serial (a serial with a zero prefix is real). A flash that cannot name
the VIN is refused before it writes, with words: `ECUIO_ERR_TOO_SOON`
while the identification still reads it, so the app and `havne-cli` wait
as they do for an unlock's identity, and `ECUIO_ERR_NOT_IMPLEMENTED` for
a car that answers none. A journal of another VIN
or serial is judged when the session's identification settles, and holds
nothing: the module is asked, cleared and flashed as usual. A recovery
refuses it in words, and refuses a journal it can't yet match to the car
(`ECUIO_ERR_TOO_SOON`).
A journal that names no car (written before this) holds as it did. This
replaces the 2026-12-03 note's choice that a journal is bound to no car;
its file stays one a module, so another car's unfinished flash at the
same reply ID in the same folder refuses a new flash there until it is
recovered or moved. A recovery that ends before its floor sends the
module no leave.

Dated note, 2026-12-05 (later): a flash takes no copy. With every sector
written there is nothing to compare a copy against, so `copy_utf8` of
`ecuio_session_operation_start_from` names only the person's own restore
file (with `ECUIO_OPERATION_OWN_RESTORE` and `ECUIO_OPERATION_RAW_IMAGE`);
any other name is refused `ECUIO_ERR_NOT_IMPLEMENTED` with words, the
field staying in the call. Section 4.5's restore check is now the
person's word alone: `ECUIO_OPERATION_OWN_RESTORE` is required of every
flash, and the restore it vouches for is a copy they made or a file of
their own; core looks for no copy in `backups/`. The hardware ids a
flash is held to come from the module itself: the run reads the plan's
identifiers before the floor and journals them, and a recovery holds the
bootloader to them. Nothing holds the first flash to an earlier record:
the plan names identifiers, not values, and the session's own
identification reads a fixed set of DIDs as text, so comparing the
module to itself proves nothing the journal's VIN and serial don't
already name. A journal that pins a copy still recovers by it, though no
flash writes one now.

Dated note, 2026-12-05 (held module's identity): a module a flash left
part-written is asked nothing, so where it is the car's VIN source the
identity a recovery is held to never comes from it. A recovery takes the
car's VIN from the session's other modules when one gives it: the same
VIN as the journal's is a checked recovery (the held module's serial,
which it can't answer, is not asked of it), another VIN refuses it in
words. While another module may still give it (its VIN item unasked), the
recovery answers `ECUIO_ERR_TOO_SOON`. With no module left to give it (a
one-module car, or none answers), the recovery goes on only on the
person's confirm (`ECUIO_OPERATION_RECOVER`) and carries
`ECUIO_OPERATION_CHECK_IDENT_UNCHECKED`; a later VIN is still judged
against the journal. The security store's key for the held module's
first unlock is the one the flash's unlock took, from its journal: the
serial it recorded, else its VIN, unless the car's VIN names another car.
A recovery by another copy that holds a VIN is refused while the car's
VIN may still come, and goes on unchecked when it can't.
