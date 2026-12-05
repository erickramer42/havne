# CI

`ci.yml` runs on every pull request to `main`, on every push to
`main`, and on demand (Actions > CI > Run workflow, on any branch, or
`gh workflow run ci.yml --ref <branch>`). The PR is the gate: each topic branch (a related batch of work, sized by the topic) takes one
PR, squash-merged, and a push to its branch cancels the PR's run it
supersedes. A PR runs the light tier, which holds the fewest runners a PR can have while every changed line is still built and tested (below); the `safety` or `abi` label adds
`core-sanitizers`, `fuzz`, `win-cross`, `macos-build`, `android-build`,
`linux-appimage` and `linux-packages`, the `safety` label alone adds
`tla`, and a diff that touches the files of
`win-cross`, `fuzz`, `linux-appimage` or `linux-packages` (below) runs that
job too. `build-vs`, `win-coverage`, `macos-app`, `macos-smoke`,
`ios-build` and `ios-simulator-smoke` never run on a PR, and a draft runs
none until it is marked ready. Four labels are live: `safety` and `abi` (the heavy jobs above), `tests-grew` (set by CI, below) and `test-growth` (the owner's exemption, below). A PR's `ci-result` is the required check. The push its squash makes to `main`
runs every job, that run is the one the release job reads, and its compiler-cache
saves seed the topic branches' runs.
A `merge_group` run (GitHub's merge queue) runs the same jobs as that push, judged against the queue's base commit, and reports the same `ci-result`.
`release.yml` also runs nightly, and on demand with `-f dry_run=true`, as a dry run: it builds and packages every download from the run's commit as the next `-rc0` and checks the SBOM and checksums, and publishes nothing (no release, tag, attestation or release key; the APK is signed with a throwaway key). A push to a topic branch gets no
run: a manual run on one is the light tier, which skips macOS, iOS,
Android, the Linux packages, the sanitizers and fuzz unless
`-f deep=true` (or `macos_repeat`) asks for them. `codeql.yml` is described below. `pr-text.yml`, a one-job workflow of its own so an edited title or body never re-runs `ci.yml`, runs `scripts/pr_text_check.py` on a pull request when it is opened, edited, reopened or pushed to: the title and body come through env, never inline, and a line shaped like a tool's footer (a link on a "generated with" line, the robot emoji, a trailer or a session link) fails it, naming the line. It gates merging only once the ruleset lists its `attribution` check as required. `repro-windows.yml`
builds the Windows release targets twice, the second copy in another folder
with every file a day newer, and fails when any `.exe` or `.dll` differs
(`packaging/windows/repro-compare.ps1`; the zips are reported). It runs on a
push to `build/**` or `main` that changes `CMakeLists.txt`, `packaging/windows`
or the workflow, on demand, or called by another workflow (`release.yml`'s `repro` job, which `publish` needs), takes about 30
minutes, and is not part of `ci.yml`'s run
([ADR-0035](adr/0035-linux-downloads-sbom-reproducible.md)). A manual run
leaves out the iOS simulator
smoke unless asked: `-f ios_smoke=true` adds it to the whole run, and
`-f smoke_only=true` runs it with `core-and-tests` alone.

**A change to docs alone runs only the `scope` job.** `scope` diffs a
pull request from its merge-base, a push from the commit it replaced,
and a manual run on a topic branch from its merge-base with `main`, and asks `scripts/docs_only.py` whether every changed path is
on its closed list: the top-level `README.md`, `STATUS.md`,
`CHANGELOG.md`, `CONTRIBUTING.md`, `SECURITY.md` and
`CODE_OF_CONDUCT.md`; Markdown anywhere under `docs/` (the release notes
in `docs/releases/` included); and png, gif or jpg files under
`docs/images/`. Nothing else is docs: not `DISCLAIMER.md` (the Windows
zip ships it), a `.md` under `tests/`, `schema/`, `plugins/` or
`packaging/`, a fixture, a log or recording under `docs/`, code, CMake,
a script or a workflow. The path and its mode decide, never a commit
message: a symlink, an executable, a submodule or a type change is not
docs, and neither is an empty diff, a diff git can't give (a forced
push's old tip is gone), a manual run on `main` or with
`-f all=true`, or a run that asks for the iOS smoke. The list is narrower than `scripts/verify_scope.py`'s
table for `verify.sh --changed`, which also takes any `.md` outside
`tests/` and all of `docs/`; `DocsOnlyTest.SelfTest` holds everything
`docs_only.py` accepts inside that table. When the diff is docs alone,
`scope` also checks that every relative link in the docs resolves (no
committed docs lint runs in CI: the full checker is local), and every
other job is skipped by its `if`, so the run ends green: a skipped job
reports as passed to branch protection, which requires only `ci-result`.
A job that is a matrix and is skipped appears under its unexpanded name
(`win-build (${{ matrix.shard }}/4)`), so a rule that requires a shard
by name would wait forever on a docs-only run; require `scope` instead,
or add a job that always runs.

**A plain PR skips the slow, rarely breaking jobs unless its diff touches their
files.** On a pull request that isn't docs alone, `scope` asks
`scripts/verify_scope.py own` which of three groups the changed paths touch and
publishes `own_cross`, `own_fuzz` and `own_packages`. A
group's jobs run on the PR when its output is `yes` (as they do for the `safety`
or `abi` label, on pushes to `main` and on manual runs asked for them):
`win-cross` (J2534 and surrogate paths, the public headers, the cross-arch script), `fuzz` (`fuzz/`,
the public headers), and `linux-appimage` and `linux-packages` (`packaging/`). A fourth group,
`own_load`, decides `win-load`: the bridge (`app/bridge*`) and its load test
(`tests/bench_bridge*`); `win-load` runs on a PR for it, for the `perf` or the
`safety` label, and in every manual run and push. The load test's invariants
run in `linux-build` on every PR, so `win-load` adds the Windows timing bounds
only.
Every group also takes a build file outside `docs/` and `tests/`, this workflow
and `verify_scope.py`. A failure of the script turns every group on. The jobs
that never run on a PR (above) take no group. `ci-result`
counts a skipped job as ok.

**A change that can't reach a job's inputs skips that job.** On a pull request
or a topic branch's manual run that isn't docs alone, `scope` also asks
`scripts/verify_scope.py ci` three questions about the changed paths, and
every doubt answers yes (an empty diff, a path its table doesn't name, a build
file, this workflow, `verify_scope.py`):

- **`core`:** when every path is the app's own C++ or QML, a bridge or QML
  test, or docs, `core-and-tests`, `core-sanitizers` and `fuzz` are skipped:
  they build nothing the change touches. A PR with the `safety` or `abi` label
  runs them anyway.
- **`tidy`:** `clang-tidy` runs only when a C or C++ file, a build file or
  the tidy configuration changed; its inputs are nothing else. The file-length
  ratchet, which `clang-tidy` also ran, runs in `scope` for every change that
  isn't docs alone, so a Python-only or QML-only change takes no Windows runner
  for it.
- **`build`:** `win-build` and `linux-build` are skipped when every path is a
  libFuzzer harness or its seeds under `fuzz/` (no build file): only `fuzz`
  builds them, and it runs for that diff (above).

`-f all=true` runs every job; a run on `main` and a push always do. The
saving is the skipped jobs' runners and queue time: a run still takes as long as
`win-build`.
`-f macos_repeat='<ctest regex>'` (and
`-f macos_repeat_count=<n>`, 200 by default) has `macos-build` run the
matching tests again until one fails, for a failure seen once on macOS
(its timeout is then 60 minutes). Every job waits for `scope` (a few
seconds), and beyond that none waits for another but `android-build`,
which starts when `core-and-tests` ends, whatever its result: a manual
run has more jobs than the account's concurrent runners, and the short
job frees its runner first. So a run takes as long as its longest job. The long suites are shared between runners,
each with a build of its own: `win-build` runs an equal share of ctest's cases
(dealt out by cost, every case once across the shards), `macos-build` alternates
halves (`-I k,,2`), `linux-build` the same over the Qt tests (`-L qt`), and
`win-coverage` three legs. **A pull request and a topic branch's run use fewer
shards than `main`:** every shard repeats the runner's setup (Qt restored from
the cache, the compiler cache, the configure) and a full build, and a PR's
runners queue for minutes before any of that, so a shard whose tests are
shorter than its setup and build costs more than it saves. A PR's `win-build`
has two shards and its `linux-build` one (all the Qt tests, `vcan0` up
throughout, the Python package's vcan cases, the probes and the load test);
`main`'s runs keep four and two. The job names carry the count
(`win-build (1/2)`), and a job's cost data is cached per count. The steps that aren't the suite (the caches'
saves, the probes) run on the first shard. The Windows load test is a job of its own, `win-load`, beside the shards. Every build and every ctest run
(`coverage.sh`'s too) runs four jobs at once, the hosted runners' core
count (`CMAKE_BUILD_PARALLEL_LEVEL` and `CTEST_PARALLEL_LEVEL` in the
workflow's `env`); `win-build` and `linux-build` run ctest eight wide
(`CTEST_PARALLEL_LEVEL` at job level), and the CPU-bound cases (every
`QmlTest.*`, the bridge's dense recording cases) carry `PROCESSORS 2`, so
they still share the four cores. The cases that share a fixed resource are
`RUN_SERIAL`, and the cases that use `vcan0` take `RESOURCE_LOCK vcan0`
(apart from each other, beside the rest). Every job that uses Qt uses 6.12.0, and each kit comes
from the Actions cache under a key of the workflow's own, which names
what decides the install's bytes (the version, the arch, any module,
`--autodesktop`, and aqtinstall's version or, for the Windows kit, its
commit): one copy of each, saved by `main`'s pushes only and read by
every other ref and by `release.yml`'s tags, so the repository stays
under the cache's 10 GB (the iOS kit alone is about 3.6 GB). A miss
installs from the mirrors. The jobs don't use install-qt-action's own
cache, whose key holds the runner's kernel version and which saves on
any ref that misses (the on-request iOS simulator smoke aside, which
caches only on `main`). The other downloads that have failed a run
with a 504 come from the cache the same way: Gradle's distribution and
the Android build's dependencies (keyed on the Qt version, whose
template pins them) and linuxdeploy's pinned files (keyed on
`make-appimage.sh`). The compiler caches (sccache in `win-build`,
`win-coverage`, `macos-build`, `linux-build`, `core-and-tests`,
`core-sanitizers` and `fuzz`; the Windows jobs and `linux-build` build with
Ninja for it) work differently:

- **Each job's first shard** (`win-coverage`'s gtest leg) saves its
  cache right after the build, before the tests, under the run's own
  key, when the build compiled 20 or more objects: a warm rerun adds no
  entry. `win-coverage` keys it `sccache-win-coverage-2-<run id>` and
  restores the newest it may read (its branch's own, else `main`'s); it
  runs on `main`, and on a topic branch only on request.
- **Every other job restores only its own branch's newest entry** (the
  key's slug is the ref name with every character outside letters and
  digits as `_`, so no slug is the prefix of another, and `main`'s
  entries never match another branch's prefix); a topic branch's first
  run takes the seed instead.
- **The seed:** with no entry of its branch's, each shard downloads main's
  newest seed, the job's `sccache-<job>-seed` artifact (`win-build`'s is
  `sccache-win-seed`, which `win-load` reads too), unpacked into
  `SCCACHE_DIR`. A run on `main` uploads it after the first shard's build
  when that build compiled 20 or more objects (stored without
  compression, kept 5 days); `seed_upload=true` uploads it from a run on
  any ref, whatever the build compiled, so a dispatch on `main` with it
  makes every seed after a merge that changed only the workflow. With no
  seed either the job builds cold, and so does a job whose download runs
  past 300 s (a stalled one sat 18 minutes with no output).
  The step "Seed the compiler cache"
  prints the tier used (own branch, a run's seed, none) and the build
  step writes it to the run's summary above sccache's statistics. A seed
  is trusted only from a `ci.yml` run of this repository on `main`; the
  dispatch input `seed_run` (a run id) pins another run's, which only
  someone who can dispatch can set. `scripts/ci_sccache.sh` does this for
  the Linux and macOS jobs, a PowerShell step for `win-build` and
  `win-load`. The jobs' tokens have `actions: read` for the download.
- **`win-build`, `macos-build` and `linux-build`** key their entries
  `sccache-<job>-3-<ref slug>-<run id>` and save on every ref. After its
  save the first shard deletes the same ref's older entries of its job
  (`gh cache list --ref`, then `gh cache delete`; `actions: write`), never
  another ref's, so the branch holds one entry of about the cache's cap
  and the shared 10 GB is not filled by reruns. A failed delete does not
  fail the run.
- **`core-and-tests`, `core-sanitizers` and `fuzz`** key their entries
  `sccache-<job>-3-<ref slug>-<ISO week>-<run id>`. `main` saves
  on every run that compiled 20 or more objects. A topic branch saves only
  when its restore found no entry of its own, so its second run builds
  warm and its later runs add nothing to the shared 10 GB. A pull request restores or seeds
  and never saves.
- **`fuzz` keeps a corpus for each harness** (`fuzz-corpus/<harness>/`)
  in one entry, `fuzz-corpus-1-<run id>-<attempt>`. Every run restores
  `main`'s newest and fuzzes from it beside the seeds. Only a push to
  `main` saves: after a run that found nothing, each harness's kept
  corpus, seeds and new finds are minimized with `-merge=1` into its own
  folder (a failed merge keeps the folder it had), then the entry is
  saved and `main`'s older ones deleted. A pull request or a branch's
  dispatch reads it and never saves. A crash's input is uploaded, not
  kept.
- **Each cache is capped** at 500 MB (1 GB for `win-build`: a warm hit
  rate of about 93% needs 700-900 MB of objects).
- **Why:** an entry for each job and week, frozen once saved and read
  by a topic branch only as `main`'s, left the hit rate at 0% on Linux
  and 15-18% on Windows and macOS. A save on every ref would put up to
  about 1.5 GB per topic-branch run into the shared 10 GB, where eviction reaches
  the Qt kits' entries: one save for each topic branch keeps the warm rerun and
  bounds the cost.

GitHub drops an entry unread for 7 days, and evicts the least recently
used past 10 GB. `win-build`, `macos-build` and `linux-build` also cache
ctest's cost data (`CTestCostData.txt`, for each shard), so the cases
that took longest last time start first within a shard.

Every job that runs `havne-cli`'s cases (`core-and-tests`,
`core-sanitizers`, `win-build`, `macos-build`, and `win-coverage` through
`scripts/coverage.sh`) configures with `-DHAVNE_CLI_TEST_SEAMS=ON`; the
workflow's `ECUIO_SEAMS_REQUIRED=1` fails the dump test's clear case in a
tree without it, where a local build skips it.

Every job has a `timeout-minutes` of roughly 3-5x its usual duration
(`linux-build`'s and `macos-build`'s are 25: each ran up to 13-14
minutes cold on a busy runner, and less with a warm cache):

| Job | Runner | Does |
|---|---|---|
| `scope` | Ubuntu | Judges whether the change is docs alone (above), and when it is checks the docs' relative links. Every other job needs it and skips on a docs-only change. Then, unless the change is docs alone or the run is a smoke-only one, it runs the cheap repository checks as steps, so each is a runner and a checkout saved: `scripts/source_rules.py check` (core, `havne-cli`, the surrogate and the app include only what their boundary allows (no Qt in core; only public headers in the CLI and the app, so the app parses no frames; no decoder in a transport), bare `QT_`, `MOCK_` and `OBD2_` names, files written whole rather than as they go, locale-dependent number parsing, and ANSI `A` calls on Windows paths; each finding prints a fix line), and, on a pull request and a topic branch's manual run, never on `main`, `scripts/append_text_check.py` (its selftest, then `check`: a snprintf return added to an offset in `core/` or `cli/` fails, since the offset runs past the buffer once a write truncates; `ecuio_append_text` in `core/src/bounded_text.h` appends instead) and `scripts/test_size.py check` (fails when the branch has more test cases or test lines than its merge base with `main`; cases by source scan, so a case in any platform's suite counts; `-f test_growth=true`, or a `test-growth` label on the pull request when the run started, lets it pass with a warning; `test-growth` is applied by the owner only. Before it fails, a step sets the informational `tests-grew` label on the pull request (creating it if missing; the job's token may write pull requests), so the growth shows in the label list either way; `tests-grew` exempts nothing, and a fork's read-only token cannot label, which the step warns about; `test_size.py selftest` and `verdict` run first). The file-length ratchet (`scripts/filelength_check.py`: a new source file past 1,000 lines, or a listed one that grew) runs here too, on every change that isn't docs alone. `scope` is the gate every job waits for, so its checks are not folded into a later job: a runner for them would still be needed, and a failure would arrive after the long jobs had started. A failed check fails `scope`, so no other job starts: the rule is named in the run's first minute. |
| `core-and-tests` | Ubuntu, GCC, no Qt | Builds core and the Qt-free tests, then runs ctest on a push, a manual run and a deep run, and on a pull request only the cases nothing else runs there, `PythonTest.*`, `SchemaFixturesTest`, `SchemaKeysTest`, `WheelTest` and `ProbeNotesTest.*`; the core cases run under the sanitizers on a pull request labeled `safety` or `abi` and in `win-build` on every pull request (jsonschema and pytest from the hash-pinned `.github/*-requirements.txt` in a venv, the tests' Python, so `SchemaFixturesTest` and `PythonTest.*` run, not skip). `WheelTest.Installed` builds a wheel from the tree's library and installs it in a venv. This enforces "core never links Qt." Then, whatever the tests did, it installs libabigail and runs `scripts/abi-check.sh` against the newest release tag ([The C ABI check](#the-c-abi-check)); the result goes to the run's summary. Builds under sccache (restored on every ref, saved on `main` and once for each topic branch). |
| `core-sanitizers` (1/2, 2/2) | Ubuntu, GCC, no Qt | The same build and tests in Debug under AddressSanitizer and UndefinedBehaviorSanitizer, each shard running every second case (`-I k,,2`) with its own cost data. LeakSanitizer runs too, so a test that closes a session without destroying it fails here. Each brings up `vcan0` and requires the vcan suites (`ECUIO_VCAN_REQUIRED`), so the SocketCAN worker runs under the sanitizers, and the first runs `SocketCanBusTest.TheInterfaceGoingDownIsAHardFailureThatRecovers` under sudo (CI's one run of it) and `CliTransferRunTest.candump` (`can-utils` gives it `candump`). Blocking since its first green run (2026-10-20). Builds under sccache (restored on every ref, saved by the first shard on `main` and once for each topic branch). |
| `fuzz` | Ubuntu, Clang, no Qt | Installs the image's clang with its `libclang-rt` runtimes, checks that `-fsanitize=fuzzer` links, builds `fuzz/` (`-DECUIO_BUILD_FUZZERS=ON`, RelWithDebInfo; every `fuzz/fuzz_*.cpp` is a harness, built as the target `fuzzers`), runs each harness for 60 s from `fuzz/seeds.py`'s seeds for it (built from the committed fixtures; a harness `seeds.py` has no builder for has none) and its kept corpus (below), as many at once as the runner has cores, each log in a group of its own, and uploads any crashing input with the logs ([fuzz/README.md](../fuzz/README.md)) Builds under sccache (restored on every ref, saved on `main` and once for each topic branch). |
| `clang-tidy` | Windows, MSVC's headers | Skipped when no C or C++ file, build file or tidy configuration changed (above). Installs the hash-pinned clang-tidy wheel, installs Qt as `win-build` does, and in a Developer shell runs `scripts/tidy.sh --qt` (a Ninja tree with Qt) over core, the J2534 layer, the surrogate, `havne-cli` and the desktop app, the whole tree in one runner (three runners' startup cost more than the work they split). Any warning fails it, and so does a baselined function whose lines or complexity grew. It also runs `scripts/filelength_check.py` through `scripts/tidy.sh`: a new source file past 1,000 lines, or a listed file that grew, fails. Only the app's moc output is built. It starts from the result cache (`scripts/tidy_cache.py`) of the newest earlier run on its branch, else on main: its `tidy-cache-1` artifact (and the `-2` and `-3` of runs from before it was one job), kept 5 days, holding only the entries that run used; the tier goes to the job summary. |
| `win-build` (four shards on `main`, two elsewhere) | Windows, MSVC 2022 | Builds the full app with Ninja and sccache, then runs its share of ctest, dealt out by case cost (`scripts/ctest_shard.py` over `scripts/ctest_costs.txt`, the cases that took 1 s or more in a run's log, the rest at a flat guess; every shard computes the same deal from the same committed file, so a case runs once whatever the order the runners start in; regenerate the file from a run's four shards' logs when the slow cases change; each shard runs the script's selftest first, as no ctest case does; the bridge, J2534 and QML suites included). sccache caches the build because the reproducible compile options are spelled `-Brepro` and `-d1trimfile:` (a `/` spelling reads as a second input file and nothing is cached). Its ctest's Python is a venv with pytest, so `PythonTest.*` run. `WheelTest.Installed` builds a wheel from the tree's library and installs it in a venv. |
| `win-load` | Windows, MSVC 2022 | On a PR only for the `perf` or `safety` label or a change to the bridge or its load test (above). Builds only `bench_bridge` (`--target bench_bridge`) in the same Ninja tree settings as `win-build`, under the same compiler cache tiers (it restores the cache and never saves it), and runs the load test (`bench_bridge --load`): its table goes to the run's summary, and the step fails on a broken invariant, a bound far below the dev machine's figures, or one of two ratios that compare the run with itself (decode at 1,000 defs against 9, looping with decoding against without) ([performance.md](performance.md#load-test-the-replay-fixture-through-the-bridge)). It installs no pytest: no ctest case runs there. |
| `win-cross` | Windows, MSVC 2022 | Configures two core-only trees with the Visual Studio generator, `build-win32` (`-A Win32`, an x86 Python with pytest from `.github/pytest-requirements.txt`) and `build` (`-A x64`), and runs `scripts/verify.sh --cross-only`: the x64 J2534 suites against the x86 surrogate and fake, then `build-win32`'s computed machine, WAMR and sandbox suites, `c_abi_shared`, the x86 DLL's exports and `PythonTest.*` against the x86 core. It runs on pushes to `main`, on manual runs and on a pull request that carries the `safety` or `abi` label or touches J2534, the surrogate, the public headers under `core/include/` or the cross-arch script. No compiler cache: the generator ignores a launcher, and `verify.sh` reads its multi-config layout. The step's lines go to the run's summary and its logs upload as `win-cross-logs`. |
| `build-vs` | Windows, MSVC 2022 | Builds core, the shared library, the surrogate and the app with the Visual Studio generator, which `release.yml` builds with (no sccache, Qt restored as `win-build` does and never saved). It needs the scope job and skips a docs-only change. Runs on every `main` run (its pushes and manual runs), and on another branch only in a manual run with `-f vs_build=true`; never on a pull request: its uncached build is CI's longest job. |
| `macos-build` (1/2, 2/2) | macOS (arm64), AppleClang | Builds the full app, then runs its half of ctest. The QML suites' link-state cases skip without the fake. A manual run's `macos_repeat` then runs the matching tests again until one fails (above). Its ctest's Python is a venv with pytest, so `PythonTest.*` run. `WheelTest.Installed` builds a wheel from the tree's library and installs it in a venv. |
| `win-coverage` (gtest, ctest-1, ctest-2) | Windows, MSVC 2022 | On pushes to `main`, and on another branch only with `-f coverage=true`, never pull requests: installs Qt as `win-build` does and OpenCppCoverage from its GitHub release (SHA-256 pinned), registers the fake DLL as a Pass-Thru device with three broken entries beside it, runs its leg of `scripts/coverage.sh` (`--part`: the gtest binaries, or one of two slices of ctest's other cases) and uploads the report to Codecov, which merges the three ([testing.md](testing.md#coverage)). Codecov then posts two project statuses on the commit (`.github/codecov.yml`): `codecov/project/floor` fails below 90% line coverage, and `codecov/project/drop` fails a fall of more than 1 point from the commit before; both are red on a `main` commit that breaks them. They are commit statuses, not steps of the run, and a pull request has none (the job doesn't run there). |
| `linux-build` (two shards on `main`, one elsewhere) | Ubuntu, GCC | Builds the app, the bridge's and QML's tests (the `qt` label), `havne-cli` and the shared core, with Ninja and the mold linker, and runs its half of the Qt tests (all of them as the only shard). The second shard, or the only one before its tests, brings up `vcan0` (the `vcan` and `can-isotp` modules load as installed on the hosted runners) and runs the Python package's vcan0 cases (`PythonTest.test_vcan`, `test_did_scan`, `test_isotp_fuzz`, selected by the `vcan` label) with `ECUIO_VCAN_REQUIRED=1` and `ECUIO_PYTEST_REQUIRED=1`, which no other job has both pytest and `vcan0` for; the first runs core's USDT probes under bpftrace (`tests/probe_trace.sh`) and the load test as on Windows. Installs QtGui's EGL and OpenGL runtime libraries, which `test_qml` loads. The Qt-free suites run in `core-and-tests` and `core-sanitizers`. |
| `linux-appimage` | Ubuntu 22.04, GCC, on x86_64; Ubuntu 24.04 on the ARM runner (`ubuntu-24.04-arm`) | Builds the app in Release, dated by the commit, and packs it with `packaging/linux/make-appimage.sh` ([Linux: the AppImage](packaging.md#linux-the-appimage)), with `GLIBC_MAX` at the runner's glibc (2.35, 2.39; a file needing a later one fails it), printing its SHA-256, then uploads `havne-linux-x86_64` or `havne-linux-aarch64` (kept 14 days). On the oldest Ubuntu each kit builds on because an AppImage runs only where glibc is at least its build machine's: Qt's arm64 kit needs glibc 2.38. |
| `linux-packages` | Ubuntu 22.04, GCC, on x86_64; Ubuntu 22.04 on the ARM runner (`ubuntu-22.04-arm`), as the release builds them | Builds the core packages twice under `reprotest` and fails on any difference, then installs and uses them (`tests/package_check.sh`, the second build with `GLIBC_MAX` 2.35: a binary needing a later glibc fails it), builds an SBOM from their component lists and validates it and `sbom.py`'s self-test document with `pyspdxtools`, and uploads `havne-core-linux-x86_64` or `havne-core-linux-aarch64` (kept 14 days) ([Linux: the core packages](packaging.md#linux-the-core-packages)). |
| `android-build` | Ubuntu to Android arm64-v8a | Starts when `core-and-tests` ends (`needs`, for a runner slot, not its result). Selects NDK r27 and JDK 21 by version, failing with a clear error if the image lacks either. Then cross-builds and packages the APK. Build only, no tests. |
| `ios-build` | macOS (arm64) to iOS device (arm64) | Runs on pushes to `main` and with `-f deep=true`, never on a pull request. Calls `ios-ipa.yml`, which `release.yml`'s `ios` job calls too. Unsigned device build with the Xcode generator. Checks the bundle's Info.plist keys (`app/ios/Info.plist.in`), its versions against `project()`'s and that it holds no signature or provisioning profile, then uploads it as an unsigned `.ipa`, `havne-ios-arm64-unsigned` (kept 14 days), for sideloading ([ios.md](ios.md)). Build only, no tests. |
| `macos-app` | macOS (arm64) | Runs on pushes to `main` and with `-f deep=true`, never on a pull request. Calls `macos-app.yml`, which `release.yml`'s `macos-app` job calls too. Builds the app in Release, deploys Qt into the bundle with `macdeployqt`, signs it ad hoc and checks it: versions, `Info.plist` keys, `Signature=adhoc` with no Team ID, arm64 alone, no library outside the bundle and the system. Uploads `havne-macos-arm64` (kept 14 days), the zip [macos.md](macos.md) describes. Reads the Qt kit `macos-build` saves; saves none. |
| `macos-smoke` | macOS (arm64) | Starts when `macos-app` ends, so it runs where that does. Unpacks its zip, opens the app through Launch Services and checks it is still running after 15 s and 30 s; fails on `QML FAILED TO LOAD` or a missing process. Uploads `macos-smoke`: screenshots of the runner's display, the app's stderr (with `QSG_INFO`) and the host's display facts, plus crash reports on failure. The app has no option to connect at start, so a synthetic click picks Home's `mock://demo` row and presses Connect (a refused click is a warning and leaves the shots on Home); the later shots show the session active. About two minutes. |
| `ios-simulator-smoke` | macOS 15 Intel to iOS Simulator (x86_64) | Runs on a manual run with `ios_smoke` or `smoke_only` ticked, or when the pushed commit's message contains `[ios-smoke]`; skipped on pull requests, other pushes and other manual runs (about 20 minutes on the Intel runner). Boots the newest iOS 18+ iPhone while the app builds, then installs and launches the app. Passes if QML loaded and the app is still running 45 s later. Uploads the `ios-simulator-smoke` artifact: a home-screen control shot, app shots at 15 s and 45 s, the app's stdout/stderr (with `QSG_INFO`), plus crash reports on failure. The job log also prints the stderr. |
| `tla` | Ubuntu, the image's Java | Runs `scripts/tla_check.sh`: fetches tla2tools.jar at a pinned version, checks its SHA-256, and model-checks the flash journal and its recovery (`verification/tla`, ADR-0068) with TLC, then each mutant under `verification/tla/mutants`, which must break the property it names. On a pull request with the `safety` label, pushes to `main` and deep runs. About a minute. |
| `ci-result` | Ubuntu | Starts when every other job ends and gives the run's verdict (`scripts/ci_result.py`, which `land.sh ci` and `merge` run too): it passes when every job succeeded or was skipped, or is a macOS or iOS job GitHub canceled before any runner took it ("The job was not acquired by Runner of type hosted": the hosted macOS arm64 queue, about 15-22 minutes in, no steps). An Apple job that ran and failed, or was canceled after a runner took it (a timeout), still fails it. The run's own conclusion still reads failure then, so a required check on `main` names this job, not the run. A GitHub 5xx or a connection error reading the jobs is retried five times over about two minutes before the job fails with the last error; a 4xx fails at once. |

The smoke job's pass/fail proves the app starts and stays up. Only
the screenshots show that it drew anything. It doesn't tap through
the UI or connect a session. It runs on an Intel runner because Qt's
simulator libraries are x86_64 only (Known Issue #29). Its first three
runs took 19.5 to 24 min, against about 11 min for the rest of CI, so
ordinary pushes skip it.

**"Core never links Qt" has two checks.** `core-and-tests` builds core
on a runner with no Qt installed. And every configure, local or CI,
ends with a check in the root `CMakeLists.txt` that fails if
`ecuio-core`'s link lists name any `Qt*::` target. That check catches
a stray link in a full build, where Qt is present and the build would
otherwise succeed. It runs after every subdirectory, so it sees a link
added from anywhere, and it reads the link lists by name rather than
testing `if(TARGET Qt6::Core)`, because Qt's imported targets are
visible only in the directory that found them.

**Kit names that moved:** since Qt 6.7 the Linux desktop arch is
`linux_gcc_64`, and `gcc_64` no longer resolves for 6.12.0. Android
kits live under the `all_os` host. The mobile jobs install the host's
desktop Qt with `--autodesktop`.

`scorecard.yml` runs the OpenSSF Scorecard. Actions are pinned to
full commit SHAs with a `# vX.Y.Z` comment, and Dependabot bumps them
weekly. `codeql.yml` runs CodeQL on pushes to `main`, a weekly schedule and
dispatch: C++ from a Windows core-only build
(core, the J2534 layer and the surrogate; not the app or QML) and the
workflows. A pull request to `main` gets the workflow analysis only (about a
minute, no build), which keeps Scorecard's SAST check scoring every recent merged
PR; `paths-ignore` doesn't apply to the compiled analysis, so a step
filters `third_party/wamr` out of the SARIF before `upload-sarif`. Results
land in the repository's code-scanning dashboard,
which needs CodeQL's default setup off (Settings to Code security),
because GitHub refuses advanced-setup uploads while default setup is
on.

**Temporary workarounds**, to revert once upstream ships tagged fixes:

- **Windows: Qt is installed with aqtinstall from a pinned master
  commit.** The PyPI release (3.3.0) builds doubled
  `qt6_xxxx/qt6_xxxx/` paths for the Qt 6.11+ Windows repository
  layout; the fix ([aqtinstall #1000](https://github.com/miurahr/aqtinstall/pull/1000))
  is on master only. Go back to PyPI once aqtinstall 3.4.0 ships it.
  Dependabot doesn't track a git pin, so check for the release by
  hand. The job extracts with the runner's 7-Zip (`--external 7z`)
  rather than py7zr, which fails sporadically on Windows with
  `Bad7zFile`. aqtinstall verifies each archive's SHA-256 before
  extracting, so that error is py7zr's, not the download's. 7-Zip
  extracts the archives in parallel, and the extracts race to create
  the install root ([aqtinstall #1002](https://github.com/miurahr/aqtinstall/issues/1002)),
  so the step creates the directory before installing. Drop that
  line with the pin.
- **macOS needs Qt 6.12.** Qt 6.8 and earlier referenced the AGL
  framework, which Apple removed from the Xcode 26 SDK.
- **The iOS simulator smoke runs on `macos-15-intel`.** GitHub has
  announced the end of Intel macOS runners for Fall 2027. Before then,
  move the job to an arm64 runner with Rosetta plus the universal iOS
  platform, or to Qt's arm64 simulator libraries if Qt ships them
  (Known Issue #29).

**Ignorable CI noise:** `Qt6TaskTree` and `QmlAssetDownloaderPrivate`
not-found warnings, and missing Vulkan headers. These come from
optional Quick plugins this app never uses.

### Retries and canceled runs

Every ctest step but the sanitizers' runs `scripts/ctest_retry.sh`: when 1 to 5
cases fail, it runs those cases once more, and a case that passes the second
time is named in a warning and the step summary as flaky; more than 5
failures, or a second failure, fail the step. A newer run on a PR or a topic
branch cancels the older one; main's runs are never canceled.

### Mutants

`mutants.yml` runs only on demand and holds no secrets: `gh workflow run
mutants.yml --ref <branch> -f lines=<branch or
commit>:<path> [-f shards=20] [-f timeout=120]`. The plan is a JSON list
with one entry for each line (`file`, `line`, the candidate cases
`cands`, the other cases that hit it `remaining`), read from origin at
the given ref and path. Each shard (up to 20 Ubuntu runners, `vcan0` up)
takes a share of the plan's files, so no two shards mutate one file, and
runs `scripts/mut_lines.py run` on the core-only Release tree of the
branch it was started on (so whatever the run caches stays that branch's),
built with `-D_GLIBCXX_ASSERTIONS`:
one mutant for each line, the candidates first, the remaining cases only
when a candidate kills it. With `scripts/mut_schema.py` in the
workflow's ref, a file's lines are wrapped and built once (a line that
won't wrap gets a build of its own); without it, every line gets its own
build. A shard stops starting lines after 5 h 20 min, inside the 6 h job
limit, and uploads its verdicts as `mut-shard-<k>`; the `merge` job
joins them into `mut-lines-out` (`mut_lines_out.json`, keyed
`<file>:<line>`) and writes the counts, unjudged lines included, to the
run's summary. The assertions make an out-of-bounds mutant abort
wherever a case reaches it, so its verdict doesn't hang on memory
contents.

### The C ABI check

`scripts/abi-check.sh` holds the C ABI to its promises
([ADR-0001](adr/0001-qt-free-core-c-abi.md)): the core at HEAD against
the newest `vX.Y.Z` tag, or a tag, commit or source folder named as
its argument. It runs on Linux, with libabigail (`abigail-tools` on
Ubuntu): each tree's core-only build has its static archive linked
into a shared object that exports what the shared core `ecuio` exports
([ADR-0053](adr/0053-python-bindings.md)'s appendix), as an FFI
consumer would load it: the functions the tree's public headers
declare, listed by `scripts/ecuio_exports.py` (none that `internal.h`
declares: core uses those across its own files and never installs
them); `abidw`
dumps the functions and the types the public headers declare, and
`abidiff` compares the two. Before the builds, `scripts/api_check.py`
compares the installed headers themselves (core/CMakeLists.txt's
`ECUIO_PUBLIC_HEADERS`), as declarations: comments and formatting never count.
Output goes to `build-abi/` (`report.txt`, and `api.txt` for the
headers); either half failing fails the check.

- **Fails:** a function removed or its signature changed; a struct
  field moved, resized or retyped; a struct's size changed; an enum
  value renumbered.
- **Passes, reported:** a new function or variable; an enum value
  appended; a struct growing into its reserved room, with its size the
  same and every field outside the room where it was.
  `scripts/abi_report.py` tells that growth from a break by reading the
  report, since a libabigail suppression of the type would hide every
  other change to the struct with it.
- **Fails in the headers, keeping the layout:** a struct member renamed
  or retyped at the same size (`uint32_t` becoming `int32_t`) or gone,
  outside the reserved room; a `#define` or an enumerator gone or with
  another value; a function's, a callback's or a typedef's types
  changed, or one gone; an installed header gone. None changes the
  binary, so libabigail sees none, but each changes what a consumer's
  source means. A parameter renamed passes.

A deliberate break (before 1.0, a minor version may make one) goes in
`abi/suppressions.abignore` (libabigail's) or `abi/api_changes.txt`
(the headers', one name a line) with its reason and its release, and
comes out once that release is tagged and becomes the base. The rules
were checked against mutants of the headers (2026-10-29; the headers'
half 2026-11-04, `ApiCheckTest.SelfTest` pins its rules): every break
above fails, and the passes pass.

### Merging to main

The `main` ruleset takes a squash merge only, with a green `ci-result` and
one approval from the code owner (`.github/CODEOWNERS`, the LLMOrc
review account), given after the last push; a push dismisses it. Force
pushes and deletion are refused. The ruleset has no bypass and the
classic protection applies to admins, so the owner's merges pass the
same gate.

**Break glass.** When the review account or its token is down and a fix
can't wait: the owner (repo admin) adds a temporary bypass for the
admin role to the `main` ruleset (Settings, Rules, or
`gh api -X PUT repos/<owner>/<repo>/rulesets/<id>`), merges that one PR,
removes the bypass at once, and adds a line to
`docs/engineering-log.md` with the PR, the reason and the time the
bypass was open. The PR gets its review once the account is back.
