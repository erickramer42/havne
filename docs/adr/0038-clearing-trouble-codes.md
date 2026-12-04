# ADR-0038: Clearing trouble codes, each ECU by its own ID, behind a gate core checks

- **Status:** Accepted. Built on 2026-10-30: core, the J2534, ELM327
  and mock transports, the app's saved report, log lines and page; not
  yet run on a car (BENCH prep #29). Where the build differs, the
  appendix of 2026-10-30. A clear with the engine running, on the
  user's word: the appendix of 2026-11-01. `havne-cli clear`: the
  appendix of 2026-11-06.
- **Date:** 2026-10-30.
- **Builds on:** [ADR-0037](0037-reading-trouble-codes.md) (the report
  a clear needs first, its generation, Read again's path through the
  worker); [ADR-0015](0015-request-engine.md) section 1 (the one-shot slot)
  and section 3 (the services the engine may send).
- **Amends:** [ADR-0015](0015-request-engine.md) section 3 and
  [ADR-0037](0037-reading-trouble-codes.md) section 1, with dated notes:
  Service 04 is sent, by one path only.

## Context

SAE J1979 Service 04 is the first request Havne would send that changes
the car. On each ECU that obeys it, it erases the stored and pending
codes, the freeze frame and the MIL, sets every readiness monitor back
to incomplete (so the car fails an emissions inspection until it has
been driven enough for them to run), and zeroes the distance and time
since the codes were cleared (PIDs 31 and 4E). Permanent codes stay:
only the ECU's own monitor clears one. An ECU may refuse it with the
engine running, `7F 04 22` (conditions not correct); J1979 lets it.

Everything Havne sends today is a read, and three places say so to a
user: the README's "Experimental, read-only" banner, DISCLAIMER.md
("It has **no** capability to clear codes"), and the Diagnostics page
("Havne reads codes and can't clear them"). Code holds the rule too:
`ecuio_engine_service_allowed` refuses 04, and a `static_assert` checks
that no one-shot list ever holds it.

What's erased can't be read back. So the clear gets a gate, which
STATUS set out before any code: the codes and the freeze frame read and
saved first, the ignition on with the engine off, and a confirmation
that says what clearing resets.

## Decision

### 1. One path sends 04; no list ever holds it

`ecuio_engine_service_allowed` stays reads only, and the `static_assert`
that keeps 04 out of every one-shot list stays. A channel's clear is a
small state of its own in the engine, which builds the one byte `04`
itself after its gate (section 2) passes, through the same one-shot slot as
identification and diagnostics, so it takes its turn with the rotation.
Nothing else can enrol 04: not a def, not a URI key, not a list. A
second `static_assert` checks that the only request the clear state
builds is `04`.

### 2. The gate: the report saved, the engine off, the user's word

- **The report the caller saved.** `ecuio_session_clear_diagnostics(
  session, channel, generation)` clears one ECU, named by its channel,
  at the report generation the caller saved. Core refuses before
  anything is sent when that channel's report isn't complete, or its
  generation isn't the one given: what the caller saved is then not
  what the ECU holds. A new status, `ECUIO_ERR_REPORT_CHANGED` (17),
  says so; a channel past the count is `INVALID_ARGUMENT`; after close,
  `SESSION_CLOSED`. The worker checks the generation once more when it
  takes the request, since a re-read could settle between the call and
  its turn.
- **The engine off.** On the worker, the clear asks `01 0C` (engine
  speed) first. Only an answer of 0 rpm sends `04`. Any speed above it
  ends the clear unsent, as "engine running" with the speed it read;
  no answer, or a negative one, ends it unsent as "no engine speed".
  The ignition being on is what the ECU's answering shows.
- **The user's word** is the app's (section 5): core can't see a confirmation,
  and doesn't pretend to through a flag.

### 3. Each ECU by its own ID

A clear goes to one ECU's physical request ID, the channel that read
it, never the functional `0x7DF`. What's cleared is then exactly what
the report showed and the saved file holds; a module that never
answered the read is never cleared. The app clears each ECU in its
report, one call each.

### 4. The result in the report, then a read

The diagnostics report grows into its reserved room: the clear's
outcome (`ECUIO_CLEAR_NONE`, `_CLEARED`, `_REFUSED` with its code,
`_UNANSWERED`, `_ENGINE_RUNNING` with the engine speed it read,
`_NO_ENGINE_SPEED`, `_REPORT_CHANGED`) and its code and speed, and a
flag, `ECUIO_DIAG_CLEARING`, while one runs. After a `44`, or no answer
to `04` (which may still have cleared), the channel reads its
diagnostics again at once (ADR-0037 section 2's list), so the report shows
what the ECU holds after the clear, at a new generation; a refusal
changed nothing, so nothing is read. The clear's outcome stays until
the next clear, a Read again included. The ABI check's growth rule
accepts fields that take reserved room at the same size.

### 5. The app: saved to a file of its own, then confirmed

- **Saved first, always.** Before any call, the bridge writes the
  report as it stands, every ECU's, to a file of its own in the
  recordings folder, `diagnostics-<YYYYMMDD-HHMMSS>[ <vehicle>].jsonl`,
  whether or not Record sessions is on: one `diagnostics` line per ECU
  in `havne-cli`'s form ([ADR-0031](0031-command-line-client.md)'s
  appendix of 2026-10-30), after a line with the time and the vehicle's
  label. A write that fails stops the clear. The activity log names the
  file, never its folder's path. A recording, when on, keeps the lines
  in its `events.log` as well.
- **Confirmed in place.** The Diagnostics page's "Clear codes..." button,
  enabled once a read has completed while connected, opens a
  confirmation that says what clearing erases (the list in Context;
  permanent codes stay), that the engine must be off with the ignition
  on, and the saved file's name; Clear and Cancel. Cancel sends
  nothing.
- **Each ECU's outcome** is a line in the activity log: "ECU 0x7E8
  clear: cleared", "refused (7F 04 22)", "no answer", "not sent: engine
  running (812 rpm)", "not sent: no engine speed", "not sent: the
  report changed".
  The read that follows logs its own line.

### 6. The transports, and the simulated car

- **J2534 and ELM327** take a clear as they take Read again: an atomic
  request per channel with its generation, taken on the worker's turn.
  `04` is one byte (5 bytes with the ID through J2534); its `44` is
  matched by service, as `43` is. ELM327 sends it with no count digit.
- **The simulated car** (`mock://`) answers `01 0C` from its drive
  cycle's engine speed, and clears its report the way the fake ECU
  does: codes and freeze frame gone, P0420 permanent, the readiness
  monitors of byte C incomplete. A new connect starts uncleared.
- **An engine-off phase** in its drive cycle, so a clear can be shown:
  every loop starts with the key on and the engine off for 15 s (0 rpm,
  0 km/h, no airflow, the temperatures soaking), then a start, cold in
  the first loop and warm after. In the first loop that's the first 15
  s after connect; in later loops it follows the cool-down idle. The
  drive cycle's tests take the phase in: the engine-speed rules (never
  under 1000 in gear, never holding still) skip it, and the heat model
  burns nothing in it.

### 7. Out of this record

- **`havne-cli clear`.** The app's confirmation is the third step of
  the gate; a script needs its own answer to who confirms. On the
  roadmap.
- **UDS 0x14** (clear diagnostic information) and enhanced codes.
- **A car.** The fakes and the simulated car carry this branch. A car's
  clear waits for one with a code worth clearing and a drive to bring
  its monitors back; it'll be a BENCH prep item.

## Alternatives considered

- **The user's word alone for the engine.** Simpler, and J1979 lets an
  ECU refuse anyway; but not every ECU refuses with the engine running,
  and `01 0C` is one request.
- **A functional clear on `0x7DF`**, as many scan tools send. It
  reaches every module, including ones that never answered the read,
  whose codes would be erased unsaved.
- **The report saved only into a recording.** A recording may be off,
  and requiring it to clear couples two settings; a file of its own
  always exists.
- **Core takes the user's confirmation as a flag.** Anything can pass a
  flag; the confirmation belongs where the user is.
- **04 as a one-shot list item.** The list path is shared with reads,
  and the `static_assert` that keeps 04 out of it is the property worth
  keeping.

## Consequences

- Havne is no longer read-only. The README's banner, DISCLAIMER.md
  (what clearing does, its inspection consequence, the list of
  services), security-assurance's request row, CONTRIBUTING's read-only
  rule and the page's status line change with the branch.
- `core.h` grows by one function, one status (17) and the clear's
  fields in reserved room; `test_c_abi` pins them.
- The drive cycle's loop is 15 s longer: the README GIF's recipe (loop
  5's times in the `run-havne` skill) and any test that pins a phase's
  time move with it.
- A clear costs one `01 0C`, one `04` and the diagnostics list again
  per ECU.

## Appendix: as built (2026-10-30)

Built as decided, but for these:

- **Section 1's second `static_assert`** checks that the clear's first request
  is a service the engine allows and that `04` is one it refuses, so
  the clear state is the one place `04` can come from.
- **Section 5, the saved file.** Its first line is `havne-cli`'s start line
  (`schema`, the core's version), not a line with the time and the
  vehicle: those are in the file's name, the vehicle for an adapter's
  session only, as a recording's folder. The file is written when Clear
  is pressed, so the confirmation says the report goes to the
  recordings folder first, and the status line names the file after.
  The activity log's "Diagnostics saved before the clear:" line gives
  the path relative to Documents, which carries no account name. A
  recording's `events.log` keeps the activity log's lines (each read's
  diagnostics line, each clear's), not the file's.
- **Section 5, the log lines** add a refusal's bytes to "not sent: no engine
  speed" when the ECU refused `01 0C` ("(7F 01 12)").
- **Section 6, the simulated car's loop** grows by 17 s, not 15: the 15 s with
  the key on and the engine stopped, then a 2 s start (cranking, the
  catch). With the pump stopped the coolant doesn't lose heat to the
  radiator in it.

## Appendix: the user's word on the engine (2026-11-01)

Amends section 2's engine-off gate, section 4's outcomes, section 5's
confirmation and "The user's word alone for the engine" under
Alternatives: a clear goes out with the engine running when the user
says so, and asks once more when the vehicle moves.

**Why.** A car in a reduced-power mode ("limp mode") over a stored code
may get moving again after a clear, out of traffic, without first
pulling over and switching the engine off. Scan tools such as OBD Fusion
warn and still clear. J1979 allows it either way: "All ECUs shall
respond to this service request with the ignition ON and with the engine
not running", and an ECU that can't clear in other conditions, "such as
with the engine running", refuses it or ignores it (SAE J1979 (2002)
section 5.4.1; (1997) section 5.5.1). The same section lists what a
clear resets (Context's list, plus PIDs 21, 30, 31, 4D and 4E) and adds:
"Other manufacturer specific 'clearing/resetting' actions may also
occur in response to this request message."

**Core.** `ecuio_session_clear_diagnostics` keeps the gate of section 2:
it is `ecuio_session_clear_diagnostics_with` and flags 0.
`ECUIO_CLEAR_ALLOW_RUNNING` takes the caller's word on the engine: `01
0C`'s answer is recorded, not a gate, and an ECU that gives no engine
speed (a transmission's) is cleared too; `01 0D` (vehicle speed) is
asked next, and `04` goes out at 0 km/h. Above it, or with no answer,
the clear ends unsent as `ECUIO_CLEAR_MOVING` (7) or
`ECUIO_CLEAR_NO_VEHICLE_SPEED` (8), unless `ECUIO_CLEAR_ALLOW_MOVING`
gave the word on a moving vehicle too. Any other flag is
`INVALID_ARGUMENT`. The report records what was read: `clear_rpm` and
`clear_kmh` (in reserved room, offset 28, the size unchanged), each
flagged by `ECUIO_DIAG_CLEAR_RPM` or `ECUIO_DIAG_CLEAR_KMH`, so a 0 read
and none read differ. `01 0D` is a read the engine allows; `04` stays
the clear's alone.

**The app.** The confirmation says a clear works best with the engine
off and the ignition on, that some ECUs refuse it while the engine runs,
and that a moving vehicle is asked about once more; Clear sends with the
word on the engine. Once every ECU's clear has ended, those that stopped
at the vehicle speed are asked about once more, naming the speed: a clear
can also reset what the manufacturer chose (the J1979 sentence above),
so the engine may run differently for a while. Clear sends to those ECUs
at the generation each ended on (a report read again since is refused
unsent), with no second file: nothing was sent, and the first holds
their reports. Cancel sends nothing more. A `7F 04 22` with the engine
turning says "this ECU won't clear with the engine running: stop and
turn it off, then try again"; a cleared line names the speeds it went
out at ("cleared (812 rpm, 0 km/h)").

**The simulated car** answers `01 0D` from its drive cycle and clears
at any engine speed, as some ECUs do; a refusal is tested through the
fake ECU's `clear_nrc`.

**Not run on a car.** The first clear on the test car is with the
engine off (BENCH prep #29); a clear with the engine running is a run of
its own, on a car whose codes are meant to be cleared.

*Amended 2026-11-01:* both ran on the test car through the MX+, a car
with no codes stored
([2026-11-01-android](../bench-sessions/2026-11-01-android.md)): with
the engine running, `cleared (747 rpm, 0 mph)`, and with it off,
`cleared (0 rpm, 0 mph)`; each read after showed the readiness monitors
incomplete. A stored code erased is still to see.

## Appendix: havne-cli clear (2026-11-06)

Answers section 7's first item: a script clears codes through the same
gate, and the question of who confirms has the script's own answer.

**The word.** `havne-cli clear <uri> --yes [--engine-running
[--moving]]`. `--yes` is the user's word that the codes may go, given
where a script gives it: on its command line. Without it the command is
a usage error (exit 2) that sends nothing, so a clear never happens by
default or by a mistyped command. `--engine-running` is
`ECUIO_CLEAR_ALLOW_RUNNING` and `--moving` (only with it)
`ECUIO_CLEAR_ALLOW_MOVING`: the words of the appendix of 2026-11-01,
each a flag of its own. Core's gate is unchanged: the report's
generation, `01 0C` (and `01 0D` under the word), each ECU by its own
request ID through `ecuio_session_clear_diagnostics_with`.

**The report first, as `diagnostics` lines.** The app saves the report
to a file of its own before it clears (section 5); the command writes it
to its output instead, where a script already keeps what it reads. Once
every ECU's read has completed (30 s at most), each ECU's `diagnostics`
line goes out, in `havne-cli stream`'s form, and the output is flushed;
output that fails then asks no clear at all, as a failed write stops the
app's. Each clear is asked at the generation of the line written, so a
report read again in between is refused unsent (`report-changed`). An
ECU whose read never completed is never cleared (`not-read`).

**Then each outcome, and the read after.** A `clear` line per ECU as its
clear settles: `rx`, `outcome` (`cleared`, `refused`, `unanswered`,
`engine-running`, `no-engine-speed`, `moving`, `no-vehicle-speed`,
`report-changed`, `not-read`, `no-outcome` for one that never settled
within 30 s), `reply` for a refusal's bytes (`7F 04 22`, or `01 0C`'s
or `01 0D`'s), and `rpm` and `kmh`, what the clear read, null for none.
After a `44` or no answer the report is read again and its `diagnostics`
line follows. The `end` line counts `cleared` and `not_cleared`, its
reason `cleared` only when every ECU answered `44`, and the exit is 0
then and 1 otherwise, so a script can tell.

Built in `cli/clear_run.h` (public headers only); tested against the
mock (`CliGoldenTest.ClearClearsTheMock`, `.ClearWithTheWordOnTheEngine`),
the fake DLL's ECU on Windows and the simulated ECU on vcan0 on Linux
(`CliClearRunTest`), and `CliClearTest`. Not run on a car.

## Appendix: a module's own codes through UDS 14 (2026-11-29)

J1979's `04` reaches the emissions responders alone, and what it does to
a manufacturer's own codes is the module's choice. A module's own clear
is ISO 14229-1's ClearDiagnosticInformation (`14` and a 3-byte group):
`ecuio_session_clear_module_codes(session, targets, count, flags)`, each
target an `ecuio_module_clear_t` (channel, the generation of the codes
report the caller saved, the group, `ECUIO_MODULE_CLEAR_ALL` for
`FF FF FF`).

**The gate is section 2's, on the module's codes report.** The report
read to its end at the generation given (a read under way, or one
asked again, is no end) and no clear running, else `ECUIO_ERR_REPORT_CHANGED` at the call or
`ECUIO_CLEAR_REPORT_CHANGED` on the worker; its `19 02` answered, else
`ECUIO_CLEAR_NOT_READ`, nothing sent: a module whose codes nobody saw is
never cleared. The engine and vehicle speed are judged once for every
target, as for `04`, under the same flags. A part-written module, a run
under way and a clear already running are `ECUIO_ERR_IN_USE`.

**Physical only.** A functional channel is `ECUIO_ERR_INVALID_ARGUMENT`:
a functional `14` reaches modules nobody read (section 3). A plan's
closing keeps its functional clear (ADR-0066's appendix of 2026-11-29).

**One path sends 14.** The clear state builds `14` and the group alone;
`14` never joins the table or a list (`static_assert` beside section 1's).
The `54` is matched by service. A `14` is no OBD service: it goes
inside a module's declared session (ADR-0067), while the judgment's
`01 0C` and `01 0D`, and the J1979 read after, leave it as before.

**The outcome and the read after.** The codes report grows into its
reserved room: `clear`, `clear_nrc`, `clear_rpm`, `clear_kmh`,
`clear_group`, and `ECUIO_MODULE_CODES_CLEARING`, `_CLEAR_RPM`,
`_CLEAR_KMH`. After a `54` or no answer the module's codes are read
again (the report reads as reading from the settle), and its J1979
report too when it reads one (`FF FF FF` takes the emissions codes as
well); a refusal reads nothing. The outcome stays across reads until the
next clear.

**The words** a front end shows: "Clears the module's own trouble codes
(UDS 14): its freeze frames and snapshots go and its readiness monitors
start over. The read after shows what remains." A group names itself in
place of "the module's own trouble codes". No battery line: the `04`
clear has none, and a `14` leaves no half-written flash.

**`havne-cli clear <uri> --uds [--ecu <rx>]... [--group <hex>] [--yes]
[--engine-running [--moving]]`.** Each module's `enhanced_codes` line
goes out and is flushed first; the confirmation on standard error names
each module and the group, asks `yes` on a terminal and needs `--yes`
elsewhere (exit 2, nothing sent); then a `clear` line per module
(`service` `"14"`, `group`, the outcome words of section 7's appendix
plus `not-read` and `not-confirmed`), the read after, and the `end`
line, exit 0 only when every module named answered `54`.

**The simulated modules.** `mock://`'s engine ECU and each sim node take
a `14`: `FF FF FF` takes every code (the engine ECU's J1979 codes and a
bootloader's lost-communication code too), a code's own value takes that
code, any other group is `7F 14 31`; `codes=` refuses it as it refuses
`19`, and its form `keeps` answers `7F 14 22`.

The app's Codes page and Python take the call in their own lanes. Not
run on a car.

*Note (2026-11-29, after review):* the outcome stays on the report
until a read it doesn't owe starts, in place of "until the next clear"
above. A `54` or no answer owes the read after; a gate's
`REPORT_CHANGED` or `NOT_READ` owes the read already asked again, and a
read under way carries it on its own report; a refusal owes none. A
part-written or functional module, a group past 24 bits and a read
asked again, found on the worker, end `ECUIO_CLEAR_REPORT_CHANGED`. The
call judges in this order under the clear's lock: a run under way
(`ECUIO_ERR_IN_USE`), the report (`ECUIO_ERR_REPORT_CHANGED`), then a
clear still counted running (`ECUIO_ERR_IN_USE`), so a stale
generation reads as stale whatever the worker's timing. A run's start
holds the clears off from its module checks to its arm and is refused
while a clear runs; the `04` takes the same lock. A session that sends
no requests refuses the call. The simulated modules answer a `14` after
their boot, session and security handling, so a `14` between a strict
module's seed and its key spends the seed.

*Note (2026-11-30):* the engine module the judgment asks `01 0C` of is
the channel a row asks PID 0C of, else the session's channel on
J1979's engine reply ID (`0x7E8`, `0x18DAF110`), so a `uds-generic`
session that names the engine ECU among the modules it reads judges
the engine off without `--engine-running`. With neither the outcome
stays `ECUIO_CLEAR_NO_ENGINE_SPEED`, nothing sent, and each front end's
words name the engine ECU to add or the word to clear without it. A
functional `01 0C` is not asked: its answer would come on an ID the
session doesn't filter.

*Note (2026-11-30, after review):* the fallback is the judgment's, so a
`04` clear takes it too, not only a module's `14`: `ecuio_engine_clear_judge`
asks one module for both. A functional channel (tx `0x7DF`) is never
the engine module, and the first channel on the reply ID wins; a row
asking PID 0C outranks both. `havne-cli`'s words say the engine ECU
gave no speed when its channel is on the URI, and name the ID to add
(`0x18DAF110` on a 29-bit session) only for `--uds`, where a `did=` can
add it; the Codes page says a refused speed apart from none.

*Note (2026-12-03):* Python's `Session.clear` and `clear_module_codes`
took each report's generation at the call, so a script that read a
channel's codes and cleared after a re-read replaced them cleared codes
it never saw. Each now takes the report the script read and kept
(`report=`, `reports=`) and clears at its generation, as the app and
`havne-cli` do; without one, or with one that session didn't read
from that channel, it raises `ValueError` before anything is asked.
The session marks each report it reads with itself and the channel,
since a generation restarts with each session and the rx ID alone
names neither. Python API only: the C ABI already takes the
generation.

Note of 2026-12-01: the `CliGoldenTest` cases are tables, one case a command family, each golden a row in it. `CliGoldenTest.ClearWithTheWordOnTheEngine` is the `clear-mock-running.jsonl` row of `CliGoldenTest.ClearClearsTheMock`.
