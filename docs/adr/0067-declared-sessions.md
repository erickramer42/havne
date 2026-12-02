# ADR-0067: A module's session declared by its signals

- **Status:** Accepted; built for v0.9.1. Run against the fakes, the
  simulated ECU and `mock://` only, not on a car.
- **Date:** 2026-11-28.
- **Builds on:** [ADR-0060](0060-extended-session-reads.md) (the
  built-in session step: `10 03`, `3E 00`, `10 01`, refusal, loss and
  the re-entry bound); [ADR-0065](0065-car-sized-profile.md) (the pick
  drives the rotation and the open modules; a vehicle's parts merged
  into one set); [ADR-0066](0066-conversation-tier-and-write-gates.md)
  (the consent store, a plugin's fingerprint and publisher block, the
  consent gate); [ADR-0051](0051-signal-files.md) (signal files);
  [ADR-0046](0046-simulated-ecu.md) (the simulated ECU);
  [ADR-0049](0049-recordings-in-core.md) (recordings).
- **Amends:** ADR-0060 section 1 ("`?session=03` ... and only
  uds-generic takes it"): a module's own signals may ask the session
  too, under the rules below; and DISCLAIMER.md's sentence on the
  extended session, changed in the same commit.

## Context

Many modules answer some DIDs only in the extended diagnostic session.
ADR-0060 enters it for every module a session reads when the address
says `?session=03`. A vehicle's plugin knows which of its modules need
it, and a person picking a vehicle shouldn't have to type a URI key
that then reaches every module, the engine ECU included.

Letting a file's one word send `10 03` to a car is a change to the
car's state on a third party's word. So the declaration needs the same
gate as every other request that changes a module's state: a person's
consent, in the one consent store. It also has to stay out of the way
of OBD's own services, which are the default session's.

## Decision

### 1. The declaration

- An ECU entry in a signal file of any format, and in a plugin manifest
  of format 3 only (beside its publisher block), takes
  `"session": "default"` or `"extended"`. Nothing else is accepted.
- The ABI: `ecuio_channel_decl_t.session` (`ECUIO_CHANNEL_SESSION_NONE`
  0, `_DEFAULT` 1, `_EXTENDED` 3) and three reserved bytes;
  `ECUIO_VALIDATE_ERR_CHANNEL_SESSION` (-27);
  `ecuio_signal_module_t.session`; Python's `Module.session`.
- `ecuio_plugin_wrap` and `ecuio_plugin_put_variant` refuse a signal
  file that declares a session, in words naming the module and saying
  only a format 3 plugin carries it.

### 2. When parts disagree: an explicit `default` wins

A module is asked the extended session only when at least one part
declares `extended` and no part declares `default`. With two values the
rule is complete and has no order in it, so every front end gets the
same answer from the same parts, and it errs toward less traffic. The
merge notes it: `ECUIO_NOTE_SESSION_OVERRULED` (9) names the part that
said `default` and counts the overruled part's signals on the module.
The merged set's text keeps the chosen session, and for a module asked
the extended session its `session_parts`; each part's entry names its
`fingerprint` (an own file's is the SHA-256 of its bytes). Older merged
files load without either key.

### 3. What makes a declaration take effect

Judged at the attach for each module (`ecuio_declare_sessions`), then as
the session runs:

| Condition | When it fails (`session_idle`) |
|---|---|
| A person consented to a part declaring `extended` on the module | `not-allowed` (1) |
| No part declares `default` on it | `default` (2) |
| The set reads no OBD Service 01 signal from the module | `standard` (3) |
| The address doesn't say `?session=01` | `off` (4) |
| A signal on the module is in the rotation | `not-read` (5) |
| No OBD-service item is pending on it, no clear step runs on it | `obd-item` (6), `retry` (7) after a clear |

- **Consent.** A declaration with no consent is inert: the module reads
  in the default session. Consent is a record in the consent store
  (ADR-0066) for the declaring part's fingerprint: a plugin variant's
  file carries its plugin's fingerprint when the plugin names a
  publisher; a user's own file is recorded by the SHA-256 of its bytes
  (`ecuio_consent_store_give_file`, `ECUIO_CONSENT_RECORD_FILE`), and
  is refused unless it loads as a signal file and declares an extended
  session. Create lists the prints a session's declarations take
  (`ecuio_session_declared_prints`); `ecuio_session_apply_consent` allows
  each module whose declaring part has a record. Every run only reads
  the store; consent is given in the app or by `havne-cli plugins
  consent`, and withdrawn there (`--withdraw-file <fingerprint>` for a
  file's record). The fingerprint names a record; it is no signature
  check. A `vcan` link and the test door need none, as for a
  conversation.
- **The standard signals' module.** A module the set reads a Service 01 signal from never
  enters a declared session: inert with a note
  (`ECUIO_NOTE_SESSION_STANDARD`, 10), never a refusal. With obd2's base
  in every app vehicle's set, a declaration on the engine pair is inert
  in the app; through the CLI, Python or the C API, a set without obd2
  honors it.
- **The off switch.** `?session=01` keeps every declaration inert for
  the session. `?session=03` asks the session of every module, as
  ADR-0060 says, whatever is declared. A functional channel never takes
  a declared session.
- **`?keepalive_ms=`** sets the tester-present interval for a declared
  session as for `?session=03`; with neither it is BAD_URI.

### 4. Entered and left by what is read

- A module enters its declared session when the first signal on it
  enters the rotation (a tick, a gauge, an alert, a log's column), and
  leaves with one `10 01` when the last one leaves, the module staying
  open. A module open only for the emissions probe, a Diagnostics visit
  or a clear enters nothing.
- **OBD's services are the default session's.** An OBD-service item
  (`01` to `0A`: the diagnostics list, identification's `09` items, a
  clear's `01 0C`, `01 0D` and `04`) that an open, a front end or a
  clear asks on an entered module sends `10 01` first; the module's rows
  wait, neither asked nor dropped, and it enters again once no such item
  and no clear step is left. An open's OBD items go before its first
  entry. Core's own re-asks (a rescan, a quiet module waking) wait inside
  the session for the next leave. UDS reads (`22`, `19`) stay inside.
- **After a clear,** some modules reset or refuse `10 03` for a while.
  A refused or unanswered re-entry is asked again after 2 s; each
  refusal after that counts a loss in ADR-0060's window and waits 2 s
  again, and `ECUIO_SESSION_LOSSES_MAX` abandons. Pressing Clear never
  leaves the gated signals refused for the drive.
- A conversation's entry (ADR-0066) takes a module over from its
  declaration and waits, as the declaration does, until no OBD item is
  left. Refusal, loss and the close are ADR-0060's, for each module.

### 5. Where a session's state shows

- **The support report** gains `session_source` (`ECUIO_SESSION_SOURCE_*`:
  none, the URI, the set, a conversation) and `session_idle`
  (`ECUIO_SESSION_IDLE_*`, section 3's table), so every front end words
  a module's line from core's value.
- **`havne-cli`'s `session` line** gains `from` (`none`, `uri`, `set`,
  `conversation`) and `idle` (`none`, `not-allowed`, `default`,
  `standard`, `off`, `not-read`, `obd-item`, `retry`) as its last keys,
  schema 1's growth. A run with a declaration and no record reads on in
  the default session with one line on standard error.
- **A recording** names in its header each module whose extended session
  may be asked at the attach (`session  <rx>,03`: `?session=03`, or a
  declaration in effect), and writes a timed `session` line at each
  change: `entering`, `entered`, `lost`, `refused` and `abandoned` with
  the code, `unanswered`, `left`. A folder export keeps both; the reader
  passes them by.

### 6. `mock://` and the simulated ECU

- `mock://` honors a declaration under the same consent: with the part
  allowed, the declared module is in its session for the session's life
  and its gated DIDs answer; without it they are refused `7F 22 31`, as a
  car's would be, and the module's report says why. `?session=01` is the
  off switch there; `?session=03` is refused.
- The simulated ECU's node for a declared module takes `10 03` and
  refuses its DIDs outside the session (`7F 22 31`; `gated=7f` for
  `7F 22 7F`); `faults=sessionlost:<n>` and `sessionrefused:<n>` strike a
  chosen module. The sim and the mock share one rule for which DIDs a
  declared module gates.
- The example car's transmission declares the extended session, and one
  of its signals reads only there.

## Alternatives considered

- **The declaration alone sends it**, shown on the pages and in the
  Log. A plugin installed today would change a module's session at its
  next connect, possibly on the road, on a third party's word.
- **A URI word (`?session=declared`).** A script or the app would type
  it with no person behind it: nobody's word.
- **Entered at the module's open.** The emissions modules are open at
  every connect, so a declared one would be held from every connect,
  read or not.
- **The latest part wins, the user's own last.** The answer depended on
  the caller's order, which only the app knows: through the CLI a
  plugin listed after the own file turned its `default` into
  `extended`.
- **The engine pair allowed, the standard signals outranking it.** New
  engine logic on the path every dashboard uses, for a case no car has
  shown yet.
- **`mock://` entering with no consent, or never.** The demo would show
  a reading a car wouldn't give, or never show the gated one at all.

## Consequences

- One gate for `10 03` from a plugin's data, the same store and words
  as a conversation's; a declaration nobody allowed changes nothing on
  the bus.
- The traffic a car sees follows what the user reads: no session
  request on a module nothing reads.
- A Diagnostics read or a clear on a held module pauses its gated
  values for a moment, with `10 01` before and `10 03` after.
- A module the standard signals are read from never takes a declared
  session, so in the app the engine ECU's declaration is inert.
- Consent given while connected takes effect at the next connect.
- A refusal stands for the Havne session (ADR-0060), so an untick and a
  tick again don't ask a module that refused, except after a clear.

## To measure

- A declared module entering, holding and returning on a car, two or
  more held at once (modules other than the engine ECU while obd2 is
  read).
- A Diagnostics read and a clear on a held module on a bus with a
  listener: `10 01`, the items, `10 03`.
- Service 01 answered inside the extended session on more than one car,
  the condition for letting the engine ECU take a declared session.
