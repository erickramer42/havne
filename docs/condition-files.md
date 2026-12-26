# Condition files: writing your own conditions

A condition is a named test of a session: "the coolant is above 110",
"full throttle past 2500 RPM", "the link dropped". A condition file is a
JSON file of them that the app, `havne-cli` and the Python package read
alike, with no code in it. The reasons behind each rule are in
[ADR-0063](adr/conditions.md). The core entry points are
`ecuio_condition_set_load` and `ecuio_session_set_conditions`. The app's
Settings, Alerts page reads and writes this file.

## A first file

```json
{
  "havne_conditions": 1,
  "name": "Daily driver",
  "conditions": [
    {
      "key": "coolant_high",
      "name": "Coolant high",
      "when": { "signal": ["obd2.coolant"], "unit": "°C",
                "above": 110, "clear": 105 },
      "for": 2,
      "alert": { "level": "danger", "banner": true },
      "mark": true
    }
  ]
}
```

When `obd2`'s coolant temperature has been above 110 deg C for two
seconds, the condition turns ON, as a danger alert with a banner and a
marker in the recording; it turns OFF at 105 or below.

## The file

| Key | | |
|---|---|---|
| `havne_conditions` | required, first | The format's version: `1`. |
| `name` | optional | The file's name, 1 to 63 bytes. |
| `checks` | optional | Thresholds for the file's check terms, below. |
| `conditions` | required | A list of 0 to 64 conditions. |

`notes` (a string) is allowed in every object, and a key starting `x-`
is a tool's own: the loader skips both. Any other key refuses the file.

## A condition

| Key | | |
|---|---|---|
| `key` | required | The stable name: 1 to 31 of `a`-`z`, `0`-`9` and `_`, once in the file. `havne-cli`'s lines and a recording's lines name a condition by it. |
| `name` | required | The name shown, and its marker's label: 1 to 40 bytes, once in the file, not starting with `=`, `+`, `-`, `@`, a tab or a CR. |
| `enabled` | optional | `false` keeps the condition in the file and judges nothing. |
| `when` | required | One term, or `all` or `any` over 1 to 4 terms. |
| `for` | optional | The terms stay true this many seconds before the condition turns ON: 0 to 600, 0 when left out. |
| `clear_for` | optional | They stay false this many seconds before it turns OFF: 0 to 600. |
| `alert`, `record`, `mark` | optional | Its uses, below. A condition with none is still judged and reported. |

```json
"when": { "all": [
  { "signal": ["obd2.throttle"], "unit": "%", "above": 80, "clear": 70 },
  { "signal": ["id:1001", "id:7003"], "unit": "RPM", "above": 2500 }
] }
```

`all` is true when every term is, `any` when one is; a term holds no
`all` or `any` of its own. Arithmetic belongs in a computed signal of a
signal file ([signal-files.md](signal-files.md)), which a term reads by
its key.

## Terms

A term tests one input, and is exactly one of three kinds.

### A signal

| Key | | |
|---|---|---|
| `signal` | required | 1 to 8 references, each signal once. The first one the session's signals provide is read. |
| `above`, `below`, `equals`, `differs` | one of them | The comparison and its level, a number in the signal's own unit. |
| `unit` | with `above` and `below` | The unit the level is in, 0 to 15 bytes. |
| `clear` | optional, with `above` and `below` | Hysteresis: once true, the term turns false only at or past this level. |
| `max_age` | optional | A sample older than this many seconds can't be judged: 0.1 to 60. Left out, the bound is three times the signal's pace: from 3 s up to 180 s. |

**A reference** names a signal in one of three forms:

- `id:<n>`: a built-in set's signal by its ID (`id:7003` is `obd2`'s
  engine speed, `id:1001` the demo's). A signal file that extends `obd2`
  keeps `obd2`'s IDs. An ID from 20000 up names nothing (those are
  numbered by order, not stable); a file's own signal goes by `key:`.
- `key:<key>`: a signal file's own signal (`key:trans_temp`).
- `obd2.<name>`: one of `obd2`'s signals by the name a computed
  expression reads it by (`obd2.coolant`, `obd2.pid_0b`), read as that
  signal's `id:`.

A list such as `["id:1001", "id:7003"]` lets one condition serve the
demo and a car. Any other form is refused.

**The unit is held to the signal.** A term is judged only on a signal
whose unit is exactly the term's, byte for byte. `above` and `below`
need `unit` (`""` for a number with no unit); `equals` and `differs`
may leave it out, which reads as `""`.

**`clear`** lies on the off side of its level: at or below it for
`above`, at or above it for `below`. Without it a value at the level
flips the term every sample.

**What a term can read:** a number, a computed signal, or an enumeration
(`equals` and `differs` only, on its raw number). Text and hex signals
have nothing to compare.

### The link

```json
{ "link": "not_ok" }
```

True while the session's link is in the state named: `not_ok` (any
state but OK), `timeout`, `request_failed` or `hard_failure`.

### A check

```json
{ "check": "rate_drop" }
```

True while a finding of one of the frames check's rules is under way on
the live frames: `gap` and `overflow` while open, `rate_drop` while an
ID is overdue; `late_id` and `isotp` hold one second. `isotp` needs a
listening SocketCAN session. The file's `checks` sets the thresholds
while a condition the session can judge has a check term:

| Key | | Default |
|---|---|---|
| `gap` | The whole bus quiet for longer than this many seconds: above 0, up to 3600. | 1 |
| `rate_drop` | An ID's interval past this multiple of its usual one: above 1, up to 1000, read to hundredths. | 10 |
| `settle` | An ID first heard more than this many seconds after the first frame: above 0, up to 3600. | 2 |

## Uses

- **`alert`**: `{ "level": "warning" }` or `"danger"`, required, with
  `sound` and `banner` (`true` or `false`, `false` when left out).
- **`record`**: `{ "before": 5, "after": 5 }`: seconds kept from before
  a firing (0 to 60) and written after the condition turns OFF (0 to
  600). Both are 0 when left out, so `{}` records while ON.
- **`mark`**: `true` writes a marker with the condition's name at each
  firing.

## Bounds

| | |
|---|---|
| File size | 256 KiB |
| Conditions | 64 |
| Terms in a condition | 4 |
| References in a term | 8 |
| `key` | 31 bytes |
| A condition's `name` | 40 bytes |
| `for`, `clear_for`, `after` | 0 to 600 s |
| `before` | 0 to 60 s |
| `max_age` | 0.1 to 60 s |

Times are JSON numbers in seconds, kept to the microsecond.

## What is refused at load

A refusal names the line, the column and the reason, never the file's
path (`line 10, column 17: unknown key 'abov' in condition 'pull''s
when`). Besides JSON's own rules (a duplicate key, trailing comma,
comment and byte order mark are refused), the loader refuses: a file that
doesn't start with `havne_conditions`, or names another format; a key it
doesn't know; a value of the wrong type or out of its bounds; a `key` or
a `name` given twice; a term that is no kind or two; a signal term with
no comparison or two; `above` or `below` with no `unit`; a `clear` with
`equals` or `differs`, or on the wrong side of its level; a reference of
another form, an `id:` past 65535, an `obd2.<name>` that names none of
`obd2`'s signals, or one signal twice in a list; an `alert` with no
`level`.

## What only a set of signals settles

Some things depend on the signals a session has, so they don't refuse
the file. They make a condition **unavailable** there: it is kept,
never judged, and reported with its reason.

| Reason | |
|---|---|
| `disabled` | `"enabled": false`. |
| `no_signal` | None of a term's references names a signal of the set. |
| `unit` | The signal's unit isn't the term's. |
| `not_a_number` | The signal is text or hex. |
| `enum_order` | `above` or `below` on an enumeration. |

A term takes the first of its references the set provides and looks no
further. A condition with one unavailable term is unavailable as a
whole, under `any` too.

## In a session

```
havne-cli stream <uri> --conditions <file>
```

After its `session` line, `stream` writes a `conditions` line: each
condition with whether this session can judge it and why not (`no_link`
on a transport with no link health, `no_check` for `isotp` with no wire
frames). A `condition` line follows each change:

```json
{"type":"condition","t_us":3806218,"key":"running","state":"on","fired":true,"stale":false,"value":943.25,"term":0}
```

- `state` is `on` or `off`; `fired` marks a change from off to on.
- `stale` means an input is older than its `max_age`: the state is kept,
  and the next judgment clears it.
- `t_us` is the session time of the change. A hold's end (`for`,
  `clear_for`) and an age bound carry their own time, so a replay gives
  the same lines at any speed. A wholly quiet bus settles nothing until
  its next frame.
- `value` and `term` are the sample and the index of the term that
  settled the change. A value that is no number (NaN) is no sample.

A live stream drops lines when its reader can't keep up
(`dropped_frames` on the `end` line); the `end` line's
`conditions_dropped` counts changes whose line was lost, and above 0 the
last `state` read may no longer be current. A replay drops nothing.
Every condition starts off and stale. From Python:

```python
with havne.Session("replay://...?profile=obd2&speed=max") as session:
    events = session.conditions()
    session.set_conditions(havne.ConditionSet(path="daily.json"))
    session.start()
    for event in events:
        print(event.timestamp_us, event.key, event.state, event.fired)
```

## Recording on a condition

An armed recorder writes nothing until a condition with `record` turns
ON, then writes a folder for each window, from `before` ahead of the
firing to `after` past the last such condition turning OFF:

```
havne-cli log <uri> --conditions <file> --armed
```

Python's `Recorder(armed=True)` and the app's **Armed** button do the
same; the file needs at least one enabled condition with `record`. The
recording keeps `conditions.json` and a `cond` line per change, read
back by `havne-cli view` and `info` and Python's `Recording.conditions`,
with `events_lost`, the changes a full ring had no room for (above 0, a
firing or turn OFF may be missing). Signals a condition adds to a focus
are written to `signals.csv` but are export columns only when picked.

## Checking one with no car

```
havne-cli conditions check <file> [--signals <file> | --profile <name> |
                                   --plugin <pkg> [--variant <id>]]
```

It writes JSON lines: `start`, a `condition_set` line (name, count,
check thresholds in force), then a `condition_def` line per condition. A
refused file is an `error` line with the loader's words and exit code 3.

With `--profile` (`obd2`, `mock`), `--signals` or `--plugin` (its only
variant, or the one `--variant` names), each condition is also resolved
against that set: a signal term gains `resolved` (the reference taken
and the signal's ID, name and unit) and the line gains `available`,
`why` and `why_term`.

From Python:

```python
import havne

conditions = havne.ConditionSet(path="daily.json")
for condition, binding in zip(conditions.conditions, conditions.resolve("obd2")):
    print(condition.key, binding.available, binding.why)
```

`resolve` takes a profile name, a `havne.SignalFile`, a `havne.Plugin`
(with its variant's id), or nothing.

## Judging one over a recording

```
havne-cli info <recording> --conditions <file> [--profile <name>]
```

The set is judged over the recording's `frames.csv` as a session with it
attached would have judged it: each row decoded as `view --frames`
decodes it (`--profile`'s set, else the recording's own `signals.json`
while its hash matches, else the profile its `events.log` names), at the
frame's own session time, so a deadline settles at its own time with the
next frame. Every condition starts OFF and stale and no event is given
at the end; a link term and a check term bind nothing, as on a replay,
and a condition left unavailable gives no event. Each event is an
`evaluated` line (`t_us`, `key`, `state`, `fired`, `stale`, `value`,
`term`), then one `evaluation` line names what decoded the frames (or
null with `why`), the status and the counts of rows, events and
firings. A condition file the loader refuses is an `error` line before
the recording is read.

From Python, `ConditionSet.evaluate_recording(folder, signals)` returns
the events as `ConditionEvent`s, `signals` taken as `resolve` takes it.
In C, `ecuio_recording_evaluate` (`conditions.h`) hands each event to a
callback on the caller's thread before it returns (a nonzero return
stops the run with `ECUIO_ERR_CANCELED`) and fills an
`ecuio_recording_evaluation_t` with the counts so far whatever the
outcome; it touches no session and writes nothing.

## Examples

[`docs/examples`](examples) holds three files for a turbo engine, their levels to replace with your own:
`knock-retard.json` (over 2 and over 5 degrees of pulled spark: the demo's `id:16001`, or a file's `knock_retard`),
`lean-under-boost.json` (lambda over 0.95 past 40 kPa of boost: the demo's rev limiter fires it) and
`oil-pressure.json` (under 170 kPa above 3000 RPM, a file's `oil_pressure`: the demo has none, so `no_signal`).
`havne-cli stream mock://demo --conditions docs/examples/knock-retard.json` runs one with no car.

## The schema

`schema/condition-file.schema.json` serves editor completion. The loader
is the truth: a few rules (a name given twice, a reference naming none
of `obd2`'s signals, a `clear` on the wrong side) are the loader's
alone. The loader refuses a `$schema` key, so map the schema to your
files in the editor's settings.
