# Flash decisions

How a flash runs, what its journal holds and how an interrupted flash is recovered, and the model that checks that recovery. What a plugin may send, the gates and the closing are in [writes.md](writes.md).

## ADR-0066, the flash part: the flash sequence, the journal and recovery

**Decision:** (ADR-0066's decision continues in [writes.md](writes.md).)

- **The flash sequence** (declarative plan): `10 02`, `27`, optional `2E`, erase `31` (`FF00` by default), `34`,
  `36` blocks with a wrapping counter (usable data is the `34` reply's value minus 2), `37`, check `31` (`FF01`),
  `11 01`. The erase precedes the download, so the whole transfer runs past the point of no return. Core owns the
  counter, keep-alive and P2/P2* timing, and computes CRC-16, CRC-32 and running sums itself (a nonstandard
  checksum is fed to the guest in bounded chunks). The plan declares the `dfi`; core sends the plaintext image as
  given and never decrypts or produces a protected vendor format. A read-back compares byte for byte only for `dfi=00`; otherwise the `31` check is the verification.
- **The restore check.** A flash writes every sector of its plan and reads no copy: `start_flash` looks in no folder.
  Its confirm shows an optional own-restore line (`ECUIO_CONSENT_LINE_OWN_RESTORE`); `ECUIO_OPERATION_OWN_RESTORE`
  journals the person's word that they hold a restore of the module, and with `ECUIO_OPERATION_RAW_IMAGE` names that
  file by its path and SHA-256. A flash without it runs and journals no word. Havne keeps no stock-image database.
- **The journal** (format 1, in `backups/`) is a module's on one car: `<reply ID>.<key>.havnejournal`, the key 16 hex
  digits of the VIN's SHA-256, or `<reply ID>.havnejournal` where the car's VIN wasn't read. It names the file being
  flashed by what it is (plan images and raw files by SHA-256, a copy by name; a raw file's path stays in the journal
  only). A recovery may resend the journal's own file over the sectors the journal names, the pinned copy or own file,
  or any other flashable file over every sector. A raw file holds the plan's ranges exactly; a copy must verify, be this
  module's and plugin's, and match the hardware ids; a file that cannot be held to ids is written with
  `ECUIO_OPERATION_CHECK_IDENT_UNCHECKED`. One claim a journal (`.havnejournal.lock`) is taken before it is read.
  `ECUIO_RECOVERY_FILE_AT_HAND` is set only as a session starts, from size and last write; a raw file is never looked up
  then. In `havne-cli` only `flash`, `restore` and `recover` need the journal folder: they make it and are refused
  without one. A clear, a dump, an unlock and every read name the settings folder's `backups` only where it already
  exists, and otherwise go on, saying on standard error that no flash journal was checked (owner's decision,
  2026-12-05).
- **The first erase.** Once the adapter has taken an erase the module may have erased and still refused, so the
  flash ends RECOVERY_NEEDED, the module is held, no leave is sent and the journal stays `writing`. An erase the
  adapter never took ends with nothing written and the journal `ready`. `ecuio_session_operation_cancel_clean` is
  refused `IN_USE` once the first floor-moving request was offered (**note 2026-12-21**: until the write is whole and checked; then the gate reopens, see 2026-12-16).

**Note (2026-12-05):** a flash and a restore write every sector of the plan; the delta path is cut, since no check could
know a copy still equals the module after a dealer update, another tool or another device. Gone with it: `"flashed"` in
the journal, section 4.5's software-id check (the hardware ids still judge a copy and a recovery), and `current_utf8` of
`ecuio_session_operation_restore` (refused `ECUIO_ERR_NOT_IMPLEMENTED`). A flash takes no copy: `copy_utf8` of
`ecuio_session_operation_start_from` names only the person's own restore file, any other name refused the same way. The
restore check is an optional confirm line (`ECUIO_CONSENT_LINE_OWN_RESTORE`); `ECUIO_OPERATION_OWN_RESTORE` only
journals that the person holds one. The run reads and journals the plan's hardware ids before the floor; a journal that
pins a copy still recovers by it.

**Note (2026-12-06):** recovery by a pinned copy is cut, since a flash takes no copy to pin. Core journals `"copy"`
as null (a journal of before that names one still reads, the name unused), never sets `ECUIO_RECOVERY_COPY_PINNED`
(kept in the header, append-only), and a copy named for a recovery goes over every sector of the plan.

**Note (2026-12-06):** the journal's removal is `journal_writer::close(remove)`, which deletes the file only when
`remove` is set and no unfinished journal of the module was found at the start. A flash or restore asks for it at
its end only before its first erase was offered (canceled clean, or refused after the journal was written); a run
past that point, a recovery and a clean write all keep the file, state `done` once the run ended written or
recovered. The `flashed` second is cut, so a kept journal no longer owes that to it.

**Note (2026-12-11):** the part-written hold is dropped: commercial tools never lock a person out over a file on the PC. A `writing` journal holds nothing; it records before the first `34` the VIN, the module's part and hardware numbers and name, the plan's ids and the images' SHA-256.
A car finds its own journal by the VIN any module reads, else an unread VIN's, never another car's (car A's never refuses a flash on B). With no VIN and another car's
journal, a recovery waits (`TOO_SOON`) while one may come, then refuses: a bricked engine ECU's journal is picked from `ecuio_session_get_recovery_candidate` with `ECUIO_OPERATION_RECOVER_CANDIDATE`,
writes only the journal's image or own restore, and ends IDENTITY_UNMATCHED, nothing erased, unless the bootloader answers a pinned id (the plan's boot ids but software ones) and all alike; EcuTek and Cobb likewise pick by hand and write stock only.
`ecuio_journal_count`/`_get` read a folder's journals with no session (Home names an unfinished flash with no car), skipping what doesn't read; `ecuio_journal_export` copies one with its image, by hash where it has one, for a bench flash. Both only read the folder.

**Note (2026-12-14):** a dfi=00 flash is read back. Once the module's check passes, core reads every written sector of a
`dfi=00` step again through a read the plugin declares for the module (a dump plan's `23` or `35` step in the programming
session at the flash's level, since the run is already there) and compares it byte for byte with the image. A differing
byte, a refused or unanswered read, or a wrong answer ends RECOVERY_NEEDED with the first differing or unread address
in the words; the module is held and the journal stays `writing`. Only a run whose every written sector was read back
equal sets `ECUIO_OPERATION_CHECK_READ_BACK` (the phase stays VERIFYING meanwhile); a plugin that declares no such read keeps the `31` check as the
verification, without the bit. Past the check the gate passes reads of the run's sectors alone, so a read stays inside the memory map's flash
ranges and out of boot (ADR-0072); `WireInMap` covers the reads. `FlashSequence.tla`
adds the read-back and a block the module takes wrong while its check passes; TLC proves `WrittenIsWhole`. Constant
change: `ECUIO_OPERATION_CHECK_READ_BACK` 0x400000, new.

**Note (2026-12-16):** the CLI shows a phase row from the state it polls, so an erase or write that ended between two polls (a fast fake DLL) left no row. Two sticky checks, `ECUIO_OPERATION_CHECK_ERASED` 0x800000 and `ECUIO_OPERATION_CHECK_WROTE` 0x1000000, rise when the run is past each phase and stay; the CLI prints the missed row before the phase it sees. Both are new and not warnings.

**Note (2026-12-16), one cancel rule (owner's decision):** `ecuio_session_operation_cancel` is the same call as `ecuio_session_operation_cancel_clean`. Before a flash's or a restore's first erase it cancels as before; from the first erase until the write is whole and checked it does nothing and returns `ECUIO_ERR_IN_USE`, where it used to stop the flash and leave the module held, RECOVERY_NEEDED; once the write is whole both calls cancel again, so the ignition-off question can be ended. The gate is the run's own: a recovery canceled before its own first erase leaves the module as it found it, held, its journal still `writing`. No front end called it, so the CLI, the app and Python already kept to "cancel only before the erase"; a host calling the C ABI now does too. `FlashRecovery.tla` has one `Cancel` action for both calls, `FlashSequence.tla`'s `Cancel` stops before the first erase, and both check `CancelBeforeFloor` (a canceled run sent no erase). Constant change: none. **Note (2026-12-19), every stop a person or the OS sends keys on the first erase's sending:** the front ends judged the floor by the phase (`havne-cli`'s Ctrl+C, the app's write guard) or by the erase's answer (Python's terminate signals), so a stop in the first erase's 11 s of `78`s ended Python's process with the erase out, and one in the window before the erase was held where it could still stop clean. `ECUIO_OPERATION_CHECK_PAST_FLOOR` is set while `ecuio_session_operation_cancel_clean` would refuse, read live from the gate (which passes as the erase is offered, and stays passed if the link takes no offer); each front end asks `cancel_clean` itself before it stops or closes, so a stop cancels before the erase or is held past it; a set check, polled, only ever holds early (`havne-cli` latches its hold on it; the app shows its notice by it). The app no longer offers "Disconnect anyway" or "Quit anyway" past the floor (12-17: Cancel until the first erase, the same on the app, the CLI and Python): Disconnect and a window close say the write runs to its end and close nothing; the reference tool offers no cancel during a write. `havne-cli` takes a hang-up (`SIGHUP`, a closed terminal or a dropped ssh session) and `SIGQUIT` as Ctrl+C in every command, so a write holds them past the floor; Python's session holds `SIGHUP` and `SIGQUIT` with `SIGTERM` and Ctrl+Break, and with a run going asks it to stop and raises `SystemExit`, so the close waits past the erase (a session made on the main thread, the signal at its default). On Windows a closed console is still ended about 5 s later by Windows. `FlashRecovery.tla` checks `ClearBitCloseIsClean` (a close with the check clear strands no module this run wrote; mutant `hold-bit-at-erase-answer`). Constant change: `ECUIO_OPERATION_CHECK_PAST_FLOOR` 0x2000000, new.

**Note (2026-12-15), a held end's words and the close after a recovery:** a held end (RECOVERY_NEEDED, CHECK_FAILED, a recovery that stops before its erase) says, before its cause: "keep the ignition on, don't disconnect the adapter or battery, don't start the engine: recover now" (HP Tuners' and Cobb's failed-write advice), and so does the module's recovery report. The words are core's, so the app, `havne-cli` and Python say the same, and recovery is the one action offered: core refuses any other run on a held module, the app's card shows only Recover while it is held and its question turns into the recovery's, and the CLI names `havne-cli recover`. Nothing is retried on its own and a held module still gets no traffic. A recovery or a restore that wrote and read back every sector ends with the plan's ignition-off close as a clean flash does (writes.md, the 2026-12-14 notes): the session set the same codes whichever image it wrote. A module's unasked frames during the key-off polls (a `41 05` flood, which the reference tool took for an answer) are no answer to a `10 01`: only a `50 01` or a `7F 10` counts.

**Note (2026-12-16), the close of a flash that didn't write:** a flash or restore that ends past its `10 82` burst and before its first erase, by a cancel, a refusal or a fault, gets the ignition-off close too (writes.md, the 2026-12-16 note), so its codes are cleared as a written flash's are. A held end still gets none.

**Note (2026-12-16), the sticky checks are latched, a recovery quiets first, a whole write can be canceled:** `ECUIO_OPERATION_CHECK_ERASED` rises when an erase is answered `71` and `ECUIO_OPERATION_CHECK_WROTE` when the module takes a block (`76`); both then stay to the run's end. A first erase refused or unanswered, a cancel before the erase, a journal that can't be written and a recovery with no sector left end with neither. A recovery of a helper flash sends its `10 82` burst first whatever its idents, then `10 02`, `27`, the boot ids and the helper: a module locks again on a repeated session request (ISO 14229-1), and the unlock comes after the burst that would lock it again, so the module still takes the helper's `34`. `ecuio_session_operation_cancel_clean` is refused `IN_USE` from the first erase until the write is whole and checked, and passes again once it is, so a front end can end the ignition-off question after a whole write (writes.md, the 2026-12-13 note: a module silent from the first poll waits for a cancel). `FlashSequence.tla` models the burst as its own request, the module dropping its unlock and its helper on it and taking a helper download only in an unlocked programming session, so `RecoveryEnds` fails under the mutant `burst-after-unlock`; `CloseCancel` is the clean cancel at the question. `FlashRecovery.tla` latches both checks in its run, and `EndsTellTruth` says an end that wrote nothing shows neither (mutant `checks-from-place`). Constant change: none (`ECUIO_OPERATION_CHECK_ERASED` and `_WROTE` keep their values).

**Note (2026-12-16), a flash request's wait and the keep-alive, matched to the reference tool's capture:** every flash request (the erase, `34`, each `36`, `37`, the check) waits for its first answer as a dump's read does: the module's P2* from its `50 02`, else 2.5 s (writes.md, the 2026-12-10 note), and a `78` then waits as before. It waited 100 ms, and the capture's helper answers a `36` 67 to 92 ms after it is sent, so one late answer held the module. The functional `3E 80` goes only between a block's answer and the next `36`, never while a flash request is out and never before a sector's first block or after its last (the last `76` moves the flash to its `37`): the reference tool sends all of its keep-alives there and none through its 11 s erase or its last `37`. A block's answer is its `76`, or a refusal the flash waits out before sending the block again (a `21`'s gap, a `92` or `93` pause): the module has answered, and a pause can outlast its S3. In a flash the next keep-alive comes a period after the one that went, so no catching-up burst follows a long wait; a dump's cadence is unchanged. The engine's own `3E 00` waits too while an unanswered write is not yet taken, so the run judges the silence, and holds the module, before anything else is sent. `FlashSequence.tla` is unchanged: a request that times out is already one of its steps.

**Note (2026-12-18), a flash over a part-written module (owner's decision):** a flash over its module's unfinished journal runs as that journal's recovery with the image the person chose, where it was refused `IN_USE`; the 2026-12-15 note's "core refuses any other run on a held module" and "the app's card shows only Recover" now except a flash. Commercial tools flash again, and recovering first cost two whole writes. The run keeps every gate of a recovery: the bootloader held to the hardware ids the journal holds, the plan's ADR-0072 map and hardware binding, the power and key conditions, the floor and the ignition-off close. A plan of any plugin goes where its sectors hold every one the journal names, else it is refused before anything is sent, and a plan other than the journal's holds every id it binds to the list, read now or journaled (`hardware_bound`), before its first erase; before the first erase the journal names that plan, its images and the own restore, so a second stop recovers to the newest choice. The same plan's images go on from the written sectors where the plan is overwrite-safe. An explicit recovery still needs the plugin and plan that began the journal; a journal that doesn't read still refuses `IN_USE`; another car's journal is still not found; a restore over a held module still runs with `ECUIO_OPERATION_RECOVER`. With the VIN read, a flash finds the car's journal, else the unread VIN's, as a recovery does. The flash ends RECOVERED and lifts the session's hold. `havne-cli flash` says once that it goes on as the recovery and refuses an unreadable journal before its confirmation; the app's card offers Flash beside Recover and asks the recovery's power checklist. `FlashRecovery.tla` models it as `StartRecovery`'s `ReflashChoices` (mutant `reflash-keeps-journal-image`). Constant change: none.

**Note (2026-12-20), a flash of any file that fits the plan (owner's decision):** a flash writes the person's own file as well as the plan's images, as commercial tools check a file against the module's definition (its memory map and ids) and never pin an image to it. `ecuio_session_operation_flash_file` (appended) takes a path and the SHA-256 the person gave: core reads the file whole, refuses it unless it holds the plan's ranges end to end exactly and hashes to that SHA-256, and sends those same bytes, so a file outside the ranges or changed since it was picked is refused before anything is sent and no journal is written. It runs as a restore of a raw file does (journaled by path and SHA-256, recovered by the journal's file or any other that fits), to any flash plan, the plan's `"restore"` no longer needed for a raw file; over the module's unfinished journal it runs as that journal's recovery, as the 2026-12-18 note's flash does. Plan images become optional stock picks: a flash plan whose downloads name no file loads without `"restore"` and takes a file alone (`ECUIO_OPERATION_FLASH_RESTORE_ONLY` still marks it). What binds the write is the module's ADR-0072 map and hardware id, read before the first erase (IDENTITY_UNMATCHED, nothing erased, on a hardware id the map doesn't list), never the file's identity, so a raw image goes on a car's bus when it is held to a SHA-256 its person gave: the app (hashed at the pick), `havne-cli` and Python start every raw file, a restore's and a recovery's too, through this call, and `ecuio_session_operation_restore`'s raw file with no hash stays off a car's bus. The person's own restore file goes beside the flashed one, by its own path and SHA-256, journaled by that SHA-256. A raw file raises `ECUIO_OPERATION_CHECK_IDENT_MATCHED` where the module answered an id the run compared (the map's, or a recovery's pinned boot id), and `ECUIO_OPERATION_CHECK_IDENT_UNCHECKED` where it answered none. Every other gate stands: the map and `NoProtectedWrite`, the boot ranges, the floor, the journal and its image SHA-256, cancel only before the first erase, the ignition-off close and the part-written hold. The confirmation of a person's file (`ECUIO_CONFIRM_RESTORE_FILE`) adds core's line that the image is their own, checked against the plan's ranges and the module's hardware, not by what it holds. `havne-cli flash --file <path> --image <sha256>`, Python's `flash(file=, sha256=)` and the app's Flash (a file picked on the desktop) take it; the own-restore file's warning that it went back only where no car is on is cut. `FlashRecovery.tla` adds the file's reflash over a writing journal (`FileReflashChoices`; mutant `file-reflash-keeps-journal-image`). Constant change: `ECUIO_CONSENT_LINE_OWN_FILE` 51, new. The VIN binds no restore or recovery either (owner's rule): a copy whose record holds another car's VIN was refused before a restore ("was read from another car"), and a copy holding a VIN was refused NOT_IMPLEMENTED on a car link while the car's VIN was unread, for a restore and a recovery alike. Both refusals are cut: the copy is bound by the plan's hardware ids and the map's DID (ADR-0072's 2026-12-15 notes), as any image is. The journal still keys by the VIN where it was read. **Note (2026-12-20), a VIN read after a flash places its journal:** a flash or recovery run before the car's VIN was read keeps its journal under the unread VIN's name while the car's own stays under its key, so the car's next session could recover the older of the two first, or offer one that a later whole write had made stale. Every part-written journal of a module is found on the next session to its car whenever the VIN was read, and no flash or recovery waits for the VIN or is refused over it. The session that ran past a journal's floor under the unread VIN knows it is this car's: at its close, with the VIN read by then, the journal moves under the car's key (`journal_place`, written whole there, then the unread VIN's file removed), so the next session finds it as the car's own. It stays where it is when the car's own is newer, or is unfinished and this one isn't a whole write of every sector it names; then both are kept. Nor does it move where a run under a key went past its floor on the module after it: that later write is the module's newer record, and a journal that says done never covers a part-written module's record. A journal the session found there but never wrote past its floor never moves, since it may be another car's, and neither does one another session recovered since (its start time must be the one this session wrote past the floor, and its recovery count no higher than this session's last run on it gave it, so a later recovery of the session's own that stopped before its floor still places it). With the VIN read, the car's unfinished journal is offered first, then the unread VIN's in the same session once the car's is recovered (it was hidden until a new session). While another of the module's journals is unfinished (any key's, a candidate's too), a recovery writes every sector its journal names, never going on from the written ones of an overwrite-safe plan: the other run may have written over them since. An unread VIN's journal another session made is still recovered as the car's only by the 2026-12-11 rule and is shown on Home as "A car whose VIN wasn't recorded" with when, what and how far it wrote. Rejected: rekeying every unread VIN's journal to the first VIN read (it may be another car's); keying journals by the module's identity (two cars' modules of one part answer the same ids, and a module in its bootloader answers few). `FlashRecovery.tla` models one car's journal at one path and is unchanged. Constant change: none.

## ADR-0068: A model-checked spec of the flash journal and its recovery

**Status:** Accepted.

**Context:** The flash journal and its recovery are where a mistake leaves a module that will not start. The rules
are about states and timing: what the journal says at each step, which request moves the floor, what a cancel, a
close or a failed journal write does at each point, and which file a recovery may send. Tests pin the cases
someone thought of; a model checker walks every interleaving of a bounded model.

**Decision:**

- `verification/tla/FlashRecovery.tla` models one module's flash, journal and every recovery, with a README table
  that maps each action to code. It covers the journal on disk and its writer thread (which may fail), a flash from
  a copy or a raw file, recoveries by the plan's images, the pinned file, the journal's own file or any other
  file, each request answered positive, refused, `78` or not at all, a cancel, a clean cancel racing the first
  erase, a close at any step, and the file at the journaled path edited, removed or replaced.
- TLC proves: `WritesJournaledFile` (a recovery from the journal's file never writes while its SHA-256 differs
  from the journal's), `SendsJournaledImages` (no erase, `34` or `36` unless the journal says writing and names
  the images), `EndsTellTruth` (WRITTEN or RECOVERED only when the module holds the images whole; "nothing
  written" only when the run changed nothing), `JournalCoversPartWrite`, `RunsEnd` (under weak fairness) and
  `FileAtHandAdvisory`.
- Assumptions: `ECUIO_RECOVERY_FILE_AT_HAND` is advisory, judged by size and last write, and a replaced file with
  both unchanged is reported wrongly (the recovery hashes the file and refuses it). A run's `sent` marks an erase
  or `34` the adapter took; a refused erase may still erase, so the hold, a recovery's put-back journal and the
  close's verdict key on `sent`, not the gate. Other refused requests leave the module as it was; a module
  answers `78` a bounded number of times; one session holds a module's journal at a time. Bounds: two sectors,
  one block per sector, three runs for safety and two for `RunsEnd`.
- `scripts/tla_check.sh` fetches a pinned tla2tools.jar, checks its SHA-256, runs both configurations, then each
  mutant under `verification/tla/mutants/` (a one-change spec that must break the property its first line
  names). CI's `tla` job runs it for a pull request labeled `safety`, on pushes to main and on deep runs.
- A change to the flash machine, journal, recovery or close verdicts (`operation/operation_flash.h`, `request/request_flash.h`,
  `core_operation_flash.cpp`, `operation/operation_journal.*`, `core_recovery.cpp`, `ecuio_operation_closed`) updates the
  spec and the README table in the same pull request, or the description says why the model is unchanged.

**Why:** Two reviews of this code went through several rounds of hand-traced interleavings. The spec writes the
flow down and lets a reviewer ask TLC about a new interleaving. It abstracts (one module, no identity reads, no
closing steps beyond the verdict), so a bug in what it omits or in the code-to-action mapping passes TLC. Refused:
more unit tests (they pin the cases written down), a property-based test of the C++ (samples, where TLC covers
every state), and TLC on every pull request (the `safety` label marks the ones that need it).

**Note (2026-12-10), ADR-0066's gates:** core holds what reaches the module, not the plugin's claim. A flash declares its bootloader's memory, `"boot"` (1 to `ECUIO_PLUGIN_MAX_BOOT` ranges; `boot_count`, `ecuio_plugin_operation_boot`), and the hardware ids those ranges hold for (`"values"` on each hardware ident; `value_count`, `ecuio_plugin_operation_ident_value`). Core has no default region: boot layout differs by chip and ECU. The loader refuses a boot range that is empty, wraps, meets another, a sector or an image, or doesn't fit every image's address bytes, and a flash with no listed hardware id. Before the first erase the module's answer must be listed, byte for byte; a recovery whose bootloader answers none takes the one its journal recorded, else `ECUIO_OPERATION_END_IDENTITY_UNMATCHED`. A gate decodes every erase, `34`, `36`, `37` and check from its own bytes at the ALFID's width and holds it to the run's sectors (each the plan's, clear of boot), the sector whose erase was answered, the `74`'s window and the last `76`; a refusal stops the run before the frame goes out (`ECUIO_OPERATION_END_OUTSIDE_PLAN`, or RECOVERY_NEEDED once an erase went). A raw image stays the images end to end, so it holds no boot byte. Constant change: `ECUIO_OPERATION_END_OUTSIDE_PLAN` 21, `ECUIO_PLUGIN_MAX_BOOT` 4, `ECUIO_PLUGIN_MAX_IDENT_VALUES` 16, all new.

**Note (2026-12-10):** `FlashSequence.tla` models the UDS sequence beside the journal: `10 02`, `27`, the checks with the hardware match, the journal, erase, `34`, `36` and `37` for each sector, the check routine and `11 01`, with power loss, an adapter drop, `78`, a timeout, a wrong reply and a cancel at every step. Requests may name any address at either ALFID width, a counter ahead or a claim reaching boot, so the gate is the only guard. TLC proves `NoBootWrite`, `EraseAfterChecks`, `NoBlockPastUnacked`, `ResetAfterCheck`, `InterruptedRecoverable` and `RecoveryEnds`, each broken by a mutant (`NoBootWrite` by two: the boot test, and the plan's address in place of the wire's). Assumptions: a module's hardware id never changes (the journal path takes the first run's match for the same reply ID), and a session entry ends any transfer. Each spec's header holds its action-to-code table (the README was cut); `tests/core/operation/test_flash_sequence.cpp` walks every fault at every request through the gate. `scripts/tla_check.sh` checks each `X.cfg` and `XLive.cfg` against `X.tla`.

**Note (2026-12-13):** ADR-0072 moves `"boot"` and the identifier's `"values"` into the manifest's memory map;
`scripts/tla_check.sh` checks each `X*.cfg` against the spec whose name it begins with.

**Note (2026-12-17), the models take the steps core takes:** a TLC pass speaks for core only where each action is a step core takes, so both headers map every action to its function and name what they leave out. `FlashSequence.tla` closes as the ignition-off close does: the wake gives up 30 s on (`CloseGiveUp`; nothing is asked or cleared when the module never answered), the plan's closing routine goes before the leave alone (`closing_skip` wants the own session entered) under the wire gate, a refused routine skips every later step, and the cancel is read at the prompt alone. A first flash judges its ids before its burst, so an unmatched one sends no burst, `10 02`, `27` or `11 81`; a recovery with no boot ids is judged right after its burst; only a helper plan bursts. `FlashRecovery.tla` writes every sector, as `flash_select` does. TLC proves `CloseEndsWhenSilent` (the give-up is strongly fair: the 30 s always pass) and `UnmatchedFirstSendsNothing`; `FlashSequenceRoutine.cfg` checks the routine over one run, as two runs exceed the CI job's time. Not modeled: a plan without the ignition-off close, leaves other than `functional_reset`, the journal's VIN key and candidate pick, and in `FlashSequence.tla` the view's phase bits. `KeyOffIsReal` rests on fewer than `KeyOffPolls` polls lost with the key on, as core judges the key off after that many unanswered in a row.

## ADR-0072: The module's memory map: an allow-list core holds every write to

**Status:** Accepted.

**Context:** The worst failure of a flash is an erase or a write reaching the bootloader: the module then needs
removing and a repair shop. ADR-0066's gates (the 2026-12-10 note) decode every erase, `34`, `36` and `37` from its
own bytes and hold it to the plan's sectors, clear of the plan's `"boot"`. Four gaps remain. A boot region left out
of `"boot"` (it may sit anywhere and be split, by chip maker, car maker and use) is writable, since only what is
listed is protected. A kernel read's helper is downloaded by `34`/`36` to the `ram` its plan names, checked against
no boot range, and its start routines may name any id. A chip erases whole physical blocks, so a sector that shares
one with boot erases boot whatever the request says. And the ranges are a plan's, while the boot region is the
module's: two plans for one module may say two things.

**Decision:**

- **An allow-list.** A manifest declares each memory map once, top-level (`"memory"`): an `id`, the identifier
  (`"did"`) and the values it holds for (the ident's `"values"` move here; the DID may be any role's, since a
  module may answer no hardware number), its erase routine ids, how an erase names its sector
  (`"erase_record"`: `"alfid"`, or `"address_size"` with no ALFID at the plan's widths), and its ranges, each
  `boot`, `flash` (with its `erase_unit`) or `ram`. Every byte no range names is protected, as `boot` is. Boot is
  still declared, as a second statement: the loader refuses a map whose `boot` meets a `flash` or `ram` range, a
  range that is empty, wraps or meets another, a `flash` range whose bounds aren't whole erase units, and a map
  with no `boot` or more than `ECUIO_PLUGIN_MAX_BOOT` (a flash's `boot_count` keeps that bound). Core has no
  default map.
- **Where it comes from.** The plugin manifest only, under its fingerprint and consent, bound to the module by the
  map's identifier, read in the extended session before the plan's own (a kernel read too) and before the first
  floor-moving request (no listed value, IDENTITY_UNMATCHED, nothing sent). Every
  write-class plan and every kernel read names its map (`"memory"`); the loader refuses one that names none. A
  plan's `"boot"` stays readable (`ecuio_plugin_operation_boot` returns the map's boot ranges).
- **The refusal points.** At load: a plan's sector not wholly inside one `flash` range, or not whole erase units of
  it; a helper's `ram` not wholly inside one `ram` range; a kernel start routine that is one of the map's erase
  ids; any plan's closing routine (a dump's too, which names no map) that is one of any map's erase ids.
  At a run's start (first run, resume and recovery alike): each sector the run (or its journal) names must be the
  current plan's and pass the load checks again, else OUTSIDE_PLAN before any request. On the wire, before the frame
  goes out: an erase is a `31 01` with one of the map's erase ids whose option record is exactly the map's record
  (an ALFID, address and size, or the address and size alone) naming a chosen sector at the plan's widths (no
  option, a block index or extra bytes is refused); a `34` names exactly the sector whose erase was answered `71`,
  or for a helper exactly its download, inside its `ram` and one of the map's ram ranges; each `36` has the next
  counter, fits the `74`'s window and keeps the bytes sent within the open range, so a block's address is the
  range's start plus the bytes already acknowledged; `37` only at the range's end. Outside a flash's gate no
  request with an erase id goes out, and `3D` is never sent.
- **A mismatch mid-transfer** stops the run before the frame goes out, with no retry, re-erase or reset: the
  module stays in its programming session, no leave is sent, the journal stays `writing`, and the run ends
  RECOVERY_NEEDED once an erase was sent (OUTSIDE_PLAN before). Only a byte-identical resend after a `78` or a
  timeout passes.
- **ABI** (append-only): `ecuio_plugin_memory_map_t` (`struct_size`, `flags` `ECUIO_MEMORY_ERASE_BARE`, `id[32]`,
  `did`, `value_count`, `range_count`, `erase_count`, `reserved`), `ecuio_plugin_memory_range_t` (`struct_size`,
  `kind` `ECUIO_MEMORY_BOOT` 1, `ECUIO_MEMORY_FLASH` 2, `ECUIO_MEMORY_RAM` 3, `address`, `bytes`, `erase_unit`,
  `reserved`), getters by index for maps, ranges, erase ids and values; `ecuio_plugin_operation_t.reserved[0]`
  becomes `memory_map` (the map's index plus one). New ends reuse `ECUIO_OPERATION_END_OUTSIDE_PLAN`. Constant
  change: `ECUIO_PLUGIN_MAX_MAPS` 4, `ECUIO_PLUGIN_MAX_RANGES` 16, `ECUIO_PLUGIN_MAX_ERASES` 4, the three kinds and
  `ECUIO_MEMORY_ERASE_BARE` 0x1, all new.
- **The model.** `FlashSequence.tla` takes a split boot, unlisted bytes, a `ram` range and erase units wider than
  a request (an erase clears every unit it touches); a rogue plan or journal may name any range, and a helper
  download is a write. `FlashRecovery.tla` adds a journal whose sector the current plan no longer holds or which
  now meets boot. Both prove `NoProtectedWrite`:
  `\A a \in Addr \ (FlashRanges \cup RamRanges) : mod.mem[a] = Init[a]`, with
  `WireInMap == \A q \in Sent : q.kind \in {"erase", "34", "36"} => Span(q) \subseteq Allowed(q)`,
  `Allowed` the chosen sector for an erase and a flash `34`/`36`, the helper's `ram` for a helper's. Mutants, each
  breaking `NoProtectedWrite`: the deny-list (unlisted bytes writable), no erase-unit check, the plan's address in
  place of the wire's, an ungated helper download, a journal sector unchecked at recovery, an erase id let out
  of the gate.

**Why:** a deny-list fails open on an omission, and an omitted split boot fragment is the mistake most likely;
an allow-list fails closed, and declaring boot too means one mistake must be made twice to pass. One map per
module and hardware id rather than per plan gives every plan one region to be held to, a helper's download
included. A separate module profile was refused: written by the same author it adds no independence, it would
need its own fingerprint and consent, and Havne keeps no layout database of its own. Block-index erases were
refused rather than mapped: an explicit address and size is the one form core can check. Stopping on a mismatch
without retry is the simpler rule; the module is held and recovery takes it from the journal.

**Assumptions:** the map's erase units are the chip's; a module erases no more than the units its request
touches; a helper's own code is the plugin's (core holds what it sends, not what the helper does once started);
the hardware id names the layout.

**Note (2026-12-15), a restore binds by the map's DID:** a restore on a car link matches the copy to the module by
the plan's hardware ids, each held in the copy under the plan's role, and by its map's `"did"` under any role the
plan or the copy gives it (a dump plan and a flash plan may name one part number's role apart); a plugin that binds by a part number (`F112`, say) had no hardware id in common and was
refused. A part number stays the same under a custom calibration, so the original goes back over a custom flash. A
calibration id changes with every calibration written and is never a binding (a map bound by one refuses its own original, failing
closed); the VIN (`F190`) and a serial (`F18C`) never bind, whatever the map says. The copy's size is then held to the plan's ranges and the confirm asked,
as before. Constant change: none.

**Note (2026-12-15), a recovery binds by the map's DID too:** a recovery the bootloader answers no plan id for is
placed by its journal: a hardware or base id journaled under the plan's role, or the map's `"did"` under any role,
at a value the map lists. A journal whose only binding was a software-role part number (`F112`) was refused
IDENTITY_UNMATCHED; a journaled value the map doesn't list still is. The VIN and a serial never bind, as for a
restore. A journal of an unread VIN is still recovered only where the bootloader answers a pinned id.

**Note (2026-12-14), a flash through a helper:** some bootloaders erase and write only through a helper the tool
downloads to RAM and starts first (a commercial tool's capture: `10 82`, `10 02`, `27`, `34`/`36`/`37` to RAM,
`31 01` start, then an address-and-size erase of each sector, the writes, the check, and a functional `11 81`).
A flash may now carry a `"kernel"` (`"stays": true`) whose two steps, the download and the start routine, come first
in its steps, one grammar with a kernel read's; its images follow. The run is ident, quiet, `10 02` and `27`, the
helper through `wire_ok`'s helper gate, the start, the journal's `writing`, then the flash's gate as before. Once an
erase went, `wire_ok` withholds any `34`, `36`, `37` and any start routine, so nothing is downloaded or started
again past the floor. A failure before the erase ends as the existing pre-floor end, the journal never having said
`writing`, and the leave runs (the application is whole; the helper sits in RAM). A failure after it holds the
module: no leave, no reset, no keep-alive, no clear, no read. A recovery replays the whole entry: quiet, `10 02`,
`27`, the helper downloaded and started again (it never survives a restart), then the journal's sectors; it is
proved on the desk fake only. The new leave `"functional_reset"` (a flash's alone) sends the suppressed `11 81` to
every module once the check passed, then waits for the module's restart as `"routine"` does. The check's pass bytes
are a prefix (`"10"` passes a `71 01 <check> 10 02`). Load refusals: a kernel whose two steps don't lead, `"stays"`
false, a start routine that is the flash's check or one of the map's erase ids, and a helper window outside the
map's `ram` ranges (which meet no `flash` range). No VIN binds the recovery beyond the journal's own rules.
`FlashSequence.tla` gives the module a helper flag that every reset, session entry and power loss clears, without
which an erase or a write is refused, and proves `HelperBeforeFloor` and `PreFloorClean`; `FlashRecovery.tla` puts
the helper before every run's erase and proves `RecoveryCompletes` (`FlashRecoveryLiveClean.cfg`). Mutants:
helper-after-floor, start-id-is-erase, recovery-skips-helper, reset-before-check, prefloor-fail-marks-writing.
Constant change: `ECUIO_OPERATION_FLASH_HELPER` 0x8 (derived, `ecuio_plugin_operation_flash_t.flags`) and
`ECUIO_OPERATION_LEAVE_FUNCTIONAL_RESET` 4, both new; no struct grows. A flash's `step_count` counts the helper's two
steps, `image_bytes` the images alone, and `ecuio_plugin_operation_kernel` answers for it.

**Note (2026-12-15), the helper that starts is the plan's blob, whole:** the start routine jumps into RAM with the
module unlocked, the one request whose effect the map cannot bound, so `wire_ok` now holds it to the fingerprinted
bytes, for a flash's helper and a kernel read's alike: each helper `36` carries the blob's bytes at the acknowledged
offset (a byte-identical resend passes); a `31 01` with one of the kernel's start ids goes out only while the gate
holds a whole download, its `37` let out with every byte acknowledged and answered `77`; a `10`, an `11`, a new `34`
or the run's session entry voids that. A refusal is the existing outside-the-plan end, before the frame goes out, so
before the floor; first run, resume and recovery go through the same gate. `FlashSequence.tla` makes the helper
window a plan claim held to the map's ram (`HelperInRam`), lets RAM hold the helper only until a session entry, reset
or power loss, and lets a start on RAM that does not hold it write any address; mutants start-before-download and
helper-window-by-plan break `NoProtectedWrite`. `FlashRecovery.tla` is unchanged: it abstracts the helper as one
step before each run's erase. Constant change: none.

**Note (2026-12-17), a helper flash's end words:** a flash through a helper is never read back: its plugin's only read
is a kernel read, which `verify_step_for` skips, so `ECUIO_OPERATION_CHECK_READ_BACK` never rises, and the reference
tool reads nothing back either (owner, 2026-12-16). Its check routine answers its pass bytes at once, the same after a
run that wrote nothing or a cancel, so the pass verifies nothing. A WRITTEN or RECOVERED end without the bit now says
the sectors were written and the image wasn't read back (`havne-cli`: "every sector written; the image wasn't read
back"; core's words: "written, not read back"); a flash that was read back keeps "and the module's check passed".
Words only: no wire, end or constant change.

## ADR-0081: Recovering a module another tool left part-written

**Status:** Accepted as a design; nothing of it is built. Built, it amends ADR-0072's "Where it comes from" for this entry alone (the binding identifier is settled inside the plan's session, as a journaled recovery's is, and may be one a person typed); every other gate of ADR-0066 and ADR-0072 stands.

**Context:** Havne recovers only a flash it journaled. A module another tool left part-written has no journal and sits in its bootloader: it answers, and refuses the default session's reads (ADR-0080 names it, read only). A first flash reads its identifiers before its own session and ends there; a recovery takes its file, its sectors and, where the bootloader answers no id, its hardware id from a journal. The bootloader may also refuse the plan's session or unlock. No car comes nearer a brick: a write under another module's map, or one that reaches boot, leaves nothing to recover over the diagnostic port.

What commercial tools do (their own pages, 2026-12-22): none proves the module's identity where its bootloader says too little. EcuTek's tool "might not be able to recognize automatically the ECU", so the person selects the vehicle by hand and programs a stock ROM, never a tuned one, after the battery's negative lead was off. Hondata's shows the ECU in recovery mode (no engine run, still programmable) and takes any calibration, then ignition off and on. Cobb's handheld knows only its own interrupted install and offers Recover alone, with a charger and the ignition on. VersaTuner offers a recovery flash to stock after the battery was off. HP Tuners says to keep power on and write again (the 2026-12-15 note above). A car maker's dealer tool that can't identify the car opens a manual entry mode: the technician types the engine ECU's number from its label. The pattern: a person names the module, the tool writes a whole known file, the power stays steady.

**Decision:**

- **In its bootloader, as core judges it.** The entry (a recovery with no journal) starts as a first flash does: the plan's binding identifiers (the map's `did`, the plan's hardware ids) asked before the plan's session. An answer rules: a listed value settles the id by a read, an unlisted one ends IDENTITY_UNMATCHED with nothing more sent. The module is in its bootloader when it answered at its reply ID in this run (a `7F` is an answer) and gave no binding identifier: the session or every read refused or unanswered. A module that answers nothing ends the run; no entry recovers a silent module. ADR-0080's verdict is the cue that offers the entry and gates nothing.
- **The id there.** The run enters the plan's own session as a journaled recovery does (a helper plan's burst, `10 02`, `27`) and settles the id before the helper's download, by the one way its plan declares. A boot read: an identifier marked `"boot"` that is the map's `did` or holds listed values; listed settles, unlisted or unanswered ends IDENTITY_UNMATCHED, and no typed id is taken (the plan's word on this bootloader failed). Else a label: the plan says its bootloader answers no id and which identifier the module's label prints. The person types it from the label; core takes it only where it is, byte for byte, a value the map lists and the module answered no binding identifier in this run. Among a format 4 plugin's several maps a typed id picks the one map that lists it only where that map states marks and the file holds one (ADR-0077), so the label and the file agree. A typed id never overrides or completes a read; a map whose values aren't printable text takes none; a front end shows no list to pick from. With none typed the run ends IDENTITY_UNMATCHED, its words asking for the label's id.
- **The run from there is the plan's flash, unchanged.** The journal is written and says `writing` before the first erase, naming the file by SHA-256, the id and how it was settled (`read` or `confirmed`). Every sector of the plan is written, never going on from what the module holds. ADR-0072's map and gate hold every request, the boot ranges are the map's, cancel passes only before the first erase, a declared read-back runs, and a whole write ends RECOVERED with the ignition-off close. A stop before the first erase leaves the module as found and the journal no longer `writing`, the entry open again. Past the first erase, or where that journal write failed, the module is a journaled one and the 2026-12-18 and 2026-12-20 notes recover it. The entry is refused where the module has an unfinished journal, and for a plan that doesn't declare it: only its author knows the session, level and helper are the bootloader's own.
- **A `confirmed` id is never a read.** Any later run over that journal (its recovery, a flash over it, another plugin's plan) settles the id again as the entry does: by a read, else by the journal's id typed again under a plan that declares the label. An unread VIN's journal is recovered by it where the 2026-12-11 note asks a pinned id, so a module whose bootloader answers none is not left with a journal nothing may recover.
- **The file** is the person's, through `ecuio_session_operation_flash_file`'s checks (read whole, the SHA-256 given, the plan's ranges end to end; format 4's window and marks). Core can't tell a stock file from a tuned one and doesn't try: the confirmation says to write the stock file first, and that a typed id is the person's word.
- **Power and refusals.** The start's words ask for an ignition cycle first (the other tool's session and helper end with it) and steady power; a write's voltage refusal stands. Nothing is timed. A refused session or unlock ends the run before the floor with its code in the words, and the words then say ignition off and on, or the battery's negative lead off, as the tools above do. Core repeats nothing on its own.
- **A plugin's part and core's.** The plugin's: the map and its listed ids, the session, level and key, the helper, the `"boot"` read or the label's declaration with where the label is, and the word that the plan takes this entry. Core's: the judgment above, the typed id's hold to the map, the gate, the journal, the floor, the close and every confirmation's words. Plugins for real modules are handed over privately; the repository ships none, and its simulated ECU's bootloader, ids and key stay fictional.
- **Order of the build.** The simulated ECU and the fake DLL, then a module on the bench. On a car's link the entry answers `ECUIO_ERR_NOT_IMPLEMENTED` until the project's own first car flash and a failed-flash recovery on a bench module have both passed. ABI: appended with the build (the entry's call with the typed id, a check bit for a confirmed id, the journal's field, the plan's keys). Constant change: none.
- **The model.** `FlashRecovery.tla` adds `StartForeign` (memory part-written, no journal), the `"id"` step, a journal's `conf` (its id was a person's word, so a run over it passes the step again) and what no run can know: whether the map lists the module, whether it answers a binding identifier, what its plan declares. A write-class request of any run (the helper's download and start, an erase, a `34`, a `36`) to a module the map doesn't list may reach any address, and a first flash is offered only where the module answers a listed id. TLC proves `IdSettledBeforeWrite` (such a run reaches no write-class step before a listed read, or a listed typed id on a module that answered none under a plan that declares the label) and `NoProtectedWrite` with the label true (`FlashRecoveryForeign.cfg`); `ProtectedButForLabel` with a label that may lie (protected memory is reached only where a silent module's plan takes the label and the map doesn't list it; `FlashRecoveryForeignLabel.cfg`); `NeverLockedOut` (between runs a part-written module's journal recovery or the entry is enabled, whatever ended before) and `JournalCoversPartWrite` from the run's first change. Under weak fairness (`FlashRecoveryForeignLive.cfg`) `RunsEnd` holds for the entry too and `RecoveryCompletes` for the recovery after an interrupted entry, the id typed again; an entry with no fault ending RECOVERED is not a property of its own. The wire gate stays `FlashSequence.tla`'s. Mutants: foreign-skips-id, confirm-unheld-to-map, confirm-where-read-declared, confirm-over-read, confirmed-journal-binds, foreign-entry-needs-no-journal, foreign-writes-unjournaled.

**Why:** The tools' way (a person names the module, a whole file goes on) is kept, and held to what Havne already proves. Typing from the label is the dealer tool's step and makes a person look at the module; holding it to the map's list makes a slip that is no listed value fail closed; a read ruling over it leaves the person's word only where the module gives none. Journaling before the first erase turns the worst module into an ordinary held one after one request. Refused: recovering on a verdict alone (the cues are likelihoods, and no tool does); a pick from the map's list (a guess passes); binding by the file's contents alone or the VIN (a file names a layout, not a module; the VIN binds nothing); a typed id beside a failed boot read; a journaled typed id counted as a read (a second plan would inherit a word given to the first); a recovery plan with steps of its own (a second place for the session and the addresses); a journal made from the other tool's log; a dump first (a bootloader reads nothing).

**Sources:** EcuTek (<https://ecutek.atlassian.net/wiki/spaces/SUPPORT/pages/1114114>); Hondata (<https://www.hondata.com/help/flashpro/ecu_recovery_mode.htm>); Cobb (<https://cobbtuning.atlassian.net/wiki/spaces/PRS/pages/62357753/How+To+Get+Out+Of+Recovery+Mode>); VersaTuner (<https://forum.versatuner.com/forum/viewtopic.php?p=16214>); the dealer tool's manual entry mode (<https://static.nhtsa.gov/odi/tsbs/2020/MC-10180792-0001.pdf>). The reference tool publishes no recovery procedure.

**Assumptions:** the label is the module's (a swapped case or a wrong label passes a typed id, on a silent bootloader under a plan that takes the label alone: `ProtectedButForLabel`); a typed slip that lands on another listed value of one map changes nothing, the map being one layout; the other tool left the bootloader whole; a bootloader that answers an identifier answers its own hardware's; ADR-0072's.

## ADR-0085: A format 4 flash declares its check, and may name a dump plan to read back

**Status:** Accepted as a design; nothing of it is built. Built, it amends ADR-0077's "Services are derived" (the check's id default) and the 2026-12-14 note of ADR-0066 (which read-back a plugin declares); every gate of ADR-0066 and ADR-0072 stands.

**Context:** ADR-0077 lets a format 4 flash leave `check` out, so ISO 14229-1's `FF01` applies and only the `pass` bytes are written. A module with no routine there refuses it, and a module's routine may answer its pass bytes at once, whatever was written (the 2026-12-17 note: a helper flash's check passes after a run that wrote nothing). A lowered flash with no check of its own would end WRITTEN with no word that the module took the image. Nor does every module upload what it holds: a read-back that is required would refuse every module that can't, and one that is guessed would read a range the plan never wrote.

**Decision:**

- **A check is required.** A format 4 flash plan declares one of two, and the loader refuses a flash plan with neither ("`<plan>`: a flash declares no check after the write"), as it refuses any plan of its kind before a request:
  - the **module's check routine**: its id and the `pass` bytes it answers when the image is good, as format 3's `check` and `pass`, now both written for each flash (no default id: `FF01` is not assumed present); or
  - a **helper CRC**: a routine of the plan's helper (ADR-0066's RAM window and start routines) that answers the CRC of each written region, which core compares with the CRC it computes from the file's bytes for that region. A differing or unanswered CRC ends RECOVERY_NEEDED as a failed check does.
- **The check is the verification.** It runs after the last sector and before the close, exactly where format 3's does, and a run that wrote nothing or was canceled never reaches it as a pass. A helper CRC is judged by core's own CRC, never by pass bytes the module chose.
- **`read_back` is optional.** A flash plan may name a dump plan of the same plugin and map in `read_back`, where the module can upload. The loader accepts it only where that plan reads by `read` or `upload` (never a kernel read) and its regions cover every region the flash writes; any other is refused at load. Where named, core reads each written region after the check as the 2026-12-14 note says and compares it byte for byte; only then does `ECUIO_OPERATION_CHECK_READ_BACK` rise. Where left out, the check stays the verification, without the bit, and the end's words say the image wasn't read back (2026-12-17 note). A module that can't upload names no dump plan and loses nothing; no key is `read_back: false`.
- **Both run inside the gate.** The read-back's requests are the dump plan's, passed by ADR-0072's `WireInMap` on the bound map; a helper CRC's start and its answer are the plan's declared requests under the protocol's ceiling. Neither adds a service no format 4 plan could already name.
- **Order of the build.** The loader's refusal and the schema, the simulated ECU's check with a module that passes at once, then `FlashSequence.tla`'s abstraction (the check step before the close; mutant: no check). Constant change: none; the ABI appends the plan's check and its `read_back` name with the build.

**Why:** A flash that ends on a check the module may answer without looking is the one an owner can't tell from a good one; a required check keeps the end's words true, and a helper CRC gives a module with no routine of its own a check core computes itself. An optional read-back keeps what a dump gives where a module uploads and costs a module that doesn't nothing. Refused: a default `FF01` check (a module without it passes or fails by its answer to a request nobody declared); a required read-back (modules that can't upload would be unflashable); a `read_back` of a plan from another plugin (its map isn't this one's); a bit set by a check alone (ADR-0066's CHECK_READ_BACK means the bytes were read).

**Assumptions:** the module's check routine, where declared, looks at what was written (the plugin author's word, shown by a bench run); a helper's CRC code is the author's and runs under ADR-0066's helper gates, and core's own CRC of the file is the reference.
