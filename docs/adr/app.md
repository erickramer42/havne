# App decisions

The app's views and profiles: vehicles, the analysis log, dashboards, night mode, the drive view, car-sized
profiles, the screen-grab hook and the navigation.

## ADR-0027: Vehicle profiles, a named vehicle remembers its connection, its plotted signals and its recordings' name

**Status:** Accepted. Amended by the dated rule below: a VIN never changes the pick.

**Context:** Each connect makes the user set up adapter, profile, DIDs and plotted signals again. The VIN arrives
after the connect, when profile and DIDs are already in the URI, so the VIN can only confirm a choice made
before connecting. The VIN is personal data and the preferences may be pasted into a bug report.

**Decision:**
- Section 1: a vehicle is a named entry the user picks (or "None"). It keeps its last connected adapter URI
  (query whole), its plotted signals and its VIN key. Plotting is stored as `unplotted` (unticked from Live's
  default) and `plotted` (ticked past it), both lists of signal keys; a text no row answers is carried through
  saves, at most 1024 per list. Missing `plotted` reads as none; a non-list drops the document.
- Labels: 1 to 40 characters after trim, unique ignoring case; defaults "Vehicle N" (lowest unused) and
  "<label> (copy)", "(copy 2)"; none comes from the VIN. Operations (Vehicle section, every platform, no popup,
  disabled while a session is not idle): New, Duplicate (not the VIN key), Rename, Forget the VIN, Forget and
  Forget all (also the salt); removals confirm in place. `mock://` and `replay://` do not use vehicles.
- Section 2: a successful adapter connect stores the URI on the picked vehicle. The recording folder is
  `<yyyyMMdd-HHmmss>[-n][ <label>]`; `ecuio_recorder_open` reduces the label (ASCII letters and digits, space,
  `-`, `_`, `.`, at most 40) and the header gets a `vehicle` `caller` line.
- Section 3: the VIN is `ecuio_identity_vin` (`09 02` text, else `22 F190`; ASCII letters and digits upper-case,
  accepted at 17). It is taken once core flags `ECUIO_IDENTITY_VIN` (set when `09 02` answered a VIN, or `22 F190`
  did and `09 02` has an outcome), not when the identity completes. QML never sees the VIN: `Bridge.vinKey(salt)` is the hex SHA-256 of a per-install 16-byte random salt
  (`Bridge.newSalt()`) and the VIN. This obscures, it does not protect. The VIN itself stays in the activity log
  and `events.log`. `havne-cli stream` writes a `vehicle` line per new VIN before the identity line.
- Section 4 (current rule): a VIN never changes the pick, because the URI and profile are fixed at connect. A
  first VIN is learned by the picked vehicle; a match changes nothing; another saved vehicle's VIN is offered
  ("pick <other> for the next connect") in the log and the Vehicle section; an unknown VIN adds an unpicked
  "Vehicle N" with the connection's URI. One key belongs to one vehicle. The session is never reconnected and
  the recording keeps its folder.
- Section 5: one JSON document in QML `Settings` (category `vehicles`): `salt`, `picked`, `list` of `id`,
  `label`, `vinKey`, `uri`, `unplotted`, `plotted`; rules are pure functions in `VehicleBook.qml`. A document
  that does not parse, or an entry missing a field, is dropped whole and not overwritten until the next change.

**Why:** Profile and DIDs precede the VIN, so VIN-only keying fails; reconnecting would drop a session and a
recording; a plain VIN would travel in registry exports; a C++ store would split the preference's owner; a
make-and-model default needs an online decoder; folders with open files can't be renamed on Windows.

## ADR-0056: The analysis log: picked signals logged at the bus's own pace between Start and Stop, one wide row per sweep

**Status:** Accepted.

**Context:** Analysts work from a log of a few dozen chosen signals over a planned drive: one header, time first,
one column per signal with its unit, one row per pass with every cell filled. Record sessions spans the whole
session, a session asks the whole profile whatever is ticked, and the CSV export was long form, in `havne-cli` only.

**Decision:**
- Section 1: connect, pick, Start log, drive, Stop log; the recorder writes as it goes, so a crash keeps all.
- Section 2: `ecuio_session_set_focus(session, ids, count)` narrows the rotation to requests carrying the picks
  until called again; count 0 asks the whole set. Others are parked (in the table, not refused); picks run in
  one rate class; packing continues. Passive signals are not asked, the focus only picks what the log keeps. The
  probe and DID scan are untouched. The call runs between two requests. A picked computed signal keeps its
  inputs' requests; the recorder and CLI still name the caller's ids.
- `ecuio_session_set_focus_with(..., min_sweep_ms, flags)`: a minimum time between sweeps of a focused session
  (0 none, at most `ECUIO_FOCUS_MIN_SWEEP_MAX_MS`, 60000); a bad flag, time or a time with no picks is
  `ECUIO_ERR_INVALID_ARGUMENT`. Only the rotation waits (the walk, identification, diagnostics and DID scan go
  out in the gap). The header notes `min sweep`.
- `ECUIO_FOCUS_DEFAULT_PICK`: a front end's own pick (ranked signals, gauges, ticks, in set order, each once)
  asked as a focus. The recording names it on a `pick` line instead of `focus`, and the wide CSV takes columns
  only from `focus`. An empty pick is refused. Under a log the log owns the focus.
- Section 3: `ecuio_session_record` also accepts a started session (time 0 at the attach); a second attach while
  one is live is refused.
- A focus change after the attach is a timed `pick` or `focus` activity line from core, only when picks, kind
  or minimum differ; header lines hold at most 4 KiB of names; the folder export keeps both.
- Section 4: a row is written once every picked signal has a sample newer than the previous row's; its time is
  the completing sample (integer ms from the log's start); each cell is the signal's newest value, held, never
  interpolated or averaged. A signal silent for 1 s (or 3x its own interval if longer) leaves the rule and its
  cells are empty, never 0, never held. A column whose usual interval is over 16x the lower median of the
  others' is sparse and paces no row (none is sparse with no other interval to compare). Rows derive at export,
  so older recordings work. No rate ceiling while logging.
- Section 5: the wide CSV is the default (`ecuio_export`, app, `havne-cli`): `Time (ms)` then `Name (unit)` in
  picked order, comma, CRLF, RFC 4180 quoting, a formula-shaped name fails the export. Units follow the app's
  choice or `--units` through `ecuio_display_convert`, with each signal's decimals (MAF two). Long form stays
  under `--layout long`. Export covers the whole log; the row interval (every sweep, 100 ms, 250 ms, custom) has
  its size estimated first, and thinning keeps each row's newest values. Scrubbed as ADR-0054 has it.
- Section 6, navigation aids, not trims. A pull: throttle at or above 80 % for at least 1 s while vehicle speed
  rose, shorter dips kept inside; engine load stands in without throttle, engine speed alone without speed. It
  ends at the throttle's lift. A steady cruise: at least 10 s from 35 mph, speed within 2 km/h, throttle within
  3 %. Roles are chosen in core by unit then name. `ecuio_recording_stretches` and `ecuio_recording_find_with`
  take an `ecuio_cancel_t`.
- Section 7: the app's Start log, Stop log and Export; `havne-cli log <uri> --signals <names> <folder>`, `export
  --layout wide|long --rows sweep|<ms>`; Python `set_focus`. Compare's Difference needs one name and unit.

**Why:** Reconnecting with the picked set blanks Live and is slow on ELM327; a per-sweep marker helps no old
recording; a rate ceiling discards data (size is set at export); trimming to pulls cuts steady state; averaging
hides spikes.

## ADR-0057: Configurable dashboards: pages of gauges, each bound to a signal by a reference that outlives the profile

**Status:** Accepted. Amended by ADR-0058 for themes.

**Context:** The Dashboard had gauges tied to def IDs and profiles. Users want pages built from a library, usable
across vehicles, surviving a restart, and never losing a layout because a signal is missing.

**Decision:**
- Section 1, kinds, append-only (a name is never reused): `analog`, `ring`, `bar`, `segments`, `digital`,
  `seven-segment`, `sparkline` (window 10 to 120 s), `shift-light`. Common options: `from`, `to`, `coldBelow`,
  `warnFrom`, `dangerFrom`, `decimals`, `peak`. Static items are built once; per frame only opacity changes.
- Section 2: a reference is `id:<n>` (a built-in set's def ID) or `key:<key>` (a signal file's or plugin
  variant's own def). A cell holds up to 8 and shows the first the set provides. An unknown form is kept and
  matches nothing. Names and file def IDs are never references; `uds-generic` rows have none. Core adds
  `ecuio_signal_file_key` and `ecuio_def_range`; `SignalHub` is keyed by ref. A ref also reaches a signal that
  ADR-0065's merge replaced.
- Section 3: a layout is never changed by a missing signal. The gauge shows "-" and the first note that
  applies: "no session", "not in this profile", "not supported by this car", "refused", "waiting for data".
  Text rows are never offered; an enum row only to `digital`.
- Section 4: two forms, phone (`Theme.mobile`, tablets included) and desktop, each with its own pages; layouts
  never cross forms. A form has 1 to 10 pages of 0 to 24 cells, stored in order and placed first-fit
  (`DashboardBook.place`); the row unit is a quarter of the column width. Phone: 6 columns upright, 12 on its
  side, `w` 1 to 12, `h` 1 to 48 in steps of 3. Desktop: columns follow width (2 to 12), `h` 1 to 16, pages as
  tabs.
- Section 5, edit mode: Edit, or a long press on a gauge (release opens its menu, a move reorders). Add (kind,
  then signals, with no session the URI's profile), the cell panel, Copy and Paste, page controls (never remove
  the last), Reset to built-in. Panels sit in the page, never a `Popup`. Undo keeps 50 steps, groups like edits
  of one cell within 1.5 s and empties on Done. The desktop can edit the phone form in a 384 px frame.
- Section 6: options are in the decoded unit, stored with `unit`, shown through `Bridge.displayValue`. A row in
  another unit gives the gauge the row's range. A new gauge's range is `DashboardBook.defaultRange`: a table by
  unit, then the field's range, then 0 to 100.
- Section 7: QML `Settings`, category `dashboards`: `phone`, `desktop` (JSON), `phonePage`, `desktopPage`. A form
  with no stored text shows the built-in layout and stores nothing until the first edit. The document is
  `format` 2 with `pages` of `cells` (`kind`, `w`, `h`, `label`, `refs`, `unit`, `options`); the key is `refs`,
  never `signals`. A format 1 text is checked at format 1's bounds, then upgraded in memory (phone spans x3, `w`
  clamped to 12), written only on the first edit. Unknown kinds and keys are kept and written back. A known
  field of the wrong type or range drops that cell or page. Unparseable text or a newer format shows the
  built-in layout and leaves the text; the first edit copies it to `phoneUnread` or `desktopUnread`. Bounds: 10
  pages, 24 cells, 8 refs, label 40, 64 KiB. Rules are pure functions in `DashboardBook.qml`.
- Layout file: the document plus `form` and `files` (at most 32 `{name, sha256}`), read up to 82,400 bytes.
  A file is refused on the other form; one without `form` is read as the loading form with a note. Files are
  named, never bundled; a missing one reads "not in profile". `havne-cli layout check <file> [--form]` ports
  the rules (exit 0 reads, 1 refused, 3 unreadable); `tests/data/layouts/` is the shared corpus.
- Section 9, colors: every gauge color comes from `Theme` roles (`gaugeFace`, `gaugeValue`, `gaugeNeedle`,
  `gaugeTick`, `gaugeWarn`, `gaugeDanger`); past `dangerFrom` a mark and a heavier stroke, not hue alone. A
  picked color holds 3:1 on its look's surface; a custom color is lowercase `#rrggbb`, else the default.

**Why:** Names differ between sets and def IDs renumber, so references; positions would not reflow across
widths, so order plus spans; one bad gauge should not cost a page. A file per form was refused for the single
preference store. `havne-cli` has no dashboard: gauges are display only.

## ADR-0058: Night mode as its own control, with an amber and a red style

**Status:** Accepted.

**Context:** One theme list mixed the occasion (night) with the style, so a schedule and a one-tap switch would
need to know which theme "night" means. A driver wants night on at dusk without hunting in Settings.

**Decision:**
- Section 1: separate `ui` keys: `look` (`dark`, `daylight` shown as Light), `night` (`off`, `on`, `schedule`),
  `nightStyle` (`amber`, `red`), `nightFrom` and `nightUntil` (default 19:00 and 07:00), `nightOverride` with
  its expiry. The palette is resolved, never stored, and night wins over the look. Palettes: `dark`,
  `nightAmber`, `nightRed` (`Theme.nightPalettes`). A value outside its list reads as the default; modes are
  append-only strings.
- Section 3, night palettes: no trace brighter than the text, `gaugeReadout` is the text color, text 4.5:1,
  outline 3:1, warm hues only; `textOnPrimary` labels a `primary` fill (4.5:1) and night keeps dim fills.
- Section 4: when `night` is absent and `ui/theme` present, it maps once (`dark` off, `lowGlare` on amber,
  `night` on red); the old key is never written again.
- Section 5, schedule: wall clock, `from` inclusive, `until` exclusive, may cross midnight; `from == until` is
  refused. `Theme.refreshNight()` runs on a 30 s timer, on a setting change and when the app becomes active;
  the clock is a replaceable seam. A tap in schedule mode sets the override to the opposite of what is shown,
  expiring at the next boundary; a tap while one is in force, or a change to Night, From or Until, clears it.
  The switch's words name when the shown state next changes ("On until 07:00").
- Section 6: `NightSwitch.qml` (a dot and "Night", hit area `Theme.touchTarget`) ends the Dashboard's
  link-state row on every form, its `Accessible.name` stating state and action.

**Why:** Three themes make night a style choice in two places; one palette with a hue parameter loses the
hand-tuned contrast floors. Amber is more legible, red dimmest, so both are offered.

## ADR-0059: The drive view: the phone's Dash with every bar hidden, the screen kept awake, and one route for Back

**Status:** Accepted.

**Context:** In a car the gauges are the point and chrome is read once. A driver's taps are coarse and
accidental, iOS has no back, Android's Back differs by navigation mode, and the app draws under system bars.

**Decision:**
- Section 1: a state of the Dash page (`driving`), phone form only, entered by the tool row's Drive button with
  a session connected and edit off. It shows the user's own pages; long press does nothing.
- Section 2: top bar, tool row, tab bar, page indicator and system bars are hidden. A 28 dp status line stays
  (link state, address, and while a log runs its time and size); it takes no taps. Stop log in the view does
  not open the viewer; the line says "Log ended" for the hide delay.
- Section 3: a tap slides the bars over the page (no reflow); they hide after the delay, a press on a bar
  restarts it, the button then reads Exit drive. Any route off Dash is Exit drive (clears `dashboards/phoneDrive`,
  restores system bars). The bars reveal by themselves, held, on `fault` and while `Bridge.logNotice` has words,
  not for `quiet`, `requests`, `stopped` or `degraded`. `disconnected` ends the view and keeps the setting;
  `stopped` keeps the view. "Tap for the controls" shows on the first three entries.
- Section 4: `Main.qml`'s `goBack()` is the one Back route: hidden bars reveal, revealed bars leave; a Settings
  subpage closes, Log returns to its origin, Connection via "Other address..." returns to Dash, an open recording
  returns to Recs; otherwise the system takes it. The manifest sets `enableOnBackInvokedCallback="false"`; the
  tap and Exit drive are the dependable exits.
- Section 5: full screen from QML (`Immersive.enter` and `leave`).
- Section 6: with a session connected and the app in front, the screen stays on when plugged in, or on battery
  while Dash shows: the pure `keepAwake(connected, powered, onDash)`, "powered" meaning plugged in, not
  charging, polled every 5 s. The desktop never asks.
- Section 7: `dashboards/phoneDrive` is set on entry and cleared by leaving the view. The app never opens in
  it; it enters when a session connects with the setting on, Dash showing and a non-`replay://` URI. With no
  session the phone's Dash lists `session/recentUris` (at most 5, newest first) with one Connect.
- Sections 8 and 9: works upright and on its side, with an orientation lock in the view only. Settings: hide delay 2, 4, 8 s or Never (`ui/driveHideMs`, default 4 s), orientation Follow, Upright, On
  the side (`ui/driveOrientation`). The panel's row pitch fills the screen without changing any `h`.

**Why:** Tap-to-exit drops the view on a stray touch, swipes collide with scrolling and Android's shade, Back is
Android only. Reopening in the view at launch shows a dark empty page in a garage. A drive page of its own
would double what a user edits.

## ADR-0065: A car-sized profile: a set defines many signals, a session asks few, and a vehicle's plugins are read together

**Status:** Accepted. Amends ADR-0015, ADR-0019, ADR-0046, ADR-0049, ADR-0051 and ADR-0052 where stated below.

**Context:** What a set defines, what a session asks and how many modules it talks to were one number. A real
car outgrows all three (a test car has 18 answering modules), and asking everything costs bus time (about 10 s
a sweep at 1024 requests). A vehicle that picked several plugins read exactly one.

**Decision:**
- Section 1: a set may define far more than a session asks; nothing is asked until picked. A car is one merged set with limits counted per module.
- Section 2, the pick is the union of: plot-ranked signals, the dashboard's gauge signals, the user's ticks (kept per vehicle by key) and the signals
  an attached condition reads (core's rule). A set that ranks nothing is asked whole, except one deriving more requests than a session may ask, which
  is asked for nothing until picked, with the Log saying so. It is the focus, set before the session starts and on each change; the walk, DID scan,
  identification and diagnostics run outside it. "Not asked" differs from "not sent" and "Refused".
- Section 3: tables are sized at create from the set; nothing is allocated on the worker later. `ECUIO_PROFILE_MAX_REQUESTS` (1024) is the most
  requests a session has in rotation (reply timing's row pool); a pick past it is refused in words. Ceilings guard bad files: 1024 requests per module
  (`ECUIO_MODULE_MAX_REQUESTS`), 1024 signals and 1 MiB per data file, 16,384 signals and 4 MiB for a merged set.
- Section 4: each module rotates its own picks, one request outstanding per module, in one rate class; the minimum time between sweeps applies to the
  pick.
- Section 5 and step 5: `ECUIO_MAX_CHANNELS` is 32 and the pick decides which modules are open: opened when a signal on it is picked, closed when none
  is, and an unpicked module is sent nothing. Modules are never swapped through slots (a swap loses an extended session). J2534 has one flow-control
  filter per module on its exact reply ID, ELM327 one receive filter (`AT CRA`, else `AT CF` and `AT CM`), SocketCAN kernel filters. Requests in
  flight are capped at 4 (`?inflight=<n>`). All modules share one ID width.
- Section 6 (`feat!`): set layout 5, `ecuio_channel_decl_t` 16 bytes. `ecuio_session_info_t` keeps 432 bytes; `channel_count`, `rx_ids` and `tx_ids`
  cover the first 4 modules, `module_count` and `ecuio_session_get_module` give all, the reports are read by index with open, closed or no-filter
  flags. A repeated name is valid in a set (`ECUIO_VALIDATE_ERR_DUPLICATE_NAME` is retired, value never reused); formats 1 and 2 still refuse it.
  Recording format 4 writes values under the signal's key (`signals.csv`, the `signal`, `focus` and `pick` header lines), `plugin` lines in merge
  order and timed `module` lines; formats 1 to 3 read by name; queries and `--signal` take a key or a name one signal has.
- Sections 7 and 8: a plugin variant holds every module and identifier its plugin knows, the author ranks a few; format 3 gives an ECU an optional
  `name`. A condition's input is rule 4 and opens its module. Section 10: the simulated ECU answers every module up to the ceiling, with per-module
  faults (`faults=late:3@7EA`).
- Section 9: a vehicle's picks (at most 16, `obd2` a pick word) merge in core with `ecuio_signal_file_merge` (`ECUIO_MERGE_BASE_OBD2`, or
  `ECUIO_MERGE_BASE_MODULES` for the base's modules alone) into an ordinary format 3 signal file (`parts`, `needs`, `base_modules`), deterministic,
  each part keeping its `source` and license (share-alike stays with its own part). Parts are layers in pick order; the vehicle's own variant merges
  last and wins. Modules with equal reply and request IDs are one; a clashing module, another ID width or one past the ceiling is left out with a
  note.
- A signal is its address (module reply ID, request, field), not its name: the same key replaces, then the same address replaces, else it is added; a
  name alone never replaces and names may repeat (screens add module or part to tell them apart). `obd2` is never replaced: a part's signal at a base
  address is kept beside it. The address key is core's text for module, request and field, the same on every device; computed signals use their
  author's key or `id:<n>`. A replaced key stays a second key of the winner, so gauges and conditions still read. Vehicle ticks are kept by address
  key. `needs` lets an expression read keys another part provides, left out with a note when absent. The profile is `merged.<16 hex>` (SHA-256 of the
  parts' profile names). The merge fails only when nothing is left or the set's bounds are passed. `havne-cli --together` and Python
  `SignalFile.merge` do the same.
- Section 11: the engine holds the cap and a slot per module; the module whose due request waited longest takes a free slot. The cap starts at 4 (or
  the open modules if fewer), rises one slot after a clean stretch counted in sweeps of the slowest module, and backs off to the last clean step on
  overflow, a lost reply with several out, a busy answer or replies past P2. ELM327 keeps one command on the line. Through the VX a segmented reply
  loses another module's single-frame reply, so no other channel is asked while one is on the bus (`?hold=0` turns it off). A silent channel is quiet:
  its rotation backs off until any frame from it.

**Why:** Raising the constants makes every sweep pay for what is defined. Slicing variants to a budget,
rotating module slots, and merging by name (names repeat across modules) were refused.

**Note (2026-12-30), the address key of a bit run (ADR-0099):** a def of byte order `ECUIO_BYTE_ORDER_BE_BITS` is
keyed `<id>:<key>:<byte>.<msb>:b<bits>`, so no little-endian def over other bits shares it; every other key is
as before.

## ADR-0079: A screen-grab hook for scripted runs, compiled in only on request

**Status:** Accepted.

**Context:** A scripted run, a reviewer's or an agent's, has no way to see a screen without a person launching the app and taking a screenshot.

**Decision:** A build with `-DHAVNE_APP_GRAB=ON` (default OFF, never in a release or packaging build) reads `HAVNE_GRAB_DIR` and `HAVNE_GRAB_SCREEN`. With both set it opens the named screen (`consent`, `dashboard` or `diagnostics` on `mock://demo`, or `connect` with no session), saves the window at logical size as `<dir>/<screen>.png` and keeps running. An unknown name logs once and writes nothing; no transport but `mock://` is ever opened; core is untouched.

**Why:** Compiling the hook out leaves a release app with no file written on an environment variable's word. The consent screen is a fixed demo screen: `mock://demo` has no conversation plugin that asks.

**Note (2026-12-28), a command channel to drive the app by the feature map:** the same build, and no other, compiles `app/platform/featuredrive.cpp`, a local server (Qt's `QLocalServer`: a named pipe on Windows, a socket file on Linux and macOS, opened with `UserAccessOption` so only the user who started the app reaches it). It is off unless `HAVNE_DRIVE` names it and `HAVNE_DRIVE_TOKEN` holds a token of 16 or more characters; every request carries the token, and a wrong one is answered once and the connection dropped. `scripts/feature_drive.py` is its client and takes the map's names (`start`, `go`, `press`, `type`, `pick`, `read`, `wait`, `shot`, `log`, `stop`), one JSON request and one JSON answer a line. `start` runs the app offscreen with its own `HAVNE_SETTINGS_DIR` and Qt's test paths for its data, never the user's, and connects only to `mock://`, `replay://` or the fake J2534 DLL; the channel refuses any other URI itself as well. `stop` ends the app by its PID, never by name. A press is a mouse press and release sent to the window at the control's center after scrolling it into view, and Qt Quick's own hit test decides what takes it: a control under another item answers "covered" with that item's name, a disabled one "disabled". Typing is key events to the focused field. A control whose map effect is `writes-module`, `deletes-file` or `leaves-app` is refused unless `--allow` names that effect, and `go` gates every control it presses on the way the same way. `ScreenGrabOffTest` pins the channel too: both files compile only inside the `if(HAVNE_APP_GRAB)` block, and no other app file reads `HAVNE_DRIVE`. Refused: a TCP port (reachable from other users and other machines), Windows UI Automation (a visible desktop, Windows only), and calling a control's `clicked` directly (it would press a covered or disabled control a person can't).

## ADR-0082: One navigation whose form follows the window's height

**Status:** Accepted.

**Context:** A phone on its side gave a fixed bottom tab bar a seventh of its height, the height Dash and the drive view need most, and the desktop's text sidebar took 220 px of every page's width. A choice by platform would give a tablet a phone's tab bar and a short desktop window a sidebar it has no room for.

**Decision:** The pages have one list and one rule for the form that shows it. A window under 480 dp of usable height (`Main.isShort`) gets a drawer opened from a menu button in the header, with no bar at the bottom; else a narrow window (`Main.isCompact`) gets a bottom bar of five tabs, each an icon over its label; else an icon rail 56 px wide, with a tooltip for each name and a toggle at its foot that widens it to 184 px (remembered). Every target is at least 48 dp on a phone. Back and Escape close an open drawer first.

**Why:** Height is what the bars take; a rule on it gives the landscape phone its height back without a platform test, and a desktop window made short gets the same drawer. The tab bar stays for an upright phone, where a thumb reaches the bottom edge.

## ADR-0097: Connecting without hunting: grouped adapters and a reconnect on open

**Status:** Accepted.

**Context:** Dash's and Settings' lists showed every paired Bluetooth device, so finding the adapter meant reading past headsets and watches, and a Windows Bluetooth port read as a bare "COM5". Each open of Havne needed the same taps again.

**Decision:** The connect lists group and never hide: every row stays selectable. With a recent address, Recent comes first and the rest folds into "Other devices". With none, the likely adapters come first (a Bluetooth device with the serial profile 0x1101 where the platform lists profiles, or a known adapter name; every wired adapter), and every other device folds. A device class no adapter has (audio, wearable, health) folds either way. Signal strength orders only BLE scan results, and only among themselves. Windows names a Bluetooth COM port by its paired device ("COM5, OBDLink MX+"), read from the registry's serial-profile entries; the address stays `elm327://COM5`. A setting "Connect to the last adapter when Havne opens" is off by default and offered once, inline on Dash, after the first good connect to a real adapter (`j2534://` or `elm327://`), answered either way. When on, the app tries once at start: the picked vehicle's address, else the latest recent live one; never `mock://` or `replay://`; no retry loop. The attempt is core's own; the app gives the try 15 s to count, and a result inside it, with Dash showing on a phone, enters the drive view. A later result connects as any connect does.

**Why:** A fold keeps a mispredicted row one tap away where a filter would hide the adapter the user owns. This is the first thing Havne does unasked, so it is opt-in, bounded to one try and to a real adapter. A new connect timeout would reach into core; the app bounds only what it does with the result.
