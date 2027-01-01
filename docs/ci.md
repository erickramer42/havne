# CI

`ci.yml` runs on every pull request to `main`, on every push to `main`, and
on demand (`gh workflow run ci.yml --ref <branch>`). The PR is the gate: each
topic branch takes one PR, squash-merged, and a push to its branch cancels the
run it supersedes; on `main` only a run still waiting is (GitHub keeps one
waiting run per group), so that commit gets no run. A PR's `ci-result`, the
whole run's verdict, is the required check; `ci-fast` judges the fast lane
alone, about ten minutes in ([ADR-0076](adr/gates.md)). The push a squash makes to `main` runs every job but the four `heavy.yml` calls (`tla`, `win-cross`, `linux-appimage`, `linux-packages`, below). The
release job reads that run for `core-and-tests`, and its compiler-cache saves seed the runs on
topic branches. A `merge_group` run runs every job, those four included, judged against the
queue's base commit.

## What runs when

A PR to `main` runs the light tier: the build and test jobs for the paths the diff touches, on the fewest runners that cover them.
A draft runs only the light jobs (`scope`, `cited-tests`, `workflow-check`, `clang-syntax`; `ci-fast` skips; `ci-result` runs as `ci-result (draft)`, judging nothing); marking it ready runs the rest. Labels:

- `safety` or `abi` add `core-sanitizers` (and `diff-coverage` on its line
  counts), `core-tsan`, `fuzz`, `macos-build` (when `own_mac` is yes) and `android-build`;
  `safety` alone adds `tla` and `mutation-gate`, as does a diff in dump, flash, consent, security-store or unlock code (`verify_scope.py ci`'s
  `safety`) with the sanitizers and tsan; `perf` or `safety` add `win-load`. A ready PR with neither `safety` nor `abi` (and no safety code) measures, beside the other jobs, what the local pre-push checks do: `mutation-measure` when the diff touches `core/src`, `core-sanitizers` and `diff-coverage` when it touches C or C++ of `core/`, `cli/` or `surrogate/` (`verify_scope.py ci`'s `mutate` and `sanitize`; a build file, a workflow or those scripts answer yes to both). A surviving mutant or under 90% of the changed lines run is a warning with its lines in the job summary, never a red; a failed test or a sanitizer finding in `core-sanitizers` is a red. `ci-fast` and `ci-result` do not wait for `mutation-measure` (`ci_result.py --ignore`); they do wait for `core-sanitizers`. A draft, docs-only and QML-only diffs run none of it.
- A PR also runs `linux-appimage`'s aarch64 leg (GCC 13) when its diff touches `core/`, its x86_64 leg (Ubuntu 22.04's GCC 11) when it touches the app's C++, and `macos-build`'s `qml` shard (`test_qml` alone, every `QmlTest` case) when it touches `app/qml/` or `tests/qml/` (`verify_scope.py ci`'s `qml`) and runs no whole `macos-build`.
- `build-vs`, `win-coverage`, `ios-simulator-smoke`, `win-cross`,
  `linux-packages`, `macos-app` and `ios-build` never run on a PR: main's push (`win-cross` and `linux-packages`: the merge queue, nightly and release runs of `heavy.yml`),
  the merge queue and a manual `deep` run cover them (`bridge-tsan`: main's push alone). A label added after the push starts and cancels no run (`labeled` is not a trigger); the next push reads it.
- **A PR that changes `.github/workflows/ci.yml`, `.github/workflows/heavy.yml` or `scripts/configure_tree.sh` takes a manual `gh workflow run ci.yml --ref <branch> -f deep=true -f coverage=true`, green, before the merge**: its own run skips the jobs such a change breaks most (#479, #508, #515). `scope`'s summary names the run and the files (`verify_scope.py ci`'s `deep`).

A manual run on a topic branch is the light tier too; `-f deep=true` (or `macos_repeat`) adds macOS, iOS, Android, the Linux packages, the AppImage's x86_64 leg, the sanitizers and fuzz, `-f all=true` runs the jobs the diff would skip (the opt-in jobs named next stay off), `-f ios_smoke=true` adds the iOS simulator smoke, `-f vs_build=true` `build-vs`, `-f coverage=true` `win-coverage`.
`-f macos_repeat='<ctest regex>'` (with `macos_repeat_count`) has `macos-build` rerun matching tests until one fails.

**A change to docs alone runs only the `scope` and `cited-tests` jobs.** `scope` diffs a PR from
its merge-base and asks `scripts/docs_only.py` whether every changed path is
on its closed list: the top-level `README.md`, `CHANGELOG.md`,
`CONTRIBUTING.md`, `SECURITY.md` and `CODE_OF_CONDUCT.md`, Markdown under
`docs/`, and png, gif or jpg under `docs/images/`, less `RUNS_CODE`, the pages `core-and-tests`
checks against the code. Nothing else is docs (not `DISCLAIMER.md`, which the Windows zip ships, not a `.md` under
`tests/`, `schema/`, `plugins/` or `packaging/`, not code, CMake, a script or a workflow). The path and its mode decide: a symlink, an executable or a type
change is not docs, and neither is an empty diff, a diff git can't give, a
manual run on `main` or with `all=true`. `verify_scope.py`'s table for
`verify.sh --changed` is wider; `DocsOnlyTest.SelfTest` holds everything
`docs_only.py` accepts inside it. For docs alone `scope` also runs the docs
link lint, and every other job but `cited-tests` is skipped by its `if`. A skipped
matrix job appears under its unexpanded name, so a rule requiring a shard by
name would wait forever: require `ci-result` or `scope`.

**A plain PR skips the slow, rarely breaking jobs unless its diff touches
their files.** `scripts/verify_scope.py own` publishes `own_fuzz`, `own_load`
and `own_mac`: `fuzz` runs for `fuzz/` and the public headers; `win-load` for
the bridge (`app/bridge*`) and its load test; `macos-build` (on a `safety` or
`abi` PR) for `app/`, `cli/`, `packaging/`, `third_party/`, the public headers
and the core's host-facing files. A build file, this workflow,
`verify_scope.py` or a failure of the script turns every group on.

**A change that can't reach a job's inputs skips it.** `scripts/verify_scope.py
ci` answers three questions, and every doubt answers yes: `core` (when every
path is the app's own C++ or QML, a bridge or QML test, or docs,
`core-and-tests`, `core-sanitizers`, `core-tsan`, `fuzz` and `tla` skip), `tidy` (`clang-tidy`
runs only when a C or C++ file, a build file or the tidy configuration
changed) and `build` (`win-build` and `linux-build` skip when every path is a
fuzz harness or its seeds), plus `qml` and `deep` (above). The `safety` and `abi` labels run the core jobs
anyway. `ci-fast` and `ci-result` count a skipped job as ok.

**Sharding.** Every job waits for `scope` (seconds); beyond that only
`android-build` waits, for `core-and-tests`, to free a runner slot. The long
suites are dealt over runners, each with a build of its own: `win-build` runs
an equal share of ctest's cases (dealt by cost, every case once), `macos-build`
alternates halves (`-I k,,2`), `linux-build` the same over the Qt tests (`-L
qt`), `win-coverage` four legs, `tla` a share of the models and mutants by their CI times (each one once), `mutation-gate` four
shares of the plan's files. A PR and a topic branch use fewer shards than `main` (`win-build` two against four, `linux-build` one against two); job
names carry the count and cost data is cached per count. Builds and ctest run
four jobs at once, the runners' core count (`CMAKE_BUILD_PARALLEL_LEVEL`, `CTEST_PARALLEL_LEVEL`); `win-build` and `linux-build` run ctest eight wide, CPU-bound cases (every
`QmlTest.*`, the bridge's dense recording cases) carry `PROCESSORS 2`, cases
sharing a fixed resource are `RUN_SERIAL`, and the `vcan0` cases take
`RESOURCE_LOCK vcan0`.

`nightly.yml` (03:17 UTC, on demand; `bench` also on the `perf` label) runs
`fuzz` (15 minutes per fuzzer), `property` (the property tests at 50 times
their rounds), `walk` (the feature map's walk and flows, the one grab-hook build; docs/testing.md)
and `bench` (`scripts/bench_ab.py` against the commit 24 hours before or the PR's base, failing past 5 %).

**The four heavy checks** (`tla`, `win-cross`, `linux-appimage`, `linux-packages`; about a third of a push's runner minutes, and a PR's jobs queue behind them on the account's 20 runners) live in `heavy.yml`, a reusable workflow whose inputs all default on and whose `verdict` job always runs, so a call with every job off is green, never skipped. A run shows them as `heavy / tla (1/4)` and so on. Callers: `ci.yml`'s `heavy` job, on a merge-queue group, a manual run and the PRs that ran them before (`tla` on a safety diff, the AppImage's legs by the diff as above), skipped on a push to `main`, which `ci-result` counts as passed; `nightly.yml`'s `heavy` job, every night on `main`, whose run saves the caches PRs restore from `main` (the AppImage aarch64 leg's Qt kit and linuxdeploy's files), so a break in the four shows up to a day after its merge; and `release.yml`'s `heavy` job, on the gate's pinned commit beside the builds, which `android-sign` and `publish` need, so a tag whose run is red, canceled or skipped signs and publishes nothing (it uploads no artifact: `publish` downloads every artifact of its run into the folder it releases from). The nightly dry run passes every input off (`nightly.yml` runs the four that night); a manual dry run and a rebuild of a tag run them.

Other workflows: `release.yml` also runs nightly and on demand with `-f
dry_run=true` as a dry run (every download built and packaged as the next
`-rc0`, SBOM and checksums checked, nothing published). `pr-text.yml` runs `scripts/pr_text_check.py` on a
PR when it is opened, edited, reopened, pushed to, labeled or unlabeled, in a workflow of its own
so an edited title never re-runs `ci.yml`: the title and body come through
env, and a line shaped like a tool's footer fails it. So does a line that attributes a decision to the owner (`(owner`, "the owner merges", "accepted by the owner"): the text states the decision as fact. `scripts/docs_lint.py message FILE...` applies the same pattern to commit messages; `pr-text.yml` runs it over every commit of the PR. Its `docs-map` job fails a PR that changes a path `scripts/docs_map.json` maps without changing that path's doc, unless the body holds a line `Docs: none (<why>)`; editing the body re-runs it ([ADR-0075](adr/gates.md)). Its `test-growth` job runs `scripts/test_size.py delta`: past 0.75 net test lines per net product line and 150 net test lines it fails unless the body holds a line `Tests: <what the new cases pin that no existing case does>` (a safety path or label only warns; [testing.md](testing.md#conventions)). `repro-windows.yml`
builds the Windows release targets twice on two runners at once, the second copy in another folder
with every file a day newer, and fails when any `.exe` or `.dll` differs
(`packaging/windows/repro-compare.ps1` over the builds' manifests); it runs on a push to `build/**` or
`main` that changes `CMakeLists.txt`, `packaging/windows` or the workflow, on
demand, or called by `release.yml`'s `repro` job beside `windows`, takes about 15 minutes
and is not part of `ci.yml` ([ADR-0035](adr/releases.md)). `coverage-floor.yml` (Mondays 06:23 UTC, on demand) reads the project's line coverage from Codecov's public API, which needs no secret, and opens or updates one issue titled "Line coverage is below the 90% floor" while the number is under 90%; no run goes red on the number, and an unreadable answer fails only that workflow (`scripts/coverage_floor.py`; its threshold logic's self-test runs in `scope` and in the workflow).

## Caches

Every job that uses Qt uses 6.12.0, and each kit comes from the Actions cache
under a key of the workflow's own naming what decides the install's bytes (the
version, the arch, any module, `--autodesktop`, aqtinstall's version or, for
the Windows kit, its commit): one copy of each, saved by runs on `main` only
and read by every other ref and by `release.yml`'s tags, so the repository
stays under the cache's 10 GB. A miss installs from the mirrors. The iOS kit
always does: at 3.5 GiB its entry evicted the compiler caches. The jobs
skip install-qt-action's own cache (its key holds the kernel version and it
saves on any ref). The other downloads that have failed a run with a 504 come
from the cache the same way: Gradle's distribution and the Android build's dependencies (keyed on the
Qt version) and linuxdeploy's pinned files (keyed on `make-appimage.sh`).

The compiler caches (sccache in `win-build`, `win-coverage`, `macos-build`,
`linux-build`, `core-and-tests`, `core-sanitizers` and `fuzz`; the Windows jobs
and `linux-build` build with Ninja for it) work differently:

- **Each job's first shard** (`win-coverage`'s gtest leg) saves its cache
  right after the build, before the tests, when the build compiled 20 or more
  objects (a warm rerun adds no entry). `win-coverage` keys it
  `sccache-win-coverage-2-<run id>` and restores the newest its branch or
  `main` owns.
- **Every other job restores only its own branch's newest entry** (the key's
  slug is the ref name with every character outside letters and digits as
  `_`, so no slug is the prefix of another); a topic branch's first run takes
  the seed.
- **The seed** is `main`'s newest `sccache-<job>-seed` artifact (`win-build`'s
  is `sccache-win-seed`, which `win-load` reads too), unpacked into
  `SCCACHE_DIR`. A run on `main` uploads it after the first shard's build when
  that build compiled 20 or more objects (uncompressed, kept 5 days);
  `seed_upload=true` uploads it from any ref. With no seed, or a download past
  300 s, the job builds cold; the build step writes the tier used to the run's
  summary. A seed is trusted only from a `ci.yml` run on `main`; the dispatch
  input `seed_run` pins another run's. `scripts/ci_sccache.sh` does this for
  Linux and macOS, a PowerShell step for `win-build` and `win-load`.
- **`win-build`, `macos-build` and `linux-build`** key entries
  `sccache-<job>-3-<ref slug>-<run id>` and save on every ref; the
  `<job>-prune` job (the only holder of `actions: write`) deletes the same ref's older entries, so a branch holds one entry and reruns don't fill the shared 10 GB.
  `win-build` keys `sccache-win-build-4-<ref slug>-<Visual Studio version>-<run id>` (runner images differ in compiler, and one's objects miss under another), every shard saves, and its prune keeps the newest entry per version.
  A pull request's `win-build` saves nothing (a merge ref's 1 GB entry evicted `main`'s) and restores `main`'s newest entry for its version.
- **`core-and-tests`, `core-sanitizers` and `fuzz`** key entries
  `sccache-<job>-3-<ref slug>-<ISO week>-<run id>`. `main` saves on every run
  that compiled 20 or more objects; a topic branch saves only when its restore
  found no entry of its own; a PR restores or seeds and never saves.
- **`fuzz` keeps a corpus per harness** (`fuzz-corpus/<harness>/`) in one
  entry, `fuzz-corpus-1-<run id>-<attempt>`. Every run restores `main`'s
  newest and fuzzes from it beside the seeds. Only a push to `main` saves:
  after a run that found nothing, each harness's corpus is minimized with
  `-merge=1` and `main`'s older entries are deleted.
- **Each cache is capped** at 500 MB (1 GB for `win-build`: a warm hit rate of
  about 93% needs 700-900 MB). One save per topic branch keeps the warm rerun
  and stops eviction reaching the Qt kits in the shared 10 GB.

GitHub drops an entry unread for 7 days and evicts the least recently used
past 10 GB. `win-build`, `macos-build` and `linux-build` also cache ctest's
cost data (`CTestCostData.txt`, per shard) so the longest cases start first.

## Jobs

`core-and-tests`, `core-sanitizers`, `win-build`, `macos-build` and `win-coverage` (through `scripts/coverage.sh`) configure with `-DHAVNE_CLI_TEST_SEAMS=ON`; `ECUIO_SEAMS_REQUIRED=1` fails the dump test's clear case without it.

Every job has a `timeout-minutes` of roughly 3-5x its usual duration. CI calls
every script through `bash` (a new one gets `git update-index --chmod=+x`).
Every ctest step but the sanitizers' runs `scripts/ctest_retry.sh`: when 1 to 5
cases fail it reruns them once, and a case that then passes is named as flaky
in a warning and the step summary; more than 5 failures, or a second failure,
fail the step.
A pull request's `core-and-tests`, `win-build` and `macos-build` (first shard) also repeat each gtest case the diff adds or changes under `tests/`, 20 times shuffled in its own binary (`scripts/flake_gate.py`); a failure names the case.

| Job | Runner | Does |
|---|---|---|
| `scope` | Ubuntu | Judges docs-alone and the groups above, checks the docs' relative links, then (unless docs alone or smoke only) runs the cheap repository checks as steps: `scripts/source_rules.py check` (layering and portability rules, and a snprintf return added to an offset: use `ecuio_append_text` in `core/src/bounded_text.h`; each finding with a fix line), and on a PR or a topic branch's manual run `scripts/filelength_check.py` (a new source file past 1,000 lines, or a listed one that grew). A failed check fails `scope`, so the rule is named in the run's first minute and no other job starts. |
| `cited-tests` | Ubuntu | Fails when a committed Markdown file (records excepted) cites a `Suite.Case` that no test defines: gtest cases by source scan, ctest-only names read from the CMake files (`scripts/docs_lint.py lint`). It runs on a docs-only change too, the one change that can cite a missing test. A `` `.Case` `` after a named suite on the same line is read against it. The job also runs `scripts/docs_only.py lint` on every change: each relative link in a docs Markdown file names a file that exists, and a `#anchor` names a heading of that file by GitHub's slug rules (or an `id` or `name` attribute); `DocsOnlyTest.Lint` is the same check in `verify.sh`. `scripts/docs_map.py lint` fails a map entry whose path, doc or heading is gone and an address scheme, `havne-cli` command, public header, page or schema no entry maps; `docs_map.py gaps --baseline` fails a new ADR, scheme, command, ABI function or feat or fix fragment that no user doc names, and a line of `scripts/docs-gaps-baseline.txt` that is no longer a gap (ADR-0075). `DocsRefTest.ThePagesMatchTheCode` fails when a page of `docs/reference/` (the `havne-cli` usage and the plugin manifest's keys, generated from `cli/usage.cpp` and `schema/`) differs from what the code gives; `python3 -P scripts/docs_ref.py write <havne-cli>` rewrites them. |
| `workflow-check` | Ubuntu | Runs `scripts/workflow_check.py selftest` and `check` (every `uses:` pinned to a full SHA with a version comment, a `timeout-minutes` on every job that runs steps, every `ci.yml` job reaching `scope` through `needs`, `ci-result` needing every job, `ci-fast`'s `--only` list naming the jobs it needs, and the tag reaching `release.yml`'s scripts only through `env`), `actionlint` v1.7.12 over the workflows, and a step that fails once PyPI lists aqtinstall 3.4.0 or later (the Windows Qt installs then return to PyPI; "Temporary workarounds" below). Skips a docs-only change. |
| `clang-syntax` | Ubuntu, Clang | Compiles every core, CLI and surrogate file `-fsyntax-only` with the tree's flags, which carry `-Wall -Wextra -Werror` in CI, plus `-Werror=unused-lambda-capture` (`scripts/clang_syntax.py check`): Clang's warnings on every diff that reaches core, which the macOS, Android and fuzz builds would otherwise be the first to show (#488's unused capture; `clang-tidy` enables no `clang-diagnostic-*` check and reads MSVC's flags, and `fuzz` runs on a PR only with a label or `own_fuzz`). An empty compile database fails it. Runs on a draft. Before a push, `python scripts/clang_syntax.py check build --changed [<base>]` runs the same compile over only the core, CLI and surrogate sources changed since `<base>` (default: the merge base with `origin/main`; a changed header is not compiled), with the local tree's flags: `-Werror` only when that tree was configured with `HAVNE_WARNINGS_AS_ERRORS`, else only an unused capture is an error there. That command line is stable: `scripts/verify.sh --changed`, the pre-push hook and LLMOrc's `precheck-clang-syntax` item all call it. On Windows it compiles with the installed LLVM's `clang-cl` and builds the database from the tree's Ninja files when CMake exported none; where no clang or database is found it prints one `clang syntax: skipped` line and exits 0. |
| `core-and-tests` | Ubuntu, GCC, no Qt | Builds core and the Qt-free tests and runs every case, on a PR too (the fast lane's test run). The tests' Python is a venv with hash-pinned jsonschema and pytest. Builds under sccache. |
| `abi` | Ubuntu, GCC, no Qt | Installs libabigail and runs `scripts/abi-check.sh` ([The C ABI check](#the-c-abi-check)) into the run's summary, beside `core-and-tests`: the script builds both trees itself. Runs where `core-and-tests` does. |
| `core-sanitizers` (1/2, 2/2) | Ubuntu, GCC, no Qt | The same tests in Debug under ASan, UBSan and LeakSanitizer, each shard every second case (`-I k,,2`). Brings up `vcan0` and requires the vcan suites (`ECUIO_VCAN_REQUIRED`), so the SocketCAN worker runs sanitized; the first shard also runs the interface-down case under sudo and `CliTransferRunTest.candump`. Blocking, on a PR with no `safety` or `abi` label too when the diff touches C or C++ of `core/`, `cli/` or `surrogate/`. Built with `--coverage`: each shard uploads its line counts (`scripts/diff_cover.py gcov`) for `diff-coverage`. |
| `core-tsan` | Ubuntu, GCC, no Qt | Core and its Qt-free tests in Debug under ThreadSanitizer, the races in `scripts/tsan-waivers.txt` suppressed (one line per race seen on `main`, removed with its fix). Blocking (ADR-0073): a race outside the list or a failed case fails the job, and the summary names each. On a `safety` or `abi` PR, `main` and deep runs. |
| `bridge-tsan` | Ubuntu, GCC, Qt | `scripts/bridge_tsan.sh`: the bridge's tests (`test_bridge`) in Debug under ThreadSanitizer, the app's races in `scripts/bridge-tsan-waivers.txt` suppressed and the races inside Qt's own code waived by both their accesses' top frames in `scripts/bridge-tsan-pairs.txt` (each with its reason, removed with its fix). Report-only: a race fails no case; the summary names each race outside both lists, how many reports each waiver took and each failed case, and the step never fails the run. Qt's kit is not instrumented, so `tests/app/tsan_qt_edges.cpp` marks the hand-offs Qt carries between threads (queued calls, signals, pooled tasks). On pushes to `main` only. On a Linux machine: `QT_ROOT_DIR=<kit> scripts/bridge_tsan.sh`. |
| `fuzz` | Ubuntu, Clang, no Qt | Builds `fuzz/` (`-DECUIO_BUILD_FUZZERS=ON`, RelWithDebInfo), runs each harness 60 s from `fuzz/seeds.py`'s seeds and its kept corpus, as many at once as the runner has cores, and uploads a crashing input with the logs ([testing.md](testing.md)). |
| `clang-tidy` | Windows, MSVC's headers | Skipped when nothing it reads changed. Hash-pinned clang-tidy wheel, Qt as in `win-build`, `scripts/tidy.sh --qt` over core, the J2534 layer, the surrogate, `havne-cli` and the app in one runner; any warning fails it, and so does a baselined function that grew. It starts from the result cache (`scripts/tidy_cache.py`) of the newest earlier run on its branch, else `main`: the `tidy-cache-1` artifact, kept 5 days. |
| `win-build` (four shards on `main`, two elsewhere) | Windows, MSVC 2022 | Builds the full app with Ninja and sccache, then runs its share of ctest, dealt by case cost (`scripts/ctest_shard.py` over `scripts/ctest_costs.txt`; every shard computes the same deal from the same file and runs the script's selftest first; regenerate the file from a run's shard logs when the slow cases change: the median seconds of each case over recent runs, the cases of 1 s or more). The reproducible compile options are spelled `-Brepro` and `-d1trimfile:` so sccache caches the build. Python tests run in a venv with pytest; `WheelTest.Installed` builds a wheel from the tree's library and installs it in a venv. |
| `win-load` | Windows, MSVC 2022 | Builds only `bench_bridge` in the same Ninja settings, restoring the compiler cache and never saving it, and runs the load test (`bench_bridge --load`): its table goes to the run's summary and the step fails on a broken invariant, a bound far below the dev machine's figures, or one of two self-comparing ratios ([performance.md](performance.md#load-test-the-replay-fixture-through-the-bridge)). The invariants run in `linux-build` on every PR, so this adds the Windows timing bounds. |
| `win-cross` | Windows, MSVC 2022 | Called through `heavy.yml`: the merge queue, a manual run, nightly and a release; never on a PR or a push to `main`. Two core-only Visual Studio trees, `build-win32` (x86 Python with pytest from `.github/pytest-requirements.txt`) and `build` (x64), then `scripts/verify.sh --cross-only`: the x64 J2534 suites against the x86 surrogate and fake, then `build-win32`'s computed machine, WAMR and sandbox suites, `c_abi_shared`, the x86 DLL's exports and `PythonTest.*`. No compiler cache: the generator ignores a launcher. Logs upload as `win-cross-logs`. |
| `build-vs` | Windows, MSVC 2022 | Builds core, the shared library, the surrogate and the app with the Visual Studio generator `release.yml` builds with (no sccache, Qt never saved). Runs on every `main` run, and elsewhere only in a manual run with `-f vs_build=true`: CI's longest job. |
| `macos-build` (1/2, 2/2; `qml`) | macOS arm64, AppleClang | On `main`, the merge queue, deep runs, and a `safety` or `abi` PR whose diff reaches `own_mac`: builds the full app, then its half of ctest. Any other PR whose diff touches `app/qml/` or `tests/qml/` runs the one `qml` shard instead: `test_qml` built alone, then `-R ^QmlTest\.` (#645's `QmlTest.kinds` failed on macOS alone). The QML link-state cases skip without the fake. Python tests and the wheel as in `win-build`. |
| `win-coverage` (gtest, ctest-1, ctest-2, ctest-3) | Windows, MSVC 2022 | On `main`, and elsewhere only with `-f coverage=true`: Qt as in `win-build`, OpenCppCoverage (SHA-256 pinned), the fake DLL registered as a Pass-Thru device with three broken entries beside it, its leg of `scripts/coverage.sh --part`, and the report to Codecov, which merges the four uploads ([testing.md](testing.md#coverage)). Codecov then posts two commit statuses (`.github/codecov.yml`): `codecov/project/floor` fails below 90% line coverage and `codecov/project/drop` fails a fall of more than 1 point from the commit before; both are red on a `main` commit that breaks them, and a pull request has none. |
| `linux-build` (two shards on `main`, one elsewhere) | Ubuntu, GCC | Builds the app, the bridge and QML tests (the `qt` label), `havne-cli` and the shared core, with Ninja and mold, and runs its half of the Qt tests. The second shard, or the only one, brings up `vcan0` and runs the Python package's vcan cases (`vcan` label) with `ECUIO_VCAN_REQUIRED=1` and `ECUIO_PYTEST_REQUIRED=1`; the first runs core's USDT probes under bpftrace (`tests/probe_trace.sh`) and the load test. |
| `linux-appimage` | Ubuntu 22.04 x86_64, 24.04 ARM | Called through `heavy.yml`: nightly, a release, the merge queue and deep runs, not a push to `main`; a PR runs the aarch64 leg (GCC 13) when its diff touches `core/` and the x86_64 leg (22.04's GCC 11) when it touches the app's C++ (`app/**.cpp`, `.h`): only that GCC's Release `-Werror` caught #578's `memcmp` (#583). Builds the app in Release and packs it with `packaging/linux/make-appimage.sh` ([packaging.md](packaging.md#linux-the-appimage)), with `GLIBC_MAX` at the runner's glibc, because an AppImage runs only where glibc is at least its build machine's. Uploads `havne-linux-x86_64` or `havne-linux-aarch64` (kept 14 days). |
| `linux-packages` | Ubuntu 22.04, x86_64 and ARM | Called through `heavy.yml`: nightly, a release, the merge queue and deep runs, not a PR or a push to `main`. Builds the core packages twice under `reprotest` and fails on any difference, installs and uses them (`tests/package_check.sh`), builds and validates an SBOM with `pyspdxtools`, and uploads them (kept 14 days) ([packaging.md](packaging.md#linux-the-core-packages)). |
| `android-build` | Ubuntu to arm64-v8a | Starts when `core-and-tests` ends, whatever its result. Selects NDK r27 and JDK 21, then cross-builds and packages the APK. Build only. |
| `ios-build` | macOS arm64 to iOS device | On `main`, the merge queue and deep runs. Calls `ios-ipa.yml` (which `release.yml` calls too): an unsigned Xcode-generator build whose Info.plist keys, versions and lack of any signature are checked, uploaded as `havne-ios-arm64-unsigned` ([mobile-build.md](mobile-build.md#havne-on-ios-and-macos)). Build only. |
| `macos-app` | macOS arm64 | On `main`, the merge queue and deep runs. Calls `macos-app.yml` (which `release.yml` calls too): builds in Release, `macdeployqt`, ad hoc signs and checks the bundle (versions, `Info.plist`, `Signature=adhoc` without a Team ID, arm64 only, no library outside the bundle and the system), uploads `havne-macos-arm64` ([mobile-build.md](mobile-build.md#havne-on-ios-and-macos)). Reads the Qt kit `macos-build` saves. Then, on the same runner (`smoke: true`; a second macOS job could wait for a runner GitHub never gives it), the launch smoke: opens the unzipped app through Launch Services, checks it still runs after 15 s and 30 s, and fails on `QML FAILED TO LOAD` or a missing process. A synthetic click picks Home's `mock://demo` row and presses Connect (a refused click is a warning). Uploads screenshots, stderr and, on failure, crash reports as `macos-smoke`. |
| `ios-simulator-smoke` | macOS 15 Intel to iOS Simulator (x86_64) | On a manual run with `ios_smoke` or `smoke_only`, or a pushed commit message containing `[ios-smoke]`; about 20 minutes. Boots the newest iOS 18+ iPhone while the app builds, installs and launches it, and passes if QML loaded and the app runs 45 s later. Uploads screenshots, stderr and crash reports. |
| `tla` (1/4 to 4/4) | Ubuntu, Java | `scripts/tla_check.sh --shard=K/4` (its share of the checks by their CI times): fetches tla2tools.jar at a pinned version and SHA-256 and model-checks the flash journal and its recovery (`verification/tla`, ADR-0068), then each mutant, which must break the property it names. Called through `heavy.yml`: on a `safety` PR (by label or by its diff), nightly, a release, the merge queue and deep runs, not a push to `main`. |
| `mutation` (`mutation-gate`, `mutation-judge`; `.github/workflows/mutation.yml`) | Ubuntu | On a `safety` PR, or a manual run with `-f mutation_base=<commit>` (its lines judged from that commit); `mutation-measure` runs the same jobs with `judge --warn-only` on a ready PR with no `safety` or `abi` label that touches `core/src` (a survivor warns, and `ci-result` does not wait for it): `scripts/mut_gate.py` plans the PR's changed lines in `core/src` (up to 40), each with the suites `scripts/mut_suite_map.json` maps to its file (up to 12), the cases its file's `Testing:` header and the PR's changed test files name (else the suites of the tests that include its header), and each of four shards runs `mut_lines.py run --shard` over its share of the files on a core-only tree of its own, `vcan0` up, stopping new lines after 20 minutes. On Linux each test runs under a 3 GiB address-space limit (`--mem-mb`, 0 for none), set by a small launcher before the test's exec, so a mutant that eats memory fails its test, which counts as a kill, instead of the runner; a case that already fails under the limit with no mutant runs without it; the shard's step has a 35-minute timeout under the job's 45, so a shard cut short still uploads the verdicts it wrote. `mutation-judge` merges the shards' verdicts: a surviving mutant fails it, named `file:line` with the mutated text, unless `scripts/mut_equivalents.json` lists it (file, exact line, mutated line, reason): that survivor prints as `equivalent (listed)` and passes while its line is unchanged, and a listed entry whose line is gone fails as `stale equivalent entry: remove it`; a line past either cap is a warning, and a plan none of whose lines was judged fails (ADR-0073). |
| `diff-coverage` | Ubuntu | After `core-sanitizers` or `win-coverage`, whichever ran: `scripts/diff_cover.py judge` merges their line counts (gcov's and the cobertura reports) and takes the diff's changed lines in `core/`, `cli/`, `app/` and `surrogate/` that a report measures (a line no report measures is not judged). Fewer than 90% of them run fails a PR (against the merge's first parent) or a manual run (against its merge base with `main`), naming each file's lines that never ran; on `main`, and on a PR with no `safety` or `abi` label, it only warns (ADR-0073). |
| `fuzz-prune`, `win-build-prune`, `macos-build-prune`, `linux-build-prune` | Ubuntu | Each holds `actions: write` for its job's cache and nothing else (a sparse checkout of `scripts/ci_sccache.sh`, `continue-on-error`, 5-minute timeout): after the job, deletes the same ref's older sccache entries (`win-build-prune` keeps the newest per Visual Studio version and deletes the old `sccache-win-build-3-` and `-2-` ones), and `fuzz-prune` `main`'s older fuzz corpora. Skipped when the job it follows was skipped; `fuzz-prune` runs only on a push to `main`, and `win-build-prune` never on a pull request, whose `win-build` saves no cache (it would only add a hop before `ci-result`). |
| `ci-fast` | Ubuntu | The fast lane's verdict: passes when `scope`, `cited-tests`, `workflow-check`, `core-and-tests`, `abi`, `clang-tidy` and `linux-build` each succeeded or were skipped (`scripts/ci_result.py --only`), about ten minutes after a push, so a red build or case reads before the long jobs end. Every other job runs beside it, not after it; it gates nothing. |
| `ci-result` | Ubuntu | Gives the run's verdict, the required check (`scripts/ci_result.py`, which `land.sh ci` and `merge` run too): passes when every job succeeded or was skipped, or is a canceled macOS or iOS job, whether or not a runner took it, or a macOS or iOS job that failed with no runner and no steps (the runner was never acquired). An Apple job that ran and failed still fails it; a job that hit its timeout reports as canceled and cannot be told apart in the job data, so it is excused too. Both verdicts hold `actions: read` only; `apple-rerun.yml` (a `workflow_run` on the finished CI run) asks GitHub to rerun the failed jobs when every non-passing job is a macOS or iOS job canceled or failed before a runner took it and `run_attempt` is below 3. A required check on `main` names this job, not the run. A GitHub 5xx or connection error reading the jobs is retried five times; a 4xx fails at once. |

**"Core never links Qt" has two checks.** `core-and-tests` builds core on a
runner with no Qt. And every configure ends with a check in the root
`CMakeLists.txt` that fails if `ecuio-core`'s link lists name any `Qt*::`
target: it reads the link lists by name, after every subdirectory, because
Qt's imported targets are visible only in the directory that found them.

`scorecard.yml` runs the OpenSSF Scorecard; Dependabot bumps the pinned
Actions weekly. `codeql.yml`
runs on pushes to `main`, weekly and on dispatch: C++ from a Windows core-only
build (core, the J2534 layer, the surrogate) and the workflows; a PR gets the
workflow analysis only. A step filters `third_party/wamr` out of the SARIF
before upload, since `paths-ignore` doesn't apply to the compiled analysis.
Results need CodeQL's default setup off (Settings, Code security), because
GitHub refuses advanced-setup uploads while it is on.

**Temporary workarounds**, to revert once upstream ships tagged fixes (Qt
kit names: the Linux desktop arch is `linux_gcc_64`, Android kits live under
the `all_os` host):

- **Windows: Qt is installed with aqtinstall from a pinned master commit.**
  The PyPI release (3.3.0) builds doubled `qt6_xxxx/qt6_xxxx/` paths for the
  Qt 6.11+ Windows repository layout; the fix
  ([aqtinstall #1000](https://github.com/miurahr/aqtinstall/pull/1000)) is on
  master only. Go back to PyPI once 3.4.0 ships it (Dependabot doesn't track a
  git pin). The job extracts with the runner's 7-Zip (`--external 7z`), since
  py7zr fails sporadically with `Bad7zFile`, and creates the install root
  before installing, because 7-Zip's parallel extracts race to create it
  ([#1002](https://github.com/miurahr/aqtinstall/issues/1002)); drop that line
  with the pin.
- **macOS needs Qt 6.12:** Qt 6.8 and earlier referenced the AGL framework,
  which the Xcode 26 SDK removed.
- **The iOS simulator smoke runs on `macos-15-intel`**, which GitHub retires in
  Fall 2027: move it to an arm64 runner with Rosetta and the universal iOS
  platform, or to Qt's arm64 simulator libraries if Qt ships them.

### Mutants

`mutants.yml` runs only on demand and holds no secrets: `gh workflow run mutants.yml --ref <branch> -f
lines=<branch or commit>:<path> [-f shards=20] [-f timeout=120]`. The plan is a JSON list with one entry per
line (`file`, `line`, the candidate cases `cands`, the other cases that hit it `remaining`), read from origin;
a name that is a suite stands for each of its cases.
Each shard (up to 20 Ubuntu runners, `vcan0` up) takes a share of the plan's files, so no two shards mutate
one file, and runs `scripts/mut_lines.py run` on the core-only Release tree of the branch it was started on,
built with `-D_GLIBCXX_ASSERTIONS` (an out-of-bounds mutant aborts instead of depending on memory contents):
one mutant per line, the candidates first, the remaining cases only when a candidate kills it. With
`scripts/mut_schema.py` in the workflow's ref, a file's lines are wrapped so one build carries all of them,
each switched on at run time by `ECUIO_MUTANT=<id>` (a line that won't wrap gets a build of its own). A shard
stops starting lines after 5 h 20 min and uploads its verdicts as `mut-shard-<k>`; the `merge` job joins them
into `mut-lines-out` (keyed `<file>:<line>`) and writes the counts to the run's summary.

### The C ABI check

`scripts/abi-check.sh` holds the C ABI to its promises
([ADR-0001](adr/core.md)): the core at HEAD against the newest `vX.Y.Z` tag,
or a tag, commit or source folder given as its argument. It runs on Linux with
libabigail (`abigail-tools`): each tree's core-only static archive is linked
into a shared object exporting what the shared core `ecuio` exports
([ADR-0053](adr/clients.md)), the functions the public headers declare as
listed by `scripts/ecuio_exports.py` (none of `internal.h`'s); `abidw` dumps
the functions and types and `abidiff` compares them. Before the builds,
`scripts/api_check.py` compares the installed headers themselves
(`ECUIO_PUBLIC_HEADERS` in `core/CMakeLists.txt`) as declarations: comments and
formatting never count. Output goes to `build-abi/` (`report.txt`, `api.txt`);
either half failing fails the check.

- **Fails:** a function removed or its signature changed; a struct field
  moved, resized or retyped; a struct's size changed; an enum value
  renumbered.
- **Passes, reported:** a new function or variable; an enum value appended; a
  struct growing into its reserved room with its size and every other field
  unchanged (`scripts/abi_report.py` tells that growth from a break by reading
  the report, since a suppression of the type would hide every other change to
  the struct).
- **Fails in the headers, keeping the layout:** a struct member renamed or
  retyped at the same size, or gone, outside the reserved room; a `#define` or
  an enumerator gone or revalued; a function's, callback's or typedef's types
  changed, or one gone; an installed header gone. None changes the binary, so
  libabigail sees none, but each changes what a consumer's source means. A
  parameter renamed passes.

A deliberate break (before 1.0 a minor version may make one) goes in
`abi/suppressions.abignore` (libabigail's) or `abi/api_changes.txt` (the
headers', one name a line) with its reason and its release, and comes out once
that release is tagged and becomes the base. `ApiCheckTest.SelfTest` pins the
rules against mutants of the headers.

### Merging to main

The `main` ruleset takes a squash merge only, with a green `ci-result` and one
approval from the code owner (`.github/CODEOWNERS`, the review account), given
after the last push (a push dismisses it). Force pushes and deletion are
refused, and the ruleset has no bypass, so the owner's merges pass the same
gate.

**Break glass.** When the review account or its token is down and a fix can't
wait: the owner (repo admin) adds a temporary bypass for the admin role to the
`main` ruleset (Settings, Rules, or `gh api -X PUT
repos/<owner>/<repo>/rulesets/<id>`), merges that one PR, removes the bypass
at once, and names the reason and the time the bypass was open in the PR. The
PR gets its review once the account is back.
