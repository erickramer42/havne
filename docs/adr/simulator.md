# Simulator decisions

The simulated ECU: the car `havne-cli sim` answers as on a virtual bus, its pace, memory and gateway.

## ADR-0046: The simulated ECU as a product

**Status:** Accepted.

**Context:** SocketCAN requests (ADR-0040) were tested against ECUs living in test code, so nobody could run
them end to end, or try `obd2`, diagnostics and the inspection line on Linux, with no car.

**Decision:**
- Core holds the simulator behind `ecuio/sim.h` (section 1): `ecuio_sim_create`, `ecuio_sim_create_with`,
  `ecuio_sim_get_stats`, `ecuio_sim_destroy`. Answers are a pure function (`core/src/sim/sim_ecu.h`); the bus
  side (`core/src/sim/sim.cpp`) is Linux only (elsewhere `ECUIO_ERR_NO_TRANSPORT`). `ecuio_sim_stats_t` is 96
  bytes with `pending` at 80; `ecuio_sim_reply_t` (the unbound `ecuio_sim_ask`) 4136, its `reserved` at 28,
  at most `ECUIO_SIM_MAX_REPLIES` 66 replies to a request (the engine ECU and 32 modules, each with a 78).
- Only on a virtual bus (section 2): the interface must be `vcan` and up (`LOAD_FAILED` with the reason). A
  real controller is refused unless the caller passes `ECUIO_SIM_ALLOW_DESK_BUS` (0x1; `havne-cli sim
  --desk-bus`; an undefined bit is `INVALID_ARGUMENT`), an option and not a URI key so a saved URI cannot
  carry the permission. The controller must be up, able to transmit, reporting its mode and error-active
  (`socketcan_judge_sim`); it answers at the rate it is up at, with or without one-shot mode.
- Yield: a frame on a sim reply ID from another node sets `ECUIO_SIM_YIELDED` (0x2) and the sim sends nothing
  more until destroyed (`havne-cli sim` ends `yielded`, exit 1); the option is the guard.
- URI (section 3): `mock://<label>[?values=drive|canned][&vin=][&faults=][&modules=][&profile=]` plus pace
  keys; any other key is `BAD_URI` naming those taken.
  - `values`: `drive` (default) answers Service 01 from the mock's drive cycle (`core/src/transports/mock_drive_cycle.h`,
    stepped every 50 ms, `kTickS`, which the worker interval must match; the bitmaps list exactly the PIDs
    answered); `canned` answers each linear PID with the fakes' reading (`core/src/sim/sim_canned.h`). `vin` is 17
    characters of the VIN alphabet, upper case, answered by `09 02`; a made-up VIN when none is given.
  - `faults=<fault>:<n>[@<reply ID>]`: `silent`, `late` (adds 130 ms), `bad_sequence`, `stalled` as ADR-0041's
    ECU, each every Nth reply (1 to 10000), plus `pending:<n>` (every Nth reply goes as `7F <service> 78` at
    once and whole 300 ms later; `pending_ms` 300 to 30000). Without `@` the period applies to every module,
    with it to that module; each module counts its own replies.
  - `modules=2` (default 1) adds a module on 0x7E1 answering as 0x7E9 with three made-up Service 22 DIDs and
    its own ISO-TP. `profile=<name>` (not with `modules=2`) makes the car answer a registered profile's
    Service 22 DIDs, looked up at create before the platform (unregistered is `UNKNOWN_PROFILE` everywhere):
    a channel on 0x7E0-0x7E8 (or a set with none) is the engine ECU, each other channel a module; only 11-bit
    IDs (else `INVALID_ARGUMENT`); `ecuio_sim_set_value(sim, signal_id, value)` sets a value from any thread.
  - Pace keys, each aimable with `@<reply ID>` (at most 32 aims a key, a later item replacing an earlier):

    | Key | Bound |
    |---|---|
    | `delay=<p50 us>:<p99 us>` | 1 <= p50 <= p99 <= 10 s (10,000,000 us); a draw at most 60 s |
    | `fc=<us>`, `cf=<us>` | each at most 1 s; the first CF waits `fc` after the go, the rest the longer of `cf` and STmin |
    | `seed=<n>` | decimal, default 1 |
    | `busy=ignore\|21` | busy from a request to its reply's last frame; `21` answers `7F <service> 21` at once |
    | `bus=<kbit/s>` | 1 to 1000; 111 bits a frame (8-byte classic, stuffing left out), one frame at a time; unbound: `BAD_URI` |

    Each module's generator is `mt19937_64(splitmix64(seed ^ reply ID))`, so adding a module never moves
    another's draws; one draw a request, before the fault's fate: `llround(exp(ln p50 + z ln(p99/p50) /
    2.3263478740))`, z the AS241 normal quantile of a uniform in (0, 1). Pinned bit for bit (the bench copies it).
    The unbound ask returns the draw as `delay_us`, `fc` and `cf` as `fc_us` and `cf_us` (two `reserved` words).
- Answers (section 4), as the engine ECU 0x7E8 to 0x7DF and 0x7E0, 11-bit: `01` one PID gives its value, a
  bitmap or readiness (`7F 01 12` for one it lacks); two to six PIDs get J1979's packed answer; `02`, `03`,
  `07`, `0A` the mock's diagnostics; `04` clears until the sim ends; `09` answers 00, 02, 0A; `22` is
  `7F 22 31`; anything else `7F <service> 11`. Requests use core's ISO-TP receiver, replies its sender.
- `havne-cli sim <uri> --on <interface> [--seconds N]` (section 5) writes `start`, `sim`, `sim_stats` and
  `end` lines; a failed create is an `error` line, exit 3. The app connects to the sim like any bus.
- The oracle log: `ecuio_sim_set_log(sim, callback, user_data)` gives every whole request an ECU heard (a
  functional one once), every reply when its last frame went (an ask's: when due) with its `ECUIO_SIM_REPLY_*`,
  each `7F <service> 78` and, on a bus, each of the tester's Flow Control frames, as a 32-byte
  `ecuio_sim_log_event_t` (`t_us` since create, `kind`, `id`, `flags`, `length`) and the bytes, on the worker's
  thread (an unbound sim: inside the ask). On a bus `t_us` never goes back, and `ecuio_sim_create_logged` sets
  the log before the first answer (the CLI's way), since a sim on a bus answers from create on; the callback
  runs under the log's lock, so a set from another thread returns once it is out and the callback may end or
  change its own log, but never destroy or ask its sim. A silent reply and one never flowed have no event. `havne-cli sim
  --log <file>` writes each as a JSON line (`request`, `reply`, `flow`; the file emptied first, a lost line exit
  1) and adds `check` where the tester broke a rule the lines show (`cli/sim/sim_log.h`): `stmin-reserved`,
  `flow-status`, `flow-short`, `tester-present-form`, `s3-lapsed` (over 5 s between requests in a session a `50`
  opened, followed for the whole car, so it can miss a lapse and never invents one). The page for other
  projects is [docs/simulator.md](../simulator.md).
- A recording as the ECU (section 7): `replay://<absolute path>[?loop=][&vin=][&faults=][&from=][&to=]`, read
  as `replay://` reads it (`core/src/frames_csv.h`). It keeps the engine ECU's whole positive replies under
  the request each answers; a request gets the last reply at or before the simulated time since create (the
  last after the end, or with `loop=1` the time taken round the span). Packs are assembled from each PID's
  reply; bitmaps are the car's own, else worked out. A request with no recorded reply is refused; a clear
  `04` is always `7F 04 22`.
- Engine ECU memory (`core/src/sim/sim_memory.h`, none under a profile, a recording or `modules=2`: `7F 23 11`):
  64 KiB at `00010000`, the node's VIN at `00018000`; in the extended session once unlocked `23` reads it and
  `35`/`36`/`37` upload it (a `75` names 0x402, 1,024 data bytes; `mem=block:<hex>` up to 0xFFF). DIDs `D220`
  and `D221` give a hardware and a software text unlocked or not. Refusals: outside the session `7F 23 7F`,
  wrong length 13, zero size or outside the region 31, locked 33, reply over one ISO-TP message 14. `mem=`
  faults (`short`, `flip`, `refuse`, `seq`, `relock`, `ident`, `volatile:<hex>`, `block:<hex>`) take periods
  of 1 to 10000.
- A gateway node (`gateway=<request ID>:<reply ID>` in 11-bit hex, or `1` for 6F0:6F8; `behind=`, `route=`,
  `sa=`, `sa_delay=<ms>` 1 to 600000 over the 10 s lockout) judges a request before the module's own handling,
  so a withheld request moves none of the module's counts. `ecuio_sim_get_gateway` holds at most 32 pairs;
  `ecuio_sim_gateway_t` is 144 bytes, `ecuio_sim_gateway_override_t` 24. Every value is made up.

**Why:** Core holds it because `havne-cli` includes only public headers and would otherwise need its own
ISO-TP and mock car. Refused: the kernel's `can-isotp` as the ECU (cannot break a frame); any SocketCAN link
(a sim on a car's bus talks over its ECU); canned values only (none move); a recording replayed frame for
frame (replies out of step with the session's requests); obeying a recording's clear (it would invent state
the recording never saw); a `?desk=1` URI key (the permission would travel with a saved URI);
resuming after yielding (an ECU on the bus does not leave); core writing the log's file (core writes no
JSON; the CLI does); the checks in core (they judge the tester, not the ECU, and need only the log).

**Note (2026-12-22), the ECU's time and S3 behind a 78:** the simulated ECU's time is its ticks (`ECUIO_SIM_TICK_US`,
50 ms each), never the wall clock: its session, security delay and drive cycle read only that count. An unbound
ask ticks it to the time the caller gives; the bus worker and `mock://`'s transport tick it once per 50 ms of wall
time. A build with `ECUIO_TEST_SEAMS` lets a test move the mock's clock through the environment:
`ECUIO_MOCK_INTERVAL_MS` (1 to 49) is the wall time of a tick, and `ECUIO_MOCK_START_TICK` (up to 1,000,000) is the
ticks the car has behind it when the session starts, so a case that needs the drive cycle's limiter starts beside
it. A release build reads neither. S3 stands still while a reply waits behind `7F <service> 78` and runs again from
that reply (`ecuio_sim_session_answers_after_pending`), as ISO 14229-2 times a server's S3; a request heard meanwhile never moves
it back, and a functional request's 78 never moves it. Why: S3 counted from the request lapsed the session under a key answered after 6 s of 78s, so the codes
read that followed met the default session, which no car does.

## ADR-0094: ECU definition files for the simulator

**Status:** Accepted (owner 2026-12-24); nothing of it is built. Built, it amends ADR-0046: a car made of files
beside the URI's car.

**Context:** The simulated car's shape is C++ tables (`core/src/sim/sim_canned.h`, `sim_types.h`, `sim_codes.h`,
the mock's codes) and URI keys, so a tool's author describes their own car only by changing core, and the
K-line module with its KWP2000 bootloader (ADR-0078) has no address a caller reaches.

**Decision:**
- **One file, one ECU.** UTF-8 JSON under ADR-0051's rules, read by the same strict parser: a duplicate or
  unknown key, a wrong type and a number out of range are refused naming line, column and key, never a path;
  `notes` and `x-` keys are ignored. An ID, a PID, a DID and bytes are hex strings, as a signal file's `rx`.
  Bounds: `ECUIO_SIM_ECU_FILE_MAX_BYTES` (1 MiB); a car is at most the engine ECU and `ECUIO_MAX_CHANNELS`
  modules (ADR-0046). `schema/sim-ecu-file.schema.json` states the same shape for an editor.
- **Schema.** `havne_ecu` comes first and is required (the format, 1; an unknown one is refused). Then:

  | Key | Holds |
  |---|---|
  | `name`, `vin`, `source` | `name` 1 to 20 bytes (Service 09's `0A`); `vin` by ADR-0046's rule; `source` as ADR-0051's, optional |
  | `link` | `{bus "can", request, reply}`, 11- or 29-bit, or `{bus "kline", address, init "fast"\|"5baud"\|"both"}` |
  | `pids` | Keyed by PID: `{bytes}` (1 to 13, a constant), `{source "drive"}` (the drive cycle's, only a PID it has) or `{source "recording"}` (ADR-0046 section 7's lookup). The bitmaps and the readiness PIDs are worked out and refused as keys |
  | `dids` | Keyed by DID: `{bytes, session "default"\|"extended", unlocked}`. `signals` names a registered profile whose defs on this reply ID answer as `profile=` does; a DID in both is refused |
  | `codes` | `stored`, `pending`, `permanent` (J2012 text, for `03`, `07`, `0A`) and `uds` (`{code, status}`, for `19`), at most 16 each |
  | `timing` | `p2_ms`, `p2star_ms`, `stmin`, `block_size` (the ECU's own Flow Control), `delay {p50_us, p99_us}`, `fc_us`, `cf_us`, `busy`, `pending_ms`, each within ADR-0046's bound |
  | `faults` | `[{fault, every}]`: ADR-0046's reply and `mem=` faults, `every` 1 to 10000. No `@`: the file is the aim |
  | `memory` | `{address, bytes, block}`, `bytes` at most 1 MiB; none: `7F 23 11` |
  | `bootloader` | `{kind}` and the kind's keys, within the bounds `boot=`, `flash=` and `kernel=` hold |

  Bootloader kinds are names, append-only, an unknown one refused: `none` (the default); `uds` (the programming
  session, `34`/`36`/`37`, erase and check routines; `helper: true` makes erase and write answer only while a
  downloaded helper runs, ADR-0072's note); `kwp2000` (only on `bus "kline"`: both inits, the rate switch, a
  polled erase, a flash status kept over a reset, ADR-0078). A CAN module flashed through a RAM helper and a
  K-line module are then two files, not two builds.
- **A car is files judged together.** `ecuio_sim_ecu_file_check(bytes, length)` judges one file and
  `ecuio_sim_create_files` takes the files as bytes (core opens no path) with ADR-0046's interface and options.
  Refused naming both `name`s: a request or reply ID two files share, a request ID that is another's reply ID,
  11- and 29-bit together, `can` and `kline` in one car, a second engine ECU. With files the URI is
  `mock://<label>` with the car's own keys only (`seed=`, `bus=`, the gateway's); a key a file holds is
  `BAD_URI` naming the file key, so a car has one description. `havne-cli sim --ecu <file>` (repeated) and
  `havne-cli sim check <file>...` (no bus) run the same judge. The desk-bus guard, yield, log and stats are
  ADR-0046's.
- **Validator plan,** in order: the parser and the one-file judge with `fuzz_sim_ecu_file` (seeded with the
  first files; it parses, judges and asks every listed PID and DID once); `tests/fixtures/schema` cases
  (`ecu-missing-key`, `ecu-unknown-key`, `ecu-wrong-type`, `ecu-bad-kind`) held by core and the JSON Schema
  alike; nodes built from files; the CLI. A property case: every accepted file builds a node whose every
  listed PID and DID answers within `ECUIO_SIM_REPLY_MAX`, allocating nothing per request.
- **The first files** are today's tables written out, in `core/data/sim/`: the engine ECU (`ECUIO_SIM_CANNED`,
  `ECUIO_MOCK_CODES`, `ECUIO_SIM_EXTENDED_DIDS`, `D220` and `D221`, its memory, VIN and name), the transmission
  module (`ECUIO_SIM_MODULE_DIDS`, `ECUIO_SIM_MODULE_CODES`) and the K-line module, which gains its address.
  The tables stay compiled in as the default car, since `mock://` needs no file on disk on any platform; a
  case builds each file's node beside the table's and compares their answers request for request. Unchanged
  by it: `SimEcuTest.CannedValuesAreTheFakesOwn` (still against `tests/fakes/fake_ecu.h`), the `SimAskTest`,
  `SimDidsTest`, `SimTimingTest` (the draws, bit for bit), `SimMemoryTest`, `SimGatewayTest`, `SimKlineTest`
  and `SimRecordingTest` suites, `fuzz_sim`'s corpus, `tests/golden/cli/sim-elm327-sa.jsonl` and
  `bad-uri.jsonl`, and ADR-0046's struct sizes.

**Why:** A file is the one form a tool's author can write, check on a desk and share without building core, and
ADR-0051's parser is already bounded and fuzzed. Refused: YAML (a second parser to fuzz, types read from
spelling); one file for a whole car (a module is not shared between cars, and faults need aims again); more URI
keys (a saved URI cannot carry tables); the ECU as a part of a plugin (a plugin is the tester's knowledge of a
car, the file is the car, and a tool with no plugin still needs one); the tables generated from the files at
build time (a generator and a JSON reader in the build for what the comparing case already holds); expressions
or a script for values (unbounded work on the worker; the drive cycle and a recording move values); faults on
a timeline in format 1 (a scenario is a later format's key, so format 1 stays what the URI already does).
