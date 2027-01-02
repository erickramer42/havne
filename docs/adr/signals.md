# Signals decisions

How a payload becomes a named, grouped, converted value: the def layout, display units, the `obd2` set and
computed signals with their functions with a past. Signal files are in [signal-files.md](signal-files.md).

## ADR-0004: Signal decoding: POD definitions, linear scaling, Intel byte order, message-ID gate

**Status:** Accepted. The field model (type enum, `num_bytes`, Intel-only order, 88 bytes) is superseded by
ADR-0016; linear scaling, the message-ID gate and the mock-encoder rule stand.

**Context:** Raw bytes become physical values inside core, from definitions of any origin, on a bus that carries
many message IDs, where decoding against the wrong message silently corrupts a value.

**Decision:**
- `ecuio_signal_def_t` is a POD struct and `ecuio_signal_set_t` a swappable collection; the decoder never sees
  where a set came from. Decoding is linear: `display = raw * scale + offset`.
- `ecuio_decode_signal` codes are a tested contract: 1 null, 2 past the payload, 3 bad bit params, 4 unsupported
  type, with the type checked before the bit params. `ecuio_validate_signal` has its own numbering, and its
  fixed-width strings must terminate within the buffer.
- Message-ID gate: a def declares the arbitration ID it rides on and decodes only frames whose ID matches, so a
  transport reporting `arbitration_id = 0` decodes nothing. The mock set uses `ECUIO_MOCK_TELEMETRY_ARB_ID`
  (0x0C0). Its frame is `ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN_V2` (20) bytes; the first length (16) keeps its name.
- The mock encoder (`encode_payload()` in `mock_transport.cpp`) is the hand-written inverse of `kMockDefs`, and
  both change together; `CoreTest.MockFramesDecodeAgainstMockSignalSet` asserts physical ranges, because
  byte-order and scale mistakes pass structural validation.

**Why:** One struct lets any loader build sets with no ABI change. Refused: decoding by position alone.

## ADR-0016: Signal definition layout, value kind, byte order, layout version

**Status:** Accepted. Supersedes ADR-0004's field model; amends ADR-0015 section 2 (3-byte mux keys).

**Context:** The first def stated width twice, had no Motorola order, a 2-byte mux key and no version on the set,
so a set written against an older struct could not be told apart.

**Decision:**
- The def is 120 bytes, no padding, in three blocks: match (`message_id`, `mux_*`), decode (`kind`, `byte_order`,
  `start_byte`, `bit_offset`, `bit_length`, `scale`, `offset`), display (`name[32]`, `unit[16]`,
  `decimal_places`, `plot_rank` at 89, `group` at 90), then `flags` and `reserved[6]`. Static asserts in
  `signals.h` and `tests/core/abi/test_c_abi.c` pin the size and key offsets (`kind` 16, `start_byte` 18, `scale` 24,
  `name` 40, `flags` 92, `reserved` 96). `kind` and `byte_order` are fixed-width; their values are append-only.
- Width lives in `bit_length` (1 to 32) alone. Kinds: UINT; INT (sign-extended from `bit_length`); FLOAT
  (binary32, 32 bits at bit 0); TEXT and HEX (a byte field, `byte_length` at offset 22, 0 = to the payload's end,
  0 for other kinds; `ecuio_decode_text` writes NUL-terminated text and `ecuio_decode_signal` refuses text
  kinds, so a def validates iff one of the two decodes it).
- Little-endian puts the LSB at `bit_offset` (0..7) of `start_byte` and runs upward; big-endian is whole bytes
  only, first byte most significant. Sub-byte Motorola would be a new `byte_order` value.
- `value = raw * scale + offset` in `double`, as are the staging buffer and model. `payload_len` and
  `start_byte` are `uint16_t` and reach whole reassembled messages.
- Mux key: `mux_length` 0 or 1 to 3 bytes at `mux_offset`, compared first byte most significant (a byte
  sequence, so `byte_order` and `bit_length` do not apply). Only a 2-byte `41 <PID>` key at offset 0 enrols a
  PID in the scheduler or routes in the J2534 transport (one helper for both).
- `layout_version` is the set's first member forever; validation refuses any value but
  `ECUIO_SIGNAL_SET_LAYOUT` before reading any def. It describes the struct, not the set. An incompatible
  layout bumps it, restating every out-of-tree set; a field that takes reserved room and reads zero as "not
  set" does not.
- Every reserved byte of def and set, and undefined `flags`, must be zero so later fields can take the room.
  The one defined flag is `ECUIO_DEF_FLAG_COMPUTED` (ADR-0051); `reserved[0]` is earmarked for the unit's
  quantity. `plot_rank` and `group` are valid at every value.
- `ecuio_validate_signal_set(set, out)` and `ecuio_profile_register(name, set, out)` fill
  `{code, index, reserved[2]}` (`out` may be NULL): `index` names the failing def (a duplicate's second, a
  channel for channel codes) or is `UINT32_MAX`. Codes are append-only, retired numbers never reused (2, 5, 10).
  Live ones: 3 `BIT_LENGTH`, 9 `MUX_LENGTH`, 11 `MUX_KEY`, 12 `BIG_ENDIAN`, 13 `KIND`, 14 `FLOAT32`, 15
  `RESERVED`, 16 `BYTE_ORDER`, 17 text length, 18 `FORMULA`, -15 `LAYOUT`, -16 `SET_RESERVED`. Code 18 refuses a
  name or unit starting `=`, `+`, `-`, `@`, tab or CR (a spreadsheet formula) where defs enter. The validator
  accepts exactly what the decoder decodes, and the kind is checked before bit parameters in both.

**Why:** No layout makes a def correct (an unsigned J1979 quantity read as signed decodes fine), so defs are
checked against the published table. Refused: keeping the type enum with a byte-order field (width stated
twice); `is_signed` plus flags; a struct size as the version (equal sizes look alike); a bare code out-parameter.

**Note (2026-12-30), a wider field and a third byte order (ADR-0099):** `bit_length` is 1 to 64 for `UINT` and
`INT` (an `ENUM` stays at 32, a `FLOAT` at binary32), read as a 64-bit integer and made the nearest `double`
before scale and offset. `ECUIO_BYTE_ORDER_BE_BITS` (2) is the sub-byte Motorola order this ADR left for a new
value: `bit_offset` is the top bit's number in `start_byte`, and the validator refuses a run of one byte or of
whole bytes (code 21, `ECUIO_VALIDATE_ERR_BIT_RUN`). No struct changes and `ECUIO_SIGNAL_SET_LAYOUT` stays 5.

## ADR-0022: Display units, metric or imperial, converted in core at the edge of the UI

**Status:** Accepted.

**Context:** Defs carry metric units, US users read mph, degrees F and psi, and the UI receives final display
values (ADR-0001 rule 2). A recording must keep what was decoded and the chart must keep its history.

**Decision:**
- `ecuio_display_convert(unit, decimal_places, value, units, out)` is keyed by the whole unit string, with
  `ECUIO_UNITS_METRIC` or `ECUIO_UNITS_IMPERIAL`, writing `ecuio_display_value_t` (value, unit, decimals,
  changed; 32 bytes pinned by static asserts and `test_c_abi.c`, six reserved bytes). Imperial turns km/h to
  mph, degrees C to F, kPa and bar to psi, g/s to lb/min, km to mi, Pa to inH2O, L/h to US gal/h and newton-meters
  to lb-ft; a coarser result gains a decimal place, capped at 3. One row per unit string; any other unit, and
  everything under metric, passes through unchanged, so a differently spelled unit shows unconverted rather than
  wrongly.
- `SignalListModel` stores decoded values and history; `ValueRole`, `UnitRole`, `DecimalsRole` and `chartData()`
  convert on read, and a change of `unitSystem` redraws list, gauges and chart at once. Dashboard scales and
  zones are written once in decoded units and shown through `Bridge.displayValue` and `Bridge.displayUnit`; the
  speedometer's end picks a round number per system (260 km/h, 160 mph); a change of units clears held peaks.
- Recordings keep the decoded value and unit. A preference in QML `Settings` (`ui`): the app defaults to imperial,
  the bridge to metric, ignoring any other. A key flipped to the other system (Live: right-click) is `ui/flippedUnits`.

**Why:** One place holds the factors. Refused: converting in QML (a second display path); a per-def imperial unit
field (every set would fill it); converting at decode time (recordings follow the screen, the chart mixes units).

## ADR-0039: Full Service 01 coverage in one set, paced by rate classes

**Status:** Accepted. Amends ADR-0015 section 1: two rate classes, and several PIDs per request.

**Context:** `obd2` decoded ten PIDs, while J1979's table has 92 linear PIDs (130 fields; checked in
`tests/fixtures/obd2/service01.csv`). One flat rotation suits neither a tachometer nor a coolant temperature.

**Decision:**
- One set: `obd2` holds a def for every linear field, and for each single-byte bit field and enumeration a public
  table names (PIDs 03, 12, 13, 1C, 1D, 1E, 51: ENUM defs over the set's enum table, one yes-or-no def a sensor
  for 13 and 1D; also 5F, the four status bits and the recommended gear of 65, four bits each of 7D and 7E, A9's
  switch and C8's three lamps, the gear, 5F's Euro VI and C8 from OBDb's SAEJ1979 set alone); the probe
  drops what a car lacks. A field of 65 or A9 has a value only while the reply's own support bit is set, and
  is listed absent otherwise, as is a reading J1979 marks unused (an FF trim of 14-1B, a sensor of 66-68 the
  support byte leaves out); bank 3 or 4 of the trims 06-09 is listed unsupported when PID 1D, answered alone,
  names no sensor of that bank. Only J1979's own field is judged (65: one bit at bits 0-3, four at bit 4; A9:
  bit 0; a whole sensor of 66-68; the trim byte of 14-1B): a plugin's or signal file's other def of those bytes
  decodes. Complex PIDs wait for the ABI. Defs are hand-written and
  checked against the CSV (`Obd2TableTest.EveryObd2DefMatchesItsRow`), never generated from it.
- IDs: `ECUIO_OBD2_PID_SIG_ID(pid, field) = 11000 + pid * 8 + field`; the original ten keep 7001-7010. Names are
  unique within a set and at most 31 bytes, written for the set; a test checks every built-in set.
- Two rate classes in the engine, by ratio not timer: per channel `ECUIO_ENGINE_FAST_PER_SLOW` (2) fast requests,
  then one slow, in set order within a class; a class with nothing to ask gives its turns to the other. Fast:
  load, short-term trims, fuel pressure, MAP, rpm, speed, timing, MAF, throttle, wide-range lambdas, commanded
  lambda, pedal. Pairs that read one sensor (`ECUIO_OBD2_DUPLICATE_PIDS`, 23 and 59) keep the first fast when
  both are listed. The class lives in core (`ecuio_engine_derive` marks requests), not the def ABI; an
  externally registered profile gets one class.
- Packing: the engine packs up to six kept PIDs of one class into one `01 p1 ... p6`, in set order, only PIDs
  the probe found supported, never a bitmap with a data PID, and never a PID whose own unpacked reply was longer
  than J1979's. The walk may ask six bitmaps at once. Packing is on whenever the probe is; `?pack=0` turns it
  off; `?packframes=<n>` (1 to 15) caps the CAN frames of a pack's reply and is refused with `?pack=0`,
  `?probe=0` or `?poll=`.
- A positive `41` reply matches when its first record's PID is one the request asked; an omitted PID has no value
  that pass and is never dropped. A pack whose records fill its `reply_len` succeeds; silence, `7F 01 xx` or a
  single record fails, and three in a row end packing on the channel until a link recovery
  (`ECUIO_SUPPORT_PACKED`, `_UNPACKED`). A reply that would fail a pack while the channel is out of step counts
  for nothing. ELM327's count digit comes from `reply_len` (`elm327_pack_count`).
- The wire stays as sent: core splits a reply into records by J1979 lengths (`ECUIO_OBD2_PID_BYTES`, `Obd2TableTest`),
  each decoded as if alone, learning a PID's length from the ECU's own replies (the test car answers 55 and 56 with one
  byte). A trim record of 06-09 or 55-58 is one byte or two: the length the car answered alone is tried first, the
  table's two bytes kept as a learned length too, then the other. Never seen alone, as in a recording begun late,
  one byte is tried first, as most cars answer: `41 06 82 0C 0D 32` reads as 06 and 0C (844 rpm), and as 06 with
  bank 3 and 0D only for a car seen answering both bytes. A reply
  that won't split, each PID once, to its end, decodes its first record alone and is counted, replay alike
  (`ecuio_session_get_unsplit_replies`). An FF trim (PIDs 14-1B) and a PID 66-68 field its support bit clears have no value.
- Live hides what the car lacks, judged in core. `ecuio_session_get_unsupported_signals` lists defs whose PID the
  answered bitmaps leave out (a range never answered judges nothing; once the walk is complete and the last
  answered bitmap's link bit is clear, later ranges count as answered with nothing set).
  `ecuio_session_get_absent_signals` lists defs whose key matched `ECUIO_ABSENT_AFTER_FRAMES` (3) frames that
  ended before their field while none carried it. The decode runs for a values callback or a recording. A
  computed def is listed when its inputs are (`ecuio_computed_input_gone`, `core/src/pid_support.h`, at most 8
  deep); a refused input is not followed. `mock://` walks its simulated ECU at attach and publishes the report
  before the session is handed out.
- `plot_rank` (0 unranked, 1 first) says which signals Live plots at start: the `SignalListModel::DefaultPlotted`
  (6) lowest-ranked rows it shows; a set ranking nothing plots every numeric row; a user's tick holds.

**Why:** One set with a schedule that knows what moves fast spares the user a profile choice. Refused: two
profiles (`obd2` and `obd2-full`); rate classes in the def ABI (no outside profile needs them); periods instead of
a ratio (the share would follow the ECU's pace); demand-driven classes (they couple the engine to the UI). Out of
scope: manufacturer DIDs.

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
first; then format 4's grammar, `least_core.h`'s row and `ECUIO_EVAL_WHY_PAST` (2027-01-01). Amends ADR-0062 (functions with a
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
  value, `total` 0, `prev` and `rate` no value with `ECUIO_EVAL_WHY_PAST` (4): no leaf lacked one, and the program
  gives a value once each `prev` and `rate` is given its argument's.
- The grammar: each call compiles to its argument's steps, then its step; `smooth`'s seconds must be a written
  number (the compiler emits steps as it reads, so `1 / 2` or `-1` would be three), refused by name out of range.
  A fifth call, a comparison or an argument over constants alone is refused by name. `ecuio_signal_file_check_expr`
  answers the lowest of formats 1, 2 and 4 that takes an expression (3 changes no grammar).
- Formats: `least_core.h` gains format 4 at 0.9.4. A format 1 to 3 file calling a past function is refused naming
  format 4; a merged set is written at format 4 only when a part is. An older Havne refuses a format 4 file by its
  format and a caller's set by the unlisted step; it still opens such a recording by `signals.csv`. `havne-cli` and
  Python gain nothing but the format number and the reason `past`; the app's form raises a file to 4 on Save and its preview says a past
  function needs a run.

**Why:** State per call, fed by frames alone, is the least that gives these four and still replays. Refused: `exp`
in the smoothing (not the same bits everywhere); a mean over a window (a buffer per call whose size follows the
sample rate); a sum of samples or a count of records (follows the polling pace); an emptying on a link event (a
replay has none) or a clock tick; a bound that follows the pace (state without end); a reset argument on `total`;
a wider program (a layout break in a patch); a stored, aged computed signal (still refused: the state is a call's,
not a signal's); a past function in a condition's term.

