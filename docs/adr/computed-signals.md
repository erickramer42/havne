# Computed signals decisions

Computed signals: their functions, conditionals and chains, and the functions with a past. Signal files are in
[signal-files.md](signal-files.md).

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
