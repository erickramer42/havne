# CI gate decisions

What CI requires of a pull request before it merges: the mutation gate, changed-line coverage, ThreadSanitizer, the docs map and the fast lane.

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
