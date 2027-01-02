# CI gate decisions

What CI requires of a pull request before it merges: the mutation gate, changed-line coverage, ThreadSanitizer, the docs map, the fast lane and the model check of the flash journal and its recovery.

## ADR-0073: A changed-line mutation gate on safety pull requests

**Status:** Accepted.

**Context:** A safety PR's tests can pass while pinning nothing the change does. `mutants.yml` judges a plan
by hand, hours long, and runs on no PR.

**Decision:** CI's `mutation-gate` job runs on a PR with the `safety` label, or a manual
run given a base commit; never on `main`.
`scripts/mut_gate.py` plans the PR's changed lines in `core/src`, each with the cases its file's `Testing:`
header and the PR's changed test files name (else the suites of the tests that include its header);
`scripts/mut_lines.py` makes one mutant per line and runs those cases. A mutant no case kills fails the job,
named `file:line` with its text. A case that times out counts as a kill. Bounded: 40 lines, no new line after
35 minutes, a 60-minute job; a line past a cap is a warning, not a pass.

**Why:** Mutating only the changed lines and only their cases keeps the gate inside one PR's CI cycle.
A whole-tree run would take hours, and `agent_tools affected` lives outside the repository. Diff coverage,
property tests and a TSan PR job are separate gates.

**Note (2026-12-15):** The other gates. `diff-coverage` fails a PR or a manual run when fewer than 90% of its changed
product lines that a coverage report measures ran (`scripts/diff_cover.py`). `win-coverage` stays off pull requests,
so the PR's counts come from `core-sanitizers` built with `--coverage`: a `safety` or `abi` PR is judged on core and
`havne-cli` lines, and `main` warns on every merge with the app's too. `core-tsan` moves ThreadSanitizer from the nightly
run into CI for the same PRs and `main`. The tree is not clean (a re-armed run in `core_operation.cpp` races the
worker's read of the ended one, and two tests read their captures unsynchronized), so it starts report-only with those
races in `scripts/tsan-waivers.txt`; it fails on a race outside the list once that core race is fixed. Property tests
need no new library: every fuzz harness aborts on a broken invariant (an ISO-TP round trip, a recording that reads
twice alike) and runs on these PRs, the hand-written property cases scale by `ECUIO_PROPERTY_SCALE` nightly, and the Python package
is ctypes over the same core, so RapidCheck and Hypothesis would repeat them.

**Note (2026-12-15):** `core-tsan` is blocking: the test captures are published through an atomic count written after the data, `scripts/tsan-waivers.txt` holds no race, and a race or a failed case fails the job.

**Note (2026-12-15):** The suites a line's mutant runs come first from `scripts/mut_suite_map.json`, a map from each core file to the suites that execute it, written by `scripts/mut_suite_map.py gen` from a `--coverage` core build (each suite run alone, ranked by lines of the file it hit), then from the file's `Testing:` header and the PR's changed tests. A suite that reaches a file only through the public API (`SessionIdentityTest` for `operation_identity.cpp`) is picked without a header. At most 12 suites per file, so a line's runtime stays bounded; a file absent from the map keeps the header and include rules. Regenerate the map when suites move.

**Note (2026-12-16):** The caps per runner. `mutation-gate` runs four shards over the plan's files (ADR-0076), each
stopping new lines after 20 minutes in a 45-minute job; `mutation-judge` merges their verdicts and fails on a
surviving mutant. The 40-line plan cap is unchanged.

**Note (2026-12-24):** Equivalent mutants no input can kill are listed in `scripts/mut_equivalents.json` (file, exact line, mutated line, reason); `mutation-judge` prints a match as `equivalent (listed)` and passes it only while the line text is unchanged, and fails an entry whose line is gone, so a suppression cannot outlive its code.

**Note (2026-12-31):** A ready PR with neither the `safety` nor the `abi` label also measures, beside the other jobs: `mutation-measure` runs this gate when the diff touches `core/src`, and `core-sanitizers` and `diff-coverage` run when it touches C or C++ of `core/`, `cli/` or `surrogate/`. A surviving mutant or a changed-line share under 90% is a warning there, never a red; a failed test or a sanitizer finding stays red, and `ci-result` waits for `core-sanitizers` but not for `mutation-measure`. Why: CI measures what the local pre-push checks measure, so a push that touches no safety code can later skip those slow local steps. The Decision above stands for a safety PR and a manual run.

## ADR-0075: A change updates its docs or CI refuses it

**Status:** Accepted.

**Context:** Docs were brought up to date by a manual pass before a release, so a how-to could go stale for weeks:
`dvi://` merged with no address section, and the memory map's refusals and the dump, flash and recovery steps had
no user doc at all.

**Decision:**
- **A docs map.** `scripts/docs_map.json` maps user-visible paths (address schemes' transports, `havne-cli`
  commands, the public headers, the app's pages, `schema/`) to the doc, and where it fits the heading, that
  describes them. `pr-text.yml` fails a PR that changes a mapped path and none of its docs, unless the body holds
  `Docs: none (<why>)`. A doc counts as changed by its file, not its section. `docs_map.py lint` holds the map to
  the tree: every entry points at what exists, and every scheme, command, header, page and schema is mapped.
- **Executable how-tos.** `scripts/doc_blocks.py` runs each shell block of README.md and the user guide against
  the built `havne-cli` (`DocBlocksTest.TheHowTosRun`), checks an `output` block's lines in order, and takes a
  block that can't run only with `<!-- doc-run: skip (<why>) -->`. In every user doc, a `havne-cli` command must
  name a real command and only options its usage lists.
- **Gaps.** `docs_map.py gaps` lists ADRs no user doc cites, schemes with no heading in addresses.md, commands
  and ABI functions no doc names, and feat or fix fragments none of whose code spans a user doc holds. CI fails a
  new gap and a baseline line that is no longer one (`scripts/docs-gaps-baseline.txt`, which only shrinks).

**Why:** The change that alters a surface is the one that knows its doc; a waiver in words keeps a refactor
cheap and leaves the reason in the PR. A file-level touch is a weak proof but never refuses a right change; the
spans' check and the run blocks catch a doc that names what no longer exists. Generated references (the CLI's
usage, the manifest's fields from `schema/`) are the next step and clear the command gaps.

**Note (2026-12-15):** The generated references landed. `scripts/docs_ref.py` writes `docs/reference/cli.md` (the
usage text, split by command) and `docs/reference/plugin-manifest.md` (every key of the plugin manifest and the
fixtures file, from `schema/`); `DocsRefTest.ThePagesMatchTheCode` fails when a committed page differs from what the
code gives, and `docs_map.json` maps `cli/usage.cpp` and the plugin schemas to them. They are generated files, so
`docs_size.py` exempts that folder from its caps. The plugin guide, `docs/guides/plugins.md`, runs its shell blocks as
README.md's and the user guide's do; a repository path in a block is read from where it is.

**Note (2026-12-24):** The reader guides, `docs/guides/user-guide.md` and `docs/guides/plugins.md`, moved into their
own folder, and `docs_size.py` caps that folder at 500 lines while every other Markdown file stays at 300. A guide is
read top to bottom, so splitting it by size hurts the reader; ADRs and reference-style pages are looked things up in
and still split at 300.

## ADR-0076: A fast required lane and sharded long jobs

**Status:** Accepted.

**Context:** A plain PR's CI took 13 to 27 minutes and a `safety` PR's 43 to 44, one job setting the pace each
time: `mutation-gate` (35 minutes of lines after a cold six-minute build, on one runner), then `win-build`,
`win-cross` and `tla` near 20. One verdict, `ci-result`, waited for all of it, so a broken build or test was
known no sooner than a slow model check. The Actions cache sat past its 10 GB with the iOS Qt kit (3.5 GiB) in it,
and the evictions left the compiler caches 0 to 60% warm on PRs.

**Decision:**
- **Two verdicts.** `ci-fast` judges a fast lane: the repository and docs checks, Linux's core build with every
  core case, the app's Linux build and Qt tests, `clang-tidy` and the C ABI (`abi`, now a job of its own).
  `ci-result`, the required check, still judges every job, so a PR merges only on a green full run. The other
  jobs run beside the fast lane, not after it, so the whole run is never longer for the split.
- **Shards.** `mutation-gate` runs four shards over the plan's files and `mutation-judge` merges their verdicts;
  `tla` checks every third model or mutant on each of three runners.
- **PR jobs `main` covers.** `linux-appimage` and `linux-packages` leave the `safety` and `abi` labels: a PR runs
  them only when it touches packaging. The iOS kit is installed on each run instead of cached.

**Why:** A red build or case now reads in about ten minutes, and the long jobs end near 20. The fast lane is a
signal, not the gate: the merge waits for the full run, which the shards bring near 20 minutes, and the name the
ruleset and `train.sh` require keeps its meaning. Refused: running the full matrix after the fast
lane (it would add the fast lane's ten minutes to every run) and a merge queue (one PR at a time lands anyway).

*Note, 2026-12-21:* `scripts/train.sh` is gone; the train and the board moved to LLMOrc's `agent_tools`. *Note, 2026-12-24:* local builds are sized by memory (low memory stopped lanes); see `docs/development.md` and `docs/ci.md`.

**Note (2027-01-01), main's push leaves four checks to the nightly run and the release:** `tla`, `win-cross`, `linux-appimage` and `linux-packages` leave the push a squash makes to `main` and run in `heavy.yml` instead, called by `nightly.yml` every night on `main`, by `release.yml` on the tagged commit, and by `ci.yml` for the merge queue, a manual run and the PRs that ran them before. **Why:** a push to `main` is about 45 jobs and 320 to 530 runner minutes on an account that runs 20 jobs at once, these four are about a third of it, and the PRs queue behind them; a change to them is judged when it is queued or on its own PR, so a break they would find on the push shows up to a day after its merge, in the nightly run, instead of minutes after it. **Kept:** `ci-result` counts the skipped call as passed and needs no other change; the nightly run saves the caches PRs restore from `main`; a release runs the four on the tagged commit and signs and publishes nothing without them (ADR-0035's note of the same date). Refused: a merge queue run of fewer jobs (it is the last check before `main`) and running the four on every push and the nightly both.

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

**Note (2026-12-28), five places where `FlashSequence.tla` and core disagreed:** each is settled on the side that was wrong, and no invariant is dropped. (1) The last journal mark can fail: `Finish` now has the failing write and a sticky `jfail`; `PreFloorClean` reads "the journal doesn't say `writing`, or the end said its write failed", and `WrittenEndsDone` says the same of a written run. Core gains the words (a pre-floor end whose `ready` mark failed after its `writing` mark reached the disk says the next connect offers a recovery while the journal says `writing`; a connect holds nothing) and one retry of a failed last mark at the next start or the session's close (`journal_writer::settle`, the model's `Settle`). (2) A `7F .. 21` to an erase is sent again: the model gains `BusyAgain` and `HeldEndsHeld`; core was right and only gets a test. (3) The ignition-off close judged the key off after three polls 0.1 s apart: the model gains a module that leaves `StartPolls` polls unanswered while its application starts, and core spaces unanswered polls by the close's 0.5 s retry (owner's decision; [ADR-0066](writes.md)). `KeyOffIsReal` holds while `StartPolls + MaxFaults < KeyOffPolls` (`FlashSequenceStart.cfg`). (4) A run on one module reached a part-written one beside it through its functional requests: core refuses at the start a run that is no recovery and sends the burst, the keep-alive or the functional `11 81` while the session holds another module its own flash left part-written; the model's `OtherHeld` and `OtherHeldStaysQuiet` (`FlashSequenceOtherHeld.cfg`) say so. A recovery, and a flash of the held module, still start and reset as their plan has it. `OtherHeld` is that session's hold alone: a journal found at the next connect gives the recovery notice and refuses nothing ([ADR-0066's 2026-12-28 note](flash.md#adr-0066-the-flash-part-the-flash-sequence-the-journal-and-recovery)). (5) The burst is queued, then written by the transport: the model splits it (`AsideOut`), and core's flash end waits for a queued one, so none goes out after the end (`NoBurstAfterEnd`); `Finish` posts the last mark with the burst still queued and `Leave` waits for it, in core's order. Beside these, a voltage refusal from the module's own reading stops the run before its next request.

**Note (2027-01-01), where CI runs the model check:** the `tla` job no longer runs on pushes to main; it runs in `heavy.yml`, nightly, before a release, and for a safety pull request, the merge queue and deep runs, as ADR-0076's note of the same date says.

**Note (2027-01-02), a mutant that never ends:** a mutant starts no more cases once 3 of its cases have timed out (its remaining cases included); the timeouts seen are kept and are still never a kill, so such a mutant is not a survivor, and it is not called unique. `--stop-after` also ends a mutant under way, in the schema pass and in a rebuild: no new case starts, a running one ends at its own 120 s limit, the line is left out of the result so the gate lists it as not judged, and its source file is restored. A mutant no case kills and none times out on is still a survivor.
