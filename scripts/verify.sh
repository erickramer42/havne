#!/usr/bin/env bash
# scripts/verify.sh: build both trees and run the tests, one summary line
# per step. Full output goes to `scripts/out_dirs.sh log verify`/<step>.log; on a failure
# the relevant lines are printed and the script stops.
#
# Usage: scripts/verify.sh [--tests-only | --build-only] [--no-cross]
#                          [--no-devices] [-R <ctest regex> | --suite <names>]
#        scripts/verify.sh --cross-only [--no-devices]
#        scripts/verify.sh --changed [base] [--no-devices]
#        either with --dry-run: print the plan and run nothing
#
#   win32       build-win32's surrogate and fake DLLs (Windows, when
#               build-win32 exists). First, because the app build copies
#               the Win32 surrogate next to havne.exe.
#   build       the build tree. Both builds pass --parallel (MSBuild
#               builds projects side by side; the root CMakeLists.txt
#               adds /MP for a project's files): a clean build of build/
#               takes about a quarter of the time it does one at a time
#   ctest       the suite, or the -R subset (an -R matching nothing fails),
#               HAVNE_VERIFY_JOBS cases at a time (default 8: the suite
#               took 34 s at 8 against 260 s one at a time on the dev
#               machine; 1 runs them one at a time). On Windows, ECUIO_EXPECT_J2534_DEVICES=1 makes the
#               discovery test demand a device from the registry, since
#               the dev machine has a Pass-Thru driver installed;
#               --no-devices for a machine without one
#   cross-arch  J2534Routing, J2534Surrogate, J2534HealthTest,
#               J2534ConnectTest, J2534TalkTest, J2534CarTest,
#               J2534ConversationTest and J2534OperationTest,
#               against the x86 surrogate and fake
#               (Windows, needs build-win32; skipped with -R). Its line
#               names each case that skipped. Fails if the env-gated
#               routing case skips, since that means the paths were wrong;
#               any other skip is reported, not failed (the surrogate's
#               session-log case skips while another checkout's run holds
#               its fixed log name). Then build-win32's ComputedTest: the
#               computed machine's results bit for bit under the x86
#               compiler, which CI never builds. Then, where build-win32
#               has the shared core (HAVNE_SHARED_CORE), its own c_abi_shared and
#               ExportsTest.TheLibraryExportsTheDeclarations: the x86 DLL's
#               export table, undecorated names included, which CI never
#               builds; and PythonTest.*, the havne package against the
#               x86 core, where build-win32 was configured with a 32-bit
#               Python (the main checkout's build-py32-venv) and so
#               registers them; the line adds "x86 core N/M", M being
#               ComputedTest's cases, plus 2 and those with the shared core.
#
# --build-only runs win32 and build and stops: fresh binaries without the
# suite, for a machine that only runs them (the laptop at the car).
#
# --cross-only runs win32, build and the cross-arch step alone: the half of
# a branch's verify that CI never runs. It writes no stamp, takes no other
# scope (-R, --suite, --changed, --tests-only, --build-only, --no-cross) and
# needs build-win32; --no-devices changes nothing, as no device is read.
#
# --suite Bridge,Qml,c_abi runs the named suites: BridgeTest.*, QmlTest.*
# and c_abi, a single test. A name that matches no test fails.
#
# --changed with --build-only or --tests-only runs one half of its plan, the
# two halves scripts/verify-turn.sh runs apart (the build outside its lock).
#
# Anything less than the full run prints what it skipped and ends with a
# "not a full verify" line, and says whether clang-tidy applies. A full
# run that ran every step writes `scripts/out_dirs.sh state full-run.stamp` (HEAD's
# SHA, whether the tree stayed clean, and the main ctest step's passed,
# skipped and total), which a PR's preflight reads.
#
# The trees must already be configured (docs/development.md).
set -u
cd "$(dirname "$0")/.." || exit 2
LOGDIR=$(bash scripts/out_dirs.sh log verify) || exit 2
STAMP=$(bash scripts/out_dirs.sh state full-run.stamp) || exit 2

usage_error() { echo "$1" >&2; exit 2; }

tests_only=0
build_only=0
cross=1
devices=1
regex=""
have_suite=0
suites=""
changed=0
base=""
dry=0
cross_only=0
targets=""
have_target=0
while [ $# -gt 0 ]; do
    case "$1" in
        --target)
            have_target=1
            case "${2:-}" in
                "") usage_error "--target needs a target name" ;;
                -*|*[!A-Za-z0-9_.+-]*) usage_error "--target: '$2' is not a CMake target name" ;;
            esac
            targets="${targets:+$targets }$2"
            shift
            ;;
        --tests-only) tests_only=1 ;;
        --build-only) build_only=1 ;;
        --no-cross) cross=0 ;;
        --no-devices) devices=0 ;;
        --cross-only) cross_only=1 ;;
        -R) regex="${2:-}"; shift ;;
        --suite) have_suite=1; suites="${2:-}"; shift ;;
        --changed)
            changed=1
            case "${2:-}" in ""|-*) ;; *) base=$2; shift ;; esac
            ;;
        --dry-run) dry=1 ;;
        -h|--help) sed -n '2,/^set -u$/{/^set -u$/!p}' "$0"; exit 0 ;;
        *) echo "unknown argument: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done
if [ "$build_only" = 1 ] && { [ "$tests_only" = 1 ] || [ -n "$regex" ] || [ "$have_suite" = 1 ]; }; then
    usage_error "--build-only runs no tests: it takes neither --tests-only, -R nor --suite"
fi
if [ -n "$regex" ] && [ "$have_suite" = 1 ]; then
    usage_error "-R and --suite both pick the tests: use one"
fi
if [ "$changed" = 1 ] && { [ "$cross" = 0 ] || [ -n "$regex" ] || [ "$have_suite" = 1 ]; }; then
    usage_error "--changed picks the steps itself: it takes only a base, --build-only, --tests-only, --no-devices and --dry-run"
fi

if [ "$cross_only" = 1 ] && { [ "$tests_only" = 1 ] || [ "$build_only" = 1 ] || [ "$cross" = 0 ] \
        || [ -n "$regex" ] || [ "$have_suite" = 1 ] || [ "$changed" = 1 ]; }; then
    usage_error "--cross-only runs win32, build and cross-arch: it takes only --no-devices and --dry-run"
fi
if [ "$have_target" = 1 ] && { [ "$changed" = 1 ] || [ "$cross_only" = 1 ] || [ "$tests_only" = 1 ]; }; then
    usage_error "--target builds the named targets alone: it takes no --changed, --cross-only or --tests-only"
fi

windows=0
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) windows=1 ;; esac
have_win32=0
[ "$windows" = 1 ] && [ -d build-win32 ] && have_win32=1
if [ "$cross_only" = 1 ] && [ "$have_win32" = 0 ]; then
    usage_error "--cross-only needs Windows and a configured build-win32"
fi

cache_value() { sed -n "s/^$2:[A-Z]*=//p" "$1/CMakeCache.txt" 2> /dev/null | tr -d '\r'; }

python_cmd() {
    local p
    for p in python python3; do
        "$p" -I -c '' 2>/dev/null && { echo "$p"; return 0; }
    done
    return 1
}

# Sets plan, plan_reason, tidy and tidy_why for the paths changed since $1
classify() {
    local py tracked untracked out key value
    plan=""
    py=$(python_cmd) || return 1
    # --no-renames lists a moved file's old path too
    tracked=$(git -c core.quotepath=off diff --name-only --no-renames "$1" --) || return 1
    untracked=$(git -c core.quotepath=off ls-files --others --exclude-standard) || return 1
    out=$(printf '%s\n%s\n' "$tracked" "$untracked" | "$py" -I scripts/verify_scope.py classify) || return 1
    while IFS='=' read -r key value; do
        value=${value%$'\r'}
        case "$key" in
            plan) plan=$value ;;
            reason) plan_reason=$value ;;
            tidy) tidy=$value ;;
            tidy_why) tidy_why=$value ;;
            regex) plan_regex=$value ;;
            cross) plan_cross=$value ;;
            app) plan_app=$value ;;
        esac
    done <<< "$out"
    [ -n "$plan" ]
}

suite_each=""
if [ "$have_suite" = 1 ]; then
    py=$(python_cmd) || usage_error "--suite needs Python 3"
    out=$("$py" -I scripts/verify_scope.py suite "$suites") || exit 2
    out=$(printf '%s' "$out" | tr -d '\r')
    regex=${out%%$'\n'*}
    suite_each=${out#*$'\n'}
fi

# What runs. scope says why this isn't the full run; empty on the full run
do_win32=1
do_build=1
do_tests=1
do_cross=1
do_main=1
do_app=1
scope=""
plan=""
plan_reason=""
plan_regex=""
plan_cross=""
plan_app=""
tidy=""
tidy_why=""
add_scope() { scope="${scope:+$scope, }$1"; }

if [ "$changed" = 1 ]; then
    if [ -n "$base" ]; then
        git rev-parse -q --verify "$base^{commit}" > /dev/null \
            || usage_error "--changed: no commit named $base"
    else
        base=$(git merge-base HEAD origin/main 2> /dev/null)
    fi
    if [ -z "$base" ] || ! classify "$base"; then
        plan=full
        plan_reason="the changed files can't be read (no origin/main, or no Python)"
    fi
    case "$plan" in
        none)
            do_win32=0; do_build=0; do_tests=0; do_cross=0
            add_scope "$plan_reason"
            ;;
        scripts)
            do_win32=0; do_build=0; do_cross=0
            regex=$plan_regex
            add_scope "$plan_reason"
            ;;
        qml)
            do_win32=0; do_cross=0
            regex=${plan_regex:-'^QmlTest\.'}
            add_scope "$plan_reason"
            ;;
        areas)
            regex=$plan_regex
            if [ "$plan_cross" != yes ]; then do_win32=0; do_cross=0; fi
            [ "$plan_app" = no ] && [ "$(cache_value build HAVNE_BUILD_CORE_ONLY)" = OFF ] && do_app=0
            add_scope "$plan_reason"
            ;;
    esac
fi
[ "$have_target" = 1 ] && { do_win32=0; do_cross=0; add_scope "--target $targets (win32 and cross-arch skipped)"; }
[ "$tests_only" = 1 ] && { do_win32=0; do_build=0; add_scope "--tests-only"; }
[ "$build_only" = 1 ] && { do_tests=0; do_cross=0; add_scope "--build-only"; }
[ "$cross" = 0 ] && { do_cross=0; add_scope "--no-cross"; }
[ "$cross_only" = 1 ] && { do_main=0; add_scope "--cross-only"; }
if [ "$have_suite" = 1 ]; then
    do_cross=0
    add_scope "--suite $suites"
elif [ "$changed" = 0 ] && [ -n "$regex" ]; then
    do_cross=0
    add_scope "-R $regex"
fi
[ "$windows" = 1 ] && [ "$devices" = 0 ] && [ "$cross_only" = 0 ] && add_scope "--no-devices"

# What a scoped run left out, for its last line
skipped=""
add_skipped() { skipped="${skipped:+$skipped, }$1"; }
[ "$have_win32" = 1 ] && [ "$do_win32" = 0 ] && add_skipped win32
[ "$do_build" = 0 ] && add_skipped build
if [ "$do_tests" = 0 ] || [ "$do_main" = 0 ]; then
    add_skipped "the suite"
elif [ -n "$regex" ]; then
    add_skipped "the suite outside $regex"
fi
[ "$have_win32" = 1 ] && [ "$do_cross" = 0 ] && add_skipped cross-arch
[ "$have_target" = 1 ] && add_skipped "every target but $targets"
[ "$do_build" = 1 ] && [ "$do_app" = 0 ] && add_skipped "the app build and QmlTest"
[ "$windows" = 1 ] && [ "$devices" = 0 ] && [ "$cross_only" = 0 ] && add_skipped "the J2534 device check"

note() { printf '%-11s %s\n' "$1" "$2"; }

tidy_line() {
    if [ -z "$tidy" ]; then
        local b
        b=$(git merge-base HEAD origin/main 2> /dev/null)
        [ -n "$b" ] && classify "$b" || { note tidy "unknown: no origin/main to compare with"; return; }
    fi
    if [ "$tidy" = yes ]; then note tidy "applies: $tidy_why"
    else note tidy "doesn't apply: $tidy_why"; fi
}

if [ "$changed" = 1 ]; then
    if [ "$plan" = full ]; then note scope "full run: $plan_reason"
    elif [ "$plan" = areas ]; then note scope "areas: $plan_reason"
    else note scope "$plan: $plan_reason"; fi
elif [ -n "$scope" ]; then
    note scope "$scope"
fi
[ "$have_target" = 1 ] && [ "$do_tests" = 1 ] && note warn \
    "builds only $targets: a test whose binary isn't among them runs as last built"
if [ "$plan" = areas ]; then
    [ "$have_win32" = 1 ] && [ "$plan_cross" != yes ] && note skip \
        "win32 and cross-arch: no surrogate/, core/src/transports/j2534*, core/include/ecuio/j2534* or tests/*j2534* path changed"
    [ "$do_build" = 1 ] && [ "$do_app" = 0 ] && note skip \
        "the app build and QmlTest: nothing under app/ or core/include/ changed (builds verify_no_app)"
fi

if [ "$dry" = 1 ]; then
    run_or_skip() { if [ "$2" = 1 ]; then note "$1" "run${3:+: $3}"; else note "$1" skip; fi; }
    [ "$changed" = 1 ] && [ -n "$base" ] && note growth "run first: test_size.py delta (a warning only)"
    [ "$have_win32" = 1 ] && run_or_skip win32 "$do_win32"
    [ "$changed" = 1 ] && [ "$tests_only" = 0 ] && [ "$plan" != none ] && [ "$plan" != qml ] \
        && note clang "run: clang_syntax.py check build --changed (skips where clang is not found)"
    run_or_skip build "$do_build" "$([ "$do_app" = 0 ] && echo "verify_no_app (no app)")$([ "$have_target" = 1 ] && echo "--target $targets")"
    run_or_skip ctest "$((do_main * do_tests))" "${regex:-the whole suite}"
    [ "$have_win32" = 1 ] && run_or_skip cross-arch "$do_cross"
    { [ -n "$scope" ] || [ "$changed" = 1 ]; } && tidy_line
    [ -n "$scope" ] && note skipped "${skipped:-nothing}"
    echo "dry run: nothing ran"
    exit 0
fi

# The last word of any scoped run, a failed one included
finish_scoped() {
    tidy_line
    echo "not a full verify: skipped ${skipped:-nothing}; run scripts/verify.sh before a PR"
}
if [ -n "$scope" ]; then
    trap finish_scoped EXIT
elif [ "$changed" = 1 ]; then
    tidy_line
fi

# A failed or partial full run must not leave an earlier run's stamp behind
full=0
if [ -z "$scope" ] && [ "$have_win32" = 1 ]; then
    full=1
    rm -f "$STAMP"
    head_start=$(git rev-parse HEAD)
    dirty_start=$(git status --porcelain)
fi

line() { printf '%-11s %-5s %4s s  %s\n' "$1" "$2" "$3" "$4"; }

# Runs "$@" into $LOGDIR/$name.log; sets rc and dur.
run() {
    local name=$1; shift
    local start=$SECONDS
    "$@" >"$LOGDIR/$name.log" 2>&1
    rc=$?
    dur=$((SECONDS - start))
}

build_failed() {
    line "$1" FAIL "$dur" "see $LOGDIR/$1.log"
    grep -E 'error [A-Z]+[0-9]+|fatal error|error:|CMake Error' "$LOGDIR/$1.log" \
        | sort -u | head -n 20
    exit 1
}

warnings() {
    grep -E 'warning [A-Z]+[0-9]+|warning:' "$LOGDIR/$1.log" | sort -u | wc -l | tr -d ' '
}

# A ctest log's counts: "<passed> <total> <skipped>"
ctest_counts() {
    local log=$1 total failed skipped
    total=$(grep -oE 'out of [0-9]+' "$log" | tail -n 1 | grep -oE '[0-9]+')
    failed=$(grep -oE '[0-9]+ tests? failed' "$log" | tail -n 1 | grep -oE '^[0-9]+')
    skipped=$(grep -cE '^[[:space:]]+[0-9]+ - .*\(Skipped\)$' "$log")
    total=${total:-0}; failed=${failed:-0}
    echo "$((total - failed)) $total $skipped"
}

# Summarizes a ctest log: "<passed>/<total> passed, <n> skipped".
ctest_summary() {
    local passed total skipped
    read -r passed total skipped <<< "$(ctest_counts "$1")"
    echo "$passed/$total passed, $skipped skipped"
}

# The cases a ctest log lists as skipped, one name a line
skipped_cases() {
    sed -nE 's/^[[:space:]]+[0-9]+ - (.*) \(Skipped\)[[:space:]]*$/\1/p' "$1"
}

ctest_failed() {
    line "$1" FAIL "$dur" "$(ctest_summary "$LOGDIR/$1.log"); see $LOGDIR/$1.log"
    sed -n '/The following tests FAILED:/,$p' "$LOGDIR/$1.log" | head -n 25
    grep -E 'No tests were found' "$LOGDIR/$1.log"
    exit 1
}

. scripts/sccache_server.sh

# A Ninja tree on Windows builds in its arch's MSVC environment, through
# sccache when it is the tree's launcher; _CL_'s /MP cap means nothing there
build_tree() {
    local tree=$1 arch=$2 sc py; shift 2
    case "$(cache_value "$tree" CMAKE_GENERATOR)" in
        Ninja*) ;;
        *) cmake --build "$tree" --config Release --parallel "$@"; return ;;
    esac
    (
        if [ "$windows" = 1 ]; then
            envf=$tree/msvc-env.sh
            tools=$(cache_value "$tree" CMAKE_CXX_COMPILER | sed -n 's|.*/MSVC/\([^/]*\)/.*|\1|p')
            if ! grep -qF "MSVC/$tools/" "$envf" 2>/dev/null; then
                scripts/msvc_env.sh "$arch" > "$envf.tmp" && [ -s "$envf.tmp" ] && mv "$envf.tmp" "$envf" || { rm -f "$envf.tmp"; exit 1; }
            fi
            . "$envf"
            unset _CL_ CL
        fi
        sc=$(cache_value "$tree" CMAKE_CXX_COMPILER_LAUNCHER)
        case "$sc" in *sccache*) sccache_server "$sc" || exit 1 ;; *) sc="" ;; esac
        py=$(python_cmd) || py=""
        [ -z "$sc" ] || [ -z "$py" ] || "$py" -I scripts/ninja_deps.py purge "$tree"
        j=$(build_jobs)
        echo "build jobs $j"
        cmake --build "$tree" --config Release --parallel "$j" "$@" || exit 1
        [ -z "$sc" ] || [ -z "$py" ] || "$py" -I scripts/ninja_deps.py check "$tree" || exit 1
        [ -z "$sc" ] || "$sc" --show-stats | sed -nE 's/^Cache (hits|misses) +([0-9]+)$/sccache \1 \2/p'
    )
}

# "<hits>/<hits + misses> cached" from a Ninja tree's log, else nothing
cached() {
    local hits misses jobs
    hits=$(sed -n 's/^sccache hits //p' "$LOGDIR/$1.log" | awk '{s += $1} END {print s + 0}')
    misses=$(sed -n 's/^sccache misses //p' "$LOGDIR/$1.log" | awk '{s += $1} END {print s + 0}')
    jobs=$(sed -n 's/^build jobs \([0-9]*\)$/\1/p' "$LOGDIR/$1.log" | paste -sd'+' -)
    grep -q '^sccache hits ' "$LOGDIR/$1.log" && printf ', %s/%s cached' "$hits" "$((hits + misses))"
    [ -z "$jobs" ] || printf ', %s jobs' "$jobs"
}

if [ "$changed" = 1 ] && [ -n "$base" ]; then
    py=$(python_cmd) || py=""
    if [ -n "$py" ]; then
        "$py" -I scripts/test_size.py delta "$base" --body-file .dispatch-body.md
        rc=$?
        [ "$rc" = 1 ] && echo "test growth: the pull request body will need a Tests: line (docs/testing.md)"
    fi
fi

if [ "$changed" = 1 ] && [ "$tests_only" = 0 ] && [ "$plan" != none ] && [ "$plan" != qml ]; then
    py=$(python_cmd) || py=""
    if [ -n "$py" ]; then
        "$py" -I scripts/clang_syntax.py check build --changed ${base:+"$base"} || exit 1
    fi
fi

if [ "$do_build" = 1 ]; then
    if [ "$do_win32" = 1 ] && [ "$have_win32" = 1 ]; then
        # test_signals and test_sandbox build here for the cross-arch step's
        # x86 core checks (ComputedTest and test_sandbox's suites).
        # The x86 shared core, havne-cli (whose ELM327 emulator
        # PythonTest.test_read_pids runs) and the CLI fixtures the PythonTest
        # cases write their plugins with join the one build call when the
        # cache has the option; an older tree's cache gets it from the
        # first call's configure, so those targets follow in a second
        win32_targets="ecuio-j2534-surrogate fake_j2534 fake_j2534_legacy test_signals test_sandbox"
        shared_listed=0
        if grep -q '^HAVNE_SHARED_CORE:BOOL=ON' build-win32/CMakeCache.txt; then
            win32_targets="$win32_targets ecuio test_c_abi_shared havne-cli cli_unlock_fixture cli_dump_fixture cli_write_fixture"
            shared_listed=1
        fi
        # shellcheck disable=SC2086
        run win32 build_tree build-win32 x86 --target $win32_targets
        [ "$rc" = 0 ] || build_failed win32
        if [ "$shared_listed" = 0 ] && grep -q '^HAVNE_SHARED_CORE:BOOL=ON' build-win32/CMakeCache.txt; then
            win32_dur=$dur
            run win32-shared build_tree build-win32 x86 --target ecuio test_c_abi_shared havne-cli cli_unlock_fixture cli_dump_fixture cli_write_fixture
            [ "$rc" = 0 ] || build_failed win32-shared
            cat "$LOGDIR/win32-shared.log" >> "$LOGDIR/win32.log"
            dur=$((win32_dur + dur))
        fi
        line win32 ok "$dur" "$(warnings win32) warnings$(cached win32)"
    fi
    build_args=()
    [ "$do_app" = 1 ] || build_args=(--target verify_no_app)
    # shellcheck disable=SC2206
    [ "$have_target" = 0 ] || build_args=(--target $targets)
    run build build_tree build x64 ${build_args[@]+"${build_args[@]}"}
    [ "$rc" = 0 ] || build_failed build
    line build ok "$dur" "$(warnings build) warnings$(cached build)"
fi
[ "$do_tests" = 0 ] && exit 0

jobs=$(jobs_for "${HAVNE_VERIFY_JOBS:-8}" "${HAVNE_TEST_JOB_MB:-400}")
if [ "$do_main" = 1 ]; then
    if [ "$windows" = 1 ] && [ "$devices" = 1 ]; then
        export ECUIO_EXPECT_J2534_DEVICES=1
    fi
    if [ -n "$suite_each" ]; then
        registered=$(ctest --test-dir build -C Release -N | sed -nE 's/^ *Test +#[0-9]+: //p' | tr -d '\r')
        while IFS=$'\t' read -r name one; do
            grep -qE "$one" <<< "$registered" || usage_error "--suite: no test in build matches $name"
        done <<< "$suite_each"
    fi
    if [ -n "$regex" ]; then
        run ctest ctest --test-dir build -C Release -j "$jobs" --output-on-failure --no-tests=error -R "$regex"
    else
        run ctest ctest --test-dir build -C Release -j "$jobs" --output-on-failure --no-tests=error
    fi
    [ "$rc" = 0 ] || ctest_failed ctest
    line ctest ok "$dur" "$(ctest_summary "$LOGDIR/ctest.log"), $jobs at a time"
fi

if [ "$do_cross" = 1 ] && [ "$have_win32" = 1 ]; then
    ECUIO_SURROGATE_EXE="$(cygpath -m "$PWD")/build-win32/surrogate/Release/ecuio-j2534-surrogate.exe"
    ECUIO_FAKE_DLL="$(cygpath -m "$PWD")/build-win32/tests/Release/fake_j2534.dll"
    export ECUIO_SURROGATE_EXE ECUIO_FAKE_DLL
    run cross-arch ctest --test-dir build -C Release -j "$jobs" --output-on-failure \
        --no-tests=error -R "J2534Routing|J2534Surrogate|J2534(Health|Connect|Talk|Car|Conversation|Modules|Operation)Test\."
    [ "$rc" = 0 ] || ctest_failed cross-arch
    summary=$(ctest_summary "$LOGDIR/cross-arch.log")
    skips=$(skipped_cases "$LOGDIR/cross-arch.log" | paste -sd ',' - | sed 's/,/, /g')
    if skipped_cases "$LOGDIR/cross-arch.log" \
        | grep -qxF J2534RoutingTest.X86FakeSelectsSurrogateBackendAndRoundTrips; then
        line cross-arch FAIL "$dur" "$summary ($skips): the routing case skipped, so the x86 paths are wrong"
        exit 1
    fi
    # The x86 computed machine (test_signals' ComputedTest) and the x86
    # WAMR and sandbox (test_sandbox's suites), then the shared core's two
    # checks and the Python package's tests where a 32-bit Python
    # registered them, in build-win32's own ctest
    cross_dur=$dur
    want=0
    pattern=''
    for suite in ComputedTest WamrBuildTest WasmCheckTest SandboxTest; do
        cases=$(ctest --test-dir build-win32 -C Release -N -R "^$suite\\." 2>/dev/null \
            | sed -n 's/^Total Tests: //p' | tr -d '\r')
        [ "${cases:-0}" -gt 0 ] || {
            line cross-arch FAIL "$dur" "$summary: build-win32 lists no $suite case (is its test binary built there?)"
            exit 1
        }
        want=$((want + cases))
        pattern="${pattern:+$pattern|}$suite\\..*"
    done
    if grep -q '^HAVNE_SHARED_CORE:BOOL=ON' build-win32/CMakeCache.txt; then
        py32=$(ctest --test-dir build-win32 -C Release -N -R '^PythonTest\.' 2>/dev/null \
            | sed -n 's/^Total Tests: //p' | tr -d '\r')
        want=$((want + 2 + ${py32:-0}))
        pattern="$pattern|c_abi_shared|ExportsTest\.TheLibraryExportsTheDeclarations|PythonTest\..*"
    fi
    run cross-arch-core ctest --test-dir build-win32 -C Release --output-on-failure \
        --no-tests=error -R "^($pattern)\$"
    dur=$((cross_dur + dur))
    [ "$rc" = 0 ] || ctest_failed cross-arch-core
    x86="; x86 core $(ctest_summary "$LOGDIR/cross-arch-core.log" | cut -d' ' -f1)"
    [ "$x86" = "; x86 core $want/$want" ] || {
        line cross-arch FAIL "$dur" "$summary$x86: the x86 core's $want checks didn't all run"
        exit 1
    }
    line cross-arch ok "$dur" "$summary$x86${skips:+: $skips}"
fi

if [ "$full" = 1 ]; then
    clean=1
    { [ -n "$dirty_start" ] || [ -n "$(git status --porcelain)" ] \
        || [ "$(git rev-parse HEAD)" != "$head_start" ]; } && clean=0
    # The main ctest step's counts, so a preflight can see a tree that
    # registered fewer tests than a release had
    read -r passed total skipped <<< "$(ctest_counts "$LOGDIR/ctest.log")"
    printf 'sha=%s\nclean=%s\ndate=%s\npassed=%s\nskipped=%s\ntotal=%s\n' \
        "$head_start" "$clean" "$(date '+%Y-%m-%d %H:%M:%S %z')" \
        "$passed" "$skipped" "$total" > "$STAMP"
    if [ "$clean" = 1 ]; then note stamp "${head_start:0:7}, tree clean"
    else note stamp "${head_start:0:7}, tree not clean: no use to a PR's preflight"; fi
fi
