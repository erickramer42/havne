# Flash decisions, the model

The model-checked spec of the flash journal and its recovery, and the notes on what it models. The flash sequence,
the journal and recovery are in [flash.md](flash.md).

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

**Note (2026-12-24), what a failed journal hides and a partial read-back:** a check whose result the run's journal couldn't record is one the next run can't know: the writer's failure is sticky, so the journal keeps the mark of before, short of every sector, and a same-image recovery of an overwrite-safe plan goes on from it over sectors that check compared. `FlashRecovery.tla` names those sectors (`blind`) and does not forget the check, so `ResumeSkipsNoCheckedSector` and `JournalCoversPartWrite` excuse only them (mutant `journal-fail-unexcused`), and `EndsTellTruth`, which has no such excuse, proves the cost is a recovery that ends short of RECOVERED, never a false one. Accepted: the only place to record that result is the journal that failed. `FlashSequence.tla` resends a refused `36` (`BlockRefused`, `flash_refused_block`) with its counter, as core does, and `NoBlockPastUnacked` holds (mutant `refusal-acks-block`). A WRITTEN or RECOVERED end that read back some sectors but not all (a resumed recovery, a packed step) says "partly read back", not "not read back"; `ECUIO_OPERATION_CHECK_READ_BACK` stays all or nothing, and `havne-cli`'s "the image wasn't read back" reads that bit alone. Placement of an unread VIN's journal at close reads the car's VIN and the recovery slots in one snapshot under the session's lock and writes the files outside it. Words only for core's ends: no wire, end or constant change.
