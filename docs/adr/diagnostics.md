# Diagnostics decisions

What a session learns about the car beyond live values: its identity and VIN, trouble codes and readiness,
clearing codes, trouble-code titles, and the inspection verdict.

## ADR-0021: Vehicle identification, the VIN and the ECU's identifiers, asked once at connect

**Status:** Accepted.

**Context:** A session knows its adapter and what each ECU supports, but not which vehicle it talks to: a
recording cannot be told from another car's and per-vehicle profiles need a key. SAE J1979 Service 09 (VIN 02,
calibration IDs 04, verification numbers 06, ECU name 0A) and ISO 14229-1's identification DIDs
(`F187`-`F195`) carry it, read-only and unchanging, so they do not belong in the rotation.

**Decision:**
- One fixed list, asked once per requesting channel (section 1), in this order: `09 02`, `09 04`, `09 06`,
  `09 0A`, then `22 F187`, `F188`, `F189`, `F18A`, `F18C`, `F190`, `F191`, `F194`, `F195`
  (`ECUIO_IDENT_REQUESTS` in `core/src/request/request_engine.h`, each with its display name). A passive session
  asks nothing; `?poll=` asks its one PID alone; `?identify=0` turns it off.
- The items go through the channel's one-shot slot after the probe's walk, taking turns with the rotation and
  ahead of it, so live values start at once. A positive reply's data past the header (`49 <item> <count>` or
  `62 <DID>`) becomes the item's text; a negative reply records its code and the item is not asked again; a
  timeout leaves it unanswered, and every unanswered item is asked again when the link returns to ok
  (`ecuio_engine_rescan`). Nothing learned enters the rotation. A `7F 22 11` to an identification DID drops
  every Service 0x22 request of the channel's rotation while the probe is on.
- The text is made in core (section 2, `ecuio_identity_format`): ASCII when every byte is printable or padding
  (NUL, 0xFF), runs joined by ", ", trailing blanks dropped; otherwise hex pairs; cut to 63 characters at a
  whole pair. The UI parses no frames.
- The report (section 3), `ecuio_channel_identity_t` in `core.h`: `flags` (`ECUIO_IDENTITY_COMPLETE` once every
  item has an outcome), `rx_id`, `generation` (bumped as each item settles, not when an item asked again goes
  unanswered again), and up to `ECUIO_IDENTITY_MAX_ITEMS` (16) `ecuio_identity_item_t` (request, outcome,
  negative code, text). The worker publishes it beside the support report under the same mutex;
  `ecuio_session_get_channel_identity` copies it (any thread, the last update after close);
  `ecuio_identity_request_name` gives an item's display name.
- The bridge polls the report on its coalesce tick and logs one line per ECU once complete, and again when a
  recovery's re-asks settle (answered items by name and text, refusals with codes, the unanswered count). The
  recorder routes it into `events.log`; the recording's folder keeps its date name.

**Why:** Identity is a fact about the session, not a signal, so it is not a def shown as a row. Taking turns
with the rotation costs nothing visible. Text is formed in core because a decode rule in the UI breaks the
layering. The recording's folder is not renamed by VIN (fragile on Windows). A connect costs thirteen extra
requests per channel (tests pinning write order use `?identify=0`); the VIN reaches the log and `events.log`.

## ADR-0037: Reading trouble codes, readiness and the freeze frame, asked at connect

**Status:** Accepted. Amends ADR-0015 section 3 (four more read services); ADR-0038 adds the one clear path.

**Context:** A scan tool is first plugged in for the MIL, the stored codes and the emissions monitors. SAE
J1979 carries them in read-only services: `01 01` (A7 the MIL, A6-A0 stored count, B3 engine type, B-D which
monitors exist and are incomplete), `03` stored, `07` pending, `0A` permanent codes (`n` then two bytes a
code), and `02 PID 00` the freeze frame. The engine already has the one-shot slot and a per-channel report.

**Decision:**
- Allowed services (section 1): `ecuio_engine_service_allowed` takes 0x02, 0x03, 0x07 and 0x0A beside 0x01,
  0x09 and 0x22, all reads. Anything that changes a session, unlocks or writes stays refused; 0x04 and UDS
  0x14 are sent by a clear alone, each behind its gate (ADR-0038), and neither joins a list.
- One fixed list, asked once per channel after identification (section 2): `01 01`, `01 41`, `03`, `07`,
  `0A`, then the freeze frame `02 00 00` (PIDs it holds), `02 02 00` (the code that stored it), and `02 <pid>
  00` for each PID in both that bitmap and the `obd2` set, through the one-shot slot, taking turns with the
  rotation. `03`, `07`, `0A` are matched by service byte (`43`, `47`, `4A`), `42` by PID and frame. A
  negative reply records its code; a timeout leaves it unanswered, asked again when the link returns to ok.
  `ecuio_session_read_diagnostics(session)` asks the whole list again on every channel. `?diagnose=0` turns it
  off; `?poll=` and passive sessions ask nothing.
- `01 41` (monitors for this drive cycle) has PID 01's layout with A always 0; it marks the monitors PID 01
  listed (`ECUIO_MONITOR_CYCLE_ENABLED`, `_CYCLE_COMPLETE`, `ECUIO_DIAG_CYCLE`) and adds none. A Service 01
  item whose PID the ECU's support bitmaps omit is not sent and settles `ECUIO_DIAG_UNSUPPORTED` (4).
- The report is raw codes; the words are core's (section 3): `ecuio_channel_diagnostics_t`, fixed size, pinned
  by static asserts and `test_c_abi.c`: `flags` (`COMPLETE`, `MIL_ON`, `COMPRESSION`, `FREEZE_FRAME`), `rx_id`,
  `generation` (bumped as each item settles, not when an item asked again goes unanswered again), three code
  lists (stored, pending, permanent: outcome, negative code, count reported, count held, up to
  `ECUIO_DIAG_MAX_DTCS` (32) two-byte codes), up to `ECUIO_DIAG_MAX_MONITORS` (12) monitors, the freeze
  frame's code, up to `ECUIO_DIAG_MAX_FREEZE` (16) freeze values, and reserved words.
  `ecuio_session_get_channel_diagnostics` copies it under the identity report's rules. `ecuio_dtc_format`
  names a code (letter from A7-A6, then four hex digits); `ecuio_monitor_name(id, compression)` names a
  monitor (C and D differ on spark and compression engines).
- The freeze frame decodes through the `obd2` set (section 4): core rewrites `42 PID 00 data` as `41 PID data`
  and decodes with the set's def, so each formula exists once and values arrive in the set's units
  (ADR-0022). A PID the set does not define is not asked.
- The bridge logs one line per ECU once complete, and again after Read again (MIL, the lists, readiness with
  incomplete monitors by short name, the freeze frame's code); the recorder routes it into `events.log`.
- `mock://` has one channel, `0x7E8`, whose report (`core/src/transports/mock_ecu.h`, mirroring the fake ECU in
  `tests/fakes/fake_ecu.h` byte for byte) is published complete at attach; `?diagnose=0` gives none. The fake's
  freeze frame (3000 rpm) differs from its live values so a test cannot pass by reading the wrong service.
- ELM327's response count (section 7): for OBD requests a digit counts frames, not messages, so a too-small
  digit cuts a reply mid-message. `elm327_response_count` gives a digit only to a two-byte Service 01 request
  to one ECU whose PID is in the one-frame set; `03`, `07`, `0A` and every `02` go out with none. A digit
  that cuts a reply is caught: the transport removes that PID from the one-frame set and logs it.

**Why:** The codes are a fact about the car, not a signal, so they are not text defs shown as Live rows.
They are asked at connect because the MIL and codes are what a user plugs in to see and belong in
`events.log`. Raw bytes keep the report exact and the formatting rule in core. The freeze frame reuses the
`obd2` formulas rather than a second table that could drift. A `7F 03 11` settles only that item.

## ADR-0038: Clearing trouble codes, each ECU by its own ID, behind a gate core checks

**Status:** Accepted. Amends ADR-0015 section 3 and ADR-0037 section 1 (04 and UDS 14, one path each).

**Context:** Service 04 is the first request that changes the car: on each ECU that obeys it, it erases stored
and pending codes, the freeze frame and the MIL, resets every readiness monitor to incomplete (so the car
fails an inspection until driven) and zeroes the distance and time since clear. Permanent codes stay. What is
erased cannot be read back, so the clear needs a gate: the report read and saved first, a check on the
engine, and a confirmation saying what clearing resets.

**Decision:**
- One path sends 04 (section 1). `ecuio_engine_service_allowed` stays reads only, and a `static_assert` keeps
  04 out of every one-shot list. A channel's clear is a small state in the engine that builds the one byte
  `04` itself after the gate passes, through the one-shot slot. A second `static_assert` checks that the
  clear's first request is a service the engine allows and that `04` is one it refuses, so the clear state is
  the one place `04` can come from. Nothing else can enrol it: not a def, a URI key or a list.
- The gate (section 2): `ecuio_session_clear_diagnostics(session, channel, generation)` clears one ECU, named
  by its channel, at the report generation the caller saved. Core refuses before sending when that report is
  not complete or its generation differs (`ECUIO_ERR_REPORT_CHANGED`, 17); a channel past the count is
  `INVALID_ARGUMENT`; after close `SESSION_CLOSED`. The worker checks the generation again on taking it.
  - Engine check: the worker asks `01 0C` first and sends `04` only on 0 rpm. A higher speed ends the clear
    unsent (`ECUIO_CLEAR_ENGINE_RUNNING`); no answer or a negative one ends it `_NO_ENGINE_SPEED`. The engine
    module is the channel a row asks PID 0C of, else the session's channel on J1979's engine reply ID
    (`0x7E8`, `0x18DAF110`); a functional channel (tx `0x7DF`) is never it and a functional `01 0C` is not
    asked. The user's confirmation is the front end's: core takes no flag for it.
- The user's word on the engine: `ecuio_session_clear_diagnostics` is `ecuio_session_clear_diagnostics_with`
  with flags 0. `ECUIO_CLEAR_ALLOW_RUNNING` records `01 0C`'s answer instead of gating on it (an ECU with no
  engine speed is cleared too) and asks `01 0D` next: `04` goes out at 0 km/h, and above it or with no answer
  the clear ends unsent as `ECUIO_CLEAR_MOVING` (7) or `ECUIO_CLEAR_NO_VEHICLE_SPEED` (8), unless
  `ECUIO_CLEAR_ALLOW_MOVING` gives the word on a moving vehicle too. Any other flag is `INVALID_ARGUMENT`.
- Each ECU by its own ID (section 3): a clear goes to one ECU's physical request ID, the channel that read
  it, never the functional `0x7DF`, so what is cleared is exactly what the report and saved file show.
- The result is in the report (section 4), in reserved room: the outcome (`ECUIO_CLEAR_NONE`, `_CLEARED`,
  `_REFUSED` with its code, `_UNANSWERED`, `_ENGINE_RUNNING`, `_NO_ENGINE_SPEED`, `_REPORT_CHANGED`,
  `_MOVING`, `_NO_VEHICLE_SPEED`), `clear_rpm` and `clear_kmh`, and `ECUIO_DIAG_CLEARING` while one runs.
  After a `44`, or no answer to `04` (which may have cleared), the channel reads its diagnostics again at
  once, at a new generation; a refusal changed nothing, so nothing is read.
- The app (section 5): saved first, always. Before any call the bridge writes every ECU's report to a file of
  its own in the recordings folder (`diagnostics-<YYYYMMDD-HHMMSS>[ <vehicle>].jsonl`, `havne-cli`'s
  `diagnostics` lines), whether or not Record sessions is on; a failed write stops the clear. The log names
  the file relative to Documents, never a path with an account name. "Clear codes..." is enabled once a read
  has completed while connected and opens a confirmation saying what clearing erases (permanent codes stay),
  that the engine works best off, that some ECUs refuse with it running, that a moving vehicle is asked about
  once more, and the saved file's name; Cancel sends nothing. Each ECU's outcome is an activity-log line.
- Transports (section 6): J2534 and ELM327 take a clear as an atomic request per channel with its generation
  on the worker's turn; `04` is one byte, its `44` matched by service, with no ELM327 count digit. `mock://`
  answers `01 0C` and `01 0D` from its drive cycle and clears its report as the fake ECU does (codes and
  freeze frame gone, P0420 permanent, byte C's monitors incomplete) at any engine speed; a new connect starts
  uncleared. Its drive cycle opens each loop with 15 s of key-on engine-off, then a 2 s start.
- `havne-cli clear <uri> --yes [--engine-running [--moving]]`: `--yes` is the user's word on the command
  line; without it the command is a usage error (exit 2) that sends nothing. Once every ECU's read has
  completed (30 s at most) each `diagnostics` line is written and flushed (output that fails asks no clear),
  and each clear is asked at that line's generation (`report-changed` if re-read; an ECU never read is
  `not-read`). A `clear` line per ECU, the read after, and an `end` line counting `cleared` and
  `not_cleared`, exit 0 only when every ECU answered `44`.
- A module's own clear through UDS 14: `ecuio_session_clear_module_codes(session, targets, count, flags)`,
  each target an `ecuio_module_clear_t` (channel, the codes report's generation, the group,
  `ECUIO_MODULE_CLEAR_ALL` for `FF FF FF`).
  - The gate is the same, on the module's codes report: read to its end at the generation given, else
    `ECUIO_ERR_REPORT_CHANGED` at the call or `ECUIO_CLEAR_REPORT_CHANGED` on the worker; its `19 02`
    answered, else `ECUIO_CLEAR_NOT_READ`, nothing sent. Speeds are judged once for every target under the
    same flags. A part-written module or a run or clear already under way is `ECUIO_ERR_IN_USE`.
  - Physical only: a functional channel is `ECUIO_ERR_INVALID_ARGUMENT`, since a functional `14` reaches
    modules nobody read. A plan's closing keeps its functional clear (ADR-0066).
  - One path sends 14: the clear state builds `14` and the group alone (a `static_assert` beside 04's); `54`
    is matched by service. A `14` goes inside a module's declared session (ADR-0067).
  - The codes report grows into reserved room (`clear`, `clear_nrc`, `clear_rpm`, `clear_kmh`,
    `clear_group`, `ECUIO_MODULE_CODES_CLEARING`). After a `54` or no answer the module's codes are read
    again (and its J1979 report when it reads one); a refusal reads nothing. The outcome stays until a read
    it does not owe starts.
  - `havne-cli clear <uri> --uds [--ecu <rx>]... [--group <hex>] [--yes] [--engine-running [--moving]]`
    writes and flushes each module's `enhanced_codes` line first; the confirmation on standard error names
    each module and the group, asks `yes` on a terminal and needs `--yes` elsewhere (exit 2, nothing sent).
  - Simulated modules answer `14` after their boot, session and security handling: `FF FF FF` takes every
    code, a code's own value that code, any other group `7F 14 31`.
- Python's `Session.clear` and `clear_module_codes` clear at the generation of the report the script read and
  kept (`report=`, `reports=`); without one they raise `ValueError` before anything is asked.

**Why:** Havne is no longer read-only; the README banner, DISCLAIMER.md and CONTRIBUTING follow the code. A car in limp mode may need a clear while moving, out of
traffic, and J1979 allows it either way, hence the explicit word. Refused: the user's word alone for the engine; a functional clear on `0x7DF` (reaches modules that never
answered the read, erasing codes unsaved); saving the report only into a recording (it may be off); a confirmation flag in core; 04 as a one-shot list item (keeping it
out of the shared path is the property worth keeping).

**Note (2026-12-17), a module's own clear goes whatever its read answered:** the `14` no longer waits on an answered `19 02` (owner, 2026-12-17: clear always sends `14`, as the reference tool clears each module with a physical `14 FF FF FF` whatever the one before answered, and reads none first). The report is still read to its end at the generation given and saved first; a module whose `19 01` or `19 02` went unanswered or refused, or which had no room to open (its clear's visit opens it or ends `ECUIO_CLEAR_NOT_OPENED`), gets its `14`. `ECUIO_CLEAR_NOT_READ` is no longer set; `havne-cli clear --uds` and the app's Clear send it alike. This supersedes the Why's "reaches modules that never answered the read" for a module's own physical `14`; the functional clear stays refused, as it reaches modules no channel names and whose report nobody saved.

## ADR-0043: VIN decode on the device

**Status:** Accepted.

**Context:** The VIN says the model year, the maker and whether it was read whole. NHTSA's vPIC decodes VINs
online, but a VIN must not leave the device (ADR-0027); vPIC also publishes its database for download. 49 CFR
565.15 sets the VIN's sections (manufacturer code in 1-3, or 1-3 and 12-14 when position 3 is 9; the check
digit in 9; the model year in 10, placed by position 7) and needs no data. Both front ends get the decode.

**Decision:**
- Core decodes what the regulation defines (section 1):
  - Check digit (565.15(c)): each character by Table III (digits their own; A-H 1-8, J-N 1-5, P 7, R 9, S-Z
    2-9) times its position's weight by Table IV (8, 7, 6, 5, 4, 3, 2, 10, 0, 9 to 2), summed modulo 11, a
    remainder of 10 written X. A mismatch is reported, never refused: other markets may not use the rule.
  - Model year (565.15(d)(1), Table VII): codes A-H, J-N, P, R-T, V-Y, 1-9 (30 in all); 0, U and Z are no
    year. A digit in position 7 places the code in 1980-2009, a letter in 2010-2039. The caller passes the
    latest model year possible (`ecuio_latest_model_year`, the UTC year plus one, used by the app, `havne-cli`
    and Python alike); a year past it is taken 30 years back and flagged `ECUIO_VIN_YEAR_EARLIER`.
  - Not a VIN: anything but 17 digits and capital letters other than I, O, Q is refused.
    `ecuio_identity_vin` takes any 17 letters and digits, so a refused VIN is still logged as the car gave it.
- The makes come from vPIC's standalone database (section 2): `scripts/vpic_wmi.py` reads the plain SQL
  release's zip and writes `core/src/vin_wmi_table.h`, committed, sorted, its header naming the release and
  the zip's SHA-256. Trailers and codes with an O are left out. The label is the make vPIC names, not the
  legal manufacturer name; a code several makes share lists them all. The script refuses non-ASCII makes and
  a duplicated code, and core checks the table at compile time. A refresh is a rerun on a newer release; the
  table never comes from the network. A code from outside the US market reads as unknown, not guessed.
- The C ABI is `ecuio/vin.h` (section 3): `ecuio_vin_decode(vin, latest_model_year, &info)` fills
  `ecuio_vin_info_t` (32 bytes: flags `ECUIO_VIN_CHECK_MATCHES`, `ECUIO_VIN_YEAR_EARLIER`, the model year, the
  check digit it works out to, the code and its length); `ecuio_vin_make(code)` returns the make or "" for an
  unlisted code; `ecuio_vin_source()` names the release. No session is needed.
- Each front end (section 4) says the same thing from the same calls (`SessionBridge::vinSummary`,
  `cli/vin_line.h`), dropping spaces and taking lower case in a typed VIN. The app writes a `VIN:` line in the
  activity log and `events.log` as soon as core has the VIN, and Settings, Vehicle has **Look up a VIN**,
  never stored. `havne-cli stream` writes a `vehicle` line (the first ECU's `rx` and the decode) once per new
  VIN ahead of the `identity` lines; `havne-cli vin <VIN>` writes a `start` and a `vin` line, not a VIN is
  exit 2.

**Why:** Offline decoding keeps the VIN on the device. Refused: vPIC's online API (leaks the VIN,
ADR-0027); vPIC's whole offline decoder (most of a multi-hundred-MB dump, for year and make); extracting the
table at build time (a release could change with no commit showing it); community VIN libraries (one draws a
share-alike list from Wikipedia); the legal name as label (inconsistent). Costs: about 110 KB of data in
core; a heavy truck's or older VIN's year may be off by 30 within the bound (the flag says when); the CLI's
`identity` and `vehicle` lines put the VIN on stdout, so shared output needs the care an `events.log` does.

## ADR-0044: Trouble-code titles on the device

**Status:** Accepted.

**Context:** The Diagnostics page and `havne-cli` show codes as written ("P0301"), which a user then looks
up. SAE J2012 names the generic codes. Five open lists were compared against each other and J2012's 2002
edition (110 codes transcribed): Wal33D's dtc-database (MIT) names the same part and fault on every
transcribed code; OBDex (CC0) contradicts it on 76 codes and adds unsourced ones; python-OBD (GPL-2.0) agrees
but would bind the code that ships it; mytrile (MIT) is shifted one row over a range; Gershy13 has too few.

**Decision:**
- Wal33D's generic titles, in SAE's powertrain and network ranges (section 1): P0, P2, P34-P39 and U0, U3.
  Left out: a manufacturer's ranges (P1, P30-P33, U1, U2), whose meaning is each maker's so a generic title
  would mislead; and body and chassis codes (B, C), which services 03, 07 and 0A rarely report and where the
  lists disagree most. No urgency is given: none of the lists rates one.
- `scripts/dtc_titles.py` reads Wal33D's `data/source-data/p_codes.txt` and `u_codes.txt` and its `LICENSE` at
  one commit and writes `core/src/dtc_titles_table.h`, committed, with the commit, each file's SHA-256, the
  license, then each code and title sorted by code. Manufacturer-range lines and a title that is itself a code
  are left out; curly quotes become straight ones and an en dash a hyphen so core's strings stay ASCII; other
  non-ASCII, a duplicated code, or a line that is not `CODE - Title` stops the script. Core checks the table
  at compile time (sorted, unique, every title text). A refresh is a rerun on a newer commit.
- Four calls in `core.h` beside `ecuio_dtc_format` (section 2): `ecuio_dtc_parse(text, &code)` ("P0301" to
  0x0301; upper case, first digit 0-3); `ecuio_dtc_title(code)` ("" outside the list);
  `ecuio_dtc_title_source()`; `ecuio_dtc_title_notice()`, the MIT notice whole.
- The license's notice ships with the titles (section 3): core compiles it in, so each binary holding the
  titles holds it (app, `havne-cli`, core library); the Windows zip, core's packages, the AppImage and the APK
  carry a `THIRD_PARTY_NOTICES` file, and `NoticesTest.EachNoticeCarriesCoresData` checks each holds
  `core/THIRD_PARTY_NOTICES.txt`'s sections word for word. The app does not name the list or license on
  Diagnostics; the release notes name both under "Third-party data". Havne's own license stays MIT.
- Each front end (section 4): the app shows each titled code under its list and the freeze frame's title
  beside its code, and Diagnostics has **Look up a code**, with or without a session. `havne-cli`'s
  `diagnostics` line adds `titles` beside `codes` (null where none) and `title` beside the freeze frame's
  `code`; `havne-cli dtc <code>` writes a `start` and a `dtc` line, not a code is exit 2. The saved report
  before a clear carries titles; the activity-log line keeps codes alone. Lookups drop spaces and lower-case.

**Why:** Offline, in core, the same in both front ends. Refused: OBDex (shifted rows, unsourced prose);
python-OBD (the GPL would bind the shipping code); manufacturer lists (no stated source; a wrong title for a
maker's code is worse than none); online lookup (needs a network); a packed string table (MSVC refuses a
literal past 64 KB). Costs: about 566 KB of data in core; titles are J2012's names in a later edition's
wording, never checked against the current edition; a later-defined, manufacturer or body/chassis code shows
no title.

## ADR-0045: Inspection readiness

**Status:** Accepted.

**Context:** A driver asks whether the car would pass an emissions inspection today or needs more driving
(monitors start over after a clear or a battery change). The federal OBD rule is 40 CFR 85.2222: (c)(1)
incomplete monitors are sent away to be driven; (c)(2) a model year 1996-2000 car with two or fewer unset
monitors, or a 2001 or newer one with at most one, may pass undriven; (d)(1) a commanded MIL fails. States
run stricter programs and Havne knows no car's state, so it judges by the federal rule only.

**Decision:**
- Core judges, both front ends show it (section 1): `ecuio_diag_inspect(reports, count, model_year, &out)` in
  `core.h` takes every channel's report and the car's model year (0 when unknown) and fills
  `ecuio_inspection_t` (24 bytes): the verdict (`ECUIO_INSPECTION_*`), the incomplete monitors' count and ids,
  how many the model year allows, and the reports counted. The reports are one car's: a monitor is incomplete
  when any ECU that has it says so, and the MIL is on when any ECU commands it. A report counts once PID 01
  has answered.
- Verdicts, in the order checked: `READING` (a report asked is still being read); `UNKNOWN` (no ECU answered
  PID 01); `NOT_COVERED` (model year before 1996); `MIL_ON` ((d)(1)); `READY`/`NOT_READY` (the incomplete
  count against the model year's allowance, (c)(2)); `YEAR_NEEDED` (no model year and exactly two incomplete:
  1996-2000 allows them, 2001 on does not). With no model year one incomplete passes and three fail.
- Every listed monitor counts (section 2): PID 01 lists only those the ECU has, and every listed monitor that
  reads incomplete counts, continuous or not; counting one an inspection would skip only makes it stricter.
- The model year is the VIN's (section 3): both front ends decode the first channel's VIN (ADR-0027 section 3)
  with this year plus one as the latest (ADR-0043); without a VIN it is 0.
- Each front end (section 4): the app's Diagnostics shows an **Inspection readiness** card above the ECUs once
  every read has completed: one sentence (the verdict, incomplete monitors by name, the allowance) and the
  rule's name and reach. `havne-cli stream` writes an `inspection` line after the `diagnostics` lines of a
  completed read: `verdict` (`ready`, `not_ready`, `mil_on`, `year_needed`, `not_covered`), `model_year` (null
  with none), `incomplete` (names), `allowed` (null with no year), `reports`, `rule`. Neither writes anything
  while a read is under way or when no ECU answered PID 01.

**Why:** One federal rule, named, beats a guess at a state's program, and the car is judged as a whole, not
each ECU alone. Costs: a stricter state program can fail a car this calls ready; the lamp's own check
((d)(3) and (d)(4)) and a station's other tests are out of reach, so the verdict is the OBD readiness part
only; a misread model year moves the allowance, which the year shown beside the verdict makes visible.

## ADR-0079: Triage after another tool's failed flash, read only

**Status:** Accepted.

**Context:** A module another tool left part-written sits in its bootloader: it answers none of the default
session's reads, its peers log U0100, and a person can't tell whether it is alive or dead. Havne recovers only
its own journaled flash (ADR-0072), so the first help is a scan that says which modules still answer.

**Decision:**
- `havne-cli triage` and the app's Diagnostics **Copy triage** read each module as a scan does (identification,
  the emissions reads, UDS 19 01 and 19 02), then send one tester present, 3E 00, to a module none of those
  answered positively: `ecuio_session_probe_module` in `core.h`, through the DID read's slot, its own talk kind
  whose ceiling is 3E 00 alone. No session change, no clear, no write.
- The judgment (`cli/triage_lines.h`, shared by both front ends): `answering` on any positive read;
  `bootloader` ("answers, likely in its bootloader: recoverable over OBD by a flash tool") when it answers the
  tester present or a session request, refuses a read with 7E or 7F (not in the active session), or refuses
  its reads while a peer holds U0100 naming it; `refusing` when it only refuses; `not_answering` otherwise.
  Generic UDS cues only: U0100 names the engine ECU at 0x7E8 (ISO 15765-4); any other U0100 to U02FF is listed
  for the car, not tied to a module. A plugin may add a make's own cues.
- The output: one `triage` line a module (state, verdict, reasons, ids, codes) and, with `--text` or the
  app's button, a text for a support thread. Both leave out the VIN (09 02, F190), the serial (F18C) and any
  item the shape of a VIN.

**Why:** The cue that separates a module in its bootloader from a dead one is an answer to something no
default session refuses; 3E 00 is the least such request and changes nothing. Costs: a module whose
bootloader ignores 3E 00 and every read reads `not_answering`; a module that answers nothing in any session
is beyond any read.
