# Signal files decisions

Finding a signal, a user's own signal files and computed signals. Decoding, layout, units and Service 01 coverage
are in [signals.md](signals.md).

## ADR-0050: Finding a signal among many: a group per def, one filter

**Status:** Accepted. Amends ADR-0016's display block and ADR-0049 section 4's `signal` line.

**Context:** `obd2` runs Live's list and the Recordings page's rows past a hundred; a def says what it is but
not what part of the car it belongs to, so neither page offers more than scrolling.

**Decision:**
- `group` (def offset 90) is one of the append-only `ECUIO_SIGNAL_GROUP_*`: 0 Other, 1 Engine, 2 Air, 3 Fuel,
  4 Oxygen sensors, 5 Emissions, 6 Vehicle, 7 Electrical, 8 Diagnostics. `ecuio_signal_group_name(code)` gives
  the name, and "" for an unknown code, which a UI shows under Other. Every value is valid and a set leaving it
  zero groups everything under Other; the layout is unchanged.
- Built-in sets are grouped (`obd2` by PID); `uds-generic` leaves DIDs under Other, since a DID says nothing of
  what it reads.
- An `events.log` `signal` line ends with the group's code as a sixth field after the rank; the reader takes five
  or six (five opens with every signal under Other) and fills `group` in `ecuio_recording_signal_t` (offset 54).
- One filter for Live and the viewer (`SignalFilterBar.qml`; rule and state in `SignalFilter`,
  `app/signals/signalfilter.h`, one instance per page): a text field and a Filter popup with Plotted only, a box per
  group the list holds (code order) and Clear. A row shows when every typed word is found, ignoring case, in its
  name or unit as shown, when plotted if Plotted only is on, and when its group is chosen or none is. It hides
  rows and changes nothing plotted.
- `havne-cli` prints the group's name on `stream`'s `signals` line and `view`'s and `info`'s `signal` lines; it
  has no filter flag (use `jq` or `grep`).

**Why:** A group is core's, like the name and unit, so the app, the CLI and a recording agree. Refused: a text
group (eats reserved room, wording varies per set); groups derived from unit or name (a coolant and a catalyst
temperature differ); per-PID groups in the app only; chips under the field (a second row of height).

## ADR-0051: Signal files: a user's own signals as data

**Status:** Accepted. Amends ADR-0016 (layout version, first flag, `reserved[1]`) and ADR-0049 (recording
format 3).

**Context:** A user's own signals on any module should need no code, load the same on every platform and in
`havne-cli`, and fail on the desk rather than at the car.

**Decision:**
- Format: UTF-8 JSON read by a strict parser in core (fuzzed as `fuzz_signal_file`, no vendored library). It
  refuses duplicate keys, unknown keys, wrong types and a duplicate `key`, reads numbers without the locale, and
  names line, column and key, never the file's path. `notes` and `x-` keys are ignored. Bounds:
  `ECUIO_SIGNAL_FILE_MAX_BYTES` (1 MiB), `ECUIO_SIGNAL_FILE_MAX_SIGNALS` (1024).
- Schema: `havne_signals` (first, required, the format; an unknown one is refused); `name`; `source` (required,
  `{name, url, commit, license, modified}`, `name` required, kept in every copy so attribution travels);
  `extends` (`obd2` only: the base's defs and channels, then the file's); `ecus` (`rx` hex, 11- or 29-bit; `tx`
  optional only where ADR-0020's rule is the standard's, rx - 8 for 0x7E8..0x7EF and the `18DA` swap; at most
  `ECUIO_MAX_CHANNELS`, the base's counted). `signals[]`: `key`, `name` (1-31 bytes), `ecu` (default the first),
  `read {service "01"|"22", number}` (mux key `41 <PID>` or `62 <DID>` at offset 0), `field {byte, bits 1-32,
  bit 0-7, order le|be (default be), signed}` (`byte` counts data bytes after the echo), `scale`, `offset`,
  `unit` (0-15), `decimals` (0-3), `group` (lower-case group name), `plot` (0-255), `kind` number (default),
  text, hex, enum or computed.
- Enum: `values` maps a decimal raw value to a label, at most `ECUIO_ENUM_MAX_ENTRIES` (256) of at most 27
  bytes; an unlabeled value shows as its number ("Unknown (7)" would claim something). A batch value of kind
  `ECUIO_VALUE_ENUM` (5) carries both `value` and `text`.
- IDs: `ECUIO_USER_SIG_ID_BASE` (30000) plus the place in the file; `key` is the stable name. Names are one each
  in a set (a recording keys by name); duplicates are refused naming both. A file extending `obd2` that names a
  signal like a base def replaces it and keeps its ID (Boost is 7011); `ecuio_signal_file_key` tells the file's
  own def from the base's.
- Refused at load, by the loader and `havne-cli signals check` alike: a mix of 11-bit and 29-bit ECUs (the base
  counted; J2534 and ELM327 cannot carry both on one connection), naming the ECU; an rx outside 0x7E8..0x7EF or
  `18DAF1xx` with no `tx`, or a `tx` of another width. A unit outside ADR-0022's table loads and is never
  converted. The formula guard (ADR-0049 section 8) covers name, unit and enum labels.
- Loading: core reads bytes, never a path (`ecuio_signal_file_load(bytes, length, out)`, `_set`, `_free`; the
  refusal's words come from `ecuio_last_error_detail()`). The app reads with Qt (Android `content://`, iOS
  scoped URLs) and keeps a copy beside the preferences, never Documents. `havne-cli stream <uri> --signals
  <file>` and `signals check <file>`. A loaded file registers as profile `user.<slug>` and selection stays in
  the URI (`?profile=user.daily-driver-extras`). A recording copies the file as `signals.json` with its SHA-256
  on an `events.log` header line, so a replay decodes the same; recording format 3 keeps an enum's number in
  `signals.csv` and labels in `events.log`, and the reader keeps reading 1 and 2.
- Computed signals run in core: after `decode_values`, each computed def with an input the frame just decoded is
  evaluated from each input's newest value within its age bound and joins the batch at the frame's time. The
  expression compiles once at load to a bounded stack machine, so the worker allocates nothing
  (`CoreTest.WorkersAllocateNothingPerFrame`). Format 1: `+ - * /`, parentheses, decimal constants, signals by
  key (`obd2.<name>`, a stable key list), at most 4 inputs and 16 operations; a division by zero or non-finite
  result gives no value. `max_age` (0.1-60 s per input) bounds an input; unnamed ones take
  `ECUIO_VALUE_STALE_US` (3 s), shared with the app's dimming and `havne-cli`. Ages run on session time. A
  computed def has `message_id` 0, asks nothing, and a focus picking one keeps its inputs asked. `obd2` carries
  the computed Boost (MAP 0B minus baro 33, `ECUIO_OBD2_SIG_BOOST_ID` 7011, baro at 30 s), its programs first.
- ABI: the loader is additive; the set gained enum and computed tables (a pointer in `uint32_t` room changes
  size between 32 and 64 bits), which bumped `ECUIO_SIGNAL_SET_LAYOUT`; a def's enum range or program index sits
  in `reserved[1]`; breaks go in `abi/suppressions.abignore` and the CHANGELOG (ADR-0048).
  `ECUIO_PROFILE_MAX_REQUESTS` is 1024 and `ECUIO_MAX_CHANNELS` 32 (ADR-0065); tables are fixed in size.
- Format 3 (files read together, ADR-0065 section 9): a format 3 file replaces no `obd2` signal (a same-named one
  is a second signal; `obd2.<key>` reads `obd2`'s); two at one address are refused; `needs` lists keys read from
  another file (alone, those signals are left out with a note); a merged set (`parts`, at most 16) is written by
  `ecuio_signal_file_merge` and never imported.
- OBDb data (CC BY-SA 4.0): a converted file is Adapted Material and a recording copying it Shares it, so the
  importer fills `source` (OBDb editors and contributors, URL, commit, `CC-BY-SA-4.0`, converted). Havne ships
  and fetches no OBDb data; tests use a synthetic file written for Havne.

**Why:** JSON needs the smallest strict parser. Refused: TOML (a larger grammar), YAML (traps like `no` as
false), CSV (enums, computed signals and ECUs do not fit a row), DBC (broadcast, not request/reply), a vendored
JSON library, an extension pointer in reserved room (not portable across pointer sizes), one fixed age bound
(blanks boost between baro reads or combines a stale MAP), a mixed width refused only at connect.

**Note (2026-12-30), format 4:** ADR-0098 adds format 4 (`prev`, `rate`, `smooth`, `total`) on format 3's
meaning; its machine steps (0x40 to 0x43) are in core from 0.9.4, and the file format follows in the same release.

## ADR-0062: Computed signals in format 2: functions, conditionals and chains

**Status:** Accepted. Amends ADR-0051 sections 2 and 5 (format 2, a computed input, a value that cannot be
worked out).

**Context:** A linear sum covers boost but not a guarded division, a larger-of or a quantity built in steps, and
every addition must give the same bits on every platform and in any recording.

**Decision:**
- Format 2 (`"havne_signals": 2`) adds `min`, `max` (two or more), `abs`, `sqrt` (no value below zero), `round`
  (half away from zero), `floor`, `ceil`, `clamp(a, low, high)` (two constants with low above high refused),
  comparisons `< <= > >= == !=` (looser than `+ -`, no chaining, `==` exact, -0 equals +0), `all`, `any`, `not`
  over truths, `if(p, a, b)` and a computed signal's key. Everything new is a call (a name followed by `(`) or a
  comparison, so no word is reserved. `min` and `max` are `b < a ? b : a`, never `fmin` and `fmax`. Only
  functions exact under IEEE 754 are in; `pow`, `exp`, `log`, trigonometry, functions with a past and a
  stand-in for a missing input are out.
- Two types, checked at load: numbers and truths. A comparison takes numbers and gives a truth; `all`, `any`,
  `not` take truths; `if` takes a truth first; the whole expression is a number. A truth never silently becomes
  a number (`if(p, 1, 0)` does).
- No value: an input is its newest value within its age bound at the frame's time, else it has none, and the
  program runs on every frame feeding it. A step with no value in gives none out, as does a non-finite number
  step; an infinite input is a value. `if` ignores the branch not taken and has none when `p` or the picked
  branch has none; `all` is false when any part is false, else none if one is missing; `any` is true when any
  part is true, else none if one is missing. A format 1 program leaves the signal without a value for any missing
  input. There is no jump: every step runs once and `if` picks between worked-out values.
- Chains: a computed signal may read another. It is worked out from the leaves (signals a reply carries) each
  time a frame feeds it, at the frame's time, nothing stored and no age compounding; fed signals with a value
  join the batch once in set order. A circle is refused naming it; depth is at most `ECUIO_COMPUTED_MAX_DEPTH`
  (8), so every walk is a fixed number of passes. An expression reads at most 4 signals, a computed input
  counting as one. A `max_age` naming a computed input is refused (`ECUIO_VALIDATE_ERR_COMPUTED_INPUT`): a
  leaf's bound is stated where the leaf is read, and a computed value's time is the frame that fed it. Two inputs
  asked more than twice their bound apart never meet and the signal reads "waiting for data".
- The program keeps `ecuio_computed_t` at 208 bytes (4 inputs, 16 constants, 33 steps); step values are
  appended and the list is append-only (`MIN` 0x24, `MAX` 0x25, `ABS` to `CEIL` 0x26 to 0x2A, comparisons 0x30 to
  0x35, `ALL` 0x38, `ANY` 0x39, `NOT` 0x3A, `IF` 0x3B). `ecuio_computed_check`, run on every program of every
  set, tracks each slot's type and refuses a wrong type, too few values, a truth left at the end or an unlisted
  step; the machine bounds-checks every pop. New validator codes `ECUIO_VALIDATE_ERR_COMPUTED_CHAIN` (-23, at
  the first program that cannot settle) and `_OUT_OF_MEMORY` (-24).
- The decoder's plan is built at prepare for a set with a computed def; an unchained set decodes in one pass. A
  chained set lists plans by depth and each frame makes three passes allocating nothing: fed (shallow to deep),
  needed (deep to shallow), worked out (shallow to deep, needed plans only). The reader's marks save leaf values
  only.
- The unsupported and absent lists hold a computed signal when its program lacks a value with the inputs the
  session does not get, judged by a walk of its steps (`ecuio_computed_lacks`, `core/src/signal/computed.h`): `if` lacks
  one when `p` does or both branches do; `all` and `any` when both parts do; any other step when a part does;
  a format 1 program when any input is gone. The focus keeps every leaf under a picked signal asked.
- Formats: this core reads 1 to `ECUIO_SIGNAL_FILE_FORMAT` (`_OLDEST` 1). A format 1 file is held to format 1 and
  refused with words naming the fix, and compiles identically under format 2; an older Havne refuses format 2
  by name. Write 1 unless a format 2 feature is used (the OBDb import writes 1). A plugin variant's files may mix
  formats, each compiled at its own, the variant's format the newest. Limits: an expression is at most 256
  characters, 4 signals, 16 distinct constants, 33 steps, 16 levels of nesting, a chain 8 deep.
- `ecuio_signal_file_format(file)` and `ecuio_signal_file_expr(file, def)` read a file back; `havne-cli`'s
  `signal_file` line gains `format`, a computed `signal_def` gains `expr`, and Python has matching accessors.

**Why:** A chain gets past 4 inputs without a wider struct, and working it from the leaves each frame keeps the
decoder stateless and ages from adding up. Refused: C-style conditionals and `&&`/`||` (a second form for what a
call says); numbers as truths (`(a > b) + 1` would load); jumps; `min`/`max` skipping a missing part; a stored,
aged computed signal; a wider program (a layout break); the grammar in format 1 (older Havne would read `max`
as a missing signal). A comparison has no hysteresis, so a level that must not flap belongs in a condition term.

**Note (2026-12-30), functions with a past:** ADR-0098 takes `prev`, `rate`, `smooth` and `total` in, in format 4,
and amends three lines above: a past step's state is kept per call in the decoder (the computed signal itself is
still never stored or aged), the decoder is no longer stateless for a set that has one, and a reader's mark saves
each call's state beside the leaves.

## ADR-0098: Functions with a past in format 4: `prev`, `rate`, `smooth` and `total`

**Status:** Accepted (owner, 2026-12-27). Built in parts: the machine, the decoder's state and the reader's marks
first; format 4's grammar, `least_core.h`'s row and `ECUIO_EVAL_WHY_PAST` follow. Amends ADR-0062 (functions with a
past were out, nothing was stored, a mark saved leaves alone), ADR-0051 (format 4), ADR-0049 section 5 (the
reader's memory) and ADR-0024 (when a session decodes).

**Context:** Acceleration from speed, a steadier reading, fuel used and "did it change" need a signal's earlier
samples. A program keeps none, a worker allocates nothing, samples come at the rotation's pace with holes in them,
and a replay or a read of the recording must give the bits the session gave.

**Decision:**
- Format 4 (`"havne_signals": 4`, Havne 0.9.4) keeps format 3's meaning and grammar and adds four calls, so no word
  is reserved: `prev(x)` (the sample before the newest), `rate(x)` (change per second between the two newest),
  `smooth(x, seconds)` (a first-order low-pass with a time constant; `seconds` a written number, 0.1 to 600) and
  `total(x)` (x summed over seconds since the session's start, by trapezoids). `x` is a number expression reading
  at least one signal; one may sit inside another. At most 4 an expression (`ECUIO_COMPUTED_MAX_PAST`), each one
  of its 16 operations.
- A sample: a program runs on every frame that feeds it, as before. A past function takes a sample when that frame
  fed a signal under its argument and the argument has a value: the value, at the frame's session time. A run that
  takes none gives what the function gave last. A past function in an `if`'s branch not taken still samples.
- State is per call, 32 bytes (last value, last time, output, flags), held by the decoder, sized at prepare and
  empty at the session's start; nothing but a new session empties it. Two samples are joined when the later is
  after the earlier by no more than the argument's bound: the smallest age bound (`max_age`, else
  `ECUIO_VALUE_STALE_US`) among the leaves the argument reads, through any chain.
- Joined, `dt` seconds apart: `prev` is x0; `rate` is `(x1 - x0) / dt`; `smooth` is `y + (x1 - y) * (dt / (seconds
  + dt))`; `total` adds `(x0 + x1) / 2 * dt`. A first sample, or one not joined: `prev` and `rate` have no value,
  `smooth` restarts at the sample, `total` adds nothing and keeps its sum (0 at its first). A sample not after the
  last one replaces its value and changes no output. A sample or a result that isn't finite leaves the state as it
  was and gives no value. With no sample, `prev`, `rate` and `smooth` hold their output until the frame's time is
  past the last sample by more than the bound; `total` holds its sum.
- No link event and no clock: a reconnect, a sleep (ADR-0033), a stall and a module gone quiet are holes in the
  frames' times, judged by that one rule. A reply cut short of the field, an error frame, a negative reply and an
  access-cut frame decode no value and so give no sample.
- The same bits: every step is one of `+ - * /` on doubles, `dt` a whole number of microseconds divided by 1e6, and
  the whole tree is compiled with floating-point contraction off (`-ffp-contract=off` for GCC and Clang in the root
  `CMakeLists.txt`, since `computed.h`'s machine is inline and compiled again by the tests and the fuzzers; MSVC 2022's
  `/fp:precise` contracts nothing without `/fp:contract`); `ComputedTest` pins a `smooth` and a `total` vector that a fused multiply-add
  changes as hex. A session, `replay://` at any `speed=`, the reader's frames decode and `ecuio_recording_evaluate`
  run one decoder over the same frame times. A recording that begins after its session did (a recorder attached
  mid-session, an armed window, a `from=` stretch) is read with every function empty at its first frame (owner,
  2026-12-27); `signals.csv` keeps what the session showed.
- The machine: steps `ECUIO_COMPUTED_PREV` 0x40, `_RATE` 0x41, `_SMOOTH` 0x42, `_TOTAL` 0x43, append-only;
  `ecuio_computed_t` stays 208 bytes and `ECUIO_SIGNAL_SET_LAYOUT` 5. A slot carries its value, whether it has one
  and whether this frame fed it; a call's state is its place among the program's past steps. `ecuio_computed_check`
  refuses a fifth past step, a `SMOOTH` whose second operand is not a constant pushed straight before it in
  `ECUIO_COMPUTED_SMOOTH_MIN_S` to `_MAX_S`, and an argument reading no input. A past step lacks a value when its
  argument does (`ecuio_computed_lacks` needs no rule of its own).
- A session decodes every frame while its set has a past function, as it does with a condition set, so a total never
  depends on who listens. The reader's mark keeps each call's state: 32 bytes a call a second with frames, in a pool
  beside the leaves' (every mark saves as many), counted by `ecuio_recording_test_table_bytes`.
- `ecuio_signal_file_evaluate` keeps nothing, so it reads a past function as at its first sample: `smooth` the
  value, `total` 0, `prev` and `rate` no value (`ECUIO_EVAL_WHY_NO_NUMBER` until format 4 adds
  `ECUIO_EVAL_WHY_PAST`, 4).
- Formats: `least_core.h` gains format 4 at 0.9.4. A format 1 to 3 file calling a past function is refused naming
  format 4; a merged set is written at format 4 only when a part is. An older Havne refuses a format 4 file by its
  format and a caller's set by the unlisted step; it still opens such a recording by `signals.csv`. `havne-cli` and
  Python gain nothing but the format number; the app's form raises a file to 4 on Save and its preview says a past
  function needs a run.

**Why:** State per call, fed by frames alone, is the least that gives these four and still replays. Refused: `exp`
in the smoothing (not the same bits everywhere); a mean over a window (a buffer per call whose size follows the
sample rate); a sum of samples or a count of records (follows the polling pace); an emptying on a link event (a
replay has none) or a clock tick; a bound that follows the pace (state without end); a reset argument on `total`;
a wider program (a layout break in a patch); a stored, aged computed signal (still refused: the state is a call's,
not a signal's); a past function in a condition's term.

## ADR-0100: Candidates: an unknown DID's meaning, found from a recording, graded by its evidence, a signal only once a person accepts it

**Status:** Proposed; nothing of it is built. Built, it adds a file kind beside ADR-0051's and amends nothing.

**Context:** A gauge needs where a value is, its scale and offset, its unit and its name. ADR-0087's survey
lists the DIDs that answer and keeps no value; `uds-generic` (ADR-0020) reads them as hex. The databases that
say what they mean are closed. Meaning can come only from correlation against something known, and a wrong
scale on a tuning signal misleads its reader, so a guess must never look like a fact.

**Decision:**

- **Offline, from a recording.** Nothing here sends a request. A plan step turns survey files, or a
  `uds-generic` scan's recording, into an ordinary signal file (one `hex` signal an answering DID, none ranked,
  the identification range `F180`-`F1FF` and every address a known set defines left out); a parked recording
  narrows it to the DIDs that move; a drive's recording is solved. Static, counter and noise DIDs are named by
  address and length, never by value.
- **References** are the signals of the same recording (Service 01, a known set's, computed ones), typed
  markers for prompted actions done parked, and another logger's CSV of the same drive imported through
  ADR-0054 section 5, aligned by engine speed or UTC, its column map confirmed by the person. A reference gives
  values and a unit. A name comes from the catalog, a prompt or the person, never from a column or a model.
- **The fit.** Every field shape of a live DID (each byte, 1 to 4 bytes, both orders, both signs, each bit)
  against every reference: pairs taken only where the reference is steady around the reading, least squares
  for scale and offset, a refit without the worst tenth, then a snap to the plainest scale and offset within
  1.5 %; both pairs are kept. A byte belongs to one number field. Byte order is a soft prior a module. A
  reference that only rises is matched by rate a second. Recognizers cover what has no reference: temperature
  by a cold soak and its lag, siblings, a target and its actual, gear by ratio clusters, a prompted bit.
- **Four grades, in words, each with its numbers.** `matches`: R2 at least 0.995 over at least 30 steady pairs
  and 8 reference values, the scale snaps, the fit holds on the held-out half within 0.01, and the next other
  reference leaves three times the unexplained part; or a bit that flipped with one prompt at least twice and
  never otherwise. `likely`: a fit of 0.95 to 0.995, a `matches` test failed for lack of readings, two
  references the recording cannot tell apart, or a recognizer's finding. `related`: 0.35 to 0.95, or a rank
  correlation of 0.9 with a poor line; it reads "follows <reference>" and takes no name, unit or scale from
  it. `unnamed`: live and below that. A catalog signal marked `needs_oracle` is `related` at best without the
  oracle. The thresholds are constants in one place, pinned by the fixture. No percentage is shown.
- **The candidates file,** `havne_candidates: 1`, JSON under ADR-0051's parser rules
  (`ECUIO_CANDIDATES_MAX_BYTES` 4 MiB, at most 4096 candidates): `signals_sha256` of the recording's
  `signals.json`, the catalog's format and hash, counts of what went in, each module's order prior,
  `candidates[]` (`id` the address key of ADR-0065, `grade`, `by`, `reference`, `r2`, `pairs`, `held_r2`,
  `rank_r`, `next`, `fitted`, `snapped`, `notes`, and `signal`, an ADR-0051 signal object) and `left`. It
  holds no reading, time of day, path or static value. It is never loaded as a signal set.
- **A person accepts; nothing else does.** No grade makes a candidate a signal. One "Accept all matches" act
  over a listed set exists, for the grade `matches` alone. `ecuio_candidates_load(bytes, length, &out)` and
  `ecuio_candidates_accept(candidates, picks, count, known, &text)` (appended; the refusal's words in
  `ecuio_last_error_detail()`) write a format 3 signal file of the picked candidates: key (the catalog's, else
  the address), `ecu` with its `session`, `read`, `field`, `scale`, `offset`, `unit`, `group`, no rank, an
  on/off bit as an enum, and `description` holding the grade, the reference, R2, the count of readings and
  "accepted by its owner". A pick may change the name, unit, scale, offset, decimals and group. Refused in
  words: a `related` or `unnamed` pick with no name, a scale on one with none typed, an address `known`
  defines, a name ADR-0049's formula guard refuses. `source.name` is "Found from a recording". The output is
  loaded before it is returned and is deterministic.
- **Front ends.** `havne-cli discover check <candidates>` prints a `candidate` line each and `left` lines;
  `discover accept <candidates> <out> --take <id>[=<name>]... | --take-matches [--known <file>]`. The app
  opens a candidates file from a recording's page, lists by grade, draws a candidate against its reference in
  the viewer's panes (ADR-0061), and puts the accepted set into the vehicle's own variant (ADR-0064), where
  the same address replaces and an accepted signal is never changed without the person.
- **A known set** (an OBDb conversion, a plugin) is a reference and an answer key: its addresses are skipped
  as unknowns, its signals serve as references, and one line reports each known signal whose own fit disagrees
  with its definition. Whether a signal fitted against a share-alike set's signal carries that license is
  decided before any sharing feature.
- **The catalog** (`wanted_list: 1`, `schema/wanted-list.schema.json`) is public and generic: packs (tuning,
  transmission, health, prompts) of signals with a name, unit, class, range, example encodings, references,
  recognizers, the conditions that show them and `needs_oracle`. No make, model or module name.
- **The solver is Python first** (`python -m havne.discover plan | narrow | record | solve`), writing the
  candidates file; it moves behind `havne-cli discover solve` and the C ABI when it has held on two cars'
  recordings, and the Python copy is then deleted. Passes for a slow sweep go through the focus (ADR-0065);
  the engine gains no scheduler. Narrowing comes first; one pass is asked when the sweep of the live DIDs is
  under 2 s, else timed passes of at most 2 s each.
- **Safety and privacy,** unchanged from ADR-0087 and ADR-0054: reads only; prompts and the narrowing run
  parked; nothing is asked of the person while moving; a load pull is described and never asked for on a road.
  A car's recordings, its candidates and any make-named result stay out of the repository.
- **What the tests prove, on the simulated car.** `enhanced=1` answers made-up DIDs (scaled, offset and
  byte-swapped copies of its PIDs, a lagging temperature, knock for each cylinder, a target and its actual,
  prompted bits, and decoys: a counter, noise, static bytes, a checksum) with a truth file the solver never
  reads. Every moving truth field is found with its byte, bit, width, order, sign, scale within 1 %, offset,
  unit and grade; no decoy is named; a reference that never moved reads "too slow"; the same inputs give the
  same candidates file byte for byte on every platform.

**Why:** A correlation in one recording is evidence, not a fact, and the people who read the result tune
engines by it, so the grade and its numbers go wherever the signal goes and nothing unaccepted loads. Words
with their numbers are honest where a percentage would claim a calibration nobody has. A file between the
solver and the front ends lets the method change without the screens, the CLI or the ABI changing. The
evidence lives in `description`, which every front end already shows; a structured key waits for a sharing
ADR. Refused: candidates written straight into a signal file (a guess shown as a signal); automatic
acceptance of a `matches`; a new provenance key (a format bump for what `description` already shows); a name
from an oracle's column or a language model; a short list of encodings to snap to (real scales are 1/2^n forms
with offsets); a classifier before the hand rules have failed on real data; the solver in core first (a build
for every change to an unsettled method); values of static DIDs in any report (a serial would leak); a
per-request rate class in the engine (the focus does it); the phone's own sensors as references (later, and
speed alone, never a position).

**Build order:** the simulated car's made-up DIDs and truth file; the wanted list and a sample recording; the
Python solver and its candidates file; core's loader, accept and CLI; the recognizers and the oracle; plan,
narrow and record; the app's Candidates view; the solver in core.
