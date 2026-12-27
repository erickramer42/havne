# Diagnostics decisions, on the device

What core decodes on the device for the diagnostics: the VIN, trouble-code titles and the inspection verdict.
The rest of the area is in [diagnostics.md](diagnostics.md).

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
