# Signals decisions

How a payload becomes a named, grouped, converted value: the def layout, display units, the `obd2` set, signal
files and computed signals.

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
  (0x0C0).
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
- Recordings keep the decoded value and unit. The choice is a preference in QML `Settings` (category `ui`);
  the app defaults to imperial, the bridge to metric, and the bridge ignores any other value.

**Why:** One place holds the factors. Refused: converting in QML (a second display path); a per-def imperial unit
field (every set would fill it); converting at decode time (recordings follow the screen, the chart mixes units).

## ADR-0039: Full Service 01 coverage in one set, paced by rate classes

**Status:** Accepted. Amends ADR-0015 section 1: two rate classes, and several PIDs per request.

**Context:** `obd2` decoded ten PIDs, while J1979's table has 92 linear PIDs (130 fields; checked in
`tests/fixtures/obd2/service01.csv`). One flat rotation is too slow for a tachometer and faster than a coolant
temperature needs; the cost is the schedule's, not the set's.

**Decision:**
- One set: `obd2` holds a def for every linear field; the probe drops what a car lacks. Complex PIDs wait for the ABI
  to carry them; the bit fields and enumerations named in the note below are words. Defs are hand-written and checked against the CSV
  (`Obd2TableTest.EveryObd2DefMatchesItsRow`), never generated from it.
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
- The wire stays as sent: core's decode splits a reply into records by J1979 lengths (`ECUIO_OBD2_PID_BYTES`,
  checked by `Obd2TableTest`), each decoded as if alone, and learns a PID's length from the ECU's own replies
  (the test car answers 55 and 56 with one byte). A reply that does not split into known-length records, each
  PID once, ending at its end, decodes its first record alone and is counted
  (`ecuio_session_get_unsplit_replies`). Replay splits the same way (`core/src/obd2_reply.h`).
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

**Note (2026-12-23), the single-byte bit fields and enumerations:** they are `ECUIO_VALUE_ENUM` defs over the set's
enum table, so no ABI value is added. PIDs 03 (a status for each of two fuel systems), 12, 1C and 51 name the raw
value in J1979's words, cut to the 27-byte label; 1E gives the power take-off (A0); 13 and 1D give one yes-or-no
def a sensor, named by bank and sensor (`O2 B1S2 Present (4 banks)`), since 256 labels a PID would be written into
every recording. A value J1979 reserves has no label, and a UI shows its number. A file that `extends` obd2 takes
the base's labels with its defs, and a freeze frame asks number defs only. The wording is Wikipedia's "OBD-II PIDs" article (its Service 01 table and its
enumerated PIDs 03, 12, 1C and 51). Needing a public source before they ship: the bits of 5F, 65, 7D, 7E, A9 and
C8, which no public table names (they stay undecoded, as 69-7F and 81-C7 stay complex), and the second data byte
of PIDs 06-09 for banks 3 and 4, which that article gives as one byte (`ECUIO_OBD2_PID_BYTES` says 1).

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
