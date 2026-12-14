# Flash decisions

How a flash runs, what its journal holds and how an interrupted flash is recovered, and the model that checks
that recovery. What a plugin may send, the gates and the closing are in [writes.md](writes.md).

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
  refused `IN_USE` once the first floor-moving request was offered.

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
verification, without the bit. Past the check the gate passes reads of the run's sectors alone. `FlashSequence.tla`
adds the read-back and a block the module takes wrong while its check passes; TLC proves `WrittenIsWhole`. Constant
change: `ECUIO_OPERATION_CHECK_READ_BACK` 0x400000, new.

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
- A change to the flash machine, journal, recovery or close verdicts (`operation_flash.h`, `request_flash.h`,
  `core_operation_flash.cpp`, `operation_journal.*`, `core_recovery.cpp`, `ecuio_operation_closed`) updates the
  spec and the README table in the same pull request, or the description says why the model is unchanged.

**Why:** Two reviews of this code went through several rounds of hand-traced interleavings. The spec writes the
flow down and lets a reviewer ask TLC about a new interleaving. It abstracts (one module, no identity reads, no
closing steps beyond the verdict), so a bug in what it omits or in the code-to-action mapping passes TLC. Refused:
more unit tests (they pin the cases written down), a property-based test of the C++ (samples, where TLC covers
every state), and TLC on every pull request (the `safety` label marks the ones that need it).

**Note (2026-12-10), ADR-0066's gates:** core holds what reaches the module, not the plugin's claim. A flash declares
its bootloader's memory, `"boot"` (1 to `ECUIO_PLUGIN_MAX_BOOT` ranges; `boot_count`, `ecuio_plugin_operation_boot`),
and the hardware ids those ranges hold for (`"values"` on each hardware ident; `value_count`,
`ecuio_plugin_operation_ident_value`). Core has no default region: boot layout differs by chip and ECU. The loader
refuses a boot range that is empty, wraps, meets another, a sector or an image, or doesn't fit every image's address
bytes, and a flash with no listed hardware id. Before the first erase the module's answer must be listed, byte for
byte; a recovery whose bootloader answers none takes the one its journal recorded, else
`ECUIO_OPERATION_END_IDENTITY_UNMATCHED`. A gate decodes every erase, `34`, `36`, `37` and check from its own bytes at
the ALFID's width and holds it to the run's sectors (each the plan's, clear of boot), the sector whose erase was
answered, the `74`'s window and the last `76`; a refusal stops the run before the frame goes out
(`ECUIO_OPERATION_END_OUTSIDE_PLAN`, or RECOVERY_NEEDED once an erase went). A raw image stays the images end to end,
so it holds no boot byte. Constant change: `ECUIO_OPERATION_END_OUTSIDE_PLAN` 21, `ECUIO_PLUGIN_MAX_BOOT` 4,
`ECUIO_PLUGIN_MAX_IDENT_VALUES` 16, all new.

**Note (2026-12-10):** `FlashSequence.tla` models the UDS sequence beside the journal: `10 02`, `27`, the checks with
the hardware match, the journal, erase, `34`, `36` and `37` for each sector, the check routine and `11 01`, with power
loss, an adapter drop, `78`, a timeout, a wrong reply and a cancel at every step. Requests may name any address at
either ALFID width, a counter ahead or a claim reaching boot, so the gate is the only guard. TLC proves
`NoBootWrite`, `EraseAfterChecks`, `NoBlockPastUnacked`, `ResetAfterCheck`, `InterruptedRecoverable` and
`RecoveryEnds`, each broken by a mutant (`NoBootWrite` by two: the boot test, and the plan's address in place of the
wire's). Assumptions: a module's hardware id never changes (the journal path takes the first run's match for the same
reply ID), and a session entry ends any transfer. Each spec's header holds its action-to-code table (the README was
cut); `tests/test_flash_sequence.cpp` walks every fault at every request through the gate. `scripts/tla_check.sh`
checks each `X.cfg` and `XLive.cfg` against `X.tla`.
