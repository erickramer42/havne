# Development guide

Building, testing and verifying, for contributors. CI is in [ci.md](ci.md).

## Start here

| | Windows | Linux | macOS |
|---|---|---|---|
| Qt | 6.12+, kit `msvc2022_64` | 6.12+, kit `linux_gcc_64` | 6.12+, kit `clang_64` |
| Compiler | MSVC 2022+ | GCC 10+ | Xcode 16+ |
| Also | Git Bash, for `scripts/verify.sh` | `libgl1-mesa-dev`, `libxkbcommon-dev` | |

CMake 3.21+ everywhere. GoogleTest is fetched on the first configure. Python
3 is optional (the pinned clang-tidy wheel, aqtinstall, the Python tests); a
core-only build needs no Qt. Android and iOS: [mobile-build.md](mobile-build.md).

**No Qt:** the core, `havne-cli` and their tests.

```sh
cmake -B build-core -DHAVNE_BUILD_CORE_ONLY=ON
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

**Windows, the app.** Build the Win32 tree first, so the x86 J2534
surrogate exists when the app tree is configured and copies it next to
`havne.exe`:

```sh
cmake -B build-win32 -A Win32 -DHAVNE_BUILD_CORE_ONLY=ON
cmake --build build-win32 --config Release --target ecuio-j2534-surrogate fake_j2534 fake_j2534_legacy
cmake -B build -DCMAKE_PREFIX_PATH=<qt-install>/msvc2022_64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

**Linux and macOS, the app:** `cmake -B build -DCMAKE_PREFIX_PATH=/path/to/qt`,
then build and test as above without `--config` and `-C` (single-config
generators); on macOS the app is a bundle (`build/app/Havne.app`).

Once the trees are configured, `scripts/verify.sh` is the everyday
rebuild-and-test ([Recommended verification
sequence](#recommended-verification-sequence)). A Windows source build needs
a Visual C++ Redistributable (x64) at least as new as the MSVC that built the
app and Qt (windeployqt doesn't copy it); the window under X11 needs
`libxkbcommon-x11-0` and `libxcb-cursor0`. A J2534 vendor driver is needed
only for a real adapter; the tests use the in-tree fake.

## Installing Qt with aqtinstall

Compiler minimums are Qt 6.12's (a core-only build needs just C++17); Android
builds need NDK r27 and JDK 21, iOS builds Xcode 16+ on macOS, every app build but iOS
needs QtBluetooth (`-m qtconnectivity`). Released aqtinstall (3.3.x)
can't install Qt 6.11+ ([#959](https://github.com/miurahr/aqtinstall/issues/959)):
install it from git (`pip install "git+https://github.com/miurahr/aqtinstall.git"`,
then `python -m aqt install-qt windows desktop 6.12.0 win64_msvc2022_64 -O <path>`;
the Qt online installer isn't affected). Pin it from PyPI here and in CI
("Temporary workarounds" in [ci.md](ci.md)) once a release carries the fix.

## Build configurations

**Full app, Windows: the two-tree layout, the Win32 tree first.** Every J2534
vendor DLL loads in a surrogate process of its own architecture
([ADR-0025](adr/j2534-backend.md)). Most are 32-bit, so their surrogate comes from a
core-only Win32 tree (Qt ships no 32-bit kits), which also builds the x86
fakes the cross-arch tests load; the app tree copies it next to `havne.exe`,
beside its own x64 surrogate. Visual Studio and Ninja Multi-Config are
multi-config: `--config` and `-C` are required.

**Ninja Multi-Config and sccache (Windows, optional)** share one job count and one compiler cache
across checkouts: configure inside the MSVC environment `scripts/msvc_env.sh` prints, with `-G
"Ninja Multi-Config"`, both `-DCMAKE_<C|CXX>_COMPILER_LAUNCHER=<sccache>` and
`-DHAVNE_EMBEDDED_DEBUG_INFO=ON` (sccache can't cache `/Zi`), or let `scripts/configure_tree.sh
<tree> x64|x86 [cmake args]` do it (`SCCACHE=none` or no sccache: cmake's default generator;
`--build <tree> <arch> <target>...` builds in the same environment). `scripts/verify.sh` then has
the sccache server list every worktree in `SCCACHE_BASEDIRS` (read only at server start; without it
a file compiled in another checkout never hits) and fails when a tree records another checkout's
headers as dependencies (`scripts/ninja_deps.py check <tree>` by hand); a new worktree then compiles
from the cache its siblings filled, and its build lines add the hits and the job count. `HAVNE_BUILD_JOBS` (default: the cores
divided by `HAVNE_BUILD_SLOTS`, 2, fewer when the free memory less `HAVNE_MEM_RESERVE_MB`, 1024, holds fewer jobs of
`HAVNE_BUILD_JOB_MB`, 800; ctest's `-j` likewise by `HAVNE_TEST_JOB_MB`, 400) and `HAVNE_LINK_JOBS` (4) set the parallelism.
Outside CI the tests, benches and fakes link without `/DEBUG` (`HAVNE_TEST_PDB=OFF`: no PDB, a fifth of a link's memory).
`HAVNE_REPRODUCIBLE` (on by default, MSVC Release) makes two builds of one commit match byte for byte ([ADR-0035](adr/releases.md));
spell any new MSVC compile option with a dash, because sccache reads a `/` spelling as a second input file and caches nothing.

**How the app tree finds the surrogates.** The x64 one is the app tree's own
`ecuio-j2534-surrogate` target. For the x86 one, with
`HAVNE_SURROGATE_SOURCE` (a CMake setting) unset, configure searches the
sibling `build-win32/surrogate/*/` and copies it next to `havne.exe` whenever
it changes (a set path that doesn't exist is a `FATAL_ERROR`; clear a cached
one with `cmake -B build -U HAVNE_SURROGATE_SOURCE`). The runtime variable
`ECUIO_SURROGATE_EXE` is separate: it points one run at a surrogate.
Detection runs only at configure time, so an app tree configured before the
Win32 surrogate existed has no copy step: re-run `cmake -B build` and look for
`Deploying Win32 J2534 surrogate`.

> **Rebuild both trees** after any change to `j2534_ptypes.h` or
> `surrogate_protocol.h`: each configure hashes them into
> `ECUIO_SUR_FINGERPRINT` and the surrogate refuses an `OP_OPEN` from another
> one ("built from other shared headers" in the session log). Other sources
> compiled into both trees carry no fingerprint: rebuild both after those too.

**The two fake vendors** compile the same source and differ only in their
`.def` export surface: `fake_j2534` exports `PassThruIoctl` (the spec
spelling) and `fake_j2534_legacy` exports `PassThruIoCtl` only, which pins the
loader's fallback resolver. A `__declspec(dllexport)` on the vendor functions
collapses the two into one.

## Recommended verification sequence

`scripts/verify.sh` (Git Bash on Windows; elsewhere it builds `build` and
runs ctest alone) rebuilds, tests and prints one line per step. The trees
must already be configured:

```sh
scripts/verify.sh                         # both trees, full suite, cross-arch
scripts/verify.sh --tests-only -R '^BridgeTest\.'   # a subset, no build
scripts/verify.sh --suite Bridge,Qml      # named suites, after the build
scripts/verify.sh --changed [--dry-run]   # the steps this branch needs, or the plan
scripts/verify.sh --cross-only            # win32, build and cross-arch alone
```

Full output goes to a folder per tree under the temp folder
(`scripts/out_dirs.sh log verify`). It fails, not passes, when `-R` matches no
test and when the env-gated routing case skips in the cross-arch step (the x86
paths are wrong then). `--cross-only` is the half CI never runs: Windows, a
configured `build-win32`. `--suite` and `--changed` are for the edit-and-check
loop; a pull request needs the plain run. `--changed` goes by `scripts/verify_scope.py`'s table, which holds the
rules (docs alone run nothing; a script without a registered self-test, such as `verify.sh`, takes
the full run; anything it can't read runs everything; a `changelog.d` fragment runs nothing). An areas run takes the
x86 steps only for `surrogate/`, `core/src/transports/j2534*`, `core/include/ecuio/j2534*` or `tests/*j2534*`, and the
app and `QmlTest.*` only for `app/` or `core/include/` (else it builds `verify_no_app`); a `skip` line says why. A run
less than full ends with `not a full verify`; a full run writes `full-run.stamp` in the tree's git folder, and a failing run removes it. `--target <name>` (repeatable, passed through by `verify-turn.sh`) builds only the named targets in `build` for a touched-only turn and skips win32 and cross-arch; it takes `-R`, `--suite`, `--build-only`, `--no-cross`, `--no-devices` and `--dry-run`, and `--changed`, `--cross-only` and `--tests-only` are usage errors, as are an empty or malformed name, while a name the tree doesn't know fails the build step: none becomes a full build or a pass. Its scope line names the targets and the skipped steps, and when the run also tests, a `warn` line says a test whose binary isn't among them runs as last built (`verify-turn.sh` prints its own line before its tests half).

Where several worktrees share a machine, run `scripts/verify-turn.sh` in
place of `verify.sh` (same flags): builds take one machine-wide build lock
(parallel builds ran out of memory), then test runs one machine-wide test lock
(parallel Windows test runs failed to start their programs, 0xc0000142). Both are thin wrappers over LLMOrc's `agent_tools turn` (`AGENT_TOOLS_DIR` names its checkout); `scripts/linux-turn.sh` runs a branch's scoped tests on the Linux host through the `linux` queue. `scripts/known-flakes.txt` lists quarantined cases, one `<test name> <added> <expiry> <root cause>` per line (dates YYYY-MM-DD); the expiry is at most 7 days after the added date, and `scripts/ctest_retry.sh` fails once it has passed.

- Run `git diff --cached --check` before committing after a merge or stash pop, because committed conflict markers fail every build that compiles the file while the Qt-free jobs stay green.
- Check every PID and DID def against a public J1979 or vendor table, never memory, because the def, the fake's reply and the decode test share one mistake and stay green.

For a change to the surrogate, the fakes or the J2534 client or transport:
rebuild both trees, Win32 first; run the full suite in a bare shell (the
cross-arch case must skip, visibly); then the cross-arch run ([Running
tests](#running-tests)). When tracing changed, read the session log
(`%TEMP%\ecuio-surrogate.log`, [surrogate.md](surrogate.md)) by eye once; each
spawn keeps the log it replaces under a dated name, the newest 50.

## Running tests

```sh
ctest --test-dir build -C Release --output-on-failure              # everything
ctest --test-dir build -C Release -R '^BridgeTest\.'               # one suite
build/tests/Release/test_core.exe --gtest_filter='CoreTest.SelfUnregister*'
```

Cases register as `Suite.Case`; anchor `-R` on the suite name, because
`-R Signal` also matches `CliSignalFileTest.TheLinesSayWhatTheLoaderRead`.
[testing.md](testing.md) lists the suites. A test finds its fixtures and fake
binaries through environment variables ctest sets (`HAVNE_TEST_SOURCE_DIR`,
`FAKE_J2534_DLL_PATH`, `HAVNE_CLI_PATH`), never through a path compiled in
(the compiler cache would reuse the object in another tree); a binary run by
hand needs them exported and aborts naming the missing one.

**Translations.** Shown strings go through `qsTr` or `tr`; a language is one more `app/translations/havne_<language>.ts` in `qt_add_translations` (`app/CMakeLists.txt`), refreshed by the target `update_translations`.

**QML tests** (`test_qml`) load the app's module against a real bridge. Each
`tests/qml/tst_*.qml` is one case, `QmlTest.<name>`, in a process of its own
(a theme over several files derives from a `<Name>Kit.qml`). ctest runs them
offscreen on the software renderer; by hand without
`QT_QPA_PLATFORM=offscreen` and `QT_QUICK_BACKEND=software` the windows show.
The page tests fail on any warning from the app's own QML, not on Qt's.

**J2534 suites carry a 30 s per-test timeout**, so a hang fails bounded as
`Failed (Timeout)`. With `ECUIO_EXPECT_J2534_DEVICES=<n>` the discovery test
fails unless that many devices are found; `scripts/verify.sh` sets 1 on
Windows (`--no-devices` without a Pass-Thru driver).

**Cross-arch run.** From the x64 tree, after building `build-win32`:

```sh
export ECUIO_SURROGATE_EXE='<repo>/build-win32/surrogate/Release/ecuio-j2534-surrogate.exe'
export ECUIO_FAKE_DLL='<repo>/build-win32/tests/Release/fake_j2534.dll'
ctest --test-dir build -C Release -R "J2534Routing|J2534Surrogate|J2534(Health|Connect|Talk|Car|Conversation|Modules|Operation)Test\." --output-on-failure
```

Use Windows-style paths (forward slashes are fine): MSYS translates paths in
arguments but not in environment values, so `/e/...` reaches Windows verbatim.
A variable not named `ECUIO_...` is ignored without a word: the routing case
(`J2534RoutingTest.X86FakeSelectsSurrogateBackendAndRoundTrips`) skips, the
other surrogate cases pass against the x64 surrogate and the run looks green.
Read the skip count, or use `scripts/verify.sh`, which fails on that skip. A
wrong value looks like a routing regression or a fast `ECUIO_ERR_LOAD_FAILED`:
echo the variable before diagnosing code. The fixed-name surrogate log always
holds the latest spawn and a suite run spawns dozens, so copy a log that is
evidence first.

**Fuzzing** isn't part of ctest; its tree, recipes and crash replay are in
[testing.md](testing.md).

**Coverage** (Windows): `scripts/coverage.sh` runs the suite under
OpenCppCoverage. CI's `win-coverage` runs it on `main` as four legs uploading
to Codecov ([testing.md](testing.md#coverage)), which waits for all four
(`after_n_builds: 4` in `.github/codecov.yml`): a leg that fails before its
upload leaves no coverage status until the run is repeated, and a leg rerun
alone counts as a fifth upload. Script cases, and a CLI script's own modes (`HAVNE_CASES_AT_ONCE=1`), run one at a time per tool, in
`COVERAGE_JOBS` (else `CTEST_PARALLEL_LEVEL`) tools side by side, dealt to the legs by `scripts/coverage_costs.txt` (seconds under the tool).

**The tests' Python.** `PythonTest.*`, `SchemaFixturesTest` and the CLI's script tests run under the Python the configure found (`-DPython3_EXECUTABLE=<venv python>`); a 32-bit Python 3.11+ with pytest given to `build-win32` adds the cross-arch package test.
A missing pytest or jsonschema fails them, never skips: in a venv, `pip install -r .github/jsonschema-requirements.txt pytest`. A test's environment lists optional packages in `ECUIO_OPTIONAL_PACKAGES` (`jsonschema,pytest`); none does today.

## The command-line client

`havne-cli` ([ADR-0031](adr/clients.md)) builds in every desktop tree, the
core-only one included; the app build copies it next to `havne.exe`.
`havne-cli --help` lists the commands; the common ones:

```sh
havne-cli stream mock://demo --values --count 20          # the simulated car
havne-cli stream elm327://COM5 --seconds 60               # an adapter: as the app would
havne-cli sim mock://sim --elm327 tcp:35000               # a simulated car as a WiFi adapter
```

`havne-cli layout check <file>` exits 0 when the layout file reads, 1 refused, 2 usage, 3 unreadable
([ADR-0057](adr/app.md)); `unnamed` counts the `key:` gauges no cell's `from` names a plugin for (ADR-0105).
A phone-only adapter is relayed by the app ([ADR-0047](adr/app-streams.md)): `adb forward tcp:35000
tcp:35000`, then stream `elm327://127.0.0.1:35000`. Output is JSON lines,
schema 1; a `slept` line marks a gap the machine's sleep made (ADR-0033), and
a non-replay `stream`'s `start` line anchors `t_us` to UTC (`t0_utc_us`, the bound
`t0_utc_within_us`, `clock`). A golden run (`Cli*` suites) compares the whole
output with `tests/golden/cli/`; after a deliberate change to it, rewrite the
golden file with the test's own command (`ctest -R '^CliGoldenTest\.' -V`
shows it) plus `--update`, and read the diff. A script that runs `havne-cli
stream --record` gets `/dev/null` on standard input, because the command
reads each input line as a marker and takes the script's own lines.

## Everyday tools

**QML lint:** run qmllint alone over the rsp the app build writes
(`qmllint @build/app/.rcc/qmllint/app_ui.rsp --json lint.json`, after a whole
app build); don't name a file after the rsp, which crashes qmllint 6.12.0.
The baseline is no warnings.

**Compiler warnings:** CI sets `HAVNE_WARNINGS_AS_ERRORS=ON`, so a GCC or
Clang warning in first-party code fails the job; locally it is off unless you
export it before the first configure. A warning that is wrong for one line
gets a pragma there with the reason, never a flag for the whole tree.
`scripts/verify.sh` prints the warning count per build step: keep it at 0.

**clang-tidy:** `.clang-tidy` runs the static-analysis and bug-finding
families over `core/`, `surrogate/`, `cli/` and `app/`; CI's `clang-tidy` job
fails on any warning, and the file says why each check is on or excluded.
Install the pinned wheel once (`python -m venv build-tidy-venv`, then
`pip install --require-hashes -r .github/clang-tidy-requirements.txt` in it),
then run `scripts/tidy.sh` from any shell (`--qt <kit>` adds `app/`).

A function past 80 lines or cognitive complexity 40 fails unless
`scripts/tidy-size-baseline.txt` lists it; a listed function that grew or a
stale line fails too, so the list only shrinks
(`scripts/tidy.sh --update-size-baseline`). A source file past 1,000 lines
fails the same way against `scripts/filelength-baseline.txt`. A warning that
is wrong at one line gets a `NOLINTNEXTLINE(<check>)` with the reason.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `QmlCacheGeneratedCode` unresolved externals after adding a QML file | Stale QML cache: a clean reconfigure (`rm -rf build`). |
| On Windows, every build recompiles the whole QML cache | `build/app/meta_types/app_ui_json_file_list.txt` stayed older than `app_ui_autogen/timestamp_<config>`. Touch the list. |
| A `QmlTest` fails with "Received a warning that resulted in a failure" | A binding in the app's QML warned (file and line in the message); a common cause is a delegate reading `index` (-1) while the model resets. |

A `test_qml` that exits at once with `module "App" is not installed` has an
`app_ui` consumer lacking `Q_IMPORT_QML_PLUGIN(AppPlugin)`. A stale `build-win32` shows as "built from other shared headers" or odd
cross-arch values: rebuild both trees, Win32 first. Surrogate child exit code
5 is an export not found by name, usually x86 `__stdcall` decoration (check
the `.def`; [surrogate.md](surrogate.md)). Mobile build and iOS Simulator
problems: [mobile-build.md](mobile-build.md#troubleshooting).

### A crash dump on Windows

Every MSVC Release build writes a PDB beside each binary
([ADR-0034](adr/releases.md)); each release publishes them as
`havne-X.Y.Z-windows-x64-symbols.zip`. As administrator, `reg add
"HKLM\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\havne.exe"
/v DumpType /t REG_DWORD /d 2` keeps a full dump of a crash in
`%LOCALAPPDATA%\CrashDumps`; open it in WinDbg or Visual Studio with the same
release's symbols. On Linux, core's USDT probes:
[linux.md](linux.md#probes-in-a-build-tree).

## Portability traps

CI builds core with GCC, MSVC and AppleClang and cross-compiles it for
Android and iOS, so code that compiles on MSVC isn't necessarily portable.
Designated initializers are C++20 (MSVC accepts them in C++17 mode, GCC
rejects them: use helpers such as `mk()` in `signal_sets.cpp`); `strncpy_s`
and the rest of Annex K are MSVC-only (use `copy_str()`); an implicit int to
enum conversion fails on MSVC with C2664.

- Build an edit inside an `#ifdef` on the other side too (the WSL tree) before it goes up, because the development compiler never sees that branch.
