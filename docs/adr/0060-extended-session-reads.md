# ADR-0060: Reads in the extended session, one built-in step

- **Status:** Accepted; built in v0.7.1. Run against the fakes and the
  simulated ECU only, not on a car.
- **Date:** 2026-11-09.
- **Builds on:** [ADR-0015](0015-request-engine.md) (the request
  engine and its service allow-list, section 3);
  [ADR-0020](0020-uds-generic.md) (uds-generic, its DID scan);
  [ADR-0046](0046-simulated-ecu.md) (the simulated ECU).
- **Amends:** ADR-0015 section 3's "session control (0x10) ... stays out
  of scope".
- **Read against:** [ADR-0052](0052-plugin-framework.md) section 6 (the
  conversation tier, which this doesn't build) and
  [DISCLAIMER.md](../../DISCLAIMER.md).

## Context

Many modules answer some DIDs only in the extended diagnostic session
(ISO 14229-1 DiagnosticSessionControl 0x10, sub-function 03): in the
default session such a DID reads as `7F 22 31` (out of range) or
`7F 22 7F` (not in the active session), so uds-generic's scan counts it
refused and a sweep of a module's range misses it. The test car's
module sweeps found refusals that a scan in the extended session may
turn into readings, and the private research workspace asked for one
read-only scan in that session to tell the two apart.

ADR-0052 places session control in its conversation tier (tier 2): code
in a sandbox that drives sessions, security access and gateway routing,
built with v0.9.0's discovery capture. A scan in the extended session
needs none of that: one request per module before the reads, one to
keep it, one to leave it. Waiting for tier 2 means waiting for a WASM
runtime to read DIDs that one fixed step reads.

## Decision

### 1. The URI asks for it, and only uds-generic takes it

- `?session=03` enters the extended session; `?session=01`, or no key,
  reads in the default session as before: no session request is sent
  at all. Any other value is BAD_URI ("?session= needs 01 (the default
  session) or 03 (the extended one), not '02'").
- Only `profile=uds-generic` takes `?session=03` (BAD_URI otherwise:
  "?session=03 belongs to profile=uds-generic, the profile that reads
  DIDs"). obd2's services are the default session's.
- `?keepalive_ms=` (500 to 4500, default 2000) sets how long a channel
  goes without a request before tester present; it needs
  `?session=03`.
- Every requesting transport takes both keys: `j2534://`, `elm327://`,
  `socketcan://`. `mock://` and `replay://` ask nothing and refuse them
  as unknown keys. A scrubbed URI keeps both (they are numbers).

### 2. The step, in the request engine

`ecuio_engine_session(e, 0x03, keepalive_us)` turns it on; each channel
(each module the `did=` keys name) then runs:

- **Entry first.** The channel's one-shot sends `10 03` before anything
  else, the walk, identification, diagnostics, the scan and the
  rotation all waiting; `50 03` enters it. A `7F 10 78` extends the wait
  to P2* (5 s) as for any request.
- **A refusal reads on in default.** `7F 10 <nrc>` (0x12 for a module
  with no such session, 0x22 for conditions not correct, 0x11, or any
  code) leaves the channel in the default session with the code kept,
  and the session goes on: the connect never fails for it, and the
  other modules' sessions are their own. A refusal stands for the
  session. An unanswered `10 03` reads on in default too, and is asked
  again when the link recovers (`ecuio_engine_rescan`).
- **Tester present in quiet gaps.** ISO 14229-2's S3 server time is
  5 s: an ECU leaves the session after that long with no request. Any
  request resets it, so a busy rotation needs nothing more; a channel
  that has sent nothing for `keepalive_ms` sends `3E 00`. The
  suppress-reply bit (`3E 80`) isn't used: the reply `7E 00` keeps
  link health's judgment on every request and keeps the engine's one
  outstanding request per channel whole. Its cost is one reply per gap.
  The engine's next event includes the keepalive, so a worker never
  sleeps past it (a focus's minimum time between sweeps included).
- **A lost session is entered again.** In the session, a `7F <sid> 7E`
  or `7F <sid> 7F` to any other request means the ECU left it (a reset,
  its S3 run out): the channel sends `10 03` again and the request is
  asked again, not dropped (a one-shot goes back unasked; a rotation
  request stays in turn). The same code straight after an entry, before
  any other positive reply, is the request's own answer and drops it as
  today (`ECUIO_DROP_ACCESS`), so a DID that needs more than the
  session can never loop. Tester present unanswered, a channel quiet
  for S3 (a stalled worker), and a link recovery each enter it again
  too.
- **A bound on re-entry.** A module that takes `10 03` and then refuses
  a read every few requests would otherwise be asked to enter again
  every few requests. Its `ECUIO_SESSION_LOSSES_MAX` (3) losses to 7E
  or 7F within `ECUIO_SESSION_LOSS_WINDOW_MS` (60 s) abandon the
  session: the module reads in the default session from then on, its
  state `ABANDONED` with the last code, and the reply that hit the bound
  takes the usual rules. Losses to silence, S3 or a link recovery don't
  count toward it: they are the link's, not the module's, and each is
  bounded by the link's own backoff. A module that entered the session
  still gets `10 01` at the close.
- **A close leaves it.** Each channel that entered the session sends
  `10 01` after its worker's loop ends: J2534 and SocketCAN write it and
  leave the reply to the disconnect; ELM327 waits for its prompt, 500 ms
  at most, since the adapter takes no command before the last one's.

### 3. The allow-list (amends ADR-0015 section 3)

`ecuio_engine_session_request_allowed` names the only session requests
the engine sends: `10 03`, `10 01` and `3E 00`. The session's one-shot
is built only through it, in the engine, whatever reached the engine's
state: a channel told to enter session 02 by any path sends nothing and
reads in default (`SessionControlTest.TheEngineNeverSendsASessionItsListRefuses`).
`ecuio_engine_service_allowed`, the table's list, is unchanged: 0x10
and 0x3E never enter a rotation, a def or a one-shot list. A
`static_assert` pins both: never 10 02 (programming), 10 04 or any
other sub-function, 3E 80, 0x27, 0x2E, 0x2F, 0x31, 0x14 or 0x11. Writes
and security access stay out of scope.

### 4. Relation to ADR-0052's tier 2

This is a built-in step, not the conversation tier: it is fixed in
core, takes no plugin code, and sends three requests the tier's ceiling
(ADR-0052 section 6) already allows. When tier 2 is built, a
conversation plugin that opens a session does so through the tier's
`begin`; the built-in step stays for `?session=03` with no plugin, and
a session that loads a conversation plugin for a module doesn't run the
built-in step on that module. Nothing here widens what tier 2 may send.

### 5. DISCLAIMER.md

The extended session is a diagnostic session for reads and adjustments;
on some modules it relaxes limits a write would need. Havne sends no
write, routine or security request in it, and returns each module to
the default session at the close. DISCLAIMER.md's "Current state" names
the session requests (`10 03`, `3E 00`, `10 01`) beside the reads, says
they are sent only on `?session=03`, and says a module may refuse the
session or, rarely, behave differently in it (some quiet a function
while a tester holds the session), so the first runs on a car are
parked.

### 6. The report: which session each module was read in

A diff of a scan against the default baseline needs each module's
session and refusal, so it can't be inferred from the counts.
Append-only, in `ecuio_channel_support_t`'s reserved room (152 bytes
kept; offsets static-asserted and in `test_c_abi.c`):

```c
/* reserved[0] at 136 becomes */
uint8_t session_asked;   /* 0 none (the default), 3 (?session=03) */
uint8_t session;         /* the session in force: 1 default, 3 extended */
uint8_t session_state;   /* ECUIO_SESSION_STATE_*: 0 NOT_ASKED, 1 ENTERING,
                            2 ENTERED, 3 REFUSED, 4 UNANSWERED,
                            5 ABANDONED */
uint8_t session_nrc;     /* REFUSED or ABANDONED: the code */
/* reserved[1] at 140 becomes */
uint16_t session_entries; /* 50 03s, the first and each re-entry */
uint16_t session_lost;    /* re-entries: a 7E or 7F, a timeout, S3, a
                             link recovery */
uint32_t reserved[2];     /* at 144 */
```

Both counts saturate at 65535 and never wrap. The size stays 152, and
`test_c_abi.c` pins each new field's offset in strict C.

with `ECUIO_SUPPORT_EXTENDED` (0x20) set while the channel reads in the
extended session. The generation moves with each change, so the
publish that support already does carries it.

- **havne-cli (schema 1, grows):** a `session` line per module when its
  state, code or counts change, `{"type":"session","ecu":"0x7E8","asked":"03",
  "session":"03","state":"entered","nrc":null,"entries":1,"lost":0}`
  (`state` in words: `entering`, `entered`, `refused`, `unanswered`,
  `abandoned`; `nrc` a hex byte or null), and the `scan` line gains
  `"session":"03"` or `"01"` as its last key, the session in force when
  it was written. A session with no `?session=` writes neither, so every
  existing line and golden stays byte for byte: a new line type and a
  new key, no key changed.
- **Python:** the regenerated `_ecuio.py` carries the fields;
  `Session.channel_support()` returns them as it returns the struct
  today, and `havne` gains the `ECUIO_SESSION_STATE_*` names.
- **The app:** the URI passes through Settings' field as any key does.
  The activity log gives each module's session a line of its own when
  its state, code or counts change (the CLI's `session` rule): "ECU
  0x7E8: reading in the extended session (50 03)", "ECU 0x7E9: refused
  the extended session (subFunctionNotSupported, 7F 10 12): reading in
  the default session", and one each for a re-entry, no answer and an
  abandoned session. Each support line ends with the session in force
  ("; extended session" or "; default session"), and Disconnect names
  each module that entered as "returned to the default session (10 01)".
  A recording keeps every one of them as a note. Without `?session=`
  none of them is written.

### 7. The simulated ECU and the fakes

The simulated ECU's engine node has an extended session and answers
DIDs D200 to D203 only in it (`7F 22 31` in default), leaves it after
S3 with no request, answers `3E 00`, and refuses any other
sub-function `7F 10 12`; its second module (`modules=2`) has none
(`7F 10 12`), nor do a profile's nodes unless `sessions=1` gives them the
engine node's session (no security access). The fakes' ECU
(`tests/fake_ecu.h`, which the fake J2534 DLL, the fake ELM327 and the
vcan ECU answer through) does the same, its modules refusing with a
knob's code (`ECUIO_FAKE_SESSION_NRC`, default 0x12).

## Alternatives considered

- **Fail the connect when a module refuses `10 03`:** loses a
  multi-module scan to one module that has no extended session, the
  usual case for a body module. The refusal is named instead.
- **Tester present with the suppress bit:** halves the gap's traffic
  but leaves a request with no reply, which the engine's one-outstanding
  rule and link health would have to special-case; a gap's single reply
  costs nothing worth that.
- **Wait for the conversation tier:** a WASM runtime and a plugin to
  send three fixed requests; the reads are wanted now.

## Consequences

- uds-generic reads DIDs the default session hides, read-only, on every
  requesting transport, and the CLI and Python see which session each
  module was read in.
- The engine sends a service outside its table for the first time
  besides 0x04: a second list, with its own static_assert, and a test
  that drives the engine past its setter.
- A car run sends `10 03` parked only, until a parked run shows no
  module refusing or misbehaving.
- A module that answers `7F 22 7F` to a DID it holds back for more than
  the session costs one re-entry before the DID drops.

## Appendix: a DID refused alone in the session (2026-11-10)

This amends section 2's "A lost session is entered again" and "A bound
on re-entry". A module may keep a DID to another session (programming,
or a manufacturer's own) and answer it `7F 22 7F` while its other DIDs
read in the extended session. Section 2 took that refusal, once other
reads had answered, as a lost session each time it came round, so one
such DID abandoned its whole module's session within three sweeps.

- **The refused request goes first once back in.** After a re-entry,
  the request the 7E or 7F answered is asked again before the channel's
  next one: a one-shot as before, and now a rotation request too (its
  class's cursor goes back to it; a focus's sweep counts it once).
- **Refused again before it has answered, it is its own answer.** Each
  channel keeps the request whose refusal made the last re-entry. The
  same code from that request again, before it has answered positively,
  is the request's answer whatever else answered between: with the
  probe on it drops (`ECUIO_DROP_ACCESS`), and the loss its first refusal
  counted is given back once, so `session_lost` and the window's count
  each fall by one. Its first refusal still costs one `10 03`, as the
  Consequences say.
- **A loss stays a loss.** A 7E or 7F from any other request, or from
  that request after it has answered, is a lost session as section 2
  says. A module whose reads all refuse once it leaves the session, and
  answer again once it is entered, still meets the bound and is
  abandoned.
- **7E** is judged the same way, but drops nothing (ADR-0015 section 4
  drops 0x7F, not 0x7E): a request refused 7E alone stays in turn, its
  own answer each time, with no loss counted.
- **With the probe off** nothing drops, and the remembered request is
  one per channel: one DID kept to another session is its own answer in
  every sweep after the first, but two or more take turns as the one
  remembered, and each such DID then costs one `10 03` per sweep. None
  of them counts toward the bound.

`SessionControlTest.ADidRefusedInTheSessionIsDroppedAlone`,
`.SeveralHeldDidsEachDropAlone`,
`.ADidRefusedInTheSessionWithTheProbeOffCostsOneEntry`,
`.AModuleWhoseReadsAllRefuseStillFallsBack` and
`.AReadAskedAgainAfterAnEntryCountsOnceTowardTheSweep` pin it, at the
unit tier only: no car has answered `7F 22 7F` in the session yet.

## Appendix: the close's line (2026-11-10)

Section 6's Disconnect line for a module that entered reads "returning to the
default session (10 01)", written as the close starts: the `10 01` goes out
on core's teardown thread, which the bridge can't see, so the line says what
the close is about to do and not that it did.

## Appendix: the session line in the log, and Python (2026-11-10)

`havne-cli log` writes `stream`'s `session` line (told from the opening
`session` line by its `ecu` key), on each change of a module's session, from the same rule (`cli/scan_line.h`'s `session_due`),
and once more after the session closes, before the end line, so a log that
ended between polls still says where each module stood. Without `?session=03`
neither writes one. Python reads the same fields through
`Session.session_state(channel)`: the module's reply ID, the session asked
and in force, the state in the line's words, the refusal's NRC as two hex
digits for a refused or abandoned session, and the entry and loss counts;
`None` while no session was asked or the module has no report yet.
`CliLogRunTest.ALogWritesTheSessionLineStreamDoes` pins the line against
`golden/cli/log-session.jsonl` (the fake DLL's engine ECU, Windows), and
`PythonTest.test_j2534` pins Python against `havne-cli stream` for the same
URI.

## Appendix: the close waits for the module (2026-11-11)

The car runs of 2026-11-11 found both closes short
([2026-11-11-ext-session-car](../bench-sessions/2026-11-11-ext-session-car.md)).
Through an ELM327, a close during a read typed `1001` into the adapter's
reply, which the adapter answered `STOPPED`, and `10 01` never went out.
Through J2534 the `50 01` came after the disconnect and the module sent it
again for about 13.5 s. So the close waits for the module, within one bound.

ELM327: a reply the stop cut off is read to its prompt first, then `10 01`,
sent once more if the adapter answers `STOPPED`. Each read at the close ends
1 s after its own send (`ELM327_LEAVE_MS`), whatever lines come, so an
adapter printing `7F xx 78` can't hold it, and the whole close ends within
2 s (`ELM327_CLOSE_MS`). A reply still running at its wait is stopped with
one space, which both chips ignore at the prompt and a running reply answers
`STOPPED`; typing `1001` into it instead is what lost the `10 01`. The wire
log names how each module answered.

J2534: the close takes at most 200 ms (`J2534_CLOSE_US`). A request still
out on a leaving channel is read for until it is answered or 100 ms pass,
whichever is first, however a `78` extends its own wait; then `10 01` is
written and read for until `50 01` or `7F 10` (not `78`), another 100 ms at
most, before the filters stop. Each wait is the engine's wait for any reply
(100 ms: P2's 50 ms plus 50 ms for the adapter). P2 alone would be too
short: it is the module's own response time, and the answer reaches the
transport only after the adapter and its link to the computer have passed it
on. An answer that missed the wait would meet a disconnected adapter, and
the module would resend it as it did on the car. A hard read failure ends
either wait at once.

SocketCAN still only writes `10 01`: the interface stays up after the
session's socket closes, so its controller acknowledges a late answer. The
section 2 sentence on the ELM327's wait (500 ms at most) is amended by this
appendix. `Elm327SessionTest.TheCloseWaitsForTheReplyUnderWayBefore1001`,
`.AReplyStillRunningAtTheCloseIsStoppedBefore1001`,
`.AChattyReplyCantStretchTheClose`, `.A1001AnsweredStoppedIsSentOnceMore`,
`.ACloseOnASilentOrDeadAdapterEndsWithinItsWaits`,
`J2534HealthTest.TheClosesAnswerIsReadBeforeTheFilterStops`,
`.TheCloseWaitsForTheRequestInFlight`,
`.APendingAnswerHoldsTheCloseNoLongerThanItsBound`,
`.ACloseWithNoAnswerEndsWithinItsWaits`, `.ACloseOnADeadLinkEndsPromptly`.
A parked car run with a listener on the bus, expecting one `50 01`, is still
to come.

## Appendix: SocketCAN's close waits for a request still out (2026-11-12)

The appendix of 2026-11-11 left SocketCAN writing `10 01` at once. A module
still answering a read when the close comes may miss the `10 01` and wait
out S3 in the extended session: inferred from the other two transports, not
seen on a car. SocketCAN's close waits as J2534's does for a request still
out on a leaving channel: until it is answered or 100 ms pass from the
close's start, whichever is first, whatever a `78` does to its own wait.
Both transports take that time from `ecuio_engine_leave_wait_until`
(`core/src/request_engine.h`), so the bound is one rule. Meanwhile the
socket is read as the worker reads it: a First Frame gets its Flow Control,
so a segmented answer completes, and a whole answer goes to the engine,
never to a callback. A hard failure (a bus-off error frame, the interface
gone) ends the close at once, with no `10 01`. Then `10 01` goes out as a
Single Frame on each leaving channel, its answer still unread for the reason
the appendix of 2026-11-11 gives.
`SocketCanRequestTest.TheCloseWaitsForTheReplyStillOutBefore1001`,
`.AnAnswerThatNeverComesHoldsTheCloseToItsBound`,
`SessionControlTest.TheClosesWaitIsTheRequestsDeadlineWithinItsBound`.
It has run against the simulated bus only: a SocketCAN session that asks
needs an adapter whose driver offers one-shot mode (BENCH prep #32).

## Appendix: tester present beside the readings (2026-11-22)

Section 2 sends `3E 00` after a quiet `keepalive_ms`. Through an ELM327,
which asks one module at a time ([ADR-0015](0015-request-engine.md)'s
appendix of 2026-11-18), a due keep-alive ended the turn holding the
adapter, so with more modules in the session than a lap's exchanges fit
in the keep-alive time only `3E 00` went out and no value updated, while
the link read OK (the pacing model; no car run).

- **Any request keeps the session:** a request restarts S3 (section 2),
  so a channel with a row due sends the row, and tester present goes
  when nothing else is due (`ecuio_engine_due` asks it last) or, under the
  J2534 hold, at its gate before S3 (below).
  `keepalive_ms` says how soon tester present fills a quiet gap, not how
  often it goes.
- **Urgent:** a session is urgent at once while its entry is due, and once
  entered at `max(keepalive_ms, S3 - 1 s)` after its last request
  (`ecuio_engine_session_urgent_us`, `ECUIO_ENGINE_S3_MARGIN_US`). Only an
  urgent session ends another channel's turn (ADR-0015's note of
  2026-11-22), so a turn stays whole and every module meets its S3 at the
  hand-over.
- **A bare keep-alive gives way:** a channel whose only request due is a
  keep-alive not yet urgent (no rows, a focus that leaves it out, a held
  quiet channel between its steps) is passed over while another channel
  has something due, so a picked signal outranks an idle module's tester
  present.
- **Too late for S3:** a channel with nothing sent for
  `ECUIO_ENGINE_S3_LATE_US` (S3 less 250 ms) enters its session again and
  counts it lost (`session_lost`) in place of `3E 00`. A request that late
  (one ELM327 exchange through a slow adapter and its link) can reach the
  module after its S3 ran out, and a module back in the default session
  answers `3E 00` as well, so tester present would read as a session kept.
  The J2534 hold's session gate opens 300 ms before S3, before that time
  (a `static_assert` in `core/src/j2534_hold.h`).
- **A module that wakes:** a module whose `10 03` went unanswered while
  it was silent reads in default until a recovery, its extended-only DIDs
  refused; its first frame after a quiet spell
  ([ADR-0065](0065-car-sized-profile.md)'s appendix of 2026-11-21) enters
  the session again. So does one whose session reads entered when that
  frame comes S3 or more after its last: its session has lapsed or it
  reset, and a `7F xx 7F` while the channel is out of step (every wait
  run out) enters nothing again. Heard again within S3 it keeps the
  session, since a needless `10 03` would lock an unlocked level again.
- **The hold** ([ADR-0065](0065-car-sized-profile.md)'s appendix of
  2026-11-18) asks `ecuio_engine_due_session`, the session request alone,
  at its gate: a row in its place would pass the hold.
- **The simulated car:** `mock://sim?profile=<name>&sessions=1` gives a
  profile's modules the extended session (section 7), so the pacing model
  holds a session on many modules.
- **The figures** (the pacing model, `?session=03`, modules of four DIDs
  unless said, the median of the values' intervals and the longest gap):
  through the MX+, 14 modules at `keepalive_ms` 500 read every 1,164 ms
  (worst 1,171) where they took 2,884 (worst 5,231); 32 modules of two
  DIDs at 500 read every 1,311 ms where none had a value in 55 s; 32
  modules at 2000 read every 2,621 ms (worst 2,646) where they read every
  2,097 (worst 16,194); a pick of four DIDs beside 31 other modules in the
  session, about 106 ms. A slow clone's model
  (uncalibrated) reads 14 modules at 500 every 3,210 ms where nothing
  came. No session went past S3 or was lost in any shape; J2534 and
  SocketCAN keep their figures.

`RequestTurnsTest.ARowStandsInForTheKeepAliveOnEveryChannel`,
`.AStandInKeepsEachTurnWholeUntilItsSessionIsUrgent`,
`.EverySessionIsKeptWhenTheLapOutlastsS3`, `.AnUrgentSessionEndsAWalk`,
`.AKeepAliveWithNothingElseGivesWayToADueRow`,
`.APendingReplyPastTheUrgentTimeLeavesNoSessionKeptByMistake`,
`SessionControlTest.AKeepAliveTooLateForS3EntersAgain`,
`RequestQuietTest.AHeldChannelsKeepAliveGivesWayToTheLiveRows`,
`J2534HoldTest.AHeldChannelsSessionRequestGoesThroughOnlyNearS3`,
`PacingTest.ASessionIsEnteredOnEachOfSixModules`,
`.FourteenModulesInTheSessionKeepTheirLapThroughTheMxPlus`,
`.APickBesideThirteenModulesInTheSessionKeepsItsPaceThroughTheMxPlus`,
`SimAskTest.TheSessionsKeyGivesAProfilesModulesTheExtendedSession`. No car
has run it.

## Appendix: a session a module's signals declare (2026-11-28)

Section 1's `?session=03` is one of two ways into the session: a
signal file or a format 3 manifest may declare a module's session, in effect only
under a person's consent for the declaring part and while a signal on
the module is read ([ADR-0067](0067-declared-sessions.md)).
`?session=01` keeps every declaration inert, and `?keepalive_ms=` takes
a declared session as it takes `?session=03`. Sections 2 to 7 hold for
each module so entered.

Note of 2026-12-01:
`Elm327SessionTest.TheCloseWaitsForOrStopsTheReplyUnderWayBefore1001`
holds `.TheCloseWaitsForTheReplyUnderWayBefore1001` and
`.AReplyStillRunningAtTheCloseIsStoppedBefore1001` as its rows.

Note of 2026-12-01: `SessionControlTest.ADidRefusedInTheSessionIsDroppedAlone`
holds `.ADidRefusedInTheSessionWithTheProbeOffCostsOneEntry`,
`.AModuleWhoseReadsAllRefuseStillFallsBack` and
`.AReadAskedAgainAfterAnEntryCountsOnceTowardTheSweep` as rows;
`SessionControlTest.SeveralHeldDidsEachDropAlone` holds
`.TheEngineNeverSendsASessionItsListRefuses` and
`.TheClosesWaitIsTheRequestsDeadlineWithinItsBound`.

Note of 2026-12-01: the cases this record names were folded into fewer
cases, each old case a block of the new one under its own trace:
`PacingTest.ASessionIsEnteredOnEachOfSixModules` is part of
`PacingTest.FourteenModulesInTheSessionKeepTheirLapThroughTheMxPlus`;
`PacingTest.APickBesideThirteenModulesInTheSessionKeepsItsPaceThroughTheMxPlus`
is part of
`PacingTest.FourteenModulesInTheSessionKeepTheirLapThroughTheMxPlus`.

Note of 2026-12-04: each worker leaves the sessions after its loop with
`session->closed` already set, so nothing read then reaches a callback.
ELM327 finishes a command the stop cut off before typing `10 01`, since
typing into it loses the `10 01`; SocketCAN leaves `10 01`'s answer
unread, since the interface outlives the socket. A waking module re-enters
its session only when its `10 03` went unanswered or its last frame came
S3 or more before: a needless `10 03` locks an unlocked level again.
