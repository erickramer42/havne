# User guide

How to do each task in the Havne app, on a desktop or laptop and on a phone. The address you connect with,
and every option it takes, is in [addresses.md](../addresses.md). Read [DISCLAIMER.md](../../DISCLAIMER.md) before
connecting to a car.

The pages (Home, Dashboard, Live, Diagnostics, Activity, Recordings, Settings) are icons down a desktop's
left edge; the arrow at its foot shows their names. An upright phone has five tabs: Dash, Live, Codes
(Diagnostics), Recs and Settings, and Activity opens from the status. On its side, or in a short window, the
menu button at the top left opens them. Shots are `mock://demo` in US units; pages go by desktop names.

## Connect

### An adapter

1. Plug the adapter into the car's OBD-II port and turn the ignition on.
2. **Desktop:** open Home. Under **Adapters** it lists the J2534 adapters and serial ports the computer has.
   Pick yours and press **Connect**. **Phone:** open Dash; with no session it shows the same list.
   On the phone the top bar's **Connect** on Dash connects the selected row too; with no row to connect it
   opens **Settings > Connection**, as it does on the desktop.
3. The status at the top reads "Session active" with the address once the adapter answers. A connect that
   fails says why under the list; **Show activity** has the rest.

Addresses that connected before are listed first, under **Recent**.

To choose what's read (a profile), or for an adapter the list doesn't show, connect from **Settings,
Connection**: pick the adapter (or type an address), pick a **Profile** (Default reads OBD-II on an adapter;
**raw (log only)** reads frames and decodes nothing, shown in the Activity page's **Frames** view;
**uds-generic (DIDs)** reads the DIDs you list, with **Extended session (10 03)** to enter the extended
diagnostic session first), then **Connect**. The other options go after `?` in the address
([addresses.md](../addresses.md)). A WiFi adapter isn't listed: **WiFi and other addresses: show** offers the
two common WiFi addresses, and the computer or phone must be on the adapter's network first.
An OBDX Pro also reads through its DVI frames: type `dvi://` and the address `elm327://` would take
([addresses.md](../addresses.md#dvi-an-obdx-pro)); it has run on one car for signal reads over USB on Linux, and
otherwise only against a simulated adapter
([elm327.md](../elm327.md#dvi-the-same-port-in-obdxs-frames)).

**Without a car:** Home's and Dash's lists end with a **Demo data** row: a simulated car (`mock://demo`) that runs every page.

### Bluetooth adapters

- **Android:** pair the adapter in Android's Bluetooth settings first. On Dash, press **Allow** to give Havne the
  nearby-devices permission; the paired adapter then appears under **Adapters**. A Bluetooth LE adapter isn't
  paired: press **Scan**. If Android stops asking, **Open settings** goes to Havne's page.
- **Windows, Linux, macOS:** pair the adapter in the system's Bluetooth settings; a Classic adapter then appears
  under **Adapters** by name (press **Refresh** after pairing) and connects with no port to pick. macOS asks once
  whether Havne may use Bluetooth: allow it. A Bluetooth LE adapter is Android's alone. A COM port still works
  (on Windows, **More Bluetooth settings, COM Ports** names it), as does a bound or `/dev/cu.*` port, and
  `havne-cli` uses one ([linux.md, Adapters](../linux.md#adapters)).

The lists group and never hide. Your recent adapters come first and the rest sit under **Other devices**; with no
recent one, the likely adapters (a known name, the serial profile) show and every other paired device sits under
**Other devices**, still selectable. On Windows a Bluetooth COM port reads as "COM5, OBDLink MX+". Under
**Settings > Connection**, **Connect to the last adapter when Havne opens** is off until you turn it on (Dash offers it
once, after your first good connect). It tries once, the picked vehicle's adapter first, never the demo or a
recording; on a phone with Dash showing, a good connect goes on to the drive view.

On Linux a serial port belongs to the `dialout` group (`uucp` on Arch); without it a connect fails with
"permission denied". Add yourself once (`sudo usermod -aG dialout "$USER"`), then log out and back in.

## Read live values

1. Connect, then open **Live**. Each signal the session reads has a row with its value, updated ten times a
   second. A signal the ECU doesn't send is hidden, and a line under the list counts them. On a profile too
   large to ask whole, nothing is asked until you tick signals or place gauges.
2. Tick a row to plot it; untick it to take it off. **Find a signal** narrows the list by name or unit,
   **Filter** by the part of the car a signal reads, or to the plotted rows (**Plotted only**). Where the car
   says which bank and sensor an O2 reading belongs to, its row and gauges read "O2 B1S1 Voltage" in place of
   "O2 S1 Voltage", and the search matches either.
3. **Window** sets the seconds the chart shows (on a narrow screen the word "Window" and the "s" drop out
   when the row would not fit). **Chart** gives it the whole page; **List** brings the list back.
4. **Pause** (or Space on a desktop) stops the chart; dragging it pauses it too. Look back through the last two
   minutes while the values keep updating; a tap reads each trace's value at that moment. **Live** (or Space)
   follows now again.
5. To see one signal in the other unit system (a km/h row in mph, or the reverse), right-click its value or
   long-press it; do the same again to undo. The choice is kept across sessions and a change of the app's
   system, and recordings keep the decoded value.

A value never received shows a dash, never a made-up 0, and one older than 3 s dims. The chart is in panes by unit, except that AFR with lambda, a bank's short with long term fuel trim, and RPM with engine load share a pane once both are plotted. A drag of a trace's label, or of its row's color swatch, onto another pane moves the signal there (by touch, hold the swatch first or start sideways: a flick up or down scrolls the list); the pane menu (a long press or right-click on the label, or Menu or Shift+F10 on the row's tick box) does the same, adds a new pane, and has **More panes** and **Fewer panes** (1 to 8, 4 until changed; a phone held upright draws at most 3 until the chart is maximized). Ctrl and the wheel zoom a pane's range, a drag on its axis pans it, a drag on a seam resizes the two panes beside it (Esc puts the sizes back while you hold it), and a double click on an axis or seam resets it; the panes and their sizes are kept for each vehicle, each size with its pane, so a pane that joins takes an average share and the others keep their proportions.

![Live: rpm, speed, MAF and lambda through a 3rd-gear pull onto the limiter](../images/live.png)

## Edit the Dashboard

![The Dashboard through a quarter mile: a launch, upshifts that refill the shift lights, and past 100 mph at the line](../images/dashboard.gif)

1. Open **Dashboard** (Dash) and press **Edit**.
2. **Add a gauge:** press **Add gauge** (or the **+** cell at the end), pick its kind (Dial, Ring, Bar,
   Cells, Number, Digits, Sparkline, Shift lights or Blank), then its signal. Its panel opens.
3. **Change a gauge:** click it (tap on a phone); out of edit mode, a long press opens the same panel. It
   holds the label, **Change signal**, **Change kind** (signal, range, zones and size stay), the range
   (**From**, **To**), the zones (**Cold below**, **Warning below**, **Danger below**, **Warning from**,
   **Danger from**), decimals, **Color**, size (**Columns** and **Rows**, or **Height** on a phone),
   **Peak hold**, its place, **Copy** and **Paste after**.
   A new gauge on a common signal starts with generic zones to type over or clear. A signal with no range
   of its own says "Range guessed: set From and To." until you set one.
4. **Move a gauge:** hold it and drag it. **Remove:** the **x** in its corner, or **Remove** in its panel.
5. **Pages:** the tabs above the gauges are the pages. **+** (on a phone, **Add page** in the **Page** row)
   adds a blank page, a preset (Standard, Temperatures, Showcase) or the pages of a layout file. **Page**
   holds the name, **Replace this page with...**, **Remove page** and **Reset all pages**. The presets read
   obd2's signals: a car that doesn't send one shows "not sent by this ECU".
6. **Layout files:** **Export layout** writes this form's layout to a `.json` file and **Load layout** reads
   one back; a file names its form (phone or desktop) and is refused on the other, and one that can't be
   read, or came from a newer version, changes nothing. Where a gauge reads a signal file's signal, loading
   says which files this vehicle lacks; import them under Signals. **Phone layout** (a computer only, in
   edit mode, in a window 432 px or wider) edits the phone's layout in a 384 px frame.
7. **Undo** and **Redo** step through the changes since **Edit** (Ctrl+Z and Ctrl+Shift+Z on a desktop). A
   change from a panel outside edit mode offers its own Undo for a few seconds.
8. Press **Done**.

Each change is saved as it's made, and the desktop and the phone keep a layout each. Out of edit mode, the
Left and Right arrows (a swipe on a phone) change pages. **Reset peaks** clears the peak marks; **Night**
dims the page. On a phone the gauges fit the screen's height, and in the drive view they keep that fit when
the controls come and go.

A gauge whose signal the session lacks says "needs" and the name of a plugin in the store that has it (the
vehicle's picks first), else the plugin the layout says it came from, or "needs a plugin" where neither names
one. Out of edit mode a tap on it opens what the page needs: each plugin the form's gauges need, picked but not
read by this session, in the store but not picked (or "another version" than the layout names), or not in the
store, and a count of the gauges no plugin answers. Loading a layout whose gauges the picks don't answer opens
the same list. **Import...** there imports as Settings
does. **Pick for** picks the listed plugins for the vehicle; with a session connected the button reads **Pick
and reconnect**, asks first, then reconnects to the same address, where a plugin that talks still asks for
consent. With no vehicle picked the panel asks which vehicle first. The button isn't offered on a demo or a
replay, while an operation or the relay runs, or past the vehicle's pick limit, and the panel says why.
A layout keeps, for each gauge, the plugin its signal came from, so an exported file names the plugins it needs
whichever vehicle is picked. **Export layout** asks "Save anyway?" before it writes a file in which a gauge
has no plugin to name, and refuses a layout that names more than 32 plugins; an edit, a load or added pages
that would take the layout past 32 isn't made.

## Log a drive

**A log of chosen signals:**

1. On **Live**, tick the signals to log (the plotted ones are logged).
2. Press **Start log** in the top bar. Only the ticked signals are asked for while it runs. The top bar
   shows the log's time and size, and from a window 720 px wide **Mark** adds a marker.
3. Press **Stop log**. The log opens on the Recordings page.

**Settings, Advanced, Minimum time between sweeps** spaces requests out for a slow adapter.

**Every session, whole:** in **Settings, Recording**, tick **Record sessions**. From the next connect, each
session's frames, values and events are kept, and **Mark** adds a marker (Start log isn't offered: the
recording already holds every signal). **Open folder** shows where they are kept.

**Armed:** an **Armed** button beside Start log keeps a recorder waiting. It records nothing until a
condition set to record fires (see [Alerts and conditions](#alerts-and-conditions)), then writes a recording
for each window, from the condition's **Before** seconds ahead to its **After** seconds past the last
condition turning off. Press it again to stop.

## Alerts and conditions

An alert is a condition on the session's signals or its link, judged as the frames arrive. **Settings,
Alerts** lists them.

1. Press **Add** and fill in the editor: **Name**, **What it watches** (**A signal**, or **The link**: not
   OK, not responding, requests failing or adapter lost, or a recording's frames check finding) and
   **Alert** as **Warning** or **Danger**. For a signal give **Above** or **Below**, the **Level** (in your
   units), a **Clears above** or **Clears below** level so it doesn't flicker, and **On after** and **off
   after** seconds. **Add a term** combines several (**All of these** or **Any of these**).
2. **Banner** shows the alert as a band under the header on every page and over the gauges in the drive
   view, a danger above a warning, then the newest, with the value it fired at. A gauge or Live value the
   alert reads takes its color. **Sound** plays a tone on Android: one beep for a warning, two for a danger.
3. **Record** (with **Before** and **After** seconds) makes the condition start an armed recording, and
   **Mark the recording** adds a marker when it fires.
4. **Add from a signal's levels** makes alerts from a gauge's danger and warning levels. **Import...** and
   **Export...** read and write a condition file ([condition-files.md](../condition-files.md)); an import
   replaces the saved alerts. A saved file that doesn't load is explained on the page, and **Start again**
   replaces it (the unreadable file is kept beside it).

![Settings, Alerts: an Engine speed high danger alert and a Speed above 50 warning alert](../images/desktop-alerts.png)

## View and export a recording

1. Open **Recordings** (Recs). **All recordings** lists them, newest first, each row giving its length, whether
   it logs chosen signals or a whole session, its signal count and its marks; press one to open it.
2. Tick signals to plot them. **+** and the button beside it zoom, **All** shows the whole recording, and
   **Values** and **Frames** switch between decoded values and raw frames.
3. **Export...** opens the choices: the format (**CSV**, **pcapng** for Wireshark, or **Folder**, a copy of
   the recording); for CSV, **Wide** (a column for each signal) or **Long** (a row for each value) and how
   often a row is written; which signals; and **Raw, not scrubbed**: left off, the file leaves out the
   vehicle's VIN and calibration IDs. A log imported from another tool keeps its security-access and
   module-memory frames even scrubbed, and the app says so when the export ends. Then **Save as...**.
4. **Replay** plays a recording back as a session, as if the car were connected. Disconnect first.

![A recording in the viewer: rpm and speed through the first loop's pulls, coolant and oil warming](../images/desktop-recordings.png)

The chart is in panes on one time axis, set as in [the live chart](#read-live-values) with the row's
**Pane** button as the grip (by touch, held first or dragged sideways) and the menu's button, and kept with the recording. Ctrl and the wheel over a pane zoom its range
and a drag on its axis pans it (pinch on a phone); a double click or tap on an axis resets it. A click or
tap places the cursor, and a second goes in with Shift+click (a long press on a phone): the span between
them shows its length, **Zoom to span** fits the chart to it, and each row shows the span's change, lowest,
highest, mean and rate. On the desktop the arrow keys step the cursor, **B** picks the other cursor, and
Home and End go to the ends.

The Jump row steps between pulls and cruises: the arrows move the view to the previous or next one, and each
is a band on the chart (**Bands** turns them off). **Stretches...** opens the levels the finder uses; an
empty field, or 0, takes the default, and **Apply** finds them again. **A pull ends** chooses where: **At
the throttle's lift** (the default) keeps a pull run onto the limiter whole, its fuel cut included; **At top
speed** ends it where speed stops rising ([cli.md, view](../reference/cli.md#view)).

A recording that holds conditions draws each time one was on as a bar along the chart's foot;
**Conditions...** lists them; `havne-cli info <recording> --conditions <file>` judges any condition file over a recording's frames, giving the events a session would have given ([cli.md, info](../reference/cli.md#info)). **Save report...** writes a health report: its codes, readiness and key
values. **Import** on the list brings in a candump log or another logger's CSV, with an optional **Label**.

**Compare...**, beside **Export**, lines two recordings up: **Align a pull** lines them up on a pull you
choose in each (full throttle for a second or more while the car accelerates), to lay a pull from before a
change over the same pull after it, and **Difference** adds a trace of the compared recording less this one
for each plotted signal both hold in the same unit (a flat line at zero means they agree).

## Read and clear codes

1. Connect with the ignition on, then open **Diagnostics** (Codes). The codes are read at connect.
2. The page shows the inspection verdict, then each ECU's stored, pending and permanent codes with their
   titles, the readiness monitors and the freeze frame. **Read again** reads them anew; **Look up a code**
   gives a code's title. **Save report...** saves what's shown as text or JSON.

To clear the codes:

1. Stop the engine and leave the ignition on (some ECUs refuse a clear with the engine running).
2. Press **Clear codes...**. Havne says what a clear erases and asks first; **Clear codes** goes ahead,
   **Cancel** sends nothing.
3. Havne saves the report to the recordings folder, then clears. If the report can't be saved, nothing is
   sent. The page then shows what the ECU reports after the clear. A module asked on a functional ID (`0x7DF`, `18DBxxF1`) or on a request ID that isn't its reply ID's pair is never cleared: `havne-cli clear` leaves it out.

**Clear codes...** stays off while a copy or write runs on a module.

A clear sets the readiness monitors back to incomplete, so the car can fail an emissions inspection until
some driving completes them. `havne-cli enhanced-codes <uri>` ends with the modules that answered, the silent ones and the ones not reached, by address. `havne-cli dids <uri> <DID>...` reads 1 to 6 of a module's DIDs in one
request and prints each answer, or the refusal by name ([ADR-0071](../adr/core.md)). After another tool's failed flash, `havne-cli triage <uri>` (or **Copy triage** on Diagnostics) says whether each module answers, is likely in its bootloader and recoverable over OBD by a flash tool, or doesn't answer; `--text` gives a text to share with no VIN or serial ([ADR-0080](../adr/exports.md)). With `--plugin <package>` (and the URI's `profile=` naming one of its variants), each module the plugin's `expected` list names that stays silent or isn't asked is listed as a gap, such as "expected at 0x7E9, silent" ([plugins.md](plugins.md)). `havne-cli monitors <uri>` reads what a module's on-board monitors measured against their limits (Service 06): one line a test with its raw and scaled value, its limits and pass or fail, and the raw words with the unit-and-scaling ID where core has no source for the ID ([ADR-0084](../adr/diagnostics.md)). It reads only, and the app has no screen for it yet.

![Diagnostics: the inspection verdict, an ECU's codes with their titles, and the readiness monitors](../images/desktop-diagnostics.png)

## Add a vehicle and pick its signals

Signals beyond the built-in profiles come as **plugins**: a package made for a model, a signal file you wrote, or
a set converted from [OBDb](https://github.com/OBDb). A plugin has one or more **variants** (a model year, a
trim), and a vehicle **picks** the variants it reads. Vehicles and picks change only with no session connected.

1. Open **Settings, Vehicle**. Type a label (left empty, it's "Vehicle 1") and press **New**; the new
   vehicle is picked. **Duplicate** copies it with its picks, and **More** has Rename and Forget.
2. Open **Settings, Signals** and press **Import...**. A plugin package (`<id>.havne-plugin.json`) goes in
   as it is; a signal file ([signal-files.md](../signal-files.md)) asks where it goes (**As a new plugin**, or
   **Into** one of your own as another variant); an OBDb set, downloaded first, shows a report of what
   converted. **OBDb model year** is the year to convert for; **Keep** makes it a plugin of your own. With no vehicle, an import makes "Vehicle 1" and picks it.
3. Every plugin is listed with a row for each variant; the ones for this car come first. Press a row to pick
   it for the picked vehicle, and again to undo.
4. Each pick is a profile on **Settings, Connection**, and Home's and the Dashboard's connect lists read it
   without a visit to Settings. On an adapter, the first pick that also reads the OBD-II signals stands
   where Default does ("obd2 + Daily driver extras"). The vehicle's set runs its picked plugin that talks to modules
   (below), so its unlock, copy and flash show on Diagnostics; with two such plugins, the vehicle's card asks which.

**More** on a row has **Save as a signal file...**, **Export plugin...**, **Check**, **Copy to my plugin** (to
change someone else's variant), **Replace...**, **Mine** and **Remove**. **Look up a VIN** on the Vehicle page
decodes a VIN's model year and make on the device and marks the variants it matches; the VIN isn't saved.

**Check** says what `havne-cli plugins check` says of the plugin's kept copy, with the CLI's verdicts and its words for
each fault: each Dashboard page that fails and why, what its `requires` core is too old for, the signals of its own
with no gauge range, each variant's license (with the share-alike line when it is one), its conversation and plans
by name, or "Nothing to fix". The license, conversation and plan lines are the app's own sentences. It reads the kept
copy alone: no session is needed or started, nothing is sent and no consent is asked or changed, so it works while
connected. Value fixtures run from a plugin's folder with `havne-cli plugins check`: a packed plugin carries none, so
Check doesn't run them.

**Add a signal**, under **Your own signals**, writes one signal at a time into the vehicle's own plugin;
**Edit** changes a saved one, and a new name keeps every gauge bound to it. **A computed signal** (type
computed) is worked out from other signals, such as boost as manifold pressure less barometric pressure.

1. Give it a name. Its key is made from the name once and kept on rename, so gauges and alerts stay bound.
2. Type the expression: `+ - * /`, brackets, numbers, and the functions `min`, `max`, `abs`, `clamp`,
   `round` and `if`. **Insert signal** lists what it can read (`obd2.map` for one of obd2's signals, the key
   for one of your own); obd2's computed Boost is listed dimmed: read `obd2.map` and `obd2.baro` instead.
   The form checks the expression as you type, and "Reads" lists each signal it uses.
3. To try it, type a value for each signal it reads to see the value it gives or why there is none; while
   connected, **Use the session's values** fills them in. Unit and decimals are optional.

A note on Save explains a file-format change (an older Havne can't read the file) or that the vehicle's
signals now extend obd2's (the car is asked obd2's PIDs and your DIDs). A name that is one of obd2's
signals replaces it.

### A plugin that talks to a module: consent and unlock

A plugin that carries code to talk to one of the car's modules (it can ask for a security-access seed and
answer with a key) names its publisher, and Havne asks your consent before that code runs.

- **The question.** On a connect over `elm327://` or `j2534://` with such a plugin picked, a screen shows
  the publisher's name, contact, license and terms, and the plugin's fingerprint. **Allow** records your
  consent to this version (any change asks again); **Decline** (or Escape, or 120 seconds with no answer)
  goes on reading the plugin's signals and sends nothing else. The record holds the plugin's id, version,
  fingerprint, the publisher's name and the date; nothing of the car.
- **Withdraw it** in Settings, Signals, under Plugins. `havne-cli plugins` prints the terms, gives, lists
  and withdraws consent ([cli.md, plugins](../reference/cli.md#plugins)); with no consent a `stream` or `log`
  sends nothing, and the app and `havne-cli` share one consent file. A run's `--consent <fingerprint>` (all 64 digits) only names the version a script expects: it records nothing, so give consent first with `plugins consent --give`.
- **Unlock a module.** Diagnostics shows **Unlock...** on the card of a module the plugin talks to. The
  dialog repeats the engine and lockout warnings, and **Unlock this module** is your word for one attempt:
  the plugin's code works out the key and Havne sends it once. A wrong key counts against the module's own
  limit. The card and the log then say how it went ("Unlocked, level 0x01"); `havne-cli stream --unlock` too.
- **Signatures.** Havne doesn't check a plugin's signature; check one with a tool of your own first.

## Copy, flash and recover a module

A [plugin](plugins.md) picked for the vehicle with a module's plans and your consent (above) adds **Copy memory...**,
**Flash...**, **Restore...** and **Recover...** to its Diagnostics card. Park, engine off, ignition on; writes have run on one car's engine module over one adapter, and nowhere else. Each run asks the engine module its speed first: an engine read running stops it, and where none answers the run says "engine-off not confirmed: no engine module answered" and goes on under your confirmation.

1. **Copy memory...** saves a copy, names it, offers **Export...** and **Show in Backups** and reads the codes again;
   **Settings, Backups** lists it (**Verify**, **Import a copy...**); `havne-cli dump` (its copy goes to the backups folder unless `--out` names another, and it prints the `restore` command that puts it back) and `havne-cli dumps verify`.
2. **Flash...** writes the plan's image or, under **What to flash**, **A file of your own...** that holds the plan's ranges end to end (a copy taken first is advised; **I hold my own restore of this module** is optional);
   **Restore...** writes a copy back (`havne-cli flash`, `havne-cli flash --file <file> --image <sha256>`, `havne-cli restore`; `--image` is needed for a plan with several images, a `--file` and `restore --raw`; a command followed by `--help` prints its own usage).
   Each question shows all its lines in full: the power, when Cancel stops being safe, the unlock count and the risk you take (`havne-cli` prints them as `confirm` lines).
3. Every write is held to the module's **memory map** in the plugin ([ADR-0072](../adr/flash.md)): a flash
   naming no map is refused at import, a module whose identifier (hardware, software or base) the map
   doesn't list is refused before anything is sent, and a request outside the map never goes out.
   A [format 4](plugins.md#versions) plugin holds several maps and takes the file you pick: `havne-cli flash --file <file> --image <sha256>`
   names the one map the file's size and marks fit and the sectors it writes (a map that states no marks is picked by size alone, and
   the line says so); a file that fits none or several is refused, naming them. Until the plugin's dump plans can read the flash back, that is where it ends: a dry run, exit 0, no question and no connection.
4. A flash, restore or recover offers **Cancel** until its first erase: nothing is erased or written; the steps before it
   take seconds (a slow unlock, the wait for the VIN). Past it the app says "Don't interrupt: this takes a while", Disconnect and closing the window say the write runs to its end and close nothing, and it hides
   **Cancel** until the ignition-off prompt, where the write is whole and closing is safe. `havne-cli` asks you to keep its
   window and the link open until it ends, says Ctrl+C still stops the run until the erase begins, and says "don't interrupt" when it does; Ctrl+C, Ctrl+Break, `SIGTERM`, a hang-up or `SIGQUIT` stops the run before the first erase and is held past it. On Windows a shutdown or sign-out is refused past the first erase, in the app, `havne-cli` and Python alike, and Windows shows why; before it, it stops the run with nothing erased, even if the shutdown is then called off; a copy or another read is left running until the shutdown really goes ahead. While Windows is still deciding (a shutdown or sign-out asked and not yet called off), `havne-cli` and Python start no flash, restore or recovery: the start is refused with "Windows is ending the session", so start it again once the shutdown is called off. This is tested against simulated session ends only, not yet on a real shutdown or sign-out, so don't rely on it: close nothing and leave Windows alone while a write runs. Three things still end a write: a closed console window or terminal tab (after about 5 s), a shutdown you force from Windows' own screen, and lost power. The module is then part-written and its recovery is the way back. In Python a Ctrl+C or timeout in `wait()` warns and raises at the run's end,
   after its ignition-off question; leaving `with Session`, or `SIGTERM`, `SIGHUP`, `SIGQUIT` or Ctrl+Break (a session made on the main thread; the shutdown hold needs none), stops the run before the first erase and past it waits for the write and skips the question. A copy keeps its **Cancel**. At "turn the ignition off now" `havne-cli` says the
   question once, with what Ctrl+C does there, and waits quietly until the module goes quiet; Ctrl+C there, even after one before the erase, says the write is whole and
   journaled (or that nothing was written, or that a read writes nothing) and whether the question was stopped. If it
   wasn't, turning the ignition off sends the plan's clear of trouble codes.
5. A write that ends whole clears trouble codes as a copy does, under its own question (an ignition-off close sends the
   plan's own clear instead); any other end sends none. `--keep-codes` or Python's `clear_caused=False` drops the clear after a write, but never a plan's own close's: that still clears (`havne-cli` refuses `--keep-codes` for such a plan).
6. A flash ends saying every sector was written and whether the module's check passed or the image wasn't read back.
   Where the plugin declares a read of the module's memory, the image was read back and compared byte for byte; `read_back` (`ECUIO_OPERATION_CHECK_READ_BACK`) says so only when every sector was, never after a recovery that went on from its written sectors or with a step's data packed.
7. A flash that stops part-written leaves **Recover...** and **Flash...** (your image, as the recovery) until the module is
   whole; Home lists it. Recover now: tick that the key is on and the engine off (a charger is advised, not required); keep
   the adapter and battery connected to the end. With no VIN read it asks **Is this the car connected now?**, nothing
   preselected; a silent bootloader gets a retry, then a bench flash package. Only the plugin that began the flash recovers
   it: under another, **Recover...** names it and offers no start. `havne-cli recover` waits for the VIN; with no module
   answering it lists candidate journals and recovers the one you name (`--journal`); one held again past its erase
   exits 5 and names `recover ... --journal <name>`. A `havne-cli` flash, restore or recover that leaves its module
   part-written names the module and why, once, with the way back as a command that carries the URI, `--plugin`,
   `--operation`, `--folder`, `--consent-store`, `--security-store`, `--vehicle`, `--parked`, `--battery-support`,
   `--keep-codes` and `--yes` that run was given, quoted for the shell (on Windows a value with `"`, `%`, `$` or a
   backtick stays a placeholder such as `<folder>`). A restore's copy or raw file and its `--image` stay for you to
   fill in, unless that run named them itself. With the car's VIN read, a flash over a journal it can't place (an
   unread VIN's) first asks the module's own id and, where the plan doesn't list it, ends with nothing erased. Such a
   journal is then recovered by its own ids once you confirm the module is on the car the flash began on:
   **Flash...** over it asks **Is this the car the flash began on?**, nothing preselected, as **Recover...** does on
   every plan; havne-cli takes `--same-car` (for `flash` or `recover`, shown among its confirm lines and named
   in each command it prints, on `flash` where a recover is refused); Python takes `same_car=True`. Without that word a
   recovery runs only where the bootloader answers an id the journal pins, and a flash only
   where the module answers its own ids and the plan lists them, else nothing is erased or written and the bench
   package is left. A pinned id answered otherwise stops it either way. With no VIN answered, a journal you pick
   (**Recover...**, `recover --journal <name>`, Python's `recover(candidate=)`) shows its car, start time, part and
   hardware numbers, ECU name and file: compare them with the module's label. Your yes (`--same-car`,
   `same_car=True`) recovers it from its own image or file, every sector written, even where it pins no id or the
   bootloader answers none; No sends nothing. A journal naming no sector goes by a flash of the plan's image (a file of your own, on a plan with no image).
   A format 4 plugin's **Recover...** writes the file its journal names again, and is refused, with nothing sent, when that file is gone or has changed since the flash.

## The Activity page, Settings and the drive view

**Activity** has the activity log and, in its **Frames** view, the raw frames, filtered and exported as CSV
with the car's identity left out. It opens from the status in the top bar (on a phone, from the Activity
row at the end of Settings) and from a failed connect's **Show activity**. **Settings** is a list of pages: Connection, Vehicle, Signals, Recording, Display (with
the theme) and Advanced, whose **developer mode** adds a frame-rate badge, the Recordings viewer's frame
test, Export's raw frames and the adapter relay.

**Settings, Advanced, Save setup...** writes one file, `havne-setup.json`, wherever you choose: the
dashboards this version can read, the vehicles and every plugin that loads (its note names any layout or
plugin it leaves out), with no VIN,
recording, log, consent or unlock. VIN keys and adapter addresses go in only when **Include what identifies
my car and adapter** is ticked. **Restore
setup...** reads such a file, lists what it would add, skip and replace, and applies on **Restore**: a
vehicle whose label is taken is skipped, a stored layout stays unless its **Replace** is ticked, and a plugin
whose code talks asks for its consent again at its connect. It waits while a session is connected. A
fresh install, with no vehicle, plugin or stored layout, offers **Restore a setup file...** on Dash
while no session is connected, at each start until **Not now** or **Restore a setup file...** is pressed; the file you pick is shown in the same review under Settings, Advanced.

On a phone, the top bar's **More** menu holds **Disconnect** and **Activity**, Codes keeps its buttons in
one row, and Settings' side list scrolls when its pages don't fit.

On a phone, **Drive** on Dash shows the gauges with every bar hidden, the tab bar included, and keeps the
screen on; the status line says "Tap for the controls" until you do. Tap the gauges
to bring the controls up (Start log or Stop log, Armed, Mark, Disconnect, Reset peaks, Night and **Exit
drive**); they slide away by themselves. On gesture navigation a back swipe doesn't leave the view: tap the
gauges, then **Exit drive**. An alert whose condition has a banner shows over the gauges, and the status line
stays. A page too tall for the screen opens below the **Exit** chip at the top right and scrolls. Left on, the view comes back at the next connect made from Dash. **Settings, Display** has **Hide the
drive view's bars after** and **Drive view orientation**.

![The phone's drive view: every bar hidden, the gauges filling the screen in a pull](../images/phone-drive-view.png)
