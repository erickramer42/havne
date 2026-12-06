# Changelog

What changed in each release, for people using Havne. The format
follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and
from v0.4.0 versions follow [Semantic Versioning](https://semver.org/)
(before 1.0, a minor version may break the C ABI;
[ADR-0048](docs/adr/0048-semantic-versioning.md)). A release's full notes,
the text of its GitHub release, are in [docs/releases/](docs/releases/).
How each change was built, with its commits and the lessons along the
way, is in [docs/engineering-log.md](docs/engineering-log.md).

## [Unreleased]

### Added

- **The flash journal and its recovery are model-checked:** a TLA+ spec (`verification/tla`, ADR-0068) of the journal, every recovery, cancels and closes at each step proves with TLC that nothing is written unless the journal names it, that a recovery never writes from a file whose SHA-256 differs from the journal's, that an end never says more was written than the module holds, and that every run ends. `scripts/tla_check.sh` runs it and CI runs it on the `safety` label.
- **A dump or a flash checks the trouble codes it caused:** every module's codes are read before the run and again after it; a module with a code that is new afterwards has all its stored codes cleared (`14 FF FF FF`) when you allow it, then read again. The run's end names each code it couldn't clear and each module that didn't answer afterwards, and `havne-cli` adds `codes_caused`, `codes_left` and `codes_unread` warnings and one `caused` line for each code, with its status; a module it goes on to clear has its earlier codes listed too, each saying whether the module was cleared. That consent is its own, apart from a plan's closing clear: a tick in the app's run question that shows the clear's consent words, `--clear-caused` on `havne-cli dump` and the write commands, `clear_caused=True` in Python. C API: `ECUIO_OPERATION_MAY_CLEAR_CAUSED`, `ecuio_session_get_operation_code` and the state's `codes`; Python: `Operation.codes()`.
- **A plan can leave its module by its closing routine:** a manifest's `"leave": "routine"` (with a routine in `"closing"`) sends the module nothing more once the routine is answered, then waits for it to drop out and come back before reading and clearing codes. A module that answered all along is named as not restarted, and `havne-cli` adds a `not_restarted` warning. Such a plan's functional keep-alive ends with its last block, and once the plan's module is back from its restart every other module is asked at once to leave the quiet session, so none stays silent while the plan's module runs. A module that was already silent before the run ends `silent before the run` and is no longer listed as never answered. C API: `ECUIO_OPERATION_LEAVE_ROUTINE` and `ECUIO_OPERATION_CHECK_NOT_RESTARTED`.
- **Read every module's own trouble codes through UDS (service 0x19):** one **Read** on Codes visits each module in turn (its standard codes, then its enhanced codes) and shows an **Enhanced codes** section in its card: each code with Active or Not now, Stored, Pending or History, "warning lamp requested", a mark where the same code is also an emissions code, and **No response** for a module that answered nothing. `havne-cli enhanced-codes <address> [--ecu <rx>] [--mask <hex>] [--timeout <s>]` writes one line a module, and Python's `Session.read_all_module_codes()` does the same loop. A clear's saved file includes each module's enhanced codes.
- **Plugins that talk to a car's modules ask your consent first,** once for each version. The app shows the publisher, the license and the terms before it connects, and `havne-cli plugins terms` and `plugins consent` do the same from a terminal; consent is withdrawn in Settings, Signals or with `plugins consent --withdraw`. A plugin that changes in any way asks again. Without consent a plugin only gives its signals. Havne doesn't check a plugin's signature: a publisher who signs gives you one to check with your own tool.
- **A plugin can declare that a module is read in its extended diagnostic session:** an ECU entry's `"session": "extended"` (or `"default"`, which wins over any other part). It takes effect only once you allow that plugin's version (or your own file) in the consent store, never on the module the standard OBD signals are read from, and not with `?session=01`; the module enters the session while one of its signals is read and leaves it when the last stops, and leaves it for a Diagnostics read or a clear. `mock://` behaves the same, and the example car's transmission reads one signal only in its session. `havne-cli`'s `session` line gains `from` and `idle`, and a recording writes each module's session changes ([ADR-0067](docs/adr/0067-declared-sessions.md)).
- **A part that declares a module's session has its consent applied at connect** in the app, `havne-cli` and Python, from the consent store's record of it; a part with no record reads in the default session, with one line saying so. `havne-cli plugins consent --list` lines carry each record's `flags` and `name` (a file's record has an empty `id`), `--withdraw-file <fingerprint>` withdraws a file's record, and Settings lists a file's record by its name. Python: `ConsentRecord.name` and `.flags`, `Session.declared_prints`, and `ConsentStore.withdraw` with no plugin id for a file's record.
- **A consent shows the lines of what a plugin's plans do:** a plugin with a dump adds the read lines, and one that flashes or restores adds the write lines (emissions rules, ABS and stability control, airbags, a module left unusable, warranty, copyright, and that the result is yours), in the app, `havne-cli plugins terms` and `plugins consent`, and Python's `consent_lines(plugin)`. C API: `ecuio_plugin_consent_set` and `ecuio_confirm_line`, the lines each unlock, dump, flash, restore and recovery confirmation shows; Python: `Plugin.consent_classes` and `confirm_lines`.
- **Havne asks your consent again when its consent words change or a plugin needs lines you weren't shown,** and says why ("Havne's consent text changed since this plugin was allowed", "This plugin now writes to your car's modules"): on the app's consent screen, in `havne-cli` (exit 2, the reason on standard error) and through Python's `ConsentStore.asks_again`. A consent made with an earlier build asks once more. `havne-cli plugins terms` starts with the consent's title (its `--json` line has `title`). C API: `ecuio_consent_again`, `ecuio_consent_line_of`, `ecuio_consent_title`, `ecuio_consent_fill`, and a record's `text_version` and `set`; Python: `consent_title`, `consent_fill`, `ConsentRecord.text_version` and `.set`, and `confirm_lines` takes the run's unlock attempts and the module's failed ones.
- **Plugin manifest format 3** names the plugin's publisher: a name, a contact, a license and the terms the person reads before consenting. A format 2 plugin with a conversation tier still loads and reads as data.
- **Unlock a module while reading together:** `havne-cli stream --together <profiles> --plugin <pkg> --unlock <ecu>:<level>` unlocks through the plugin whose code talks to that ECU, with that plugin's consent; two such plugins are refused, naming both, and so is a `--together` list without that plugin's variant. C API: `ecuio_plugin_register_merged`.
- **Unlock a module:** `havne-cli stream --unlock <ecu>:<level>` (optionally with `--security-store` and `--vehicle`) unlocks a module a consented plugin talks to, once, counting attempts in the security store; the app's Diagnostics has **Unlock...** on the module's card, and Python has `Session.unlock`. `stream` writes `conversation` and `unlock` lines.
- **`havne-cli` asks for a plugin's consent in the command itself:** `stream`, `log`, `dump`, `flash`, `restore` and `recover` show the terms on a terminal and ask once, recording your yes as `plugins consent --give` does; a script gives `--consent <fingerprint>` (the 64 digits, or 8 or more of its first). Then a dump or a write asks one question for the run: its confirmation lines (a clear of trouble codes the plan ends with among them), that the vehicle is parked and, for a write, that a charger holds its power. A script's word is `--parked`, `--yes` and `--battery-support`.
- **`havne-cli dump`** copies a module's memory by a plugin's plan, kernel-assisted reads included: it asks for consent and your word that the vehicle is parked, warns of a low or high battery without stopping, and keeps a sealed copy it reads back (exit 4 when it ends without one).
- **`havne-cli flash`, `restore` and `recover`** write a plugin's images into a module, write a saved copy or a file back, and recover a module a write left part-written. Each image is named by its SHA-256 (`--image`, which `plugins check` lists), and a flash takes a copy of the module that covers it (`--current`) or your word that you hold your own restore (`--own-restore`, optionally naming its file). They ask your consent, your word that the vehicle is parked and a charger holds its power, and show the write's confirmation lines. Ctrl+C stops a write only before its first erase; past it the write runs to its end. Exit 4: nothing was written; exit 5: the module was left part-written, with the command that recovers it (by the file that failed, the copy the flash was judged against, or any other flashable file).
- **The app copies, flashes, restores and recovers a module from its Diagnostics card:** a consented plugin's plans add **Copy memory...**, **Flash...**, **Restore...** and **Recover...** to the module's card. Each asks in place with the run's confirmation lines, what to write (a flash: a copy of the module from Backups, or your word that you keep your own restore; a restore: a copy, or on the desktop a file), your word that the vehicle is parked and, for a write, that a battery support unit holds the voltage, asked afresh on every question and after every run (nothing stays ticked, and a restore's file is chosen again); then it shows the run's progress and **Cancel**. Cancel stops a write only before its first erase; past it the write runs to its end. A module left part-written puts a band with **Recover...** on every page, and a disconnect or quit while a module is being written asks first (**Keep writing**).
- **Settings, Advanced lists your Backups:** the copies of a module's memory a run saved (the folder `havne-cli` keeps them in), each with **Verify**, **Export...** and **Remove...**, which warns when the copy was read before Havne ever wrote to the module; **Import a copy...** adds a `.havnedump` file. On a phone the copies are kept only on that phone, so export one to keep it elsewhere.
- **Python runs a plugin's plans:** `Session.dump`, `flash`, `restore` and `recover` start a run and return its `Operation` (`state()`, `wait()`, `cancel()`), with the person's word for each confirmation a keyword (`parked`, `battery_support`, `may_unlock`, `may_clear`, a flash's `own_restore`); `Session.journal_folder` names the folder whose unfinished journals hold their modules, and `recoveries()` names each module's state and the copy or file its recovery writes back. `Operation.cancel()` stops a run only before a flash's first erase, as `havne-cli` and the app do; past it, it raises `Error` and the write runs to its end.
- **C API:** `ecuio_plugin_fingerprint`, `ecuio_plugin_publisher` and `ecuio_plugin_terms`; the consent store (`ecuio_consent_store_open`, `_find`, `_latest`, `_count`, `_get`, `_give`, `_withdraw`, `_close`); `ecuio_consent_line`; `ecuio_session_apply_consent`; the error code `ECUIO_ERR_CONSENT_REQUIRED`; `ECUIO_PLUGIN_FORMAT_MAX` is 3.
- **Python:** `ConsentStore`, `consent_lines`, `consent_path`, `Plugin.fingerprint`, `.publisher`, `.terms` and `.conversation_ecus()`, and a session's `security_store`, `apply_consent`, `conversation` and `unlock` (`TooSoon` for an unlock refused for time).
- **A plugin's dump plan can read a module in its programming session:** a step names `programming`, Havne enters the session, unlocks there and leaves it by `10 01` or a reset as the plan's `leave` says, however the read ends. `havne-cli plugins check` shows each plan's `leave` and its services.
- **A dump plan can open a module's programming session the way its bootloader asks:** the functional `10 82` sent as a burst (`every_ms`, `for_ms`), a settle after it (`settle_ms`), the `10 02` sent again until the module answers (`entry_wait_ms`, 0 for one send), pauses before the unlock and the first step (`unlock_pause_ms`, `step_pause_ms`), and a ceiling (`retry_ms`) for a module that answers busy or asks for a delay. Each is a floor or a ceiling: the module's own answers move the run within them, its P2* included. `mock://`'s `boot=` simulates such a bootloader, and `faults=` adds `entryunanswered`, `seeddelay` and `busyrepeat`. C API: `ecuio_plugin_operation_timing`.
- **A dump, flash or restore plan can close the way a module's own tool does:** a routine before it leaves the session (`31 01` and the routine's number), then a clear of the trouble codes (`04`, `14 FF FF FF`), on the module or on every module. The steps go however the run ends, never to a module left part-written, their answers are logged, and the confirmation names the routine and the clear. `mock://`'s `boot=` leaves the other modules a lost-communication code for a clear to take. C API: `ecuio_plugin_operation_closing`, `ECUIO_OPERATION_MAY_CLEAR`, `ECUIO_CONFIRM_CLEAR`.
- **A closing that clears every module waits for each module's answer, then reads its codes back:** after a burst each module is asked to leave its session (`10 01`) until it answers, and one that never answers is cleared no sooner than 16 s after the last keep-alive. `closing_settle_ms` is now the closing's ceiling (0: 30 s). Each module is read back (`19 02`) until two reads in a row find no code, cleared again when a code returns (three clears at most), and ends clean, with codes left, never answered or not read back. The run's end words, the app's end note and `havne-cli` name each module that didn't end clean. The run's own module is asked `10 01` until it answers before any clear, the first `14` waits 2 s after a functional `04`, and every module is cleared in turn before any is read back; a plan's `closing_hold_ms` keeps asking the run's module `10 01` for that long after the closing.
- **Clear one module's own trouble codes through UDS (service 0x14):** `havne-cli clear --uds` reads each module's own codes first, names each module and the group in its confirmation (`yes` on a terminal, `--yes` elsewhere), clears every code or the group or code `--group` names on the module's own ID only once the engine is off (or with `--engine-running`), and reads the codes again. Its freeze frames and snapshots go and its readiness monitors start over. `--ecu` names the modules (by default every module but a functional one). A clear, `04` or `14`, and a plugin's run refuse each other while either is under way. `mock://` and `havne-cli sim` take a `14`, and `codes=keeps` refuses it. C API: `ecuio_session_clear_module_codes`, `ecuio_module_clear_t`, `ECUIO_CLEAR_NOT_READ` and the codes report's clear fields.
- **Clear one module's own codes from the Codes page and Python:** a module's Enhanced codes section has **Clear codes...** once its codes are read. It asks in place as the page's Clear codes does (what the UDS 14 clear erases, the engine off and the ignition on, a moving vehicle asked about once more), saves the module's report first, and shows the module's answer, its refusal code included, with its codes read again. Python: `Session.clear_module_codes(channels, reports, confirm=True, engine_running=False, moving=False)`, with `Session.clear`'s guards.
- **A dump reads the module once and checks every block,** as a commercial datalogger does: each block's counter and exact length, the range's total and the transfer's end, the block length the module names, so a dump takes about half the time it did. A block that fails ends the dump with nothing kept and says where. The functional keep-alive waits for a block's reply instead of being sent into it. A copy's record says `"passes": 1`; copies read twice still open.
- **A dump starts only behind checks:** the person's parked confirmation, the engine off and the vehicle still, read first. It warns when the battery is under 11.8 V at the start or falls under 11.0 V during the read, and keeps reading: a low battery never stops a dump. The recording's `events.log` and the transport's log note the readings.
- **An unsigned iPhone app joins each release:** `havne-X.Y.Z-ios-arm64-unsigned.ipa`, installed by sideloading it with your own Apple ID ([docs/ios.md](docs/ios.md)). It has launched on one iPhone and nothing past the launch has been tried, so reports are welcome.
- **A macOS app for Apple silicon joins each release:** `havne-X.Y.Z-macos-arm64.zip`. It isn't notarized, so macOS blocks the first open; Privacy & Security's **Open Anyway** opens it once ([docs/macos.md](docs/macos.md)). Intel Macs are not supported. No person has run it on a Mac yet, so reports are welcome.
- **A scrubbed export masks a VIN in text you wrote** instead of failing: in the CSVs and a folder copy's `events.log`, `signals.csv`, `markers.csv`, `signals.json` and `conditions.json`, a VIN (17 characters, alone or inside a longer run) is written as `*` and counted in the report's `left_out`, whose sixth class is `ECUIO_EXPORT_LEFT_OUT_VIN_MASKED` (`ECUIO_EXPORT_LEFT_OUT_COUNT` is 6). A VIN in bytes core writes (a pcapng, `frames.csv`, `latency.csv`) still refuses the export. In a JSON file a letter or digit written as a `\u` escape counts as its character, and a run holding one refuses the copy. Python's `LeftOut` has six fields, so code unpacking `left_out` into four names needs six.
- **A plugin whose code talks to a module asks consent on a SocketCAN `can` link too,** as on ELM327 and J2534 adapters; `havne-cli` refuses such a run without a record (exit 2). A `vcan` link still asks none. C API: `ecuio_session_wants_consent`; Python: `Session.wants_consent`.
- **`mock://`'s engine ECU has a made-up memory region** that services 23 and 35/36/37 read in its extended session once unlocked, and `mem=` breaks those reads.
- **The simulated ECU's download helper can serve for a set time:** `kernel=life:<ms>` stops it answering that long after its start, while the module's own session still answers, so a read that outlasts it ends unanswered.
- **The simulated car can have a gateway in front of its modules:** `gateway=`, `behind=` and `route=` forward, refuse or hold back a module's requests, `sa=` puts the withheld routes behind the gateway's own security access, and Python reads its state as `Sim.gateway`. All of it is made up.
- **A vehicle's plugins are read together,** with obd2's standard signals as one of its picks: Settings, Signals lists what the vehicle reads and in what order, and the profile row offers the vehicle's set by its name. Live filters signals by module, tells two signals of one name apart, and says when the adapter has no room to read one and what would free it. Diagnostics says which modules weren't read. Gauges and alerts that showed a signal a plugin now reads beside obd2's keep showing it. An earlier Havne reading a vehicle saved by this one lists obd2 as a missing pick and passes it by.
- **havne-cli reads a vehicle's plugins together** (`--together`), says what a merge makes (`plugins together`), and `log` names the signals the adapter has no room for; Python merges signal files (`SignalFile.merge`).
- **A plugin's flash writes a module's memory sector by sector against the simulated ECU,** with a write-ahead journal that refuses a second flash of a module left mid-flash.
- **A flash is judged by a saved copy that covers it, or by your own restore:** the copy must hold every range the flash writes, be this module's and this car's, and be newer than the module's last flash; with no such copy you confirm your own restore and may name its file. A stopped flash names the copy or file its recovery writes back.
- **A plugin's flash plan may declare that it restores:** a copy a dump took, or a raw image of the module's size, is written back through the flash's run, only the sectors that differ from the module's current copy. A module a flash or restore left part-written is asked nothing from the session's start until a recovery writes it back, from the file its journal names or any other flashable file. Like the flash, it has run only against the simulated ECU, whose `flash=` adds a part-written module and a locked bootloader.
- **Havne keeps the computer awake while connected:** Settings, Connection's **Keep the computer awake while connected** (on a phone, **Keep the phone awake while connected**, which gates the session's wake lock) is on by default; turned off it lets go at once, turned on it holds from the next connect. `havne-cli stream` and `log` hold the host awake unless `--allow-sleep`, and the session line carries `awake`; `mock://` and `replay://` hold nothing. Python: `Session.keep_awake()` and `.awake`.
- **A recording writes a `module` line when a module opens or closes,** with its reason (`open,read+visit`, `closed`, `no-room`), and its header names each module not open when it began. SocketCAN's kernel filter and ELM327's receive filter follow the modules being read.
- **Codes says how to reach a module's enhanced codes** when the module reads them only in its extended session and a plugin declares that session without consent (allow the plugin in Settings, Plugins, then connect again), or with consent while its session hasn't opened (read one of its signals to open its session).
- **C API:** dump files in `ecuio/dump.h` (`ecuio_dump_list`, `_open`, `_read`, `_verify`, `_export`, `_import`, `_remove`, `_close` and the `_get_` calls); runs in `ecuio/operation.h` (`ecuio_session_operation_start`, `_start_from`, `_restore`, `_cancel`, `_cancel_clean`, `ecuio_session_get_operation`, `ecuio_session_journal_folder`, `ecuio_session_get_module_recovery`) and a plugin's plans (`ecuio_plugin_operation`, `_count`, `_blob`, `_step`, `_step_blob`, `_step_option`); enhanced codes (`ecuio_session_read_module_codes`, `ecuio_session_get_module_codes`, `ecuio_session_read_diagnostics_channel`, `ecuio_dtc_format_uds`, `ecuio_dtc_title_uds`, `ecuio_dtc_status_state`, `_class`, `_lamp`, `ecuio_module_code_emissions_lists`); one clear over several ECUs (`ecuio_session_clear_diagnostics_set`, `ECUIO_CLEAR_NOT_OPENED` for a module with no filter free); merged signal files (`ecuio_signal_file_merge`, `_part`, `_part_count`, `_part_source`, `_needs`, `_note`, `_note_count`, `_replaced_keys`, `_module`, `_def_part`, `ecuio_signal_set_def_module`); `ecuio_expr_names`; `ecuio_session_keep_awake` and `ecuio_session_get_awake`; `ecuio_session_security_store`, `ecuio_session_security_unlock`, `ecuio_session_get_channel_conversation` and `ecuio_session_declared_prints`; `ecuio_sim_get_gateway`.
- **`ecuio/signal_sets.h` is a public header:** the core packages install it, so a C program has the built-in sets' signal IDs (`ECUIO_OBD2_SIG_*`, `ECUIO_MOCK_SIG_*`) and the OBD-II request and reply IDs, and Python's `havne._ecuio` carries them.

### Changed

- **Python, breaking: a clear takes the report the script read:** `Session.clear(channel, report, confirm=True)` and `Session.clear_module_codes(channels, reports, confirm=True)` take the report the script read (`diagnostics()`'s or `module_codes()`'s, a list beside a list) and clear at its generation, as the app and `havne-cli` do. Without one, or with one that session didn't read from that channel (an earlier session's, another channel's), they raise `ValueError` and send nothing; a report read again since is refused with `REPORT_CHANGED`, nothing sent. In a list such a report is left out, `None` in its place, and the rest cleared; when every one was read again, `REPORT_CHANGED`, nothing sent. A 0.9.0 script's `clear(channel, confirm=True)` raises `ValueError` until it passes the report it read, and `confirm` is now the third parameter: a positional `clear(0, True)` raises `ValueError` too, so pass `confirm=True` by name.
- **Contributions go as topic PRs to `main`:** each related batch of work is one branch with one PR, squash-merged; there is no `dev` branch ([CONTRIBUTING.md](CONTRIBUTING.md#pull-requests)).
- **The Linux deb, tarball and wheel run on glibc 2.35 or later** for x86_64 and 64-bit ARM (Ubuntu 22.04, Debian 12), as does the x86_64 AppImage; the 64-bit ARM AppImage needs 2.39. The AppImage is named `havne-<version>-<arch>.AppImage` (`havne-0.9.1-x86_64.AppImage`).

### Fixed

- **`havne-cli` holds a module a failed flash left part-written in every session that writes,** not only in `flash`, `restore` and `recover`: `dump`, `clear` and `unlock` name the settings folder's `backups` at connect (a write's `--folder` instead), so a module with an unfinished journal is refused as the app refuses it, and a plan's functional clear is too. With no settings folder known and no `--folder`, such a session is refused; `HAVNE_SETTINGS_DIR` names one. `stream`, `log`, `health` and `enhanced-codes` write nothing: they name the settings folder's `backups` only when it already exists, make no folder, and with none say on standard error that no flash journal was checked, so a read never fails over the settings folder.
- **A second security level that unlocks brings back the rows a module refused with `7F xx 33` while the first was open,** where they stayed out for the rest of the session.
- **The ELM327 wire log and the capture lines no longer carry the SHA-256 of a short seed or key:** a cut of fewer than 16 bytes is its length alone, since a seed of two to four bytes could be found again from its hash.
- **The security store names a car by a salted hash:** a 16-byte random salt kept in a file beside the store (`<store>.salt`) goes into the hash of the module's serial, the car's VIN or the label, so a store file passed on without it can't be matched against a serial range. Entries a store of before wrote move to their salted number when their car is next named; none is forgotten. Each salted entry says so in the file (`"salted": true`); a salt file that is gone while the store holds one is refused with its words and the counts are kept, never made again, so deleting it can't reset a lockout. A store with no salted entry, one of before included, gets its salt when a car is next named.
- **`havne-cli` asks a run's questions on a terminal only,** in every release build (each passes `BUILD_TESTING=OFF`): `HAVNE_CLI_ASK_TERMINAL`, which let a piped answer stand in for one, is read only by a build configured with `-DHAVNE_CLI_TEST_SEAMS=ON`, which is off by default, whatever `BUILD_TESTING` says; CI's test jobs pass it, and the tests that need it skip without it.
- **A module whose plugin declines or fails keeps the session you asked for:** a `?session=03` connection no longer drops that session on a module whose plugin conversation declines or faults at its start. A refused unlock word no longer carries the last word's error into the unlock delay, and a word that arrives while another is under way no longer changes that word's level.
- **After a failed flash, recover with any flashable file, and a module's last flash is never forgotten:** the journal now records the file being flashed (a raw file by its path and SHA-256) and how far the write got. A recovery takes that same file again while it is unchanged (a copy in the folder is offered as a session starts; a raw file is checked only when the recovery runs, so a start never reaches a network drive), and takes any other file too: an earlier copy, a dump, or a raw file you pick, on a car as well, with a warning when the file can't be matched to the module's hardware ids, and a copy holding a VIN is refused until the car's VIN is read. A file holding the same images as the one that failed goes over only the sectors not yet written; any other file goes over every sector. The check that refuses a copy older than the module's last flash now survives a later flash that stops before it writes, a refused unlock and a disconnect. Two programs can no longer write over each other's journal.
- **A flash whose first erase the module refused now holds the module for a recovery:** a module may erase a sector and still refuse, so once the adapter has taken an erase to send, a refusal ends the flash as part-written (exit 5 in `havne-cli`), keeps its journal and sends the module no reset, as a recovery already did. An erase the adapter never took (a link lost first) still ends with nothing written.
- **Python: a session left unclosed is closed when its last name goes, not when the garbage collector next runs;** `Session.security_store` takes a path object; a text with a NUL in it, or a time below zero given to a recording's queries or `read_frames`, is a `ValueError` instead of being cut or read as a huge time; a signal index outside the recording's list is a `KeyError`; typed VINs and codes are upper-cased as ASCII only; `Session.flash` warns about an own restore file once core has accepted the start.
- **Android: the notification a relay shows no longer carries the adapter's whole Bluetooth address on the lock screen;** it names the adapter by the last two parts of its address, as the connected session's notification does.
- **Smaller fixes in Diagnostics, Settings, Recordings and the CLI:** a restore's picked copy holds when the copy list refreshes; an unlock answer is forgotten at connect, a new unlock question starts at the first level, and a delay counts down from its start; Recover... waits for a free page and says when no plan recovers the module, and the part-written band shows while driving; a vehicle's name isn't shown twice in a session's heading; Enter in the address field doesn't connect while the relay runs; a pane pick a view can't keep says why; the own-signal note about an obd2 name says the signal replaces it; Export... of a backup offers the copy's own name; `havne-cli enhanced-codes` ends on Ctrl+C with an `interrupted` end line.
- **Windows: a J2534 session started while the last session's log is open in a viewer no longer empties that log;** it writes to a log of its own (`ecuio-surrogate-<pid>-<n>.log`), named in its `open: log` line.
- **A module's own clear (`havne-cli clear --uds`, the Codes page, Python) works key on, engine off when the connection reads only other modules' DIDs:** the engine speed is asked of the engine ECU (7E8, or 18DAF110) when no signal reads it, so `--engine-running` is no longer needed with the engine off. With no engine ECU on the connection the clear is refused, and the words say to add it or clear with the engine running.
- **Clear codes in the app, `havne-cli clear` and Python's clear reach every ECU asked;** they cleared the first alone. A retried clear while moving reports its confirmed clear, where the app showed nothing.
- **With `?session=03`, a module is entered again** when its keep-alive would arrive near its S3 timeout, or when it wakes after its session request went unanswered, so its extended-session signals keep reading.
- A one-row button's word no longer wraps on a scaled screen.
- **The simulated car's `faults=`:** a fault no module can take (a session fault on `replay://` or aimed at the gateway, a count aimed at any module but the engine ECU) is refused with the reason; `seeddelay` delays only a seed asked in a session; a bitmap PID asked packed with others is never faulted; every kind is listed in `docs/addresses.md` and `havne-cli`'s help.
- **Python:** a J2534 session no longer loses sync when the host redirects stderr (pytest's capture, for one); the client writes its lines to the session log only. A request the pipe hands to the surrogate in pieces is assembled, and a close names the exit code of a child that ended first.
- **A quit or disconnect after a flash or recovery was written and checked ends WRITTEN or RECOVERED,** while its leave or closing steps still ran, where it said RECOVERY_NEEDED and the next recovery was refused as having nothing to recover. Its journal stays done: a recovery that had no sector left to write no longer puts the module's earlier part-written journal back. A module a flash left part-written is asked nothing more: no `10 01` at the close, no J2534 keep-alive beside another module, and a clear with that engine module held ends without its engine speed, or asks the next module for the vehicle speed, instead of waiting for good. A module's declared session waits out a run's hold before its `10 01`.
- **The ELM327 wire log keeps a security access's key cut in every line that names it,** where a key that went unanswered, met a port failure or spanned the machine's sleep was written whole.
- **Windows: a J2534 adapter whose reply claims more bytes than it holds no longer ends the link while frames are recorded;** the frame log reads only the message.
- **C API: `ecuio_dump_verify` and `ecuio_dump_import` refuse a name buffer of capacity 0** with `ECUIO_ERR_INVALID_ARGUMENT`, where they wrote past it.
- **A plan's closing clear of every module goes on after one module is left part-written,** skipping only that module, whether it is written `"modules": "all"` or as a functional `14 FF FF FF`; and a closing step that went unsent stops a modules sweep after it too.
- **A folder copy's export line says a scrubbed copy's marker labels have their VIN-shaped tokens masked** (`masks.txt` counts them), where it said the labels were as typed; `havne-cli`'s usage says the same.

## [0.9.0] - 2026-11-21

### Added

- The Dashboard has three presets for each form: Standard (the built-in page), Temperatures (coolant, oil, intake air, outside air, catalyst, battery, boost and MAF as numbers, a color for each row) and Showcase (one gauge of each kind, with zones and peak hold). The "+" tab and a phone's Page > Add page open a list (Blank page, Standard, Temperatures, Showcase, From a file...) that adds the choice as a new page after the shown one. The Page row's "Replace this page with..." puts a preset's gauges on the shown page and keeps its name; it asks first only when the page holds gauges that are none of the presets'. Each is one undo step. A gauge whose signal the car doesn't send (outside air and catalyst temperature are the likely ones) says so.
- **C API:** a signal's key (`ecuio_signal_key_t`, 32 bytes; ADR-0065 section 9). `ecuio_signal_address_key(def, &key)` writes where a def's value is read as text (`7E8:410C:2.0:16`: the reply ID, the request's reply bytes, the field), the same for one address in every set. `ecuio_signal_set_keys(set, file, keys, capacity, &count)` gives the key each def of a set is kept under: its address key, or for a computed signal and the later of two at one address the author's key from `file`, else `id:<n>`. `ecuio_signal_set_find(set, keys, count, text, &index)` finds the def a person names by its key, or by a name one signal has, and says which keys a repeated name could mean.
- The Python package's `SignalFile` gains `keys()` (each signal's key, in the set's order) and `key_of(name_or_key)`; `Plugin` gains the same two for a variant (`keys(variant)`, `key_of(name_or_key, variant)`).
- **C API:** `ecuio_recording_signal_t.key` (in the struct's reserved words, size unchanged), `ECUIO_RECORDING_FORMAT_KEYS`, `ecuio_recording_find_signal` (a key, or a name one signal has) and `ecuio_recording_open_frames_with` (the frames open with the set's signal file, so a computed signal's key is its author's).
- **Python:** a recording's `Signal` has `key`; `Recording.signal()` takes a key or a name one signal has.
- **Computed signals in the signal form.** Add a signal has a "computed" type: write an expression, see it checked as you type, pick the signals it reads from a list, try values (or fill them from the connected session) to see its result, and save it into your vehicle's own signals. Save says when the file now needs Havne 0.8.0 or newer, and when your signals now read with obd2's.
- Edit mode on a computer has a **Phone layout** switch: the Dashboard's edit mode shows and edits the phone's layout in a frame as wide as a phone, so a layout for the phone can be built at the desk, exported with Export layout and loaded on the phone. Done returns to the computer's own layout.
- **`havne-cli signals expr`** checks an expression against a signal file or a plugin's variant before it is written into one: what it reads, the file format it needs, or the character it is refused at and why (the same words a load of the file gives). `--key` names the signal it is for, so an edit that would read itself is caught; `--value <name>=<n>[@<age s>]` gives signals values and the expression is worked out from them as a session would, saying which signal is missing or stale when there is no value. With no expression it lists the name an expression reads each signal by (`obd2.rpm`, or a file's own key).
- **C API:** `ecuio_signal_file_check_expr`, `ecuio_signal_file_expr_ref`, `ecuio_signal_file_expr_leaves` and `ecuio_signal_file_evaluate` (`signals.h`): an expression compiled against a loaded signal file as one of its computed signals would be, the name an expression reads a def by, the numbers under a program, and a program's value from values given, with no session. All four only read the file and may be called from any thread. (ADR-0062)
- **Python:** `SignalFile.check_expr`, `expr_ref` and `evaluate`, and the same on `Plugin` for a variant; a refused expression raises `havne.ExprRefused` with its character (`at`) and core's words.
- **`havne-cli log` says what the log reached.** After the recording closes, an `interval` line for each picked signal (each signal, when none is picked) with its values and its interval's P50, P99, minimum and maximum, then a `summary` line: values a second, sweeps a second, frames a second, the median of the signals' P50s and the worst signal by its P50. The figures count from the moment every signal that answered had answered, so the connect, the supported-PID walk, identification and a DID scan stay out; `from_s` and `span_s` say where that window lies, and `short_window` marks one under half the log. Any car and adapter is measured the same way, so the figures compare.
- **`havne-cli plugins check`** notes each number or computed signal of a plugin's variants that has no gauge (a `no_gauge` line, exit code unchanged), so its author can set the range the Dashboard would guess.
- The Dashboard says when a new gauge's range is a guess (a signal with no range of its own): its panel shows "Range guessed: set From and To." until you set From or To.
- A replay's log starts with the profile the recording was made under, and says when the recording holds no signal values.
- Windows builds are reproducible: building a release commit again gives byte-identical `havne.exe`, `havne-cli.exe`, `ecuio.dll` and surrogates, and the same release zip (the symbols zip differs). A manual CI workflow, `repro-windows.yml`, checks it.
- **The simulated ECU can answer at a car's pace:** `delay=<p50>:<p99>` draws each reply's time to its first frame from a log-normal through its median and 99th percentile (in microseconds), `fc=` and `cf=` set when its Consecutive Frames go, and `seed=` repeats a run; each can be aimed at one module (`@<reply ID>`). With none of them it answers as before. `havne-cli sim --elm327` sends a reply's frames at the sim's `fc=` and `cf=`.
- `packframes=` keeps each packed Service 01 request's reply within that many CAN frames (`packframes=1`: one frame), for an adapter that is slow after a reply of several frames, such as the OBDX Pro VX in ELM mode.
- **The simulated ECU's faults can be aimed at one module** (`faults=late:3@7EA`), and each module counts its own: a profile's modules no longer share one count.
- **A second example plugin, `example-car`,** is a whole made-up car of 18 modules that `plugins check` reads with no car.
- **C API:** `ecuio_sim_reply_t` gains `fc_us` and `cf_us` in its reserved words (size and other offsets unchanged). **Python:** `Sim.ask`'s replies carry them.
- **The simulated ECU can be busy and share a bus:** `busy=ignore|21` makes a module that is still answering ignore another request or answer it `7F <service> 21`, and `bus=<kbit/s>` makes the simulated modules' frames share the bus one at a time; `busy=` can be aimed at one module (`@<reply ID>`).
- **A plugin can carry Dashboard pages,** one page for one form each, and `havne-cli plugins check` checks them as a layout file is checked. The Dashboard's Add page list offers the pages a plugin carries for the window's form: a page is added as your own copy, and its gauges read the plugin's signals once the plugin's variant is picked.
- **C API:** `ecuio_plugin_info_t.page_count` (in its reserved words), `ecuio_plugin_page` and `ecuio_plugin_page_text`. **Python:** `Plugin.pages()` gives each page's path, form and text.
- A plugin's manifest may be format 2, with a conversation part (a module, the services it may use and its security levels). Havne reads and checks the part and runs no module in this version: such a plugin loads as data only, and its code runs from v0.9.1.
- **The viewer moves a plotted signal to another pane:** a Pane button on each plotted signal's row, or a long press on its value label, puts the signal in another signal's pane, a new pane or its unit's. The arrangement and the panes' heights are kept for each recording (the 100 most recently used), and another recording opens with the panes its units make.
- **Live lists the signals it hides, each with its reason:** the ECU's supported-PID list leaves it out, or its replies come without the field. The note above the rows opens the list.
- A new Dashboard page is named as it is added, and a tab is renamed by a double-click.
- The Dashboard's signal list for a gauge shows a cell's signals as sections, the picked plugin's first, each with its count.
- Home's session detail and the Dashboard's link label name the vehicle and the plugin of a plugin's session, and the address in the headers, Home's card and the pill no longer shows the `profile=` pair (the log, Settings and recordings keep the whole address).
- After a replay has played, a row whose signal the recording doesn't hold reads "Not in this recording" (Live) or "not in this recording" (a Dashboard cell) instead of waiting for data, and the log says when no signal of the profile decoded at all.
- Export layout counts the gauges it can't name a plugin for (a gauge bound by a plugin's key that none of the vehicle's picks gives); the file's format is unchanged.

### Changed

- A signal file that replaces some of obd2's signals says so in Settings' Signals list, instead of "0 signals".
- Reset in the Page row reads "Reset all pages": a single page can now be put back with "Replace this page with...".

- **A set may declare 32 modules** (`ECUIO_MAX_CHANNELS`, 4 before), so a signal file, a plugin, an OBDb import and `uds-generic`'s `?did=` take up to 32 ECUs. Every declared module is still opened when the session connects. (ADR-0065)
- **C API, breaking:** the set's layout is 5 (`ECUIO_SIGNAL_SET_LAYOUT`): `ecuio_channel_decl_t` is 16 bytes (`flags` and `reserved` after `rx_id` and `tx_id`, both zero; a set with either set is refused, `ECUIO_VALIDATE_ERR_CHANNEL_RESERVED`). A set built by hand is rebuilt against the header.
- **C API:** `ecuio_session_info_t` gains `module_count` in its reserved room (432 bytes kept); `channel_count`, `rx_ids` and `tx_ids` list the first four modules, and `ecuio_session_get_module` gives any module's IDs. The three channel reports and `ecuio_session_clear_diagnostics` take an index under `module_count`.
- **C API:** `ECUIO_SIM_MAX_REPLIES` is 66 (10 before): a caller that sized 10 replies and reads to `*count` must size by the constant.
- `havne-cli`'s `session` line lists every module in `channels`; the Python package gains `Session.modules`.
- **A profile may hold a whole car's signals.** A set is no longer held to 1024 requests in all: each module may be asked up to 1024 (`ECUIO_MODULE_MAX_REQUESTS`), a plugin variant's files together may hold 16,384 signals (`ECUIO_SIGNAL_SET_MAX_SIGNALS`), and the copy a recording keeps of a session's set may be 4 MiB (`ECUIO_SIGNAL_SET_MAX_BYTES`). A data file keeps its own bounds: 1024 signals and 1 MiB. A plugin made from such a set names 0.9.0 as the core it requires. (ADR-0065)
- **A session asks at most 1024 requests at a time.** On a set that derives more, nothing is asked until signals are picked (`ecuio_session_set_focus`) or an attached condition reads them, and the session's info says so (`ECUIO_SESSION_INFO_PICK_ONLY`). A pick whose own requests, with the attached conditions', number more than 1024 is refused in words with nothing changed, and so is a set of conditions that would take the rotation past it. With nothing picked such a session reports "not responding" only when the vehicle answered none of what the connect itself asks (identification, diagnostics); it then asks one request every 5 s, a module in turn, until one answers. One module that stays silent while another answers is not the vehicle's silence.
- On a car-sized profile, which Havne asks only the signals you pick, the app's log and `havne-cli` say that nothing is asked until you tick signals or place gauges, `havne-cli log` without `--signal` or `--conditions` stops with a message instead of recording nothing, and `havne-cli`'s session line carries `"pick_only": true`.
- The OBDb import no longer stops at 1024 requests for the whole file: each ECU is held to 1024, and a signal past it is skipped with a note that names the bound.
- `havne-cli` and the app read a recording's `signals.json` up to 4 MiB; `--signals` and an import still take a file of 1024 signals and 1 MiB at most. The Python package's `SignalFile` takes `recorded=True` for a recording's copy.
- Dropping a variant from a plugin (`havne-cli plugins drop`, the app's Plugins page, `ecuio_plugin_drop_variant`) raises a `requires.core` below what the result needs, as putting one in does, and keeps a higher one. It left the value as it was.
- **Recordings are format 4: a signal's values are kept under its key** (ADR-0065 section 9), so two signals of one name stay two. `signals.csv`'s `signal` cell, a `label` line and the `focus` and `pick` lines hold the key; a `signal` line gives the key, then the name. Older recordings open as before. A build before this one reads a format 4 recording as a format it doesn't know: the keys shown as names, kinds inferred.
- **Breaking for a reader by position:** the long CSV export of every format 4 recording gains a last column, `key`, whether or not two of its signals share a name; a reader that goes by the four named columns (`time_s`, `signal`, `unit`, `value`) is unaffected. The wide CSV's head cell gains ` [key]` only where two columns share a head cell. A named column (`columns_utf8`, `--signal` in `havne-cli`) is a key, or a name one signal has; a name several have is refused with their keys.
- **`havne-cli`'s `--signal` takes a signal's key or a name one signal has** (`log`, `view`, `export`; `view`'s `--align-on rise:`/`fall:` signal and `--role` too). A name two signals have is refused with their keys listed (exit 2; `export` an `error` line). An export's `missing` count does not count a column named by its key.
- Every `havne-cli` line that names a signal by its name gains `"key"`: the `signals` and `focus` lines' entries, and `view`'s `signal`, `columns`, `stats`, `stretch` and `at` lines. It is `null` for a recording older than format 4. Lines that go by `id` are unchanged.
- `havne-cli view --frames` decodes through the recording's own `signals.json`, a `--signals` file or a `--plugin` variant with that file's keys, so a computed signal, or the later of two signals at one address, shows its author's key, as a recording of the file keeps it.
- A pull now ends at the throttle's lift, so a pull run onto the limiter includes the limiter and its fuel cut (it ended at top speed before, leaving them out). The viewer's Stretches panel has **A pull ends: At the throttle's lift | At top speed**, kept with the levels; `havne-cli view --pull-end top-speed` and Python's `Recording.stretches(..., pull_end="top-speed")` give the earlier rule.
- **C API:** `ecuio_stretch_rules_t.flags` takes `ECUIO_STRETCH_PULL_ENDS_AT_TOP_SPEED`, the earlier rule; a zero `flags` ends a pull at the throttle's lift. Every other bit is refused as before.
- **C API:** `ecuio_signal_file_load_with(bytes, length, flags, &file)` with `ECUIO_SIGNAL_FILE_LOAD_SET` reads a set's written copy (a recording's `signals.json`) at a set's bounds. `ecuio_signal_file_load` is the same call with no flag and keeps a data file's bounds.
- **C API:** `ecuio_session_timing_t` gains `untimed` in its reserved room (64 bytes kept): the requests asked that have no timing row, because all 1024 rows were taken before they were first picked. `ecuio_session_get_timing`'s rows are in the order the requests were first asked.
- **C API, breaking for callers that size by it, and changed meanings (no value or layout changed):** `ECUIO_PROFILE_MAX_REQUESTS` is the most requests a session has in its rotation at one time, and the timing rows it keeps; it no longer bounds what a set defines. `ECUIO_VALIDATE_ERR_REQUEST_COUNT` names the first def whose request is past its own module's 1024. On a session with `ECUIO_SESSION_INFO_PICK_ONLY`, a focus of count 0 leaves nothing asked but an attached condition's signals, and `ecuio_session_get_unasked_signals` lists every other signal from create on.
- **C API, breaking for callers:** `ecuio_validate_signal_set` takes a set with two signals of one name, and `ecuio_profile_register` registers one; `ECUIO_VALIDATE_ERR_DUPLICATE_NAME` (-25) is retired, never returned or reused. Every signal file still names each signal once: formats 1 and 2 refuse a repeated name.
- **Python:** `Session.set_focus`, `Session.ranked_signals` and `Session.health_report(values=...)` take a signal's key as well as its id or name, and a name two signals of the session's set have is a `KeyError` whose words list their keys.
- **A vehicle's ticks on Live are kept by each signal's key** (ADR-0065 section 9), not its name. Ticks saved by an earlier version are read as they are and saved by key at the next tick. A tick on a signal the connected profile lacks is no longer dropped at the next tick: it stays with the vehicle and comes back under a profile that has the signal. A version before this one reads such a vehicle's ticks as none.
- After an update from a version before v0.8.0, the vehicle list and signal files that version kept are removed at the second start, once the first has moved them into the plugin store. Files added by an earlier version after the move are removed with the rest. A signal file that couldn't be moved stays until it is saved or removed. A downgrade past v0.8.0 then shows no vehicles or signal files. (ADR-0064)
- The CSV exports (a column for each signal, and a row for each value) start with a UTF-8 byte order mark, so Excel shows units such as the degree sign correctly instead of garbled. Read an export with encoding `utf-8-sig` (Python) or `fileEncoding = "UTF-8-BOM"` (R's `read.csv`); the folder export's files are unchanged.

### Fixed

- Through the OBDX Pro VX, which loses a second module's single-frame reply that arrives beside another module's long one, Havne now waits out a long reply before asking the other modules (not yet confirmed on a car). `j2534://...?hold=0` turns this off.
- Through J2534 with several modules, each signal is now read about as often as every other: a module with more signals takes more turns, and modules answering in one frame go between the long replies. On a simulated four-module car the slowest signal updates every 0.72 s where it took 1.57 s with equal turns, and the car's values a second rise from 103 to 137. A module's first replies after connecting are no longer lost to another module's long reply.
- A J2534 adapter whose frame timestamps stand still, or count frames and not microseconds, no longer stalls a session's frame times: once the adapter's clock lags the computer's by 10 s, Havne stamps frames with the computer's clock.
- A paused Live chart drew almost none of its samples (one in eight on the mock); it now draws every column in view, and paints faster with a long history.
- `ecuio_signal_file_expr_leaves` and `ecuio_signal_file_evaluate`, given a program whose depth comes through a base program (obd2's Boost over a replaced input), refuse it with words that name that base program, not the program's own depth. Which programs are refused is unchanged.
- A DID scan whose reply was lost on a healthy link asks that DID once more after the rest, so the scan completes instead of stopping one or two short (`?did=` ranges).
- An expression refused at a character outside ASCII (such as "a + é") shows the character in the refusal's words, not '?'.
- Running out of memory while a session is created or a recorder attached no longer leaves an adapter's port and wire log open, and is answered as an error instead of an exception across the C API.
- A plugin made from a signal file names the oldest Havne that reads it, not the version that made it, so the same file makes the same plugin on every version and the store keeps one copy of it. (ADR-0064)
- **A pick spread over several ECUs no longer stalls through an ELM327 adapter.** The adapter asks one ECU at a time, and it gave each ECU the same share of its exchanges, so one signal on a second module was asked as often as all of the engine's together, and the engine's values went stale (dimmed) every few seconds. Now each ECU is asked each of its requests once in turn, under one header switch. Each ECU's supported-PID check (the walk) now has its own second, so with several ECUs the engine's no longer stops at the first range and leaves the PIDs above 0x20 asked one per request.
- A connected car's VIN no longer switches the picked vehicle during a session: the vehicle it names is offered for the next connect, and a new one is added unpicked. Default's hint, on an adapter's address, says it reads plain OBD-II when the picked vehicle's plugin isn't one that extends obd2.
- A connect no longer logs "no answer to the supported-PID query" while the first supported-PID query is still being asked again; the line appears only when the ECU never answers.
- Fixed a rare crash in the Dashboard's edit mode after adding and removing a page.
- A SocketCAN session reading nine or more modules whose replies are longer than a frame no longer loses replies to one another.
- A recording that fails to open no longer leaves an empty folder on the Recordings page, in the app or from `havne-cli`.
- The J2534 adapter's own timestamps come back after one late reply (a reply read after the computer slept), so reply intervals are measured on the adapter's clock again.
- A plugin folder whose file names use a Windows device name (`con.json`, `nul`) is refused before any of its files is read, on every platform; a packed plugin with such a name still loads, and a signal file named Aux or Con imports with its data file numbered (`data/aux-2.json`).
- Earlier-version signal files that no vehicle used are kept after the update, with Save and Remove, instead of being deleted at the next start; after an update from v0.8.0, whose move recorded none of them, they stay in the earlier version's folder, since a copy is deleted only once a plugin was made from it or its bytes are kept.
- Through a J2534 adapter, a module that never answers a run of eight or more of its DIDs no longer holds the bus on every lap.
- Through a J2534 adapter, modules that aren't in the car no longer slow the others' first seconds, and a module that wakes after the connect (the ignition turned on later) no longer loses other modules' replies while it catches up.
- **A module that stops answering no longer slows the others.** Through an ELM327 a module that is off, asleep or not fitted cost every other module's signals its NO DATA on every lap (six such modules left the engine's values about 3 s apart, dimmed as stale). While another module answers, Havne now asks such a module one request at 0.5, 1, 2 and 4 s, then every 5 s, and leaves its identification and diagnostics unanswered until it answers; a connect beside 14 absent modules shows the others' first values in about 5 s where it took about 13 s. Through a J2534 adapter the long replies no longer slow beside absent modules. A module switched off and on again is read again within about 5 s on every adapter, SocketCAN included; one that was off from the connect is too, but through a J2534 adapter beside long replies it can take up to about 40 s. (Measured on the pacing model; not yet confirmed on a car.)
- Through an ELM327 adapter with `?session=03` on several modules, a keep-alive that falls due goes out next instead of after one request on each module between, so the session no longer lapses past S3.
- A connect error that quotes an adapter's reply is drawn as text, so a hostile adapter can no longer make Windows open a network share from it.
- The ELM327 wire log says when the machine slept with a request out (`the machine slept 1139.2 s with 22<DID> out: its reply is lost`), where it read as an adapter gone quiet for 5 s.
- The simulated ECU: a second `faults=` key adds to the first; a module whose request ID is another's reply ID is refused at create; a flood on the bus no longer holds its close.

## [0.8.0] - 2026-11-15

### Added

- Conditions and alerts. A condition file is a set of named tests of a session: a signal above or below a level (with hysteresis and a hold), the link's state (`timeout`, `not_ok`, `request_failed`, `hard_failure`) or one of the frames check's findings, joined by `all` or `any`, each with what it is for (an alert, a recording, a marker). Conditions are judged on the frames' own time: one turns ON and OFF after its holds, and one whose input is older than its age bound keeps its state and says it is stale. The same recording replayed gives the same events at any speed. See [docs/condition-files.md](docs/condition-files.md).
- `havne-cli conditions check <file> [--signals <file> | --profile <name> | --plugin <package> [--variant <id>]]` says what a file holds, why it is refused (line, column and reason) and which signal each term reads. `havne-cli stream <uri> --conditions <file>` writes a `conditions` line and a `condition` line at each change. `schema/condition-file.schema.json` is the format's JSON Schema.
- Settings has an Alerts page: add, edit, switch off and remove alerts on the session's signals and its link, each with its level, banner, sound (Android), a recording's window and a mark, with levels typed in your units. Import and export a condition file there. A gauge's panel makes an alert from its own danger or warning levels.
- An alert whose condition has `"banner": true` shows as a band under the header on every page, and over the top of the gauges in the drive view: the highest alert first (danger above warning, then the newest), with the value it fired at and how many more are on. It stays at least 3 seconds after it fires and says when nothing new has been read for it. A gauge or Live value whose signal an alert reads takes the alert's color.
- On Android, an alert whose condition has `"sound": true` plays a short tone when it fires: one beep for a warning, two for a danger, at most once in 5 seconds for each condition. It uses the alarm volume, so it sounds with the phone on silent.
- Armed recording: an Armed button beside Start log (and in the Dashboard's drive view) records nothing until a condition set to record fires, then writes a folder for each window, from the condition's `before` ahead of its firing to its `after` past the last condition turning off. It is off, with its reason, while no condition records. `havne-cli log --conditions <file> --armed` and Python's `Recorder(armed=True)` do the same.
- A recording keeps its session's conditions with it, and a folder export keeps them. `havne-cli view` and Python's `RecordedConditions` read them back, with `events_lost` for condition events a live stream dropped.
- The recordings viewer shows a recording's conditions: each time one was ON as a bar along the chart's foot (an alert's in its level's color, under the others), and each stretch where nothing fresh was read dashed. Conditions... beside Stretches... lists them with their start and length; a row moves the view there.
- Python: `ConditionSet` reads and resolves a condition file, `Session.set_conditions()`, `.conditions()` and `.condition_states()` attach one, and a `ConditionEvent` ends with `code`, the link's state for a link term (0 for any other term): a script that unpacks an event by position takes nine names.
- Settings, Signals is one list of plugins. Every signal set on the device is a plugin there, and each of its variants is a row: a press picks it for the picked vehicle, a second press undoes the pick. A plugin comes first, whole, under "For this car:" when the vehicle picks one of its variants, when it was imported for the vehicle or when the car's VIN matches one. A plugin no vehicle has picked says so and how to pick it.
- One **Import...** button takes all three kinds of file. A plugin package goes in as it is. A signal file asks where it goes: **As a new plugin**, or **Into** one of your own plugins as a variant. An OBDb set shows its report first and is kept as a plugin of your own. An import that gives one variant is picked for the picked vehicle at once.
- **More** on a row: **Save as a signal file...**, **Export plugin...** (a plugin holding data under a share-alike license says what that asks first), **Copy to my plugin**, **Replace...**, and **Mine**, which marks an imported plugin as yours so a newer export of it updates it in place ("Trip extras updated from 1.1.0 to 1.2.0"); the vehicles' picks stay.
- `havne-cli plugins wrap`, `plugins put` and `plugins drop` make and change packed plugins, each writing a new file; `signals import obdb --plugin` writes the converted set as a plugin, its variant named for a model year you type, with an optional match (`--wmi`, `--years`). `plugins check` names each variant's license and says when it is share-alike (OBDb's CC BY-SA 4.0). Python has `Plugin.wrap`, `put_variant` and `drop_variant`, a plugin's `lineage`, and each variant's `source`, text and `format`.
- Signal files in format 2 can compute with functions, comparisons and a conditional, give a stale input as no value, and read another computed signal up to 8 deep. A format 2 file can replace one of obd2's signals with a computed one and have another computed signal read it, as `examples/boost-ratio.json` does. `havne-cli signals check` and Python say a file's format and each expression.
- The app asks a session's ranked signals, the Dashboard's gauges and the rows ticked on Live, not every signal of a large set: the rest read "Not asked" until a tick asks them, Live's filter has Asked only, and Stop log returns to that pick. A set that ranks none is asked whole. A text row on Live can be ticked: the tick asks it, a log records it, and it plots nothing. `havne-cli stream` and `log` take `--pick ranked`, and Python's `Session.ranked_signals()` gives the same pick.
- Under an analysis log's focus a session keeps asking the signals its loaded conditions read, so an alert keeps working while a log of a few fast signals runs. Python: `Session.unasked_signals()`, `unsupported_signals()` and `absent_signals()` list the signals a focus leaves unasked, the ECU's PID bitmaps leave out, and its replies end before.
- A recording notes each change of the signals asked (a pick, a log's focus, its end, a new minimum time between sweeps) as a line of its own, which a scrubbed folder export keeps.
- A connected car is recognized as soon as it answers its VIN, without waiting for the rest of its identification: a session that ends before every item has answered still names its vehicle, offers its plugin matches and gives the inspection its model year. `havne-cli stream` writes a `vehicle` line with the VIN as soon as it is in.

### Changed

- A set may derive up to 1024 requests (256 before), and `uds-generic` polls up to 1024 DIDs: an OBDb import of a whole car's set keeps its signals. A session that asks requests holds about 1.2 MB more memory.
- The minimum time between sweeps (Settings, Advanced) paces the signals a session picks, on Live and the Dashboard too, and a change takes effect at once; a session asking every signal isn't held to it, and its activity line says so.
- J2534 sessions pace their requests by the replies, not by the adapter's read hold.
- The **Log** page is now **Activity**: "Log" also names Start log and a recording, so the page that shows the session's activity gets its own word. The sidebar entry, the page's title, Settings' phone row and the button beside a refused connect (**Show activity**) say it.
- **Add a signal** saves into the vehicle's own plugin, named for the vehicle ("Daily driver signals"), which is made with the first signal and picked for the vehicle. **Edit** on one of your own signals keeps what reads it: renaming the signal no longer unbinds a Dashboard gauge or a layout that shows it, and two signals whose names differ only in punctuation or case are both kept.
- At the first start after the update, the vehicles' signal files move into the plugin store, each as a plugin of your own picked for the vehicles that had it. A file that could not be moved is listed under "Not moved from the earlier version:" with why, **Save as a signal file...** and **Remove**. A saved address that named a signal file's profile (`profile=user.<name>`) names its plugin's profile instead. An older Havne on the same computer keeps the vehicles and signal files it had; it doesn't load the moved plugins, and changes made in it afterwards don't reach v0.8.0. A vehicle list saved by a later Havne is left as it is.
- A dashboard layout file names the plugins its gauges read. Loaded for a vehicle that doesn't pick one, the note says which; a layout file saved by an earlier version still finds its signal file. Export layout's note says which form the file is for: a desktop layout loads on a desktop and a phone layout on a phone.
- The Dashboard's signal list works offline from the vehicle's picked plugin or signal file after a restart, and Add can add every signal of that plugin at once. A gauge without its signal says which plugin it needs, or which profile the session reads. A dial with no caption shows its signal's name, and a cell's picked color shows on its title before a session starts.
- A connect from Home's or the Dashboard's list to an adapter reads the picked vehicle's plugin: the first of its picks that reads the OBD-II signals too. The row says what it reads ("obd2 + Daily driver extras"). Settings, Connection still connects exactly what its Profile row shows.

### Fixed

- On Android, a save that fails or is refused leaves nothing behind in Downloads or the phone's own storage, and never removes a document you chose to replace. On a cloud provider that gives no file time, such as Proton Drive, it may leave the empty document the save picker made. A CSV save can replace an existing CSV file, and a second Export layout offers the layout's own name again.
- Opening a recording with a long events log can be canceled at once.
- **Forget** on a vehicle keeps its signal files that didn't move: they stay listed until each is saved or removed.
- A rare crash in Qt 6.12's step-by-step cleanup of the app's script memory, seen in Havne's Dashboard tests, is avoided: Havne has Qt do the cleanup in one go. On a phone at 120 Hz that can cost a frame now and then.
- `havne-cli` exits 1 when log, stream, health or play can't write a refusal.
- Settings, Signals asks before it removes a variant or a file that didn't move, and judges a typed model year once it has four digits; an alert's level on the Alerts list shows in its signal's decimals; a long refusal on Settings, Connection wraps at words.

## [0.7.4] - 2026-11-14

### Added

- Dashboards: export a layout to a file and load one back from Dash's
  Page row (the phone's and the desktop's layouts are separate and are
  not scaled into each other). The file names the signal files its
  gauges read, and loading says which this vehicle lacks.
  `havne-cli layout check <file>` checks a layout file with no app.
- A gauge's color can be one of five more standard colors (red, blue,
  yellow, green and light blue; the old green is called Light green) or
  one you make from three numbers, red, green and blue, under
  "Custom..." in the panel's Color row.
- The recordings viewer's Compare has a Difference switch. For each plotted
  signal that both recordings hold under the same name and unit, it draws
  the compared recording's value less this one's in a pane of its own, each
  column of the chart over the same stretch of time in both. A recording
  compared with itself shows no difference, however the two are lined up.
- The demo car (`mock://demo`) answers OBD-II under the `obd2` profile:
  engine speed, road speed, load, temperatures, manifold and barometric
  pressure, airflow, throttle, lambda and battery voltage come from its
  drive cycle, so the `obd2` Dashboard, Boost included, shows values with
  no car. `havne-cli sim`'s simulated car answers the same PIDs, MAP,
  barometric pressure and the commanded lambda among them.
- Python: a Ctrl+C stops a long `Recording.stretches`, `find_threshold` or
  `find_marker` at its next second of the recording instead of waiting for
  the search to finish, and each takes `cancel=` like the imports do. The
  C API adds `ecuio_recording_stretches_with` and
  `ecuio_recording_find_with`, which take the cancel.

### Changed

- Settings' Signals page lists every imported plugin's variants for the
  picked vehicle, whether or not its VIN is known, so a plugin can be
  picked for a car whose VIN wasn't read. The variants a VIN covers come
  first, under "For this car, by its VIN:"; a session's matches are kept
  with the vehicle it identified, so they stay marked after it ends and
  at the next start. Nothing asks for a VIN, and nothing is picked for
  you ([ADR-0052](docs/adr/0052-plugin-framework.md)).
- The recordings viewer's chart keeps its detail further out. Whether it
  reads a recording's samples or its per-second summaries goes by the
  signals plotted, not by every signal the recording holds, so two short
  logs lined up on a pull draw sharp from the start.
- The Log's frame table and the viewer's keep their place by the order the
  frames arrived in, not by their time, so an adapter's time stamp that
  steps back no longer moves a table that was hidden.
- Import's kind and the viewer's Values, Frames and List, By ID switches
  have the same edge as the app's other switches.
- A car whose supported-PID list ends early (the last list says no further
  one follows) shows the signals past its end as not sent by the ECU, as it
  does the ones its lists leave out, rather than waiting for them.
- `mock://` under a signal file or plugin that reads other ECUs gives each
  its own channel, and an OBD-II PID read on one reads as not sent rather
  than waiting for a value.
- On a phone, the viewer's pane seams and the chart's splitter take a touch
  anywhere within a finger's width; they look as before.
- On a phone, a gauge's panel gives its size as Columns and Height, both
  in columns, rather than rows a quarter of a column high.
- On Android, paired headsets, watches and health devices no longer sit
  among the adapters in the connect list: they are under Other paired
  devices, which opens by itself when one of them is picked. Settings'
  "Bluetooth: N found" counts the adapters alone.
- A phone in developer mode logs its display as its form and orientation
  alone, never its size, scale or insets, so a shared log or health report
  says less about the device.
- With a screen reader on, Live's rows and the Log's By ID list read as one
  item each (a row as its signal and value), rather than an item for every
  value that changes.

### Fixed

- The Dashboard's sparkline and Number tile keep their trace when you go
  to another dashboard page, Settings or Live and come back, and a short
  spike (lambda through a fuel cut) stays at its height and in its place
  as the trace scrolls instead of flickering.
- Live's chart no longer shimmers as it scrolls: a signal that swings up
  and down keeps the same shape from frame to frame instead of its edges
  twitching, a trace no longer rescales at every update as its highest
  or lowest value enters or leaves the window (its scale widens at once
  and narrows only when the trace has shrunk well inside it), and the
  plot no longer narrows and widens when a value gains or loses a digit
  or a minus sign.
- On Android, opening a file whose name holds parentheses (a second
  download, "name (1).json") was refused, and Load layout, Import a log,
  a column map, a signal file, an OBDb set or a plugin then read the file
  picked before it, or nothing. These six ask Android's own document
  picker and read the file picked. A picker Android refuses to start says
  so, and a cloud provider slow to name the picked file no longer holds
  the phone's screen. The import panel names a file from Downloads by its
  name instead of an id like "msf:1234".
- On Android, exporting to a name already taken (the picker names the new
  document "name (1)") failed with "Couldn't write the file" and left an
  empty document behind, and a folder export through the picker failed
  every time. A save the app refuses removes the picker's empty document,
  for a layout, a signal file and a frames CSV too; a provider's refusal
  sent before the save ends is a failed save, and a failed save tells the
  provider so.
- A report or an export that is refused, stopped or fails on Android no
  longer removes a file you picked to replace: only the empty file the
  picker made for it is removed.
- Closing a recording while a span's statistics are still being read no
  longer waits for the read (up to a quarter of a second on an hour-long
  recording whose values hold gaps).
- Closing a recording in the viewer stops its pull and cruise search where
  it is, and `havne-cli view` ends at Ctrl+C with the interrupted end line.
- Over SocketCAN, closing a connection that asked for the extended session
  waits for a read still under way (100 ms at most) before it returns each
  module to the default session, as the J2534 and ELM327 closes do, so a
  module still answering isn't left in the extended session.
- Live's chart: a drag after pressing Live (or Space) starts from the live
  edge, so a leftward drag no longer jumps the chart back.
- The Stretches panel keeps the levels in force across a change of units,
  and reads and writes them in the locale's decimal point (a stored
  "1.125" no longer becomes 1125 under a comma locale).
- An import's words no longer stay over the next recording opened from the
  list.
- A recording's row in the list no longer counts the signal file line as a
  signal, and counts all the signals of a recording with a long header.
- A CSV of three columns or fewer whose first rows hold a row with no
  time and a word in it (a gear or a mode with the time cell empty, or
  only spaces) has its column map guessed; the guess refused such a file
  before, though an import with a map took it.
- `havne-cli export --rows <ms>` says when the interval thins nothing: on
  a recording slower than it, the `exported` line adds
  `no_fewer_than_sweep` and standard error says so, and
  `export --estimate` marks each such interval the same way. The
  viewer's Export already said "no fewer rows than every sweep" for each
  interval, a typed one included.
- A relay that can't start says why in the log, so Show log beside its
  words has something to show, and those words no longer name the adapter.
- Switching an address in Settings between J2534, ELM327 and SocketCAN
  keeps its `keepalive_ms`.

## [0.7.3] - 2026-11-12

### Added

- The recordings viewer has a Jump row: previous and next for a recording's
  pulls and for its cruises, which puts the stretch in view with the cursor
  at its start and says where you are ("Pull 2 of 5 · 12.9 s"). Each pull
  and cruise is drawn as a band on the chart; the Bands switch hides them.
  Stretches... sets the levels that make a pull or a cruise (throttle, hold,
  gap, engine-speed rise, speed gain, and the cruise's bands and floor), with
  the defaults shown in the fields; they are kept between runs and used for
  the pull numbers when two recordings are compared by a pull.
- Compare... is a button beside Export in the viewer (in About on a phone),
  and opens its controls above the chart.
- An OBD-II connection reads Boost, the intake manifold pressure minus the
  barometric pressure, as the demo connection does, so a gauge for Boost
  reads on either.
- A signal file that extends OBD-II and gives a signal the name of one of
  OBD-II's replaces it: the session shows the file's, with the same ID, so a
  gauge or layout that named OBD-II's signal reads it. Two signals in one
  file with the same name are refused, since a recording keeps its values by
  name; a file with a repeated name needs one renamed. The OBDb import
  numbers a repeated name (`Name 2`) and never takes an OBD-II signal's.
- A log that picks a computed signal, such as Boost, asks the signals it is
  computed from, and records only the pick.
- `havne-cli log` writes the `session` line `stream` writes when a connection
  asks for the extended session, so a log's output says which session each
  module was read in.
- Python reads each module's extended session as words
  (`Session.session_state()`), and looks up a VIN's decode and a trouble
  code's title offline (`havne.decode_vin`, `havne.dtc_title`), as
  `havne-cli vin` and `dtc` do.
- `havne-cli view --span A:B` writes each shown signal's statistics over a
  span (`stats` lines: samples, first, last, lowest, highest, mean), and
  `--stretches` lists a recording's pulls and cruises with the signals each
  was found from (`--role` and `--stretch-level` set them). Python's
  `Recording` has `stats`, `step`, `role_signal` and `stretches`, and the C
  API adds `ecuio_recording_stats`, `ecuio_recording_step`,
  `ecuio_recording_stretches` and `ecuio_recording_role_signal`.
- Dashboard: change a gauge's kind in its panel (**Change kind**, beside
  Change signal); its signal, range and zones stay, and changing back
  restores the old kind's own settings.
- Dashboard: pick a color for a gauge from a set; warning zones and Night
  still win, and at Night the Color row is dimmed, with a note, since Night
  draws every gauge in its own tint.
- Dashboard gauges can warn below a level as well as above one: "Warning
  below" and "Danger below" sit beside the existing zones, on the dial, bar,
  ring, number and segment kinds. The built-in Battery gauge has all four
  levels and warns when charging stops.
- A new gauge on a common signal (coolant, oil, intake air, battery, engine
  speed) starts with generic zones for a gasoline engine, and a signal file's
  own gauge (range and levels) wins over them. Shift lights ask for "First
  light at" and "Shift at" and start from the shift band on engine speed.
- Recordings: the chart is in panes, one for each unit, stacked on one time
  axis, each with its own axis. A pane's range zooms with Ctrl and the wheel
  or a vertical pinch and pans with a drag on its axis, and a double click
  or tap there puts it back; dragging the line between two panes sets their
  heights, which are kept.
- Recordings: a second cursor, placed with a long press or Shift+click, or
  both at once by dragging a box. The span between them shows its length,
  and each signal's change, lowest, highest, mean and rate. Handles at the
  chart's foot move the cursors; on the desktop the arrow keys step a
  sample, B picks the cursor, and Home and End go to the ends.
- Live: drag the chart to pause it and look back through the last two
  minutes while the values keep updating. A tap reads each trace's value at
  that moment, and Live (or Space on a desktop) follows now again.
- The demo vehicle (`mock://demo`) is turbocharged: boost builds with lag
  to about 17 psi in each pull and vents on a lift, MAP, MAF, load, lambda
  and the intake temperature follow it, and the quarter mile runs about
  13 s. The built-in MAF gauge reads to 500 g/s.
- Compare lines two recordings up on a pull you choose in each: **Align a
  pull** in the Recordings viewer, and
  `havne-cli view <a> <b> --align-on pull:<n>[,<n>...]` (`pull:3,1` lays
  the first recording's third pull on the second's first).
- `havne-cli view`'s `columns` lines carry each column's `mean`, and a
  recording compared with an earlier one its `delta` from it, column by
  column.
- `havne-cli view --stretch-level` takes `pull-rise=` (rpm) and
  `pull-gain=` (speed), and the Python package's `Recording.stretches()`
  takes `pull_min_rise` and `pull_min_gain`.
- Pulls are found as road logs drive them: a lift between gears of up to
  1.5 s stays inside its pull, and a pull must climb 750 rpm in engine
  speed, so a stab at the throttle and a launch held at a standstill aren't
  listed, and a pull in top gear that gains little speed is. Where a
  recording has no engine speed, a pull must gain 10 km/h.
  `ecuio_stretch_rules_t` carries both as `pull_min_rise` and
  `pull_min_gain`.
- Connection: an **Extended session (10 03)** box under uds-generic's DIDs
  (over an adapter or a CAN interface), and a line saying where the other
  address options are listed.
- Mark stands beside Stop log from 720 px of header, and the running log's
  time reads "Logging 0:02" there. Live's line says Start log records the
  plotted signals, and "Logging the N plotted signals" while a log runs.
- Settings says what Record sessions keeps and that it replaces Start log,
  what a vehicle is for, and what an OBDb set and a signal file are, and
  says "Disconnect to ..." on Vehicle, Signals and Recording while a
  session runs. The Settings list's Signals row says when a file doesn't
  load.
- A signal set registered by a program, a plugin's, or the one a recording's
  frames are opened with is refused when two of its signals share a name,
  as a signal file's always was: a recording keys its values by name.
- A signal file that stands a text in for a signal one of `obd2`'s computed
  signals reads (Boost reads the manifold and barometric pressures) is
  refused, naming that signal, where it said only "refused by its validator
  (code -22)".

### Changed

- Recordings: a row says how long it is, whether it is a log of chosen
  signals or a whole session, its signal count and its marks; an import opens
  its recording; Import takes an optional label and, for a CSV with dates, is
  listed at the drive's time; the import panel's Import and Cancel are at its
  head.
- Dashboard: editing says a gauge is clicked and held; a gauge's panel shows
  the gauge it edits; Peak hold and the signal's name have their own rows; a
  range end is shown to the signal's decimals plus one.
- The viewer: the chart's help line names pan, zoom and the pane
  double-click; a cursor's time tag no longer hides the time label beside it;
  a folded pane names its units; a long pane name or trace label is cut with
  an ellipsis.
- Android: the import picker offers every file.
- The Recordings page's Import can be canceled while it runs: Cancel stops it
  and nothing is imported.
- The Light look sets the Light color scheme on Linux too, where the platform
  theme takes the request; the window's frame keeps the desktop's colors.
- A recording opens in the viewer with at most four signals plotted: the
  lowest ranks, else the first in the recording's order.
- The Demo data row on Home's and Dash's lists and the `mock://demo` button
  are there for everyone, not only in Developer mode, which now gates the
  frame rate, the viewer's frame test, Export's raw frames and the adapter
  relay. The Log page's Activity | Frames switch is for everyone.
- On a phone the status reads "Connected" ("Replaying" for a replay) and
  ends in a chevron where there is room; a connect from **Other
  address...** returns to the page that sent it; Profile is a segmented row
  (Default, Raw, UDS DIDs); the Connection count and device list drop what a
  phone never has; the Diagnostics page is titled "Codes"; and Settings'
  Recording row reads off, on, or on while a session is being recorded.
- The WiFi presets are under **WiFi and other addresses**, and a recent
  address of a listed adapter shows the adapter's name. Home's and Dash's
  lists say a recording is played back from Recordings.
- The drive view offers Mark during a log too.
- Recordings on a phone, upright: the title row and the chart stay at the
  top while one list scrolls under them, and About this recording is a view
  of its own beside Values and Frames.
- Dashboard on the desktop: the built-in layout leaves no empty square at
  any window width from 5 to 8 columns; a gauge after the dials fills the
  space beside it. A layout you've saved is drawn as before.
- Every choice among a few values (Display's look, Night, units and the
  drive view's settings, the Log's and the viewer's switches) is drawn the
  same way: a bordered track with the picked value outlined. The Log page's
  buttons are phone-sized.
- The recording viewer's values are drawn in the value face, like the
  gauges.
- A wide CSV export by sweep no longer lets a column far sparser than the
  rest (its usual interval over 16 times theirs, such as an event counter in
  another logger's CSV) set every row's pace: the rows follow the other
  columns and that column's newest value is written in them. A tuner log's
  shape that gave 6 rows by sweep gives one for each of its 420
  ([ADR-0056](docs/adr/0056-analysis-log.md)).
- A CSV whose time column is named as one (Time, Timestamp, Elapsed...) and
  holds whole numbers with no unit in its header imports as milliseconds,
  with a note saying so; the unit stays changeable in Import and with
  `havne-cli import csv --time-unit`. A time with fractions, or a first
  column that only counts up, still asks for its unit.
- Import's preview shows a padded file's cells as they will be imported, and
  its column names without the padding; a header cell of spaces alone shows
  as "(no header)".
- The import's guess says when a number column holds a value in under half
  its rows: a wide export by sweep then follows that column's rate, so a row
  interval gives every row.

### Fixed

- In the recordings viewer a trace's color follows the order the signals are
  plotted in, so two plotted signals no longer share a color.
- A computed signal whose input the ECU doesn't send is hidden as not sent,
  not left waiting: on a car without the barometric pressure PID, Boost no
  longer sits in Live and on the Dashboard with no value.
- The demo connection says which signals it never sends. Under OBD-II, or a
  signal file or plugin that extends it, the demo sends no Service 01 value;
  those rows are left out of Live and a Dashboard gauge reads "not sent by
  this ECU", where it read "waiting for data" for good. A signal file's DIDs
  are answered as before.
- After Reset, or an undo back to nothing stored, the Dashboard draws the
  built-in layout as the built-in one (no empty square, Boost and Lambda
  where they belong), and leaving the page in edit mode keeps its undo
  history.
- Connect lists tell two recent addresses on one adapter apart on a phone by
  their profile (Default, Raw, UDS DIDs), and Connect stays off until a row
  is chosen.
- Live: Space presses a focused button instead of resuming the chart, and the
  first-pause hint shows only for a drag back in time that pauses it.
- Settings drops `session=` from the address under every profile but UDS
  DIDs.
- A segment row that can't be changed while a session runs is dimmed.
- An OBDb signal set with two signals under one long name imports when the
  name holds a character of more than one byte near its end. The number
  added to the second name cut that character in half, and the whole import
  was refused.
- A recording read through its frames leaves a decoded value that isn't
  finite out of its statistics and steps, as its summaries already did, and
  a signal with no finite value at all no longer stops the others from being
  read.
- Python: `Recording.stretches()` answers an empty list for a recording with
  no duration, where it raised.
- Recordings viewer: Home, End, B and F go to a focused drop-down and the
  arrows keep stepping the cursor, and a click on the chart takes the focus
  back; a cursor handle can't be dragged out of the view (a drop past the
  view's end lands on the last sample in it); and Compare's readout follows
  the earlier of the two cursors.
- The CSV import's preview ends a cell at a tab after a quoted cell in a
  tab-delimited file, as the import does.
- The viewer says "Report not saved: the report couldn't start" when a health
  report can't start, instead of keeping an earlier note.
- The built-in Lambda cell says its value is the commanded equivalence ratio,
  as OBD-II's PID 44 gives it.
- `havne-cli view` in an aligned view: columns of a second or more hold
  exactly their own time in each recording, so a delta compares the same
  stretch of the axis in both (a recording against itself half a second later
  differed by up to 272 rpm at eight columns), and a sample exactly at the
  axis's end is counted in the last column.
- `havne-cli export`, `import` and a recording's `health`: a second Ctrl+C
  that arrived after the work was done no longer replaces the result with an
  interrupted end line and exit 1; the result line is written and the exit
  code is the run's own.
- A Dashboard cell with no value says why, and its title and the undo line
  keep their place; a cell made under OBD-II reads under the demo connection
  too.
- On a phone with no session, the empty-page note no longer draws over the
  connect list.
- Settings' Log summary no longer shows the screen's display lines.
- An import that couldn't start says so.
- With two cursors, the chart's value labels follow the readout's earlier
  cursor.
- An export interval that gives no fewer rows than every sweep says so in
  place of a size.
- Importing a CSV whose fields are padded with a space after each comma, as
  many tuner logs are, keeps a mostly empty number column (an event counter)
  as numbers instead of losing it from the wide export; the spaces around an
  unquoted value are dropped for text too, while a quoted value keeps its
  spaces.
- A CSV with a row whose time cell is empty (a logger's last line of
  padding, or a blank part way down) imports: the row is left out and
  counted. The app's finished line says how many, `havne-cli import csv`
  adds `rows_no_time` to its `imported` line and says so on standard error,
  Python's `Imported` ends with `rows_no_time`, and the recording's
  `events.log` names the first such row's line. The guessed map's notes say
  how many of the rows it read have no time. A file in which no row has a
  time is refused, by the guess too.
- A session in the extended session (`?session=03`) returns each module to
  the default session at the close even when a read is under way: through an
  ELM327 adapter the close waits for the reply's end before `10 01` (and
  sends it again if the adapter answers `STOPPED`), and through J2534 it
  reads the module's answer before disconnecting, so the module isn't left
  repeating it.
- A shift light's cell panel no longer shows the zone and Decimals fields it
  doesn't use; they keep their values if you change the gauge's kind back.
- Settings' side list on the desktop shows the Display value whole (under
  its title, on two lines at most) instead of cutting it off.
- Live fits a 320 px phone: the "Window" caption gives way and a long value
  stays inside its row.
- The Log's frame table, switched away from and back to, returns to the same
  frame rather than the same row number while frames arrive.
- On a phone the recording viewer's About view opens at its start on every
  platform.
- The name of negative response 0x36 is `exceedNumberOfAttempts`, ISO
  14229-1's, in `havne-cli`'s refused, session and clear lines and in the
  app's refused signals.

## [0.7.2] - 2026-11-11

### Added

- The Recordings viewer's Export panel has a Cancel button while an export runs:
  it stops at once and leaves nothing half written.
- A Light look, dark text on white for reading the screen in sun, chosen
  on Settings' Display page. Night still shows over it when it's on, and on
  Android the status and navigation bar icons turn dark to match.
- A signal file can give a signal a gauge: its range and its low and high
  warning levels, in the signal's own unit. `havne-cli` and the Python
  package report it; the app's dials don't read it yet. A file that uses
  it needs Havne 0.7.2 or later. The C API adds `ecuio_signal_file_gauge`
  (an `ecuio_signal_gauge_t`) and `ecuio_plugin_requires_core`.
- The demo connection (`mock://`) reads a battery voltage: about 12.45 V
  with the key on, a dip while the engine cranks, and the alternator's
  14.1-14.6 V once it runs. A Dashboard gauge added for Battery Voltage
  on the demo or on an OBD-II connection reads on the other too. A battery
  gauge added before 0.7.2 reads only on the connection it was added on,
  until its signal is chosen again.
- Dashboard: the gauge's panel (a long press, or a tap in edit mode) has
  Remove; Undo brings the gauge back.
- Dashboard: Undo and Redo in edit mode, at the start of the bar, back to
  the first change since Edit (at most 50 steps). On the desktop Ctrl+Z
  undoes and Ctrl+Shift+Z or Ctrl+Y redoes, in edit mode or out of it. A
  change made from a gauge's panel outside edit mode shows a line for 5
  seconds with Undo, and Edit then Undo takes it back too. A run of steps
  on one control (a stepper held, a switch flipped) is one Undo.
- Dashboard: a gauge whose value has stopped updating says "no new data"
  beside its dimmed value.
- Python: `havne.export_pcapng`, `export_csv`, `export_folder`,
  `estimate_csv` and `health_report` write what `havne-cli export` and
  `health` write, and `Session.health_report` writes a connected car's
  report. Each long call stops on `cancel=` or Ctrl+C with nothing left
  behind. `Plugin.requires_core` gives the core a plugin needs as
  (major, minor, patch).
- A user guide, task by task ([docs/user-guide.md](docs/user-guide.md)),
  and a reference of every address and option, each with its default and
  an example ([docs/addresses.md](docs/addresses.md)).
- Phone: a Log row at the end of Settings' list, showing the newest
  activity line, opens the Log. A connect that fails, on Dash's list or
  in Settings, offers Show log beside its words.

### Changed

- Dashboard: edit mode's remove box draws as a button, and stays inside a
  short cell such as the shift lights.
- Dashboard: the Number gauge has no status dot; a value that stops
  updating dims and says so, as on every other kind.
- Dashboard on the desktop: the gauges sit on one panel with hairlines
  between them, as on the phone, and a short gauge fills the empty space
  under it. The pages are tabs on the panel's upper edge, with a "+" tab in
  edit mode; a long row of tabs scrolls sideways, by the wheel too. Edit
  mode's "Pages" button reads "Page".
- Dashboard: the built-in layouts show Boost, Lambda and Battery in place of
  Throttle and Engine load, and on the desktop leave no empty square at 5 or
  8 columns. Boost reads on the demo (`mock://`) only until a later version;
  a layout you've edited keeps its gauges.
- Dashboard: Paste is in the "+" cell, beside the "+" while a gauge is
  copied, and no longer on the bar. Done is at the bar's end, and on a
  narrow screen Add gauge reads "Add".
- Drive view: the gauges fill the screen, and a tap brings the controls up
  from the bottom with the tab bar, leaving the top row and the status line
  in view. Start log, Stop log, Mark and Disconnect are there too, so the
  view no longer shows the top bar.
- Dash's connect list on a phone, and the desktop's Home, which is now the
  same list, show your paired and plugged-in adapters beside the recent
  addresses, so a first connect takes a tap or two. On a phone, Bluetooth's
  permission is asked only when you tap Allow there.
- Home on the desktop shows the session once connected, with Dashboard
  and Disconnect. Its tachometer sweeps once when Home first shows, and
  stops while Home is hidden or the app is in the background.
- A button that can't be pressed yet, such as Connect while it connects,
  draws as a dimmed ordinary button in every look, not as a gray block.
- The recordings viewer opens onto a recording's chart and signals; what
  applies to the whole recording (its info, Replay and Save report, the
  decode choice, the baseline, Compare and the frames check) follows under
  an "About this recording" heading. Maximized, its side view follows the
  Values | Frames switch: Frames gives the frames table the page, Values the
  chart.

### Fixed

- Holding a Dashboard gauge opens its menu even when the finger drifts a
  little while it's held, as a thumb or a finger on a phone in a holder
  does; dragging it to another place and back still changes nothing.
- `havne-cli log` no longer ends a short replay with a values count of 0 (or
  short) in its end line; the recording itself was always whole.
- Quitting during an import or while the log viewer writes a health
  report no longer waits for it to finish: it stops, and nothing half
  made is left. `havne-cli import`, and `havne-cli health` over a recording, stop
  cleanly on Ctrl+C, and Python's
  `import_csv` and `import_candump` take a `cancel` and stop on Ctrl+C.
  The C API adds `ecuio_import_with` and `ecuio_health_export_with`.
- `havne-cli export`, `import` and `health` over a recording end at once
  on a second Ctrl+C, with the interrupted end line and exit 1.
- A Save report or an export on a phone that fails or is stopped, or can't
  start, no longer leaves an empty document where you picked it. A temporary folder an import or a report
  left behind is removed at the next start, as an export's was.
- The C API's `ecuio_export` and `ecuio_export_with` leave `report` zeroed
  but for `failed_class` when they fail or are canceled.
- At night, the red Clear codes buttons on Diagnostics draw their words in
  the page's color, so they stay readable.
- Recordings on a phone: the signal list stops at five rows, so a swipe
  above or below it scrolls the page.
- The Log page on a phone has a back arrow, as Settings' pages have. In
  developer mode its Activity | Frames switch sits under the title, so the
  title row fits a narrow screen.

## [0.7.1] - 2026-11-10

### Added

- Phone: a drive view. Drive on the Dash page shows the gauges to the
  screen's edges, with the system's bars hidden and a one-line status. A
  tap brings the controls back for 2, 4 or 8 s, or until tapped away, as
  set under Settings, Display, where Android also sets which way the view
  holds the screen. It keeps the screen on, and comes back by itself the
  next time a session connects on Dash
  ([ADR-0059](docs/adr/0059-drive-view.md)).
- Recordings viewer: Export. Save the whole recording as a CSV (wide or
  long), pcapng or a folder copy, scrubbed, with the file's size shown
  beside each row interval before anything is written. It uses the
  system's file and folder pickers, so a scrubbed copy can be saved to
  share from a phone
  ([ADR-0056](docs/adr/0056-analysis-log.md)).
- `havne-cli export --format csv --estimate` prints the wide CSV's rows
  and exact bytes for each row interval, without writing a file.
- The analysis log takes a minimum time between sweeps, for a slow
  adapter or a busy ECU (default off): Settings' Advanced page,
  `havne-cli log --min-sweep <ms>` and Python's
  `set_focus(signals, min_sweep_ms=...)`. No real adapter has run it.
- `uds-generic` can read in the extended diagnostic session: add
  `?session=03` to the address, and Havne asks each module to enter it
  before reading, keeps it there while it reads (tester present after
  `?keepalive_ms=` without a request, default 2000), and returns it to
  the default session at the end. A module that refuses is read in the
  default session, and the Log page, `havne-cli`'s new `session` line
  and the Python bindings say which session each module was read in.
  Nothing but reads and the session's own requests (`10 03` to enter,
  `3E 00` to stay, `10 01` to leave) is sent in it: no write, routine or
  security-access request. It has run against the simulated car only,
  not on a real one
  ([ADR-0060](docs/adr/0060-extended-session-reads.md)).
- C ABI, append-only: `ecuio_session_set_focus_with` (a focus with a
  minimum time between sweeps, at most `ECUIO_FOCUS_MIN_SWEEP_MAX_MS`),
  `ECUIO_SESSION_INFO_REQUESTS` (the session asks requests),
  `ecuio_export_with` and `ecuio_export_estimate_with` (an export and
  its sizing that an `ecuio_cancel_t` can stop; `ecuio_export` and
  `ecuio_export_estimate` are the same calls with none), and the
  session fields of `ecuio_channel_support_t` with
  `ECUIO_SUPPORT_EXTENDED` and `ECUIO_SESSION_STATE_*` (ADR-0060). A
  CMake consumer that uses them asks for `find_package(ecuio 0.7.1)`
  ([ADR-0048](docs/adr/0048-semantic-versioning.md)).
- The Dashboard has a **Night** switch in its header (on a phone, its
  tool row): one tap turns night on or off. Under a schedule (default
  19:00 to 07:00, set under Display) a tap holds the opposite until the
  schedule's next boundary, and a second tap hands back to the schedule.
  The switch says when the shown state next changes ("On until 07:00")
  ([ADR-0058](docs/adr/0058-night-mode.md)).
- Press and hold a gauge on the Dashboard, in or out of edit mode: let go
  to open its menu (signal, size, Copy, Paste after), or move to drag it
  to a new place. Near the top or bottom edge the page scrolls with you
  ([ADR-0057](docs/adr/0057-dashboards.md)).
- Dashboard gauges can be copied and pasted, on the page or onto another
  page, for as long as the app runs.
- A blank cell in Add holds a spot open, for instance beside a floating
  overlay app. It draws nothing outside edit mode.
- Phone: with no session, Dash lists the last five addresses that
  connected, replays and the demo left out, ready to connect, with Other
  address... for any other.

### Changed

- Night is its own control: **Night** (Off, On or Scheduled) and a
  **Night style** (Amber or Red), under Settings, Display, in place of the
  Low glare and Night themes. A stored v0.7.0 theme carries over (Low
  glare becomes Night on in amber, Night becomes Night on in red). In both
  styles no chart trace and no gauge readout is brighter than the text.
- The look is neutral graphite with a light accent, squarer corners (4 and
  6), flat gauge cards and Barlow type (Barlow Semi Condensed with
  fixed-width digits for readings). Captions are sentence case, and the
  link status and the Night switch are a dot and a word.
- Dashboard gauges are flatter: a dial has no bezel and draws larger in
  its cell, needles and bars are one flat color, and a trace is a line
  with no fill under it.
- Buttons have four ranks: one primary action per page or bar, secondary,
  quiet, and a selected state for a choice that is on. Text fields and
  check boxes share one look and are a touch's size on a phone. Live's,
  Diagnostics' and Home's Connect are secondary; the header's gives way
  to the Dashboard's connect list, whose Connect is primary only with a
  row to connect; and Export shows as selected while its panel is open.
- One vocabulary: "address", "Disconnect" and "No session" everywhere.
  Live's empty line reads "Connect a session to read live values", and
  Home's hint names every way in.
- Small text is one size (12), and on a phone the filter field, Live's
  status line and the viewer's hints say less, so they are no longer cut
  off. The header has a hairline rule, its logging readout fits one line
  with its size, and the tab labels stay inside their tabs at 320 px.
- Live's values take the value face with fixed-width digits, as the
  gauges do, and the activity log wraps at words. The chart's axis labels
  stay in the mono face.
- Color: blue only where it means cold. In Night Red, success is a quiet
  warm tint and danger alone is full red; lit shift lights keep their
  stage's color.
- Phone: the tab bar has five labeled tabs: Dash, Live, Codes, Recs and
  Settings. Tap the status in the top bar for the Log. The phone opens on
  Dash. The status shows the link state and the address; a long address
  shortens from its end.
- Phone: the Dashboard is laid out on 6 columns upright and 12 on its
  side, and its built-in page opens with the RPM dial beside three
  readouts. A layout you have already edited keeps its shape and is only
  rewritten by your next edit to it
  ([ADR-0057](docs/adr/0057-dashboards.md)).
- Phone: the Dashboard's tools share one row (Drive, Reset peaks, Edit
  and the Night switch), and its gauges are one flat panel with thin lines
  between the cells, in place of a card per gauge. The title and the link
  line are gone from the page: the tab bar names it and the top bar shows
  the link. The desktop keeps its cards.
- Phone: a gauge shorter than its neighbor fills the empty space under it
  on the Dashboard, so the panel has no empty strips. A blank cell stays
  open, and edit mode shows the true sizes.
- Dashboard: Reset peaks moves to the end of edit mode's Pages row where
  the tool row is narrow (a small window, a zoomed phone, or no session);
  Drive reads "Connect first" with no session; the status reads "Live"
  alone where the address wouldn't fit; the cell panel says Columns,
  Rows and Peak hold; a cell the ECU doesn't send reads "not sent by this
  ECU"; a stored blue accent draws as the value's color.
- A tall Digits gauge puts its unit under larger, centered digits, and
  takes its digit count from its range unless one is set.
- Phone: the screen stays on while connected, on external power or with
  Dash showing.
- Phone: the Recordings page, the Frames filter and the Frames table's
  header, and every button, box and field on them, are at least 48 dp
  high, and the Save report, Export and views row wraps instead of running
  past a narrow screen.
- Recordings: Replay connects in one tap and lands on Live, or on
  Settings with the reason when core refuses it. It reads "Disconnect to
  replay" while connected and "Stop the relay to replay" while the relay
  runs, and is a plain, disabled Replay while a session starts or ends.
  A plotted signal with no values is said in
  the chart, unless a compared recording draws it. The cursor hint says
  "Click the chart for values" on the desktop and wraps on a phone; the
  Frames view's switch reads List and By ID; the Export panel names
  Signals and says what the scrub leaves out; a row's details are at
  the caption size, with "replays as" only where it differs.
- Settings: the title row stays while a page scrolls, with a back arrow
  at its left on a phone; the Vehicle page's rows and the Night row share
  a row on a phone; the list's values give way in a narrow row; the
  signal form names its choices and Save is its primary.
- Diagnostics' header actions take two rows on a phone, Save report
  across the second.
- Signals: with no vehicle picked, the page says that signal files and the
  OBDb import need one.

### Fixed

- Android: Back, the key or a back swipe under gesture navigation, reaches
  the app: it closes a Settings page however it was reached, closes an
  open recording to the list, closes a Dashboard gauge's panel and then
  edit mode, and returns from the Log, or from Connection opened through
  Other address... or by a refused Replay, to where it came from.
- Android: with an accessibility service on, such as a screen reader or a
  password manager, Havne could stop answering for minutes after you left
  the Dashboard and came back during a session. The gauges and the Log's
  frame table no longer add and remove screen-reader items as values
  arrive, and each gauge reads as one line: its name, value and unit.
- Quitting the app during a long export, or Android closing it, no
  longer waits for the export to finish: it stops, and nothing half
  written is left. `havne-cli export` stops cleanly on Ctrl+C.
- An export the app was closed in the middle of leaves no temporary copy
  behind: the app removes it at its next start, once it is a day old.
- The Dashboard says Log ended when your own Disconnect ends a log, with
  no reason; it gives one only for an end you didn't ask for.
- Settings no longer brings back a replay or the demo (`mock://`) as the
  address at the next start, and Dash's recent addresses leave both out
  (Recordings is a replay's way back); one an earlier version stored is
  dropped.
- Imperial units show bar as psi (tire pressures from imported OBDb signal
  sets).
- With no session, a gauge's signal list follows the profile chosen in
  Settings, even with no adapter typed in.
- A gauge's status, such as "waiting for data", stays inside its card on a
  narrow card.
- Remove no longer covers a gauge's title in edit mode.
- A Shift lights gauge's Lights box shows the number of lights it draws
  (11 on a narrow page, where it showed 15), and a Digits gauge's Digits
  box does the same when its menu is opened outside edit mode.
- A Number's trace keeps drawing when its signal gives a value that
  isn't a number.
- A SocketCAN session that asks requests, or one halted after its first
  request failed, no longer keeps a CPU core busy between reads.
- Python: `havne.Plugin` loads a packed plugin file; it raised
  `ArgumentError`.

## [0.7.0] - 2026-11-08

### Added

- The Dashboard can be built by hand: Edit (or, on a phone, a long press
  on a gauge) adds dials, rings, bars, cells, digits, numbers, sparklines
  and shift lights for any of the profile's numeric signals, with or
  without a connected vehicle, and sets each gauge's label, range,
  warning zones, decimals, size and place. Pages can be added, renamed,
  moved and removed, and Reset brings back the built-in layout. Each
  change is saved as it is made, separately for the phone and the
  desktop, and the layout is the same for every vehicle
  ([ADR-0057](docs/adr/0057-dashboards.md)).
- Three more Dashboard gauges: Cells (a tachometer-style bar of cells
  along a rising curve), Digits (a seven-segment readout) and Sparkline
  (10 to 120 seconds, with its low and high). A bar can stand up and
  leave its ticks out, and any gauge with a scale can mark its held peak.
- Low glare and Night themes: amber and red on near black, for a cabin
  after dark. Choose one under Settings, Display; it is kept between
  runs. The gauges, the charts' traces, Home's logo and the Windows title
  bar (and Android's window background) follow it.
- Start log in the header records the signals ticked on Live from the
  press on, asking the ECU for those alone, and shows the log's time and
  size while it runs. Stop log opens it on Recordings, and a disconnect
  ends it where you are. It is refused while Record sessions records.
  The Dashboard's header says when a log wasn't started or ended without
  Stop log, and why, until Dismiss or the next log
  ([ADR-0056](docs/adr/0056-analysis-log.md)).
- `havne-cli log <uri> <folder> [--signal <name>]...` is the same log
  from the command line: the session asks only the signals named,
  records to a folder of its own, writes a `log` line every 10 s with
  the recording's size, and ends at Ctrl+C or `--seconds`. `export` then
  takes the picked columns by itself.
- `havne-cli export` takes `--rows sweep|<ms>` (a grid instead of a row
  a sweep), `--units metric|imperial` and `--signal <name>` (the columns,
  repeated, in order), beside `--layout`.
- The recording viewer shows a recording's frames: a Values | Frames
  switch beside Save report opens the Log page's table, filter and By ID
  list over the part in view (the first 10,000 frames when more lie in
  it), and a tap on a row puts the chart's cursor there.
- `havne-cli frames <recording> [--from S] [--to S]` and Python's
  `havne.read_frames` read a recording's frames between two times
  (`ecuio_recording_read_frames`).
- The Recordings page imports a CSV or candump log as a recording, on
  every platform (Android's document picker too): Import guesses the
  file's kind from its first line and asks for a candump log's bus when
  it holds several.
- Importing a CSV in the app needs no column map file: the Import panel
  reads the file's header and shows what it guessed (the time column and
  its unit, then each column with its name, unit and kind and the first
  rows of its cells). Each column can be left out or put back, renamed,
  given another unit or kind, and a time of plain numbers takes its unit
  from a choice of s, ms and us. **Save as map** keeps the edited map
  under the settings folder's `maps/`, and a **Saved maps** list offers
  it for the next file; **Column map...** still picks a file and skips
  the guess.
- A CSV with no column map is read by its header from the command line
  too: `havne-cli import csv <file> <folder>` guesses the time column and
  its unit, the delimiter, a preamble, decimal commas, each signal's
  name, unit and kind, and the placeholders that mean no value, then
  imports with that map, writing the guess and its notes first.
  `--time-unit s|ms|us` gives a time of plain numbers its unit when the
  header names none, and `--print-map` prints the guessed map alone, to
  edit and pass with `--map`. Python's `havne.guess_csv_map(path)`
  returns the same guess, and `havne.import_csv(path, folder)` imports
  with it.
- The Log page filters by an ID mask (candump's `ID:mask`, beside IDs
  and ranges), a length (byte counts and ranges) and a time (a range of
  the table's seconds, either end open), and By ID draws the bytes that
  changed from an ID's frame before in the warning color.
- The health report names the vehicle's baseline recording: its start,
  length, profile and backend, and whether the report's own recording is
  it, never its folder (whose name holds the vehicle's label). The app's
  Save report on Diagnostics and in the log viewer names the picked
  vehicle's; `havne-cli health` takes `--baseline <recording>`. A
  baseline that's gone or can't be read is said so, and the report is
  still written ([ADR-0054](docs/adr/0054-exports-and-imports.md)'s
  appendix "the health report as built").
- A running session's requests can be narrowed to picked signals
  (`ecuio_session_set_focus`; Python `Session.set_focus`): the picked
  requests run in the fast class and the rest wait, until a count of 0
  asks the whole set again. A focus that would leave a requesting
  session nothing to ask is refused
  ([ADR-0056](docs/adr/0056-analysis-log.md) section 2).
- A recorder attaches to a session that is already running
  (`ecuio_session_record` after start; Python `Session.record` after
  `start()`): the recording holds the frames from then on, its header
  says what the link's state and the focus were at the attach, and once
  it closes another can attach. One recorder at a time
  ([ADR-0056](docs/adr/0056-analysis-log.md) section 3).
- `ecuio_export_estimate` gives the rows and exact size a wide CSV export
  would write, for up to 64 row intervals in one pass, before anything
  is written. A count above 64 is `ECUIO_ERR_INVALID_ARGUMENT`.
- The C ABI names a signal file's key for one of its signals
  (`ecuio_signal_file_key`) and the span a signal's field decodes to
  (`ecuio_def_range`), which the Dashboard's gauges start from.

### Changed

- **Breaking for scripts that read the CSV export, and for C callers of
  `ecuio_export`:** the CSV export's default is the wide layout
  ([ADR-0056](docs/adr/0056-analysis-log.md) section 5): `Time (ms)` then
  a column a signal, a row each sweep (or on a grid, `--rows <ms>`), each
  cell in the signal's decimal places and units, the columns the
  recording's focus or the ones named (`--signal`), CRLF and no comment
  line. The long form as before, a row a value under a comment line, is
  `havne-cli export --layout long` (C: `layout = ECUIO_CSV_LONG`; an
  `ecuio_export_options_t` with its reserved words zeroed, which v0.6.0
  callers pass, writes wide). A `--signal` name the recording has no
  values for is an empty column, said on stderr and counted in the
  `exported` line's `missing`. A wide export of more than 16,384 columns,
  picked ones too, is refused.
- Python's `Recording(folder, profile=..., signals=...)` raises
  `ValueError` when given both, since a recording decodes through one
  set. Before, `signals` won without a word.
- A recording's `latency.csv` writes each row's `t_s` on the recording's
  clock, as `host_us` in its other files, so reply timing plots against
  the frames of a recording begun mid-session. A recording made before
  this holds the session's time there.
- Settings is a list of pages (Connection, Vehicle, Signals, Recording,
  Display, Advanced) instead of folding sections. Add a signal is a page
  of its own, and the buttons on a phone are a finger's size.
- A gauge past its danger value shows a mark beside its reading, and the
  danger zones are drawn heavier (in every theme), so danger doesn't rest
  on color alone.
- The shift lights flash at 3 Hz at most, down from about 7 Hz.
- The Connection page's presets start collapsed, `j2534://` shows on
  Windows only, and the WiFi labels carry the address in smaller text.
- The mock's MAF shows two decimals.

### Fixed

- A session kept connected while one request's answers paused for 36
  minutes or more and then resumed (the key turned off with the app,
  `havne-cli stream` or `havne-cli health` connected over J2534, ELM327
  or SocketCAN, and on again later) hung the session's worker for good.
  Since v0.3.5, which brought reply timing
  ([ADR-0042](docs/adr/0042-reply-timing.md)).
- `havne-cli stream --record` crashed when its output went away (the
  reader of its pipe gone, a full disk under stdout) instead of ending
  quietly. It ends quietly with the recording closed whole, its end
  line's why `output-failed`. Since v0.4.0, which brought `--record`.
- A `--seconds` above 366 days is a usage error for `stream`, `play` and
  `sim`, instead of wrapping and ending at once.
- A phone's tab bar: each tab is at least 48 dp at any zoom, with a gap
  above the window's edge so a low tap doesn't land on Back or Home, and
  a phone keeps its tab bar in both orientations. The header and tab bar
  no longer count the system's bars twice.
- On Android, a tap on Refresh or Scan asks for Nearby devices again
  after a refusal, a refusal Android answers at once names the way to
  the permission with an Open settings button, and the page reads the
  permission again when the app returns.
- The Linux AppImage and the Android APK carry Qt's notice and the
  LGPL-3.0 and GPL-3.0 texts, as the Windows zip does, with Havne's
  license and those of the other libraries they bundle:
  `usr/share/doc/havne/` in the AppImage, `assets/havne/` in the APK.
- The Windows zip, the AppImage and the APK carry the credits and license
  texts for the third-party code inside Qt
  (`licenses/Qt-third-party.txt`), rather than a link to them. The
  Windows zip carries the license texts for its software OpenGL renderer.
- The Windows download no longer includes Microsoft's shader compiler
  DLLs (`D3Dcompiler_47.dll`, `dxcompiler.dll`, `dxil.dll`). Havne runs
  the same without them, and the download is smaller.
- The Linux AppImage starts with a pinned AppImage runtime (type2-runtime
  20251108), checked against its SHA-256, instead of the newest build
  downloaded at packing time. Its notice names the runtime and what it
  contains (libfuse, squashfuse, musl, mimalloc, zstd, zlib), with their
  license texts, and each release attaches the sources of libfuse and the
  runtime.
- The Android APK no longer carries Qt's QML debugger plugins (about
  1.3 MB). They were never usable: the release app is built without QML
  debugging.

## [0.6.0] - 2026-11-07

### Added

- `havne-cli sim <uri> --elm327 tcp:<port>` serves the simulated car as
  an ELM327 adapter on a TCP port, on Windows, macOS and Linux: Havne's
  own `elm327://127.0.0.1:<port>`, python-OBD and ELM327 apps that take
  a WiFi adapter's address read it with no car. It listens on 127.0.0.1
  unless you name another address, takes one host at a time, and
  answers from the same simulated ECU as `sim --on`: the mock's drive
  cycle or canned values, a recording, a second module, a signal file's
  or a plugin's DIDs, and the faults
  ([ADR-0055](docs/adr/0055-elm327-emulator.md)).
- Core's simulated ECU answers with no bus: `ecuio_sim_create_unbound`
  and `ecuio_sim_ask` (`ecuio/sim.h`) take one request and return each
  ECU's reply, its fault as the time it starts and a flag, on the
  caller's clock.
- `havne-cli clear <uri> --yes` clears each ECU's trouble codes, freeze
  frame and readiness from a script, through the same gate as the app:
  each ECU's report is written first as `diagnostics` lines, then each
  ECU is cleared at that report by its own ID, only with the engine
  stopped unless `--engine-running` gives your word (and only standing
  still unless `--moving` does too), then read again. A `clear` line
  says what each ECU did; the exit is 0 only when every ECU cleared
  ([ADR-0038](docs/adr/0038-clearing-trouble-codes.md)'s appendix of
  2026-11-06).
- The viewer and `havne-cli view --frames` can read a recording's
  values from its frames through a profile: a raw recording (a
  SocketCAN listener's among them) has values to plot, and a signal
  file written today decodes an older recording. The viewer offers it
  beside the values as recorded, and opens a folder that holds frames
  alone through its frames
  ([ADR-0049](docs/adr/0049-recordings-in-core.md)'s appendix of
  2026-11-06).
- JSON Schemas for signal files, plugin manifests and plugin value
  fixtures in `schema/`: an editor mapped to them completes and checks
  a file as you write it, and another repository can lint its files in
  CI. A file can't name its schema with `"$schema"`, which the loader
  refuses, so map it in the editor's settings by file name or folder.
- `havne-cli export <recording> <out> --format pcapng` writes a
  recording's frames for Wireshark, scrubbed: identification replies
  (Service 09, the F180-F1FF DIDs) on any CAN ID, in normal or extended
  addressing and CAN FD's forms, and text signals' messages are left
  out and counted, then every message (ISO-TP segments on any ID joined)
  and the file itself are searched for the car's identity values and
  anything shaped like a VIN (one run together with other letters or
  digits found by its check digit), and a match writes nothing. A message an adapter delivered whole goes out
  as the frames its ECU sent, each marked as made up, so Wireshark's
  ISO-TP dissector reassembles it. `--from`/`--to` take a stretch;
  `--raw` writes it as recorded, and the file says so
  ([ADR-0054](docs/adr/0054-exports-and-imports.md)'s appendix of
  2026-11-06).
- `havne-cli import candump <log> <folder> [--interface <name>]` reads
  a `candump -L` log into a recording's folder: `view --frames`, `info`
  and `replay://` read it like any other. One bus to a recording: a log
  of several takes the one you name.
- `havne-cli import csv <file> <folder> --map <map.json>` reads another
  logger's CSV of timed signals into a recording's folder that `view`
  reads like any other, by a column map: the time column (seconds,
  milliseconds, microseconds, ISO 8601 times or times of day with a
  date) and each column's signal name, unit and kind, with the
  logger's preamble, `;` and decimal commas, quoted cells and a
  logger's texts for no reading (`---`) taken. A column the map leaves
  out is ignored and named; a typo in the map is refused by its name
  ([ADR-0054](docs/adr/0054-exports-and-imports.md)'s appendix "the
  CSV import as built").
- The Recordings page lists a folder of values alone (a CSV import
  moved into the recordings folder) and opens it in the viewer, which
  says the recording has no frames to replay and hides Replay and the
  decode choice.
- A CAN FD frame's error state indicator (ESI) is kept: SocketCAN
  sessions flag it, recordings and replays carry it, and `havne-cli
  play` puts it back on the bus.
- Settings imports an OBDb signal set for a vehicle (Import an OBDb
  set, in the Vehicle section, on every platform, Android's document
  picker too): the model year comes from a VIN (the one you look up, or
  the connected car's) or is typed, and the report shows what
  converted, each field that differs and each signal left out before
  Keep saves the file as the vehicle's. Importing the set again, for
  another year say, replaces the vehicle's earlier import, and says so
  first.
- The Log page's frame table (developer mode) filters its frames by ID
  or range (`7E8, 7E0-7EF`), data bytes anywhere or from the start
  (`^62 F1 ??`), direction and flag, and says how many of how many it
  shows. By ID lists one row per ID with its frame count, rate and
  newest payload; a tap shows that ID's frames. A Flags column names
  each frame's flags, and the Time header turns the order.
- Export CSV writes the frames the Log page holds, those the filter
  shows, oldest first, with identification replies and text signals'
  messages left out and a check that fails the export rather than write
  a VIN or another identity value. Copy still copies the selected rows
  as they are ([ADR-0054](docs/adr/0054-exports-and-imports.md)'s
  appendix "frames in memory").
- Core builds as a shared library beside its static one
  (`libecuio.so`, `libecuio.dylib`, `ecuio.dll`), for a program that
  loads core by path: it exports the C API's functions and nothing
  else, which a check holds it to on every desktop platform, and
  `ecuio_version` gives core's version as three numbers
  ([ADR-0053](docs/adr/0053-python-bindings.md)). It isn't in the
  downloads yet.
- Core's pull queue (`ecuio/queue.h`): a program that can't take a
  callback on core's worker thread (Python's ctypes, Rust, Go, C#)
  reads a session's frames or decoded values in batches from a thread
  of its own, waiting up to a timeout, the oldest dropped and counted
  when it falls behind ([ADR-0053](docs/adr/0053-python-bindings.md)).
- `havne-cli export <recording> <out> --format csv` writes a
  recording's values, one row per sample (`time_s,signal,unit,value`),
  after a comment line of counts, for a spreadsheet, pandas
  (`skiprows=1`) or R. Scrubbed unless `--raw`: text signals and
  signals read from identification replies are left out, and the file
  is checked for the car's identity before it's written. A signal name,
  unit or raw text value that a spreadsheet would run as a formula
  fails the export instead of being changed
  ([ADR-0054](docs/adr/0054-exports-and-imports.md)'s appendix "the
  CSV export as built").
- `havne-cli export <recording> <out> --format folder` writes a copy
  of a recording to send, one Havne opens, views, checks and replays as
  the original. Scrubbed unless `--raw`: identification replies and
  text signals are left out of its frames and values, the session's
  address and the vehicle's label out of its log, the app's activity
  notes left out, and every file is checked for the car's identity
  before the copy is put in place. Markers keep their labels as typed.
  Name the copy by its time (`20261106-142233`): the original's folder
  name can hold the vehicle's label
  ([ADR-0054](docs/adr/0054-exports-and-imports.md)'s appendix "the
  folder export as built").
- The `havne` Python package (`python/havne/`): sessions on every
  transport with their frames and decoded values read as iterators,
  recordings, the simulated ECU, a script's own signals as a signal file
  and a plugin's variants, over core's shared library through ctypes,
  with no compiler at install time
  ([ADR-0053](docs/adr/0053-python-bindings.md)). It runs from the source
  tree against a built shared core (`HAVNE_LIBRARY`), or installs from
  a release's wheel (below).
- Core's pull queue tells a replay's end: once a replay that doesn't loop
  has played its last frame, a read returns `ECUIO_ERR_STREAM_ENDED`, so
  a loop over a replay's values finishes.
- A vehicle's baseline recording: on the Recordings page, "Use as
  <vehicle>'s baseline" keeps an open recording as the baseline of the
  vehicle picked in Settings, a Baseline badge marks its row, and
  "Compare with the baseline" overlays it on another recording, the two
  lined up on their engine starts (RPM reaching 500 after being below
  100). A baseline whose folder was moved or deleted says so, with a way
  to clear it. The compare's alignments gain "Align engine starts", and
  `havne-cli view <run> <baseline> --align-on engine-start` lines up the
  same two recordings
  ([ADR-0049](docs/adr/0049-recordings-in-core.md)'s appendix "a
  vehicle's baseline").
- A Python wheel with each release, for Windows x64, Linux x86_64 and
  64-bit ARM, and macOS on Apple silicon (13 or later):
  `pip install havne-<version>-py3-none-<platform>.whl` installs the
  `havne` package with core's library inside, and on Windows the J2534
  surrogates, so no build, `HAVNE_LIBRARY` or Visual C++
  redistributable is needed. Python 3.11 or later
  ([ADR-0053](docs/adr/0053-python-bindings.md)).
- `python/examples/read_pids.py <uri>` prints the engine speed, vehicle
  speed and coolant temperature from any session: `mock://`, SocketCAN,
  an ELM327 adapter or the ELM327 emulator.
- Three more Python examples in `python/examples/`, each runnable with
  no car: `did_scan.py <uri>` lists which identifiers (DIDs) an ECU
  answers, through core's own read-only scan on any session, printing
  each answer as text or hex; `isotp_fuzz.py --interface vcan0` sends
  malformed ISO-TP exchanges to the simulated ECU on a Linux virtual
  CAN bus, from a seed a failing case replays by, and refuses any
  interface that isn't a virtual bus; `ecu_states.ipynb` predicts fuel
  cut half a second ahead from a recording's engine speed, speed and
  throttle with scikit-learn, against a "nothing changes" baseline, on
  a synthetic recording of the mock's drive cycle that comes with it
  ([ADR-0053](docs/adr/0053-python-bindings.md)).
- Python: `havne.import_csv` and `havne.import_candump` make a
  recording's folder from a CSV or a candump log, each returning the
  import's counts.
- `havne-cli health` writes a car's health as one file, JSON or text to
  share with a shop or a buyer: the vehicle from its VIN (model year,
  make, check digit; never the VIN itself), the emissions inspection's
  verdict, each ECU's readiness, trouble codes with their titles,
  freeze frame and the values since the codes were cleared, the
  identification by name only, then the profile's key values. It reads
  a live session (reads only, parked or driving) or a recording, and
  checks the file for the car's identity before writing it. Live, it
  waits within `--seconds` for each value an ECU lists as supported; from
  a recording, an older one's whole replies give its ECUs too, and a
  since-cleared value no ECU takes is among the key values. In the app,
  Save report on Diagnostics and in the log viewer writes the same file,
  text or JSON ([ADR-0054](docs/adr/0054-exports-and-imports.md)'s
  appendix "the health report as built").
- An export, an import or a health report is written under a name of
  its own beside its file and put in place only when whole: another
  one's unfinished file is never in its way, a failure, running out of
  memory included, leaves nothing behind, and a file or folder made
  under its name meanwhile is never replaced, wherever the file system
  can refuse it. A scrubbed export of a
  recording whose own signal file doesn't load is refused, saying why.

### Fixed

- `havne-cli` exits with a failure when its output can't be written,
  a full disk or a closed pipe found only at the last flush included,
  where it could exit 0.
- `havne-cli signals import obdb` writes its file through a partial of
  its own, so two runs writing the same file can't leave a cut-short
  one in its place.
- A value that isn't a number (NaN or infinity) is written in a
  recording as `nan`, `inf` or `-inf` on every platform, words Havne's
  reader and other tools take; Windows wrote a form neither reads.
- A packed Service 01 reply holding several PIDs decoded as text (a
  signal file's hex values, say) gives each its value: the decoder could
  run out of text slots for them.

## [0.5.1] - 2026-11-06

### Added

- A replay decodes with the signal file its recording holds, so a recording replays as it was recorded after the vehicle's file has changed or been removed, or on another machine: the app's Replay loads the copy under a name of its own when it differs from the file loaded now, and `havne-cli stream replay://` uses it with no `--signals`; a copy that no longer matches its hash isn't used, and the replay says why ([docs/signal-files.md](docs/signal-files.md)).
- A signal its module refuses shows as refused, not blank ([ADR-0051](docs/adr/0051-signal-files.md) section 3): Live's row reads "Refused: requestOutOfRange (7F 22 31)", the negative reply's code by name, and `havne-cli stream --values` writes a `refused` line naming each such signal with its request, the reply and the code's name. A module that leaves PIDs out of its bitmaps (most cars, with a signal file that extends `obd2`) still has its refusals named, and past the eight a module's report lists, Live's status line says how many more it refused ("ECU 0x7E8 refused 3 more requests") and the `refused` line's `more` counts them. A refused signal gives its place among the chart's default signals to the next.
- Settings' Vehicle section saves each of a vehicle's signal files out of the app with **Save a copy** ([docs/signal-files.md](docs/signal-files.md)): the desktop's save dialog or Android's document picker, the file named for its profile, written byte for byte as the app keeps it, so a file made in the form can be shared or given to `havne-cli --signals`.

### Changed

- In the form for a vehicle's own signals, a Request ID left empty keeps the one the module has while another of its signals reads it, and a typed one that differs moves the module's other signals too, the note naming them; before, the last signal saved set the module's request ID without a word.
- Each box in the form for a vehicle's own signals has its name above it (Byte, Bits, Start bit, and the rest), so a box still says what it holds once something is typed; the names were only placeholders before.
- On a phone, a signal its module refused reads "Refused (7F 22 31)" when the full words don't fit beside its name, and the name keeps its room; before, both were cut short.
- When the connected car's VIN picks another saved vehicle than the one picked, the Vehicle section says so ("The connected car's VIN picked Daily driver (Weekend car was picked)") until you pick one yourself; before, only the activity log said it.
- The viewer's **Replay view** is **Replay in Settings**: it fills Settings' field with the part in view for Connect, as the list's Replay does, and it's off while a session runs.
- Picking another vehicle, or New, puts **What to read** back to Default when it named the last vehicle's signal file or plugin, and so does the end of a session in which the car's VIN picked another vehicle; a vehicle the VIN adds keeps no signal file or plugin in its connection. So a connect never reads with another vehicle's signals and keeps them as this one's.
- For programs that use the core library: a channel's support report (`ecuio_channel_support_t`) lists in `dropped_list` the requests a negative reply refused before those its supported-PID bitmaps left out, each in set order; before, all were in set order, so on a module whose bitmaps leave out many PIDs the list filled before it reached a refusal.

### Fixed

- A plugin whose data files hold a number in its shortest 17-digit form, as Python and most tools write one (`1.0212934580499022e-07`), loads; it was refused, its variant "reading back as another set". Every number a signal file, a plugin, an OBDb import or a recording holds reads as the double nearest it, where a 17-digit one could land a unit in its last place off.
- On Windows, `havne-cli` takes a path with a character outside the system's code page, so a replay, a recording, `view`, `info`, a signal file, an OBDb import and a plugin under a folder named with an accent or in Greek work; such a path failed, or a character came through as `?`, which a URI reads as its query.
- The charts draw their traces on the GPU: on the test phone, a tap on the Recordings page's chart, given the page with every signal plotted, holds the app for about 50 ms instead of 150, and a drag moves the chart as it goes (about 36 frames in a 600 ms swipe) where it stood still until the drag ended.
- On Windows, a session that asks waits out the engine's 20 ms floor between two requests to a module on time, instead of at Windows' 15.6 ms timer step: against an adapter whose empty reads return at once, each module was asked about every 31 ms, now about every 21 ms, however many modules. A session through the OBDX Pro VX keeps its pace (about 27 ms), which its own held reads set.
- Importing a newer version of a plugin that couldn't be kept (its copy not written) left neither version loaded; the version loaded now stays loaded and kept until the new one has loaded in its place.

## [0.5.0] - 2026-11-06

### Added

- Linux downloads for 64-bit ARM, such as a Raspberry Pi 3 or later on the 64-bit Raspberry Pi OS 13 or Ubuntu 24.04 and newer: the app as an AppImage, and `havne-cli` and the core as a deb and a tarball, beside the x86_64 ones, with their checksums, build provenance and SBOM entries ([docs/linux.md](docs/linux.md)).
- `havne-cli sim "mock://sim?modules=2"` adds a second module on 0x7E1/0x7E9 with Service 22 DIDs of its own (D100, D101, D102, made up for the simulated car), so one session can ask two ECUs; the fault `pending:<n>` answers every Nth request `7F <service> 78` first and the reply 300 ms later, and the `sim_stats` and `end` lines count it as `pending` (`ecuio_sim_stats_t.pending`).
- The simulated ECU answers the Service 22 DIDs of a registered profile (`mock://sim?profile=<name>`): each signal is a field of its DID's reply, written from the value `ecuio_sim_set_value` gives it by inverting its scale and offset, on the engine ECU or on a module of the profile's own channels, so a set of DIDs is checked against a session with no car.
- Core decodes enumerations and computes signals from others ([ADR-0051](docs/adr/0051-signal-files.md)), the groundwork for signal files: an enum's value is its raw number with its label (`ECUIO_VALUE_ENUM`, `ecuio_enum_label`), which `havne-cli`'s values lines carry as `value` and `label`, and Live and the Recordings viewer show in place of the number; a computed signal (`ECUIO_DEF_FLAG_COMPUTED`) is a bounded program over up to four other signals, each no older than its own age bound or `ECUIO_VALUE_STALE_US` (3 s), and a division by zero gives no value.
- Core reads signal files, a user's own signals as JSON ([docs/signal-files.md](docs/signal-files.md), [ADR-0051](docs/adr/0051-signal-files.md)): Service 01 PIDs and Service 22 DIDs on up to four modules, as numbers, text, enumerations and signals computed from others, from the file's bytes (`ecuio_signal_file_load`), registered as a profile `user.<name>`. Everything a file gets wrong is refused when it's loaded, its line and column named: an unknown key, two widths of ID, a module with no request ID where the standard gives none, more requests than a session asks.
- Settings' Vehicle section imports your own signal files ([docs/signal-files.md](docs/signal-files.md)): **Import a signal file** adds one to the picked vehicle, keeping a copy named by its SHA-256, and each file is then a profile of its own under **What to read** (`?profile=user.<name>`). A file the loader refuses shows its line, column and why, never its path; one whose profile another file makes already is refused; **Duplicate** copies a vehicle's files, and **Remove**, **Forget** and **Forget all** delete the copies no vehicle keeps.
- On an adapter, a signal file that extends `obd2` takes obd2's place under **What to read**: its button reads **obd2 + <name>**, and importing one while the field reads Default chooses it, the note under the files saying so ([docs/signal-files.md](docs/signal-files.md)).
- `havne-cli signals check <file>` says what a signal file holds, in the file's own terms, and each unit that never converts, or why the file is refused, with the loader's line and column; `havne-cli stream <uri> --signals <file>` and `sim <uri> --signals <file>` load one and read through its profile, added to a URI that names none. The `signals` line carries each enumeration's labels and marks each computed signal.
- Settings' Vehicle section writes a vehicle's own signals ([docs/signal-files.md](docs/signal-files.md)): a form for one signal at a time (the module, the PID or DID, the field, the scaling, an enumeration's values, the group) that **Save** adds to the vehicle's own file and profile (`user.<vehicle>-own`), **Edit** and **Remove** for each one saved, and **Read once**, which asks the adapter for that signal once while no session is connected and shows the reply's bytes in hex beside the value it decodes to, or the ECU's refusal by name. Core's loader checks the signal as it checks a file, in the same words.
- Core reads plugins' data tier ([ADR-0052](docs/adr/0052-plugin-framework.md)): a package of signal files with one manifest naming the plugin, the cars it's for and its ECUs, as a folder or packed into one file (`ecuio_plugin_load`). Each variant, an ordered list of the package's files merged by signal key, registers as the profile `plugin.<id>.<variant>`; a car's VIN proposes the variants its manufacturer and model year fall in, and the user picks. A package is refused whole, the file, line and column named. The repository's example plugin, `plugins/example-sim/`, is for the simulated car. `ecuio_signal_file_extends` says which set a signal file extends. A variant is one signal file too (`ecuio_plugin_variant_file`): its files' signals merged and written as one, which a recording copies as `signals.json` with a `plugin` line naming the plugin, its version and the variant.
- `havne-cli plugins list`, `plugins check` and `plugins match <pkg> --vin <VIN>` say what a plugin holds, check it as a session would read it, and list the variants a VIN proposes; `stream --plugin` and `sim --plugin` read the variant the URI's `profile=` names, and `stream --plugin --record` keeps that variant's file in the recording. On Linux, `plugins check --on <vcan>` runs a plugin's value fixtures through the simulated ECU and decodes each back, within half its field's step, and CI checks every plugin in the repository that way; core reads a plugin's fixture files for it (`ecuio_plugin_values`) ([ADR-0052](docs/adr/0052-plugin-framework.md)).
- `havne-cli signals import obdb <file> --out <file>` converts an OBDb signal set on disk to a signal file ([docs/signal-files.md](docs/signal-files.md), `ecuio_obdb_import`): Service 01 and 22 on 11-bit IDs, numbers, enumerations and ratios, the commands a model year takes with `--year`, each field that differs from OBDb's reading and each signal left out reported with why, the file's `source` naming OBDb's contributors and CC BY-SA 4.0. Havne fetches nothing and ships no OBDb data.
- A recording of a session a signal file decodes holds a copy of the file (`signals.json`) with its SHA-256 on `events.log`'s header, from the app (the vehicle's file) and `havne-cli stream --record --signals`; a replay with that copy decodes the same values, `ecuio_recording_get_signals` says whether the copy is still the bytes named, and `havne-cli view` and `info` show it on the `opened` line as `signal_file`.
- The simulated car (`mock://`) reads its intake manifold and barometric pressure, and Live shows its boost, computed in core as MAP minus baro (a vacuum, never above zero, on its naturally aspirated engine). Its frames are 16 bytes of CAN FD.
- Settings' Vehicle section imports plugins ([plugins/README.md](plugins/README.md), [ADR-0052](docs/adr/0052-plugin-framework.md)): **Import a plugin** takes a packed plugin (`<id>.havne-plugin.json`) and keeps a copy, every variant becomes a profile (`?profile=plugin.<id>.<variant>`), and with a vehicle picked, the variants a plugin proposes for the car's VIN (the connected car's, or one typed in the VIN lookup) are buttons, to pick once no session is connected: the one picked is kept with the vehicle and offered under **What to read**, and pressed again it's undone. A plugin's **Remove** takes its variants off every vehicle. An import of an id already there replaces it; neither that nor **Remove** goes ahead while a session decodes with it.
- Recordings are format 3: an enum signal's raw number goes in `signals.csv` and its labels in `events.log`'s header, which the reader gives back (`ecuio_recording_get_labels`, `ecuio_recording_enum_label`) and `havne-cli view` and `info` show on the signal's line as `"labels"`; recordings in formats 1 and 2 still open as before.

### Changed

- **C ABI break:** the signal set's layout is 4 (`ECUIO_SIGNAL_SET_LAYOUT`): the set gains its enum and computed tables, and a def's reserved room gives `table_first` and `table_count`; a set built against an earlier layout is refused until it's rebuilt. A set may derive up to 256 requests (`ECUIO_PROFILE_MAX_REQUESTS`, 128 before), and `uds-generic` polls up to 256 DIDs.

## [0.4.1] - 2026-11-05

### Added

- In developer mode, a corner badge counts the frames the window draws each second.
- A pinch on Live's chart, or the mouse wheel over it, steps its window: fingers spreading show less time, closing show more.
- Live's chart and the Recordings viewer's take the page at a press of **Chart**, a double-click or `F`, and give it back the same way; on a phone on its side they start that way. The viewer then shows the values at the cursor once you tap one, beside its chart, or below it when the page is taller than wide (a phone upright); until then the chart has the page, and a button folds those values away and opens them again, kept between runs. A handle below Live's list, and one below the viewer's chart, sets how much of the page each takes, kept between runs.
- The Log page's frame table copies the rows you pick: a tap selects a row (a shift-click a run of them), and **Copy** or `Ctrl+C` (`Cmd+C` on a Mac) puts them on the clipboard as tab-separated lines with a header, ready for notes or a spreadsheet. The selection stays on its frames while new ones arrive.
- With `ECUIO_SUR_LOG_FRAMES=1`, the J2534 session log gives each driver read that brought messages its own line: the timeout asked, the messages asked for and returned, the status, and how long the driver held it ([docs/j2534.md](docs/j2534.md)).

### Changed

- On a phone, upright or on its side, and in a window as small, pages are denser: smaller margins, spacing, buttons, toolbar and sidebar, and shorter rows on Live, so more of each page fits at 100 %.
- On a phone upright, the Dashboard's tachometer and speedometer sit side by side, so the whole Dashboard fits the screen; they stack only on a narrower page.
- Paused, the Log page's frame table says where new frames still go: the recording keeps every one when Record is on; otherwise the table leaves them out. Live and the Dashboard carry on either way.
- An ELM327 session that only listens (`?profile=raw`) needs no flow control, so it turns the adapter's off (`AT CFC0`). Through an OBDLink MX+ it still hears only replies that fit in one frame: the adapter's monitor misses the rest of a longer one.

### Fixed

- Live's chart no longer shimmers as it scrolls, nor the Recordings viewer's as you pan it: a noisy trace's peaks stay where they are instead of shifting at every update.
- On a phone upright, Live's **120 s** button no longer wraps onto two lines.
- Through a J2534 adapter, replies reach the session as they arrive: a reply that took longer than 10 ms no longer comes about 50 ms late on the OBDX Pro VX, and the others no longer wait out the rest of a 10 ms read, so requests go out sooner.
- Through a J2534 adapter, a read that fails right after frames were lost reports the failure at once, not one read later, and messages a driver returns beyond those asked for count as lost, so the next frame carries the overflow flag.
- The Recordings viewer's chart zooms a notch's worth per notch of a high-resolution mouse wheel or a touchpad, which send a notch in parts, instead of a notch per part, and a sideways scroll no longer zooms it out.
- On a phone, a double-tap on Live's or the viewer's chart no longer misses when the two taps land a little apart, nor when the viewer's chart has the page and takes a moment to draw.
- A tap on the Recordings viewer's chart places the cursor on the nearest sample of the first signal plotted, and a dot on each trace marks the sample its value comes from, so the value read always matches the line. Between two samples it used to read the earlier sample's value where the line had moved on.

## [0.4.0] - 2026-11-04

### Added

- The Recordings page: the recordings sessions saved, newest first, each opening in a viewer. It shows the recording's signals and a chart of the part in view: drag it sideways, zoom with the wheel or a pinch, and tap for the values at that moment; on a phone the page scrolls, upright or on its side. Its markers and what a check of its frames found are on the chart's time axis, and each finding listed shows its place. Replay still puts a recording's `replay://` URI in Settings' field.
- A stretch of a recording replayed: `replay://<recording>?from=<s>&to=<s>` plays the part between those seconds, read off the viewer, `havne-cli view` or `havne-cli info`, as a session of its own, and `havne-cli sim` answers from that part alone. The viewer's **Replay view** puts the part in view in Settings' field.
- `havne-cli sim --desk-bus` answers on a real CAN controller too, on a desk bus with no car, so a tester reads the simulated ECU over real wire; the controller must be up, not listen-only and error-active, with or without one-shot mode. `ecuio_sim_create_with` and `ECUIO_SIM_ALLOW_DESK_BUS` in `ecuio/sim.h`. On any bus the simulated ECU goes silent for good once another node sends on its reply ID, 0x7E8 (`ECUIO_SIM_YIELDED`), and `havne-cli sim` ends with `yielded`.
- `havne-cli devices` and Settings show each CAN interface's controller state, the modes it's in and, from Linux 6.0, the modes its driver offers, in `ip link`'s words; `ecuio_can_interface_t` carries them, named by `ecuio_can_state_name` and `ecuio_can_mode_name`. Settings' CAN rows say which mode a session needs, listen-only to listen and one-shot to send requests, and never suggest one the driver doesn't offer.
- Two recordings overlaid on the Recordings page: another recording's signals drawn dashed beside the first's, on the same scales, lined up on their starts, their wall-clock starts, a marker, or a signal rising or falling through a level typed in the units on screen.
- Finding a signal among many: Live's list and the Recordings page's signals filter by words in the name or unit, by **Plotted only**, and by the part of the car each signal reads (Engine, Air, Fuel, Oxygen sensors, Emissions, Vehicle, Electrical, Diagnostics). The filter sits beside Live's title and above the viewer's signals, and on both a line counts the signals shown and plotted.
- Each signal says which part of the car it reads: a `group` in `ecuio_signal_def_t` with `ecuio_signal_group_name`, the last field of a recording's `signal` lines, and `group` in `havne-cli`'s `signals` and `signal` lines.
- **Mark** in the header, while a session records, puts a marker in the recording ("Mark 1", "Mark 2", and so on), as a line typed into `havne-cli stream --record` does.
- `havne-cli stream --record <folder>` records the session into a folder of its own under `<folder>`, named for when it started, with the files the app writes (`frames.csv`, `signals.csv` and `events.log`; `markers.csv` and `latency.csv` once they have a row). `--label <name>` adds a name to the folder's. Each line typed while it runs is a marker. The recording is written on a thread of its own, so a slow disk never holds the session up; a write that fails says why in a `recording` line, and the stream exits 1.
- `ecuio/recording.h` in core's C API: a recorder opened on a folder, attached to a session before it starts, with notes, markers and its state.
- `havne-cli view <recording>...` reads recordings offline: what each holds, then each signal's lowest, highest and count over time in columns (`--columns`, `--from`, `--to`), and with `--at` the values at a moment. `--align-on` puts several on one axis, at a signal rising or falling through a level, a marker, or their wall-clock starts.
- `havne-cli info <recording>` checks a recording's frames offline: what it holds, then each stretch with no frame at all (over `--gap` seconds, 1), each ID whose frames slowed past `--rate-drop` times their usual interval (10) and by a tenth of a second at least (a reply's frames as they crossed the bus counted as one message), each ID first seen over `--settle` seconds in (2), each overflow, broken ISO-TP sequence, link change and sleep, then a summary. A folder holding only `frames.csv` is still checked. Its `signal` lines, and `view`'s, carry each signal's rate.
- `ecuio_recording_check` in `ecuio/recording.h`: one pass over a recording's frames, each finding passed to a callback as it's settled, with a summary of the frames, the IDs and each kind's count.
- A reader in `ecuio/recording.h`: `ecuio_recording_open` reads a recording's folder once, with a progress callback that can cancel it (`ECUIO_ERR_CANCELED`), then answers a time range's lowest and highest per column, the value in force at a time, and the first time a signal crosses a level or a marker was set. An hour of recording opens in a fraction of a second.

### Changed

- A connect or an open refused for what it was given (a J2534 driver, a port, a CAN interface, a recording) reads "couldn't open what was named" before its reason, where it read "couldn't load what the URI names": `havne-cli view` and `info` take no URI.
- A SocketCAN connect through a controller whose driver offers no one-shot mode (or, to listen, no listen-only mode) is refused saying so, instead of suggesting an `ip link` command that can't work; a refusal names a mode's command only where the driver offers it, and the one for a listen-only controller says `listen-only off`, which `ip link` needs.
- The recent recordings moved from Settings to the Recordings page, whose tab reads Recs on a phone.
- The app's recordings are written by core, on a thread of their own, as `havne-cli`'s are: a recording holds every frame the session read, also the ones the Log page skips under load, and its last note says how many it skipped. A write that fails, a full disk among them, stops the recording with `Recording stopped: <reason>` while the session runs on.
- A recording's `events.log` has a new layout: a format line, the app's details under `caller` lines, a kind word on every line (`note`, `link`, `asleep`, `drop`, `end`), and a summary of anything the recording dropped.
- A frame carrying a whole ISO-TP message, as a requesting session's replies and an ELM327 adapter's monitor deliver them, is flagged `0x100` (`ECUIO_FRAME_FLAG_REASSEMBLED`), and the Log page's and `havne-cli`'s `frame` lines show it.
- A signal whose name or unit starts with `=`, `+`, `-`, `@`, a tab or a carriage return is refused when its profile is registered (validator code 18): a spreadsheet opening the recording would run it as a formula.
- A J2534 adapter that refuses to open without saying why gets an error that asks whether the adapter is attached and not open in another program, the two usual causes, instead of naming the status alone.
- A replay of a recording whose last row was cut short, as a crash or a power loss leaves it, plays the rest instead of refusing the recording, and says so: the Session line adds ", its last row cut short and left out", and `havne-cli`'s `session` line counts it in `rows_torn`. The simulated ECU loading such a recording leaves the row out too.

### Fixed

- A SocketCAN session that sends requests no longer drops a long reply, a VIN among them, when the computer is busy: the kernel's times of the session's own frames, and of frames read slightly out of order, no longer put a stall into the reply's timing.
- A SocketCAN session that sends requests counts the bus rate as proven only once its first request is answered, or 25 ms pass after the controller echoed it with no error frame. An adapter can echo a frame no node acknowledged and report the missing acknowledgement after, so a wrong rate could pass for the right one.

## [0.3.6] - 2026-11-02

### Added

- A simulated ECU on Linux's virtual CAN bus: `havne-cli sim mock://sim --on vcan0` answers OBD-II requests as the simulated car's engine ECU, so `havne-cli stream "socketcan://vcan0?profile=obd2"` or the app reads its values, identification and trouble codes with no hardware. `?values=canned`, `?vin=` and `?faults=` change what it answers. `havne-cli sim replay://<recording> --on vcan0` answers as the car in a recording did: its own supported PIDs, its values as they changed, and the identification and trouble codes it gave when the recording holds them.
- `ecuio/sim.h` in core's C API: `ecuio_sim_create`, `ecuio_sim_get_stats` and `ecuio_sim_destroy`.
- Inspection readiness: the Diagnostics page says whether the car would pass the federal OBD inspection rule (40 CFR 85.2222) today, from every ECU's monitors and check-engine light and the model year in its VIN, and names the monitors still incomplete. `havne-cli stream` writes the same as an `inspection` line. A state's program may be stricter.
- `ecuio_diag_inspect` and `ecuio_inspection_t` in core's C API.
- Trouble codes with their names: the Diagnostics page shows SAE J2012's title beside each generic powertrain and network code ("P0301  Cylinder 1 Misfire Detected") and the freeze frame's, and **Look up a code** names a typed one, offline. `havne-cli`'s `diagnostics` line carries the same as `titles`, and `havne-cli dtc <code>` looks one up. The titles come from Wal33D's dtc-database under its MIT license, whose notice ships with every download.
- `ecuio_dtc_parse`, `ecuio_dtc_title`, `ecuio_dtc_title_source` and `ecuio_dtc_title_notice` in core's C API.
- The VIN decoded on the device, with nothing sent anywhere: the model year, the make and whether the check digit matches, by 49 CFR 565 and the manufacturer codes in NHTSA's vPIC database. The activity log adds a `VIN:` line for the connected car, and Settings' Vehicle section has **Look up a VIN** for a typed one, never saved. `havne-cli vin <VIN>` does the same, and `havne-cli stream` writes an `identity` line per ECU: each identification item and the VIN's decode.
- `ecuio/vin.h` in core's C API: `ecuio_vin_decode`, `ecuio_vin_make` and `ecuio_vin_source`.
- The Diagnostics page shows each readiness monitor for this drive cycle beside its state since the last clear: done, not yet, or disabled for the rest of the drive. `havne-cli`'s `diagnostics` line carries the same, with PID 41's own outcome.
- A channel's diagnostics report in core's C API holds this drive cycle's monitors (Service 01 PID 41: `ECUIO_MONITOR_CYCLE_ENABLED`, `ECUIO_MONITOR_CYCLE_COMPLETE`, `ECUIO_DIAG_CYCLE`, the `cycle` outcome), and a new outcome, `ECUIO_DIAG_UNSUPPORTED`, for an item whose PID the ECU says it lacks, which is then not asked.
- A faster DID scan: `?scan=first` under `profile=uds-generic` asks a `did=` range back to back before polling what it found, and over an ELM327 each scanned DID is asked so the adapter returns as soon as a one-line answer is in. `havne-cli stream` writes a `scan` line with the scan's progress, and `--until-scanned` ends the stream once every range is asked.
- The phone relays a paired Bluetooth adapter to a computer on its USB cable, so `havne-cli` on the computer reaches an adapter only the phone can: in developer mode, select the adapter in Settings and press **Relay**, then on the computer `adb forward tcp:35000 tcp:35000` and `elm327://127.0.0.1:35000`. The relay listens on the phone alone, never on a network, takes one computer at a time and keeps running with the screen off.
- `ecuio_session_clear_diagnostics_with` in core's C API: a clear with the caller's word on a running engine and on a moving vehicle. A channel's diagnostics report records the engine and vehicle speeds a clear read (`clear_kmh`, `ECUIO_DIAG_CLEAR_RPM`, `ECUIO_DIAG_CLEAR_KMH`) and two outcomes, moving and no vehicle speed.

### Changed

- Clearing trouble codes no longer needs the engine off. The confirmation says a clear works best with the engine off and the ignition on; the clear then goes out with the engine running, and if an ECU refuses it running, its card and the activity log say so. If the vehicle is moving, the Diagnostics page asks once more, naming the speed, before clearing.
- When no ECU has codes stored, the clear's confirmation says so: a clear then only sets the readiness monitors back to incomplete and resets any values the manufacturer chose.

### Fixed

- Through a J2534 adapter on Windows, the driver process's log of a session that ran while another held the usual log's name was never deleted, so the temporary folder grew on a computer that ran two sessions at once; those logs are kept to the newest 50, as the others are.
- Through a J2534 adapter on Windows, values refresh about a third more often: a reply was seen up to 15.6 ms after it arrived, Windows' default timer step, and is now seen within the 10 ms the read waits. On the test car through the VX, 28 % more replies arrived in the same time.
- After an ignition cycle with the app connected, values refreshed at about a third of their rate for the rest of the session: the requests that went unanswered while the engine was off ended asking several PIDs per request. Asking several resumes once the car answers again.
- Over an ELM327 adapter, the first reading of a PID whose reply spans two CAN frames (such as PID 68, intake air temperature) was lost and counted as a timeout: the request asked the adapter for one frame. It now asks for the whole reply from the start.
- On a phone, Live and the Log's frame table ran off the right edge of the screen; they now fit its width, and the frame table wraps a long payload under its row.
- On a phone, the confirmation for clearing codes could run past the bottom of the screen with no way to reach Clear or Cancel; it now scrolls with the page.
- On a phone, tapping Disconnect while an adapter's replies were still arriving over Bluetooth could crash the app (once in eight disconnects on a car). The closed link's socket now stays until Android has stopped reading it (20 disconnects on a car, none crashed).
- A request sent to every ECU at once (`?txid=0x7DF`) now gets a reply longer than one CAN frame, such as the VIN, through a J2534 adapter or SocketCAN: the reply's flow control went to the functional ID, where an ECU doesn't listen for it, and goes to that ECU's own request ID.
- `havne-cli` ends a connect that hasn't finished within 60 s, with an `error` line and exit code 3, instead of waiting on it; an antivirus holding a newly built driver process at its first run held one.
- A DID scan through a J2534 adapter could stop one DID short and never finish, so `havne-cli stream --until-scanned` ran until `--seconds`: a long reply that came after its request's wait was dropped. A scanned DID's late reply now counts it found.

## [0.3.5] - 2026-11-01

### Added
- Each CI run builds an unsigned iPhone app, `havne-ios-unsigned.ipa`,
  that a tester installs with a sideloading tool and their own Apple ID
  ([docs/ios.md](docs/ios.md)). On iOS the app asks before reaching a
  WiFi adapter on the local network, and its recordings show in the
  Files app.
- **Trouble codes, readiness and the freeze frame**
  ([ADR-0037](docs/adr/0037-reading-trouble-codes.md)): a session that
  asks the car (`obd2` or `uds-generic`, through a J2534 or ELM327
  adapter) reads each ECU's check-engine light, its stored, pending and
  permanent trouble codes, its readiness monitors and the freeze frame
  stored with a code, once at connect, taking turns with the live
  values. `?diagnose=0` leaves them out.
- **A Diagnostics page** (after Live in the sidebar, "Codes" among a
  narrow window's tabs) shows each ECU's light, its codes by list,
  which monitors are complete and the freeze frame's values in the
  chosen units; **Read again** asks once more. The last read stays on
  the page after a disconnect.
- The activity log gets one line per ECU per read
  (`ECU 0x7E8 diagnostics: MIL on; stored P0301 …`), so a recording's
  `events.log` keeps the codes as they were.
- The simulated car (`mock://`) has an engine ECU with trouble codes, a
  readiness report and a freeze frame, so the page and the log line
  show with no hardware (`?diagnose=0` leaves them out).
- `havne-cli stream` writes a `diagnostics` line per ECU when its read
  completes: the light, each list's codes, the monitors and the freeze
  frame's values, with a refusal's reply bytes.
- **Clearing trouble codes**
  ([ADR-0038](docs/adr/0038-clearing-trouble-codes.md)): **Clear
  codes...** on the Diagnostics page asks first, saying what a clear
  erases (the stored and pending codes, the freeze frame, the
  check-engine light, the readiness monitors' results) and what it
  keeps (permanent codes). The report is saved to
  `diagnostics-<date-time>.jsonl` in the recordings folder before
  anything is sent, and nothing is sent if it can't be. Each ECU is
  asked its engine speed first and cleared only with the engine
  stopped, then read again; the page and the activity log say what
  became of each (`ECU 0x7E8 clear: cleared`, `not sent: engine
  running (812 rpm)`, ...). Not yet run on a car.
- **Every standard Service 01 reading**
  ([ADR-0039](docs/adr/0039-full-service01-coverage.md)): the `obd2`
  profile reads every linear field of SAE J1979's Service 01 table,
  130 signals in all (both banks' fuel trims, every oxygen sensor, the
  wide-range sensors' lambda and current, fuel pressure, catalyst
  temperatures, torque, run times and distances among them), and asks
  each car only for the ones it has. The fast-changing readings (rpm,
  speed, load, MAF, throttle, fuel pressure, lambda) are asked twice
  for each slow one (temperatures, pressures, counters).
- Live lists only the signals the car's ECU supports and sends, with a
  line saying how many it left out; the Dashboard and recordings keep
  every signal. A field the ECU's replies come without (bank 3 of a
  two-bank engine's oxygen-sensor trims) is left out too.
- Live plots six signals when a session starts, not every one: the
  first six the car has of a ranked list (rpm, coolant, intake air and
  oil temperatures, MAF, speed, load, timing advance, the fuel trims,
  then MAP, voltage, the pedal and commanded lambda), so a car without
  one plots the next. A tick or untick is kept for the picked vehicle;
  the mock and `uds-generic` still plot every signal. Each signal def
  carries its place as `plot_rank` (core's C API).
- Live's chart shows the last 10, 30, 60 or 120 s, picked above it and
  kept between runs: every trace covers that span, however fast its
  signal refreshes.
- With the probe on, a Service 01 request carries up to six PIDs of
  one rate class, each one the car has already answered alone, so a
  pass asks the same signals in fewer requests; `?pack=0` asks one PID
  per request. A car that answers such requests with silence, a refusal
  or one PID three times in a row is asked one PID per request for the
  session, and its support report says so, as does the activity log's
  ECU line. On the test car through the MX+, each signal refreshed four
  to five times as often.
- Core decodes a Service 01 reply that carries several PIDs (as
  J1979 allows, and as other tools' recordings may hold) record by
  record, using each PID's length as the car sends it;
  `ecuio_session_get_unsplit_replies` counts the ones that wouldn't
  split.
- `ecuio_session_get_absent_signals` (core's C API) lists the signals
  a session's replies come without, and `havne-cli stream --values`
  writes them as an `absent` line.
- Core's C API makes three more judgments for a front end:
  `ecuio_session_get_unsupported_signals` lists the signals whose PID
  the ECU doesn't support, `ecuio_identity_vin` picks the VIN from an
  identification report, and each channel's support report counts its
  supported PIDs (`pids_supported`) and the highest PID its bitmaps
  answered for (`pids_through`).
- Imperial units show Pa as inH2O, L/h as gal/h and `N·m` as `lb·ft`.
- **Requests on SocketCAN**
  ([ADR-0040](docs/adr/0040-socketcan-requests-isotp.md)): on Linux,
  `obd2` and `uds-generic` run on a native CAN interface
  (`socketcan://can0?profile=obd2&baud=500000`), with ISO-TP done in
  core and the same query keys as `j2534://` and `elm327://`. Havne
  sends only through a controller brought up to stop at once on a
  fault (normal mode at the rate `?baud=` states, `restart-ms 0`,
  `one-shot on`, no errors counted), and after a CAN error on its first
  request it sends nothing more; each refusal gives the `ip link`
  commands that fix it. ISO-TP's timeouts run on the kernel's receive
  times, so a reply the bus carried on time still counts when the
  computer is slow to read it. Run on Linux's virtual CAN bus; not yet
  through a real controller or on a car.
- An ELM327's replies reassemble through the same ISO-TP code.
- **Fault injection on a replay**
  ([ADR-0041](docs/adr/0041-replay-fault-injection.md)):
  `replay://<recording>?faults=drop:5,overflow:1,corrupt:1,truncate:2,stall:1:500`
  plays a recording with frames dropped, lost to an overflow (the next
  frame flagged), corrupted (one bit flipped), cut short or held back,
  each at its chance per frame, the same each run from `?seed=`. The
  activity log says a replay has faults and what they did when it
  finishes, `havne-cli stream` writes the counts in its `end` line, and
  `ecuio_session_get_replay_faults` reads them.
- **Reply timing per request**
  ([ADR-0042](docs/adr/0042-reply-timing.md)): a requesting session
  measures each PID's (or DID's) answers, refusals and timeouts, its
  reply latency and its refresh interval at P50, P99 and P99.9, the
  interval on the adapter's, the kernel's or the host's clock, as the
  output says. A recording of the session holds them in `latency.csv`,
  added to every 10 s, and `havne-cli stream` writes them as `timing`
  lines; the activity log sums them up at the disconnect, with ISO-TP's
  counts on SocketCAN and ELM327. `ecuio_session_get_timing` reads them.

### Changed
- The simulated car starts each loop with the key on and the engine
  stopped for 15 s, then a start, so a clear can be shown with no
  hardware; `mock://`'s first frames read 0 rpm.
- The Log page's **Activity | Frames** switch (developer mode) sits
  beside the title and stays in place when the view changes, so it no
  longer moves out from under the pointer as the buttons beside it
  change.
- A release's page opens with a table linking each platform's
  download, and one build provenance file,
  `havne-X.Y.Z.intoto.jsonl`, covers every download instead of one
  beside each, so the list of files is shorter.

### Fixed
- A replay's end is judged by the rows read and the frames lost to
  faults, so the activity log's "Replay finished" line and `havne-cli
  stream`'s end come for a replay whose faults dropped frames.
- Live's time axis no longer draws its captions over one another on a
  narrow window, such as a phone's: the step between ticks grows until
  each caption fits.

## [0.3.4] - 2026-10-30

### Added
- **`havne-cli`**, a command-line client
  ([ADR-0031](docs/adr/0031-command-line-client.md)):
  `havne-cli stream <uri>` opens any session the app can (`mock://`,
  `replay://`, `elm327://`, `j2534://` on Windows) and writes its
  frames to standard output as JSON lines, one object per line, for
  `jq`, scripts and logging without a desktop; `--values` adds the
  values the profile decodes. It stops at Ctrl+C, after `--count`
  frames or `--seconds`, at a replay's last frame, or when a replay
  stops early because its recording changed, and always ends with an
  `end` line. `havne-cli devices` lists the serial ports and
  J2534 adapters a URI can name. On Windows it ships beside
  `havne.exe` in the zip.
- **SocketCAN, listening, on Linux**
  ([ADR-0032](docs/adr/0032-socketcan-listening.md)):
  `socketcan://can0` reads a native CAN interface (a candleLight or
  CANable adapter, PEAK, Kvaser, a Raspberry Pi's CAN hat) and sends
  nothing: every frame on the bus, or the IDs `?filter=` names, CAN FD
  and error frames included (an error frame is reported, never decoded
  as values), timed by the kernel. Bring the interface
  up first, at the bus's bit rate and in listen-only mode
  (`sudo ip link set can0 up type can bitrate 500000 listen-only on`);
  Havne refuses one that could transmit and says how to fix it.
  Settings and `havne-cli devices` list the CAN interfaces. Requesting
  profiles (`obd2`, `uds-generic`) don't run on SocketCAN yet.
- **A simulated car on a virtual CAN bus:** `havne-cli play mock://demo
  --to vcan0` puts the simulated car's frames on Linux's `vcan0`, where
  `socketcan://vcan0?profile=mock` (or any SocketCAN tool) can listen,
  with no hardware. It writes only to virtual interfaces, never to a
  real bus.
- **A sleep says so:** when the computer or phone sleeps during a
  session, the activity log (and a recording's `events.log`) says
  "Asleep for N s: nothing was read meanwhile", and `havne-cli` writes
  a `slept` line.
- **Debug symbols with each release**
  ([ADR-0034](docs/adr/0034-debug-symbols-and-probes.md)):
  `havne-X.Y.Z-windows-x64-symbols.zip` holds the PDBs of `havne.exe`,
  `havne-cli.exe` and both J2534 surrogates, checksummed and attested
  like the zip, so a crash dump or a profile reads against the source.
  `docs/development.md` ("Debug symbols and tracing") says how to keep a
  dump and open it.
- **USDT probes on Linux:** core marks a session's start and close and
  each frame (`ecuio:session_start`, `session_close`, `frame`), so
  `bpftrace` and `perf` can count and time the frame path of a running
  Havne or `havne-cli` with no debug build. Unused, a probe costs one
  `nop`.
- **Linux downloads** ([ADR-0035](docs/adr/0035-linux-downloads-sbom-reproducible.md)):
  each release carries the app as an AppImage, and core alone as
  `havne-core_X.Y.Z_amd64.deb` and a tarball: `havne-cli`, the static
  library and its C headers, with a CMake package (`find_package(ecuio)`)
  and a pkg-config file (`ecuio`) for your own programs. Built on
  Ubuntu 24.04, they run on distributions with glibc 2.39 or later.
  `havne-cli`'s debug info ships beside them, as `havne-core-dbgsym`
  and a `-debug` tarball, found by `gdb` and `perf` by build ID.
- **An SBOM with each release:** `havne-X.Y.Z.spdx.json` (SPDX 2.3)
  lists what each download contains, Qt and the other libraries it
  bundles at their versions, and is attested like the downloads.
- **Reproducible Linux downloads:** the deb and tarball build to the
  same bytes from the same source, wherever they're built, which CI
  checks on every change; the AppImage does too, built on the same
  Ubuntu packages.

### Removed
- The build option `QTTUNE_BUILD_CORE_ONLY`, the name before the
  rename: use `HAVNE_BUILD_CORE_ONLY`.

### Fixed
- **A sleep on Linux or Android is a gap,** on Live, in a recording's
  times and in `havne-cli`'s stream, instead of the values on either
  side being joined as if nothing had been missed; values read before
  the sleep dim as stale at the wake
  ([ADR-0033](docs/adr/0033-session-time-counts-sleep.md)). Windows,
  macOS and iOS already counted a sleep.
- **A replay of a recording cut short after it was opened** says
  "Replay stopped" with the frames it sent, as one whose rows turned
  bad does, instead of going quiet as if finished. Rows added to a
  recording while it plays (one still being written) wait for the next
  replay, so its frame count and length stay as shown at the start.

## [0.3.3] - 2026-10-29

### Added
- An app icon on Windows, Android and iOS: the Home page's tachometer
  on the app's purple. On Windows it's `havne.exe`'s icon, in Explorer,
  the taskbar and the title bar; on Android it's an adaptive icon,
  shaped to fit whichever icon style the launcher uses.
- **ELM327 adapters** ([ADR-0026](docs/adr/0026-elm327-transport.md)):
  `elm327://<port>` reads a car through an ELM327-compatible adapter,
  such as an OBDLink or an OBDX Pro in its ELM mode, on a serial port:
  USB, or Bluetooth paired as a port (`COM5` on Windows, a `/dev/` path
  on macOS and Linux). It takes the `obd2` profile by default and the
  same query keys as `j2534://`, plus `?serial=` for a wired adapter's
  rate. A dropped Bluetooth link recovers on its own. Settings lists
  the machine's serial ports beside the J2534 interfaces, without
  opening any, and the activity log's "Session:" line names the
  adapter's firmware and the battery voltage. Each connect writes a
  wire log to the temporary folder (`ecuio-elm327.<date-time>.log`):
  every command and what the adapter answered, and, while recording,
  every request and reply with its timing. It has read a car through
  an OBDLink MX+ over Bluetooth and an OBDX Pro VX over USB.
- `elm327://` reaches a WiFi adapter by its address and port, for
  example `elm327://192.168.4.1:23` (an OBDX Pro) or
  `elm327://192.168.0.10:35000` (most clones), once the computer has
  joined the adapter's network. The address is typed: Havne doesn't
  search the network. A connection that drops is tried again on its
  own, as a serial port is.
- An `elm327://` session that asks nothing (`?profile=raw` without
  `?poll=`) listens: the adapter monitors the bus for the engine ECU's
  messages (or `?filter=`'s ID), silently, so another tool's
  conversation can be logged and recorded.
- When an adapter's buffer overflows and frames are lost (an ELM327's
  `BUFFER FULL`, a J2534 driver's `ERR_BUFFER_OVERFLOW`), the next frame
  says so in the recording's flags, the activity log says so once, and
  the Log page's frame view counts them.
- Settings remembers the last URI that connected, with its profile and
  DIDs, and the Record sessions switch between runs. A URI that failed
  to connect isn't kept.
- Settings' adapter list shows each device's firmware versions as last
  seen at a connect ("last seen: ..."), without opening the adapter. A
  serial port shows whatever adapter answered on it last.
- Vehicles ([ADR-0027](docs/adr/0027-vehicle-profiles.md)). Settings'
  Vehicle row keeps named vehicles: pick one before connecting and it
  fills in that car's adapter, profile and DIDs, restores the signals
  plotted on Live, and names the session's recording folder after it.
  The VIN recognizes a saved car on the next connect, and an unknown
  one is saved as "Vehicle N". Only a salted hash of the VIN is stored.
  New, Duplicate, Rename, Forget the VIN, Forget and Forget all are
  buttons there, so nothing needs a file edited.
- Developer mode, a switch in Settings that's remembered between runs.
  It adds the `mock://demo` preset and the Log page's raw frame table,
  with its delivery counters; with it off, the app offers only real
  adapters.
- On Android (12 or later), Settings lists the phone's paired
  Bluetooth adapters, and a **Scan for BLE** button finds BLE ones.
  Selecting one puts `elm327://bt:<address>` or `elm327://ble:<address>`
  in the field, and the session runs over the phone's Bluetooth as it
  would over a serial port, reconnecting on its own when the link
  drops. Pairing stays in Android's Bluetooth settings, and Havne asks
  for the Nearby devices permission when the adapter list first opens.
  It has read a car through an OBDLink MX+.
- On Android, an adapter session keeps running in the background and
  with the screen off, recording included. While it's connected a
  notification says so ("Connected to ...", "· recording"), with a
  small gauge in the status bar and no sound; a tap opens the app. Havne asks once, at the first adapter connect, to
  show notifications, and the phone stays awake (not its screen) for
  as long as the session lasts. A dropped classic Bluetooth link
  reconnects with one connection attempt at a time. It has held an
  OBDLink MX+ on a car through the Home screen and the screen off. A
  `mock://` or `replay://` session may pause while the app is in the
  background.
- **An Android download** beside the Windows one: each release carries
  `havne-<version>-android-arm64-v8a.apk`, for Android 12 or later,
  signed with Havne's release key
  ([ADR-0030](docs/adr/0030-signed-android-releases.md)), so each
  release installs over the one before and keeps the app's data. The
  notes give the key's certificate fingerprint, and the APK has its
  own build provenance, as the zip does.
- Settings lists the recent recordings, newest first. Selecting one
  puts its `replay://` address in the field, with the profile and DIDs
  it was recorded with, so a recording replays without typing its path
  (on a phone, the only way).

### Changed
- **QtTune is now Havne**: the program is `havne.exe`, the release
  zip `havne-<version>-windows-x64.zip`, and the repository
  `erickramer42/havne` (the old address redirects). The first
  launch copies QtTune's preferences, vehicles included, and
  Settings' recent recordings list the sessions in
  `Documents\QtTune\recordings` beside the new ones in
  `Documents\Havne\recordings`; neither is moved or deleted. On
  Android Havne is a new app (`io.github.erickramer42.havne`) that
  starts empty. The build option `QTTUNE_BUILD_CORE_ONLY` is
  `HAVNE_BUILD_CORE_ONLY`; the old name still works, with a warning,
  until v0.3.4.
- Settings opens on the connect bar and five folded sections, each
  heading saying what it holds now: Adapter (the devices found, then
  the WiFi addresses and other choices the list doesn't show), Vehicle,
  What to read, Recording (with the recent recordings to replay) and
  Display. Connect... on Home, Live or the header opens Settings with
  Adapter unfolded. A button too long for a phone's width wraps its
  text.
- Selecting a device, a recording or a preset in Settings scrolls back
  to the URI field and Connect when they're out of view, as on a phone,
  and the chosen row is outlined.
- With **Record sessions** on, a replay isn't recorded: it would copy
  the recording it plays. Settings' Record line and the activity log
  say so; the switch keeps its setting for the next live session.
- Live's chart draws a crowded trace's back-and-forth stretches as a
  faint band, the range it swings over edged by thin lines, so a signal
  that swings every moment (lambda through the rev limiter, on a
  phone's narrow chart) reads as one shape rather than a hatch; its
  ramps, steps and small wiggles stay a line. Ten signals get a color
  of their own before any repeats dashed.
- Settings' presets include the two usual WiFi adapter addresses,
  `elm327://192.168.4.1:23` (an OBDX Pro) and
  `elm327://192.168.0.10:35000` (most others), and the Log page has a
  Copy button for the whole activity log.
- The window's title bar is dark on Windows, to match the app; on
  Windows 11 it takes the header's color, so the two read as one bar.
- The Log page shows the activity log (every connect, link change and
  ECU line, time-stamped), which sat at the bottom of Settings. The raw
  frame table is behind its Activity | Frames switch in developer mode.
- Home's logo is a small tachometer whose needle idles and blips into
  the red.

### Fixed
- An ELM327 adapter whose reset answered twice, the second time late
  (an OBDLink MX+ over a new Bluetooth link), no longer fails the
  connect: the setup command that drew the late answer is sent again.
- A supported-PID query answered with another PID's reply is asked
  once more, instead of the session polling without knowing which
  PIDs the car supports.
- Choosing a preset or a device of another kind in Settings no longer
  carries options it can't use into the URI, which failed the next
  connect (a replay's `profile=mock` or `speed=` on an adapter): keys
  that kind doesn't take are dropped, and the profile row shows Default
  in place of the mock's. One of the same kind keeps them all.
- On a phone, the app fills the screen after the phone turns, where
  bands showed at the right and the bottom.
- On a phone, connecting a long URI no longer pushes Settings past the
  screen's right edge: the "Connected:" line wraps.
- A WiFi adapter that can't be reached because this computer left its
  network says so ("the connection was cut off on this computer's
  side"), instead of a Windows sockets error number.
- Settings and Home fit a narrow window: Settings' rows of buttons wrap
  instead of pushing Connect off the right edge, and Home scrolls when
  the window is shorter than it. On a short window the Dashboard's
  dials fit the page.
- On a phone, the URI field no longer capitalizes or predicts what's
  typed into it, and Settings no longer offers an Open folder button
  that no app can open.
- A J2534 driver reporting a buffer overflow on a read no longer reads
  as "Adapter fault" with the read's messages dropped: the messages
  arrive, and the session carries on.
- Over an ELM327, a Service 01 PID whose reply spans several CAN frames
  (engine run time, 0x7F, for one) is read: it was asked with a
  response count that ended the reply after its first frame, so every
  request timed out. Only a profile you register can ask one; the
  built-in `obd2` doesn't.
- On Android, nothing of Havne's goes into the phone's backup or a
  transfer to a new phone: its preferences and recordings can hold the
  vehicle's VIN.
- The phone's session notification, and the header's connection label,
  show a Bluetooth adapter's address only by its last two parts
  (`elm327://bt:…:44:55`), so a screenshot or the lock screen doesn't
  carry the whole address.

## [0.3.2] - 2026-10-26

Replay, decoding in core, and every driver in a process of its own
([full notes](docs/releases/v0.3.2.md)).

### Added
- **Replay** ([ADR-0023](docs/adr/0023-replay-transport.md)):
  `replay://<recording>` plays a recording's `frames.csv` back on every
  platform at its own pace, at `?speed=` 0.1 to 100 or `max`, and with
  `?loop=1` round again (a recording whose frames all share one time
  plays once). Its default profile is `raw`; a J2534
  recording decodes under `?profile=obd2`. The activity log says what's
  playing and when it ends, and the session stays open at the end. If
  the recording changes or disappears while it plays, playback stops
  and every page says "Replay stopped"; playing a recording never locks
  the file.
- Connect-failure text names a vendor's status in hex as well as
  decimal ("status 34 (0x22, vendor-specific)").
- The Windows executables carry a version resource, so Explorer's
  Details tab names QtTune and its version.
- The Windows download's signed build provenance is a release file
  too (`<zip>.intoto.jsonl`), so the zip can be checked with
  `gh attestation verify <zip> --bundle <zip>.intoto.jsonl -R erickramer42/qttune`.

### Changed
- Every J2534 driver runs in a helper process of its own architecture
  ([ADR-0025](docs/adr/0025-one-j2534-backend.md)): 64-bit drivers in
  the new `ecuio-j2534-surrogate-x64.exe`, which ships beside
  `qttune.exe`, as 32-bit ones already did in
  `ecuio-j2534-surrogate.exe`. A driver that crashes ends its helper,
  not QtTune, and the session reports an adapter fault; every
  session's driver calls are in the surrogate's session log. A file
  that isn't a Windows DLL is refused with a plainer message.
- Decoding runs in core on the transport's thread, not in the UI
  ([ADR-0024](docs/adr/0024-decode-on-the-worker.md)): a frame dropped
  under load still delivers its values to the pages and the recording,
  and the UI's work per frame no longer grows with the profile.
- A raw session on an adapter listens to the engine ECU without
  `?filter=`, and `?profile=raw&poll=` asks it; Settings adds no
  `filter=` of its own.
- At disconnect the activity log, and a recording's `events.log`, give
  the session's delivery: frames received and dropped, and how long
  frames took to reach the app and values to reach its pages (median,
  99th percentile and maximum).
- Live's strip chart places each value at the time its frame was
  received (a replay's own time), and keeps the highest and lowest
  value of every 100 ms window, so a short peak stays on the chart.

### Fixed
- A link failure's activity-log line always counts its own episode:
  one could read "adapter fault (0 episode(s))" and repeat with 1.
- The Dashboard's held peaks and lows catch a value between two
  refreshes, as the strip chart does: the engine start replayed fast
  had shown a peak of 1,195 rpm against the recording's 1,261.
- Choosing raw for a replay in Settings no longer gives a URI the
  replay refuses.
- A replay that can't play its recording no longer says it failed to
  load a transport library.
- The dropped-frame count includes frames a fast replay drops while
  the connect completes.
- A URI with spaces around it, as pasted, connects.
- The loader refuses a relative DLL path, from the registry or a
  direct caller, before anything loads it.
- The strip chart stays sharp under zoom, and its labels fit when many
  traces meet a short plot.
- Live's signal list gives up rows on a short page, so the chart stays
  on screen.
- The Log page holds long replies without keeping their memory after
  short frames replace them.
- The first frame of a session is never lost to the connect.

## [0.3.1] - 2026-10-25

The first release with a Windows download
([full notes](docs/releases/v0.3.1.md)).

### Added
- A request engine that paces requests by the ECU's replies
  ([ADR-0015](docs/adr/0015-request-engine.md)), and a PID-support
  probe that stops asking for what the ECU says it lacks.
- Vehicle identification at connect: VIN, calibration IDs and the
  ECU's identification DIDs
  ([ADR-0021](docs/adr/0021-vehicle-identification.md)).
- The `uds-generic` profile: poll the DIDs a URI lists, or scan a range
  for the ones that answer ([ADR-0020](docs/adr/0020-uds-generic.md)).
- Frames carry a whole ISO 15765 message, up to 4,096 bytes.
- A failed connect says why, with the driver's own error text
  ([ADR-0018](docs/adr/0018-connect-failure-reporting.md)); a
  successful one names the adapter, its battery reading and versions
  ([ADR-0019](docs/adr/0019-session-info.md)).
- Metric or imperial display, chosen in Settings and remembered
  ([ADR-0022](docs/adr/0022-display-units.md)).
- Settings composes the URI from a preset, a profile row and a DID
  field.
- The simulated car: a scripted loop of pulls, a cruise and a quarter
  mile, warming over its first loops.

## [0.3.0] - 2026-10-22

### Added
- Signal decoding in core: linear scaling of unsigned, signed and
  float fields in either byte order, gated on message ID and mux key
  ([ADR-0004](docs/adr/0004-signal-decoding-model.md),
  [ADR-0016](docs/adr/0016-signal-definition-layout.md)).
- Profiles chosen by the URI: `mock`, `raw` (log only) and `obd2`
  (Service 01 PIDs on the engine ECU's channel)
  ([ADR-0013](docs/adr/0013-protocol-profiles.md)).
- LiveView with a strip chart, updated at 10 Hz whatever the bus rate
  ([ADR-0005](docs/adr/0005-coalesced-signal-updates.md)), and a
  Dashboard of gauges and shift lights.
- The J2534 transport on Windows: discovery of installed adapters,
  32-bit drivers through a surrogate process, and link health that
  tells a quiet bus, failing requests and a dead adapter apart
  ([ADR-0008](docs/adr/0008-x86-surrogate-host.md),
  [ADR-0012](docs/adr/0012-j2534-transport-adoption.md),
  [ADR-0014](docs/adr/0014-single-threaded-surrogate.md)).
- Session recording: every frame, decoded value and activity line per
  connect ([ADR-0017](docs/adr/0017-session-recording.md)).
- UI zoom, kept between runs.

### Changed
- The C ABI's names carry the `ecuio_` prefix; the frame struct and the
  close and destroy calls were redesigned
  ([ADR-0006](docs/adr/0006-frame-abi-v0.3.md)).

## [0.2.0] - 2026-10-05

### Added
- A session-scoped frame callback API with snapshot dispatch
  ([ADR-0002](docs/adr/0002-callback-pair-identity-snapshot-dispatch.md)).
- The mock transport, streaming synthetic CAN frames.
- A live frame log, fed through the bridge with bounded backpressure
  ([ADR-0003](docs/adr/0003-backpressure-bounds-in-flight-frames.md)).
- CI builds the app on Qt 6.12 LTS.

## [0.1.0] - 2026-09-30

### Added
- The skeleton: a Qt-free C++17 core behind a C ABI
  ([ADR-0001](docs/adr/0001-qt-free-core-c-abi.md)) and a Qt 6 / QML
  shell with a responsive layout.
- CI on Windows, macOS and Linux, running the core's tests.

[Unreleased]: https://github.com/erickramer42/havne/compare/v0.9.0...HEAD
[0.9.0]: https://github.com/erickramer42/havne/compare/v0.8.0...v0.9.0
[0.8.0]: https://github.com/erickramer42/havne/compare/v0.7.4...v0.8.0
[0.7.4]: https://github.com/erickramer42/havne/compare/v0.7.3...v0.7.4
[0.7.3]: https://github.com/erickramer42/havne/compare/v0.7.2...v0.7.3
[0.7.2]: https://github.com/erickramer42/havne/compare/v0.7.1...v0.7.2
[0.7.1]: https://github.com/erickramer42/havne/compare/v0.7.0...v0.7.1
[0.7.0]: https://github.com/erickramer42/havne/compare/v0.6.0...v0.7.0
[0.6.0]: https://github.com/erickramer42/havne/compare/v0.5.1...v0.6.0
[0.5.1]: https://github.com/erickramer42/havne/compare/v0.5.0...v0.5.1
[0.5.0]: https://github.com/erickramer42/havne/compare/v0.4.1...v0.5.0
[0.4.1]: https://github.com/erickramer42/havne/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/erickramer42/havne/compare/v0.3.6...v0.4.0
[0.3.6]: https://github.com/erickramer42/havne/compare/v0.3.5...v0.3.6
[0.3.5]: https://github.com/erickramer42/havne/compare/v0.3.4...v0.3.5
[0.3.4]: https://github.com/erickramer42/havne/compare/v0.3.3...v0.3.4
[0.3.3]: https://github.com/erickramer42/havne/compare/v0.3.2...v0.3.3
[0.3.2]: https://github.com/erickramer42/havne/compare/v0.3.1...v0.3.2
[0.3.1]: https://github.com/erickramer42/havne/compare/v0.3.0...v0.3.1
[0.3.0]: https://github.com/erickramer42/havne/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/erickramer42/havne/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/erickramer42/havne/releases/tag/v0.1.0
