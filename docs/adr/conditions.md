# Condition decisions

Conditions: named tests of a session that core judges on the worker, for alerts, triggered logging and markers.

## ADR-0063: Conditions: one model in core, stored as data and judged on the worker

**Status:** Accepted. Built: the loader, evaluator, signal, link and check terms (the frames check run live, the
note of 2026-12-24), recording, replay, the armed recorder, the focus keeping a condition's inputs, the app's
Alerts, and `ecuio_recording_evaluate` (a set judged over a recording's frames: `havne-cli info --conditions` and
Python's `ConditionSet.evaluate_recording`; the viewer's run is not built).

**Context:** Triggered logging, alerts and markers all ask "does this hold". The UI sees coalesced values and
`havne-cli` has no gauges, so judging belongs in core once. A worker allocates nothing per frame; signals arrive
at their own pace; a value at a level crosses it often; a recording is evidence and a replay must fire the same;
data, not code (iOS, ADR-0015); a condition never sends anything.

**Decision:**

- **Model.** A condition has a `key` (1 to 31 of `a-z`, `0-9`, `_`, unique), a `name` (1 to 40 bytes, through the
  formula guard), one to four terms joined by `all` or `any` (one level), timing and uses. Core keeps OFF or ON
  and a `STALE` flag. A term is exactly one of: a signal (`above`, `below`, `equals`, `differs` a number), a link
  (`not_ok`, `timeout`, `request_failed`, `hard_failure`), or a check (`gap`, `rate_drop`, `late_id`, `overflow`,
  `isotp`). A term compares only and holds no expression; arithmetic belongs to computed signals (ADR-0062).
- **References.** A signal term's reference is an ordered list of at most 8 of `id:<n>` and `key:<key>` (or
  `obd2.<name>`, read as that def's `id:`); the first the set provides is taken and nothing is searched. An ID
  from 20000 up names nothing; any other reference form refuses the file. Levels are in the signal's own decoded
  unit and the term names it (`unit`, byte for byte); a mismatch makes the term unavailable. Enumerations take
  `equals` and `differs`; text and hex signals take nothing. An unavailable condition is never judged and is
  reported with its reason.
- **Uses** are a closed list and none sends a request: `alert` (level `warning` or `danger`, `sound`, `banner`;
  core carries it, a front end shows it), `record` (`before` 0 to 60 s and `after` 0 to 600 s) and `mark` (a row in
  `markers.csv` at each firing). A condition with no use is still judged and reported.
- **Time** runs on the frames' session time. A sample holds until the next. `clear` (hysteresis) lies on the off
  side of the level. `for` and `clear_for` run 0 to 600 s. A term's age bound is `max_age` (0.1 to 60 s), else
  three times its signal's pace (the larger of the last gap and the running average, at least
  `ECUIO_VALUE_STALE_US`, at most 180 s). The join is three-valued: unjudged when no term is decisive and one
  cannot be judged. An unjudgeable condition keeps its state and gains `STALE`; a stale ON never turns OFF by age
  alone; `record` reads stale as OFF; only OFF to ON is a firing, so coming back from stale fires nothing.
- **Deadlines** (a hold's end, an input's age bound) are settled by the next frame at the deadline's own time,
  never by a clock, so a live session, a replay at any speed and a read of the recording give the same events. A
  wholly silent bus settles nothing until it speaks; link health reports silence within about a second.
- **Where it runs.** On the worker in the frame decoder, after the computed stage: frame callbacks, decode,
  judgment, recorder, values callbacks, then conditions callbacks. A decode allocates nothing (a prepared plan, a
  fixed event buffer, at most three events a condition a frame). Bounds: 256 KiB a file, 64 conditions, 4 terms
  each. A session decodes every frame while a set is attached. A swap is lock-free for the worker through
  pending and retired slots, with a generation in events and states; `ecuio_session_set_conditions` takes a new set
  between frames and refuses with `ECUIO_ERR_IN_USE` while a recorder is attached.
- **The file.** JSON `havne_conditions` 1, read by the strict signal-file reader (unknown key, wrong type or
  duplicate key refuses, naming line, column and key, never a path; `notes` and `x-` keys ignored), with a JSON
  Schema and a fuzz target. `checks` may set `gap`, `settle` and `rate_drop` once for the file. `above` or `below`
  needs a unit and `clear` on the right side of the level; `sound` or `banner` needs a level. What only a session
  settles is not refused but makes the condition unavailable. No condition ships switched on.
- **Link terms** judge only where the transport publishes link health (`j2534://`, `elm327://`, `socketcan://`);
  on `mock://` and `replay://` they bind `ECUIO_CONDITION_WHY_NO_LINK`. A silent session start reports
  `ECUIO_CONDITION_WHY_NOT_RECEIVED` for a signal it does not get.
- **ABI.** `ecuio/conditions.h`, all additive: `ecuio_condition_set_load` and `_free` (a refusal is
  `ECUIO_ERR_INVALID_ARGUMENT` with words in `ecuio_last_error_detail()`), getters for the set, a condition and a
  term (fixed structs with no pointer, sizes pinned by static asserts on both pointer widths),
  `ecuio_condition_set_resolve` (the bind with no session), `ecuio_session_set_conditions`, a conditions callback
  and queue kind, `ecuio_session_get_condition_states` (published under a lock taken only when one changes),
  `ECUIO_RECORD_ARMED`, and the reader's condition calls. No event is delivered at close.
- **Recording.** A recording of a session with conditions holds `conditions.json`, a header line
  `conditions  conditions.json,<SHA-256>`, `cond  <key>,<on|off>,<flags>,<value>,<term>,<host_us>,<t_us>` lines
  stamped at the event's own time, and `markers.csv` rows for `mark`. Events ride in their frame's record and a
  record that does not fit carries them to the next, counted in `drop` lines (`events_lost`).
- **Replay.** A `replay://` session with the recording's `signals.json` and `conditions.json` attached fires the
  same events at any `speed=`; front ends attach the copy while its hash matches the header unless the user names
  another set. Link terms never fire on a replay. A window begun mid-session replays with every condition OFF and
  stale.
- **Armed recorder.** `ECUIO_RECORD_ARMED` writes nothing until a `record` condition turns ON; the ring is the
  pre-roll, holding records only as old as the longest `before`. Each window is its own folder (a whole recording
  with `trigger` and `condition  <key>,on` header lines), the union of the `record` conditions ON, ending `after`
  seconds past the last turning OFF or stale. An armed recorder that never fired leaves nothing on disk. The
  attach needs a condition that records. Record sessions, a log and armed exclude each other.
- **The focus** never parks a request that carries an attached, enabled condition's input (amends ADR-0056 section
  2); a computed input counts as the signals it reads. Attaching a set that would put more than
  `ECUIO_PROFILE_MAX_REQUESTS` in the rotation is refused with nothing changed.
- **Alerts in the app.** Theme gains warning and danger roles held to the contrast tests, never separated by hue
  alone. A gauge or Live row of an ON alert draws in the level's role. The banner is a band in the page, never a
  `Popup`, shown at least 3 s, danger above warning, with a stale alert's band saying nothing fresh has been
  read. Sound is one short tone per firing on the alarm stream (Android through `ToneGenerator`), one beep for
  warning and two for danger, at most one per condition in 5 s. An alert from a gauge is a copy of the zone's
  level with `clear` 2 % of the range back. DISCLAIMER.md says an alert is an aid and never replaces the car's
  own warnings.
- **Front ends.** `havne-cli`: `stream --conditions` (a `conditions` line, then `condition` lines; the `end` line's
  `conditions_dropped` counts lost changes), `log --conditions [--armed]`, `conditions check <file> [--signals f |
  --profile name | --plugin pkg]`. Python: `ConditionSet`, `session.set_conditions`, events through the pull queue,
  `Recorder(armed=True)`. Neither has color, banner, sound or an editor.

**Why:** One evaluator on the worker gives the app, `havne-cli` and Python identical events and lets a replay be
held to what fired live; settling deadlines at their own frame time is what makes that repeatable. Stale keeps
state with a flag (a third state burdens every consumer; stale-as-OFF re-fires slow alerts). Refused: judging in
each front end, a separate thread, a host-clock tick, conditions as computed signals (a program keeps no state),
an expression inside a term, conditions inside signal files, code in a sandbox, a focus that parks a condition's
inputs, alerts that latch until acknowledged, and an alert bound by reference to a gauge's zone.

**Note (2026-12-24), the live checks (step 6b): designed, not built.** A check term is judged from the frames
check ([ADR-0049](recordings.md) section 6) run on the session's frames, and the same detector gives `stream` its
anomaly lines. This note fixes the terms, where the detector lives, the ABI and the tests; the build is its own
task, and a check sends nothing.

- **One detector.** `ecuio_check::checker` moves from `core/src/recording/recording_check.h` to
  `core/src/frame_check.h` with its rules and thresholds unchanged, over a store it is given. The recording check
  keeps its growing map and its `link` and `asleep` lines. A session gives a table of 512 IDs sized at the attach
  (about 110 KB by estimate, held only while the detector runs), so a new ID costs the worker no allocation; an
  ID past the table is not judged and is counted. The findings are `ecuio_check_finding_t`, live and read back.
- **Deadlines, so a run opens while it is under way.** Read back, a run is known at the frame that ends it, which
  is no use live: a module that stops answering never ends its drop. The detector keeps a deadline for each run:
  the bus's last frame plus `gap`, and an ID's last frame plus `rate_drop` times its median (100 ms at least,
  once 16 intervals are judged). The next frame of any ID settles each deadline before it at the deadline's own
  time, as the evaluator settles a hold, so the same frames give the same findings at any speed. A run is given
  twice: when it opens (`ECUIO_CHECK_FINDING_OPEN`, `at_us` its start) and when it settles, as now. An ID's
  deadline that falls in a whole-bus quiet waits for the quiet's end: void if the quiet passes `gap` (it is the
  gap's), else opened at its own time. A gap or a sleep that opens settles every drop under way at the quiet's
  start.
- **What the recording check gains from it.** `ecuio_recording_check` passes on settled findings only, so its
  callers read what they read now, with two additions: an ID that stops and never returns, and an ID that
  stopped before a whole-bus gap, are rate drops (each was nothing). The build names the goldens that move.
- **A term's truth.** `gap`: from the deadline to the next frame. `rate_drop`: while any ID's drop is open.
  `overflow`: from the first frame flagged `OVERFLOW` to the first that isn't. `late_id` and `isotp` (a
  consecutive frame out of order, a first frame cut short by the next message) are instants: each holds its term
  true for 1 s (`ECUIO_CHECK_INSTANT_US`), a burst within it one stretch, so an alert shows, `for` under a second
  can hold and an armed window is `before`, the second and `after`. A first frame nothing follows is the
  recording check's at the file's end and no live event. ON is stamped at the deadline, never at the finding's
  start, so events never go back in time; the finding carries the start.
- **Where it runs.** On the worker, in the frame decoder ahead of the evaluator's judgment: frame callbacks,
  decode, detector, judgment, recorder, values callbacks, conditions callbacks, findings callbacks. Each open or
  close is a change of a check term's truth at its own time and is judged as a change of the link is (every hold
  and age bound before it first), so a frame's events stay in time order. `ecuio_session_dispatch_link` gives the
  detector the change's time, which settles a gap on a silent bus where the transport publishes link health; on
  any other session a gap's ON and OFF come together at the frame that ends it, and "quiet right now" stays the
  link term's. Time is the frames' session time on the evaluator's clock. The detector runs only while an
  attached set has a check term it can judge or findings are switched on. The evaluator's event buffer grows
  past three a condition a frame, sized at the build and held to none dropped by the fuzz target.
- **What a session knows that a file doesn't.** A sleep (the rise of `ecuio_clock_slept_us` since the frame
  before) comes out of a quiet and voids the deadlines in it. A change of what the session asks (a focus, a scan
  step, a re-walk, a set keeping its inputs) restarts `settle` and every ID's median, since the rotation sets
  each ID's pace; the focus's minimum time between sweeps is added to `gap`, as the recording check adds it. A
  `replay://` session runs the detector on its frames with the recording's `asleep` lines as its sleeps.
- **Which sessions.** `gap`, `rate_drop`, `late_id` and `overflow` bind on every session. `isotp` binds where the
  transport hands ISO 15765-4's IDs as they crossed the bus (a flag set at its attach, as `judges_link` is) or a
  replay's source says its frame flags are complete; elsewhere it stays `ECUIO_CONDITION_WHY_NO_CHECK`.
- **Thresholds.** The attached set's `checks` while it has a check term; else those given to
  `ecuio_session_set_checks`. One detector a session, one set of thresholds, said in the `conditions` line.
- **ABI, append-only.** `ECUIO_CHECK_FINDING_OPEN` (0x4) on a finding and `ECUIO_CHECK_IDS_FULL` (0x8) on a
  summary. `ecuio_session_set_checks(session, options)` switches findings on with no set (NULL: off);
  `ecuio_register_checks_callback` and its unregister take a frame's findings in one call under the frame
  callback's contract; `ECUIO_QUEUE_CHECKS` (4) is their pull queue; `ecuio_session_get_check_summary` fills an
  `ecuio_check_summary_t`. An event of a check term carries the finding's ID in `arbitration_id` (0 today), its
  kind in `code`, and its flags (whole bus, extended) in `reserved0`, which stays zero for every other term.
  `ECUIO_CONDITION_IDS_FULL` (0x20) joins a state's flags. No struct changes size, no value is renumbered, and
  the file format, its schema, `ecuio_check_options_t` and the `cond` line stay as they are.
- **Front ends.** `stream --conditions` and Python get check terms with no new line or call.
  `stream --anomalies` prints one `anomaly` line a finding with `info --check`'s keys and `open`, and counts
  lost ones on the `end` line (additive in schema 1); Python gains `session.set_checks` and the queue kind. The
  app's Alerts page lists a check term as any other. The line's exact keys are the `stream` task's.
- **Tests, on the simulator.** `havne-cli sim` on `vcan0` with `seed=`, so each count repeats:
  - `rate_drop`: two modules, `faults=late:20@7E9` and `checks.rate_drop` 2: one drop every twentieth reply,
    its events naming 7E9 and none 7E8; `silent:20@7E9` the same through the tester's timeout.
  - A drop that never ends: two testers each asking one module while a listening session watches, one tester
    ending first. The drop opens at its deadline and stays ON, and an armed recorder's window opens `before`
    ahead of it. If two testers prove flaky the simulator gains a fault that ends a module after n replies.
  - `gap`: `faults=silent:5` with `checks.gap` under the tester's timeout: ON at each deadline, OFF at the next
    reply, no `rate_drop` inside it. A clean run of an armed recorder leaves nothing on disk.
  - `isotp`: `faults=bad_sequence:<n>` on a multi-frame reply, read by a listening SocketCAN session: one
    stretch a broken reply; `stalled:<n>` gives none; the requesting session's term reads `NO_CHECK`.
  - `late_id`: a listener started before a second tester; none on a requesting session whose focus adds a module.
  - `overflow`, a sleep, and the table's 513th ID: fixtures through `replay://` and the detector's unit tests.
  - One detector, three ways: a simulator session recorded with a set of check terms, its replay at
    `speed=max`, and `ecuio_recording_check` of the folder. The events equal the `cond` lines; the session's
    settled findings equal the check's by kind, ID, count and order (the session's on session time, the check's
    on `host_us`). `fuzz_recording` feeds each row to both stores and holds their findings equal.
  - `CoreTest.WorkersAllocateNothingPerFrame` with check terms attached, a set swapped under frames for the
    sanitizers, `bench_ab`'s load A/B (a cost past 5 % of the saturated mock is a reason to rework), `c_abi`
    offsets, the exports test, the regenerated Python declarations and `havne-cli` goldens for each line.
- **Refused:** a second detector in `stream` or a front end; anomaly lines made from condition events (a term
  that is ON hides the next ID's drop); ON stamped at a finding's start (events would go back in time); an
  instant as ON and OFF at one time (the evaluator joins changes at one time into one event, so nothing would
  fire); a clock tick for a silent bus; a threshold or an ID of a term's own (a file format step); a table that
  grows on the worker; a receive timeout as a new ISO-TP rule (the check has none).

**Note (2026-12-24), the live checks built.** Built as the note above gives them, with these choices of the build:
- A drop under way when a gap or a sleep opens settles at the quiet's start, so a recording check gives a drop
  before the gap that ends it, where it gave it after; a drop that never returns ends at the last frame of the
  bus with a count of 0. The recording check passes on settled findings alone; its goldens kept their lines.
- A replay's sleeps are not read yet: a replay judges its `asleep` stretch as a gap, as it did before.
- `isotp` binds on a listening SocketCAN session alone. A replay's `complete` frame flags say every frame was
  kept, not that the frames crossed the bus as they were sent (an ELM327 or J2534 recording's replies are
  reassembled), so a replay binds it `ECUIO_CONDITION_WHY_NO_CHECK`.
- A set the worker takes, at a frame or at a change of the link, starts its check terms from the detector's
  state then, its ID and flags included, so a set attached while a gap or a drop is open reads ON at once.
- The C API's contract. `ecuio_session_set_checks` may be called at any time before the close; NULL switches
  findings off. While a condition the session can judge has a check term, the set's thresholds run and the
  call's wait until the set goes. Findings come on the worker, a frame's or a link change's in one call, under
  the frame callback's contract. `ECUIO_CHECK_SESSION_IDS` is the IDs the session's table judges; an ID past
  it is counted and not judged, and sets `ECUIO_CHECK_IDS_FULL` on the summary and `ECUIO_CONDITION_IDS_FULL`
  on each available condition with a check term. A finding with `ECUIO_CHECK_FINDING_OPEN` is a run's open;
  its settle comes again without it. An event's `code` is a link term's link state or a check term's kind,
  `arbitration_id` and `reserved0` a check term's finding ID and flags; each is 0 for any other term. A header
  comment is refused by `comment_check.py`, so the contract lives here.
- `stream --anomalies` writes an `anomalies` line with the thresholds in force (`source` says whether the set's
  checks or the defaults), then an `anomaly` line a finding with `info --check`'s keys and `open`; the `end`
  line's `anomalies_dropped` counts those with no line.
- The unregister is `ecuio_unregister_checks_callback`, idempotent as the other unregisters are.
- The vcan cases are `CheckTermBusTest`'s (`rate_drop` through `late:20@7E9`, `isotp` through `bad_sequence`
  and the requesting session's `NO_CHECK`); the detector's own cases are `LiveCheckTest`'s and the session's
  `ConditionCheckTest`'s, on frames dispatched with their own times. The armed recorder, gap and late-ID vcan
  cases and the three-way equality are not built.

**Note (2026-12-26), a set judged over a recording built.** `ecuio_recording_evaluate` (`conditions.h`) runs the
session's evaluator over a recording's `frames.csv` with these choices:
- One call over the recording's folder, not a handle: it reads the rows with `ecuio_recording_read_frames`,
  decodes each as the frames reader does (the session's decoder, core's ISO-TP for frames as they crossed the
  bus) and judges it at the frame's own session time, so a deadline settles at its own time with the next frame
  and the events are the ones the session gave. No session is touched and nothing is written.
- A link term and a check term bind nothing (unavailable, no event), as on a replay; every condition starts OFF
  and stale and the end gives no event. An event's condition is its index in the set, its generation 0.
- Events reach a callback on the caller's thread before the call returns; a nonzero return stops the run with
  `ECUIO_ERR_CANCELED`. `ecuio_recording_evaluation_t` (64 bytes, `reserved` for growth) holds the counts so far
  whatever the outcome.
- `havne-cli info --conditions` decodes the frames as `view --frames` does; Python's
  `ConditionSet.evaluate_recording` takes its signals as `resolve` does. The viewer's run is not built.
