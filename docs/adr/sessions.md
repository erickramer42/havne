# Session decisions

How a module is read in its extended diagnostic session, and how its signals declare that session.

## ADR-0060: Reads in the extended session, one built-in step

**Status:** Accepted. Amends ADR-0015 section 3's "session control stays out of scope". Run against the fakes
and the simulated ECU only.

**Context:** Many modules answer some DIDs only in the extended session (`10 03`); in default they read
`7F 22 31` or `7F 22 7F`, so a scan counts them refused. The conversation tier would need a WASM runtime for it.

**Decision:**
- `?session=03` enters the extended session; `?session=01` or no key sends no session request; other values are
  BAD_URI. Only `profile=uds-generic` takes it. `?keepalive_ms=` (500 to 4500, default 2000) sets how long a
  channel goes without a request before tester present and needs `?session=03` or a declared session (ADR-0067).
  `j2534://`, `elm327://`, `socketcan://` take both keys; `mock://` and `replay://` refuse them.
- Each channel's one-shot sends `10 03` before anything else (`ecuio_engine_session`); `7F 10 78` extends to
  P2*. A refusal or no answer leaves the channel reading in default with the code kept and never fails the
  connect; a refusal stands for the session; an unanswered entry is asked again at a link recovery.
- Tester present: S3 is 5 s (`ECUIO_ENGINE_S3_US`). Any request resets it; a channel idle for `keepalive_ms`
  sends `3E 00`, never `3E 80` (the reply keeps link health and one-outstanding whole), and a bare keep-alive
  gives way to other channels' rows. A channel idle for `ECUIO_ENGINE_S3_LATE_US` (S3 less 250 ms) enters again
  and counts a loss in place of `3E 00`; the J2534 hold's session gate opens 300 ms before S3, an event of a held
  channel's own (`core/src/j2534_hold.h`, `ecuio_engine_due_session`).
- A `7F <sid> 7E` or `7F <sid> 7F` to another request means the session was lost: `10 03` again, and the
  request asked again first (a one-shot goes back unasked). The same code from that request again before it has
  answered is its own answer: it drops with the probe on (`ECUIO_DROP_ACCESS`) and the first loss is given back
  once; 7E drops nothing; with the probe off one request is remembered per channel. `ECUIO_SESSION_LOSSES_MAX`
  (3) losses within `ECUIO_SESSION_LOSS_WINDOW_MS` (60 s) abandon the session (`ABANDONED`, reads in default);
  losses to silence, S3 or a recovery do not count. A waking module re-enters only when its `10 03` went
  unanswered or its first frame after a quiet spell comes S3 or more after its last.
- A close sends `10 01` on each channel that entered, after the worker's loop ends with `session->closed` set,
  waiting for the module within one bound. J2534: at most 200 ms (`J2534_CLOSE_US`); a request out is read for
  until answered or 100 ms, then `10 01` and its `50 01` or `7F 10` for 100 ms, before the filters stop. ELM327:
  a cut reply is read to its prompt (a running one stopped with one space), `10 01` is sent, once more if
  answered `STOPPED`, each read ending 1 s after its send, the whole within 2 s (`ELM327_CLOSE_MS`). SocketCAN
  waits as J2534 does (`ecuio_engine_leave_wait_until`), answers Flow Control, writes `10 01` as a Single Frame
  and leaves its answer unread. A hard failure ends a close at once.
- Allow-list: `ecuio_engine_session_request_allowed` names the only session requests sent (`10 03`, `10 01`,
  `3E 00`), built only through it; `ecuio_engine_service_allowed` is unchanged (0x10 and 0x3E never enter a
  rotation, def or one-shot list). A `static_assert` pins never `10 02`, `10 04`, `3E 80`, 0x27, 0x2E, 0x2F, 0x31,
  0x14, 0x11. A conversation plugin opens a session through the tier's `begin`, and the built-in step does not
  run on a module it holds. Havne sends no write, routine or security request in the session.
- The report is append-only in `ecuio_channel_support_t`'s reserved room (size 152 kept, offsets
  static-asserted): `session_asked`, `session`, `session_state` (`ECUIO_SESSION_STATE_*`: 0 NOT_ASKED, 1 ENTERING,
  2 ENTERED, 3 REFUSED, 4 UNANSWERED, 5 ABANDONED), `session_nrc`, `session_entries`, `session_lost` (saturating
  at 65535); `ECUIO_SUPPORT_EXTENDED` (0x20) while reading extended. `havne-cli` `stream` and `log` write a
  `session` line per module on each change, Python has `Session.session_state(channel)`, and the activity log
  words each session; none is written without `?session=`.
- The simulated ECU's engine node and the fakes' ECU answer D200 to D203 only in the extended session; a second
  module has none (`7F 10 12`, `ECUIO_FAKE_SESSION_NRC`) unless `sessions=1`.

**Why:** Refused: failing the connect when one module refuses (a body module usually has none); tester present
with the suppress bit (a request with no reply for link health to special-case); waiting for the conversation tier.

## ADR-0067: A module's session declared by its signals

**Status:** Accepted. Amends ADR-0060 section 1 (a module's own signals may ask the session) and DISCLAIMER.md's
sentence on the extended session. Run against the fakes, the simulated ECU and `mock://` only.

**Context:** A plugin knows which modules need the extended session, but a file's word sending `10 03` changes a
car's state on a third party's word, so it needs a person's consent and must stay out of OBD's own services.

**Decision:**
- An ECU entry in a signal file of any format, or a plugin manifest of format 3 only, takes
  `"session": "default"` or `"extended"`. ABI: `ecuio_channel_decl_t.session` (`ECUIO_CHANNEL_SESSION_NONE` 0,
  `_DEFAULT` 1, `_EXTENDED` 3), `ECUIO_VALIDATE_ERR_CHANNEL_SESSION` (-27), `ecuio_signal_module_t.session`,
  Python's `Module.session`. `ecuio_plugin_wrap` and `ecuio_plugin_put_variant` refuse a file declaring one.
- An explicit `default` wins: a module is asked only when some part declares `extended` and none `default`. The
  merge notes it (`ECUIO_NOTE_SESSION_OVERRULED`, 9); the merged text keeps the session and `session_parts`, each
  part naming its `fingerprint`.
- A declaration takes effect, judged at attach (`ecuio_declare_sessions`) and as the session runs, only when all
  hold; the first failing is `session_idle`: consent for the declaring part (`not-allowed`, 1); no part declares
  `default` (2); the set reads no OBD Service 01 signal from the module (`standard`, 3); the URI does not say
  `?session=01` (`off`, 4); a signal on the module is in the rotation (`not-read`, 5); no OBD-service item pending
  and no clear step running (`obd-item`, 6; `retry`, 7 after a clear).
- Consent is a record in the consent store (ADR-0066) for the declaring part's fingerprint: a plugin's when it
  names a publisher; a user's own file by the SHA-256 of its bytes (`ecuio_consent_store_give_file`,
  `ECUIO_CONSENT_RECORD_FILE`), refused unless it declares an extended session. `ecuio_session_declared_prints`
  lists prints and `ecuio_session_apply_consent` allows each module whose part has a record. Runs only read the
  store; consent is given in the app or by `havne-cli plugins consent`, applies at the next connect, and names a
  record with no signature check; `vcan` and the test door need none.
- A module the set reads a Service 01 signal from never enters a declared session (inert, note
  `ECUIO_NOTE_SESSION_STANDARD`, 10), so in the app the engine pair's declaration is inert. `?session=01` keeps
  every declaration inert; `?session=03` asks every module whatever is declared; a functional channel never takes
  one. `?keepalive_ms=` applies as for `?session=03`.
- A module enters when the first signal on it enters the rotation and leaves with one `10 01` when the last
  leaves; one open only for the emissions probe, Diagnostics or a clear enters nothing. OBD services `01` to `0A`
  asked on an entered module send `10 01` first, its rows waiting neither asked nor dropped, and it enters again
  once no item or clear step is left; UDS reads (`22`, `19`) stay inside. After a clear a refused or unanswered
  re-entry is asked again after 2 s, each later refusal counting a loss in ADR-0060's window. A conversation's
  entry (ADR-0066) takes a module over and waits likewise.
- The support report gains `session_source` (`ECUIO_SESSION_SOURCE_*`: none, URI, set, conversation) and
  `session_idle` (`ECUIO_SESSION_IDLE_*`); `havne-cli`'s `session` line gains `from` and `idle` last. A
  recording's header names each module whose extended session may be asked (`session  <rx>,03`) and writes a
  timed `session` line at each change.
- `mock://` honors a declaration under the same consent (without it the gated DIDs read `7F 22 31` and the
  report says why; `?session=03` is refused there). The simulated ECU's node takes `10 03` and gates its DIDs
  (`faults=sessionlost:<n>`, `sessionrefused:<n>`); sim and mock share the gating rule.

**Why:** One gate for `10 03` from a plugin's data, in the same store as a conversation's, with traffic that
follows what the user reads. Refused: the declaration alone sending it (a plugin installed today would change a
session on the road); a URI word `?session=declared` (nobody's word); entry at the module's open (emissions
modules open at every connect); latest part wins (depends on the caller's order); the engine pair allowed (new
engine logic on the dashboards' path for a case no car has shown). Still to measure on a car: a declared module
entering, holding and returning, and Service 01 answered inside the extended session on more than one car.
