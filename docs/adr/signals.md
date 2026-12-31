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

