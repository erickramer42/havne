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

## ADR-0099: Wide and packed replies: fields to 64 bits, a big-endian bit run, a block of status bits and a record

**Status:** Accepted for the decoder (width to 64, the bit run, the text of a large number); the file syntax below
is proposed and lands with signal-file format 4 (`least_core.h`, shared with the format's other changes). Amends
ADR-0016 (`bit_length` to 64, a third byte order), ADR-0051 (format 4's keys), ADR-0065 (the address key of a bit
run, `member` in a merged set) and ADR-0049 (a large number's text).

**Context:** A module's reply often holds a counter wider than 32 bits, a word of status bits, a big-endian
field that starts inside a byte, or one shape many times (a cell, a cylinder, a wheel). A signal file says none
of them but bit by bit and row by row, and the OBDb import leaves the first and third out. A def is 120 bytes,
a value is one double, a worker allocates nothing and a patch release adds append-only.

**Decision:**
- A record and a block of status bits are syntax: the loader turns each into ordinary defs, so the worker, the
  batch, recordings and exports change for neither. The decoder gains two things: a width to 64 and a
  big-endian bit run.
- Width: `bit_length` is 1 to 64 on `UINT` and `INT`; an `ENUM` stays at 32 (its labels are keyed by a 32-bit
  raw value) and a `FLOAT` is binary32. The raw value is read as a 64-bit integer, made the nearest `double`
  before scale and offset (exact through 2^53) and, for `INT`, sign-extended from `bit_length` first. For a
  field of 32 bits or fewer the value is what it was. `ecuio_def_range` gives the nearest doubles of the
  field's ends (2^64 for the top of a 64-bit `UINT`).
- Bit run: `ECUIO_BYTE_ORDER_BE_BITS` (2) with `bit_offset` the number (0 to 7) of the bit of `start_byte` that
  holds the field's top bit, the field running down through that byte and on into the next. The validator
  refuses a run that fits one byte or is whole bytes from a byte's top (`ECUIO_VALIDATE_ERR_BIT_RUN`, 21): the
  loader writes those as little-endian and as big-endian, so one address has one key. The decoder refuses what
  the validator refuses (`ECUIO_DECODE_ERR_BAD_PARAMS`). A text kind or a `FLOAT` in a run is refused
  (`ECUIO_VALIDATE_ERR_BYTE_ORDER`). The address key of a run is `<id>:<key>:<byte>.<msb>:b<bits>`; every other
  key is unchanged, so no little-endian def over other bits shares one.
- Where a numeric field ends is one sum (`ecuio_numeric_field_end`, `core/src/signal/field_end.h`): the decode
  bounds, the simulated ECU's reply size, ELM327's response-count digit, the request engine's test for a long
  reply. A run's `bit_offset` is its top bit, so `bit_offset + bit_length` is wrong for it. The J1979
  judgments (`ecuio_obd2_field_unused`, `ecuio_service01_bit_unsupported`) never take a run for J1979's own
  field. The simulated ECU inverts a wide field and a run, so a plugin's value fixtures cover them.
- `"kind": "bits"`: `read`, `ecu`, `word {byte, bytes 1 to 8, order}`, optional `group` and `values`, and `bits`,
  1 to 64 entries of `bit` (0 the word's least significant, in the word's order), `bits` (1 to 32, default 1),
  `key`, `name` and optional `values`, `description`, `group`, `plot`. Each entry is one enum def; its labels
  are its `values`, else the block's, else none (the value shows as 0 or 1). Entries sharing a bit are refused.
- `"kind": "record"`: `key`, `read`, `ecu`, optional `group`, `record {byte, bytes, count 1 to 256 | each,
  first}` and `signals`, 1 to 32 number, enum, text or hex entries whose `field` lies inside one record. Member i
  of a field reads at `byte + i x bytes`. Its key is `<record key>_<n>_<field key>` and its name the field's with
  `{n}` replaced, n counted from `first` (default 1) or taken from `each` (a `key` and a `name` a record). A name
  without `{n}` in a record of more than one, a key or name over 31 bytes, a record ending past
  `ECUIO_FRAME_DATA_MAX`, a computed field and a block inside a record are refused by name. Members are in field
  order and count toward the file's and the set's signals.
- A reply with fewer records than `count` leaves the rest without a value and, after `ECUIO_ABSENT_AFTER_FRAMES`,
  absent (ADR-0039). No count is read from the reply.
- ABI: no struct changes size and `ECUIO_SIGNAL_SET_LAYOUT` stays 5. `ecuio_signal_file_member(file, def, out)`
  gives a member's record, index, count and field; a merged set keeps them in a `member` key Havne writes. An
  older core handed a set refuses a width over 32 or the new byte order by the validator's codes.
- Formats: format 4 is Havne 0.9.4. A format 1 to 3 file using any of this is refused naming format 4; an older
  Havne refuses a format 4 file by its format and still opens its recording by `signals.csv`. A merged set is
  written at format 4 only when a part is. The OBDb import converts fields of 33 to 64 bits and big-endian
  fields across bytes, writing format 4 only when it must.
- Recordings: `signals.csv` writes a number of 1e12 or more with 17 significant digits and every other as
  before, no recording format step. The text feeds the reader, the wide CSV, the import and a condition's value
  alike. A value of 1e12 or more reads back as the double the session decoded; one under it keeps 12 digits,
  so a 48-bit counter at a scale under 1 can still show only 12.

**Why:** Turning a shape into defs at load costs the worker nothing and leaves one decoder for a session, a
replay and a read. Refused: a record the decoder walks (state and a second address form for what position
says); a record found by an id inside it or of unequal lengths (Service 06 and trouble codes are core's own
reads, ADR-0084); a count byte (a short reply already says it); an exact 64-bit value beside the double
(`ecuio_value_t` has no room without a size break); counting bits from the reply's top (a second numbering
beside `byte` and `bit`); a new kind for a status bit (an enum of one bit is one); a wider def or a set layout
step in a patch.
