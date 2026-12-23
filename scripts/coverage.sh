#!/usr/bin/env bash
# scripts/coverage.sh: line coverage of the first-party C++ (core/,
# surrogate/, app/) over the whole ctest suite, Windows only. One summary
# line per step, as in verify.sh; logs and reports go to
# `scripts/out_dirs.sh log coverage`.
#
# Usage: scripts/coverage.sh [--tests-only] [--no-devices] [--part <gtest|k/n>] [-R <ctest regex>]
#
#   configure   build-coverage, once, if it doesn't exist: the app and the
#               tests, RelWithDebInfo with /Od /Ob0, so there are PDBs and
#               no inlining to hide lines. Release Qt, so no debug kit
#   build       build-coverage, RelWithDebInfo
#   coverage    each gtest binary run whole, then ctest for the other cases
#               (scripts, QML), under OpenCppCoverage with --cover_children,
#               so every test process and the x64 surrogate child it spawns
#               count. Report: cobertura.xml there (repo-relative
#               paths, one entry per file; CI uploads it to Codecov); logs
#               cover-<binary>.log and cover-ctest.log. Failing tests are
#               listed but don't stop the report: the build is unoptimized
#               and the tool attaches to every process, so a timing case can
#               miss its bounds. A whole binary shares one process across its
#               cases, so a knob a case leaks reaches the next
#
# Not counted: QML/JS (OpenCppCoverage sees only native code), the x86
# surrogate (the cross-arch run isn't covered), the tests and the fake
# DLLs. OPENCPPCOVERAGE names the tool if it isn't on PATH or in
# Program Files; QT_PREFIX the Qt kit (by default the one `build` was
# configured with, from its CMakeCache.txt).
set -u
cd "$(dirname "$0")/.." || exit 2
LOGDIR=$(bash scripts/out_dirs.sh log coverage) || exit 2
TREE=build-coverage

tests_only=0
devices=1
regex=""
part=all
while [ $# -gt 0 ]; do
    case "$1" in
        --tests-only) tests_only=1 ;;
        --no-devices) devices=0 ;;
        -R) regex="${2:-}"; shift ;;
        --part) part="${2:-}"; shift ;;
        -h|--help) sed -n '2,27p' "$0"; exit 0 ;;
        *) echo "unknown argument: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done
# --part is judged where it is read: k from 1 and no more than n
case "$part" in
    all|gtest) ;;
    *) if ! [[ $part =~ ^([1-9][0-9]*)/([1-9][0-9]*)$ ]] || [ "${BASH_REMATCH[1]}" -gt "${BASH_REMATCH[2]}" ]; then
           echo "--part takes gtest or <k>/<n> with k from 1 to n" >&2; exit 2
       fi ;;
esac

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) ;;
    *) echo "coverage.sh runs on Windows only (OpenCppCoverage)" >&2; exit 2 ;;
esac

tool=${OPENCPPCOVERAGE:-$(command -v OpenCppCoverage || true)}
[ -n "$tool" ] || tool="/c/Program Files/OpenCppCoverage/OpenCppCoverage.exe"
if [ ! -x "$tool" ]; then
    echo "OpenCppCoverage not found: winget install OpenCppCoverage.OpenCppCoverage, or set OPENCPPCOVERAGE" >&2
    exit 2
fi

line() { printf '%-11s %-5s %4s s  %s\n' "$1" "$2" "$3" "$4"; }

# Runs "$@" into $LOGDIR/$name.log; sets rc and dur. MSYS path conversion
# is off: it rewrites /Od into a path and mangles html:<dir>.
run() {
    local name=$1; shift
    local start=$SECONDS
    MSYS_NO_PATHCONV=1 "$@" >"$LOGDIR/$name.log" 2>&1
    rc=$?
    dur=$((SECONDS - start))
}

build_failed() {
    line "$1" FAIL "$dur" "see $LOGDIR/$1.log"
    grep -E 'error [A-Z]+[0-9]+|fatal error|error:|CMake Error' "$LOGDIR/$1.log" \
        | sort -u | head -n 20
    exit 1
}

if [ "$tests_only" = 0 ]; then
    if [ ! -f "$TREE/CMakeCache.txt" ]; then
        qt=${QT_PREFIX:-$(sed -n 's/^CMAKE_PREFIX_PATH:[A-Z]*=//p' build/CMakeCache.txt 2>/dev/null)}
        if [ -z "$qt" ]; then
            echo "no Qt kit: set QT_PREFIX, or configure build first (docs/development.md, Build configurations)" >&2
            exit 2
        fi
        # HAVNE_COVERAGE_NINJA=1 (CI, from a Developer shell): a Ninja tree with
        # sccache and /Z7, since the Visual Studio generator ignores a launcher
        gen=(); dbg=/Zi
        if [ "${HAVNE_COVERAGE_NINJA:-0}" = 1 ]; then
            gen=(-G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
                 -DCMAKE_C_COMPILER_LAUNCHER=sccache -DCMAKE_CXX_COMPILER_LAUNCHER=sccache)
            dbg=/Z7
        fi
        run configure cmake -B "$TREE" ${gen[@]+"${gen[@]}"} \
            -DCMAKE_PREFIX_PATH="$qt" -DHAVNE_CLI_TEST_SEAMS=ON \
            "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=$dbg /Od /Ob0 /DNDEBUG" \
            "-DCMAKE_C_FLAGS_RELWITHDEBINFO=$dbg /Od /Ob0 /DNDEBUG"
        [ "$rc" = 0 ] || build_failed configure
        line configure ok "$dur" "$TREE"
    else
        run configure cmake -B "$TREE" -DHAVNE_CLI_TEST_SEAMS=ON
        [ "$rc" = 0 ] || build_failed configure
    fi
    run build cmake --build "$TREE" --config RelWithDebInfo --parallel
    [ "$rc" = 0 ] || build_failed build
    line build ok "$dur" ""
fi

# A multi-config tree puts binaries in a folder per configuration, a Ninja tree's are one level up
bindir=$TREE/tests/RelWithDebInfo
grep -q '^CMAKE_GENERATOR:INTERNAL=Ninja' "$TREE/CMakeCache.txt" 2>/dev/null && bindir=$TREE/tests
if [ "$devices" = 1 ]; then
    export ECUIO_EXPECT_J2534_DEVICES=1
fi
root=$(cygpath -w "$PWD")
export HAVNE_TEST_SOURCE_DIR="$root"
# trap: --modules matches real paths, so a junctioned tree reports 0/0
treedir="$root\\$TREE"
target=$(powershell.exe -NoProfile -Command "(Get-Item -LiteralPath '$treedir').Target" 2>/dev/null | tr -d '\r' | head -n 1)
[ -n "$target" ] && treedir=$target
# tests/CMakeLists.txt puts the fake DLL in tests/<config> under every generator
fakedll=$TREE/tests/RelWithDebInfo/fake_j2534.dll
if [ ! -f "$fakedll" ]; then
    line coverage FAIL 0 "fake_j2534.dll is not at $fakedll; build the tree first"
    exit 1
fi
export FAKE_J2534_DLL_PATH="$(cygpath -w "$PWD/$fakedll")"
ctest_args=(--test-dir "$(cygpath -m "$PWD/$TREE")" -C RelWithDebInfo --output-on-failure --no-tests=error)
[ -n "$regex" ] && ctest_args+=(-R "$regex")
rm -rf "$LOGDIR/html" "$LOGDIR"/rc-* "$LOGDIR"/raw*.xml "$LOGDIR"/cover-*.log "$LOGDIR/cobertura.xml"
# A program the tool starts runs under a debugger, which gives it Windows'
# debug heap: an allocation-heavy case runs many times slower there.
export _NO_DEBUG_HEAP=1
cover() { # cover <name> <seconds, 0 for none> <program> [args...]: into raw-<name>.xml
    local name=$1 limit=$2; shift 2
    run "cover-$name" timeout --kill-after=10 "$limit" "$tool" --quiet --cover_children \
        --modules "$treedir" \
        --sources "$root\\core" --sources "$root\\surrogate" --sources "$root\\cli" --sources "$root\\app" \
        --export_type "cobertura:$(cygpath -w "$LOGDIR")\\raw-$name.xml" \
        -- "$@"
}
# A gtest binary runs whole: a ctest case is a process, which costs seconds
# under the tool. The bound stands in for ctest's per-case TIMEOUT.
start=$SECONDS
owned=""
skip=""
failed=""
gtest_jobs=${COVERAGE_JOBS:-3}
if [ -z "$regex" ]; then
    # Binaries with a RUN_SERIAL case (shared logs, the fake DLL's knobs) run alone, last
    # A list that can't be read would run the serial binaries in the parallel batch
    listed=$(ctest --test-dir "$TREE" -C RelWithDebInfo -N --show-only=json-v1 2>"$LOGDIR/ctest-list.err") ||
        { line coverage FAIL 0 "ctest couldn't list the tests; see $LOGDIR/ctest-list.err"; exit 1; }
    # python alone under its own guard: in a pipeline only sort's status would count
    serial=$("${PYTHON:-python}" -c 'import json,sys,os
for t in json.load(sys.stdin)["tests"]:
    if any(p["name"] == "RUN_SERIAL" and p["value"] for p in t.get("properties", [])):
        print(os.path.basename(t["command"][0]))' <<<"$listed") ||
        { line coverage FAIL 0 "the serial list couldn't be read from ctest's JSON"; exit 1; }
    serial=$(tr -d '\r' <<<"$serial" | sort -u)
    cover_one() { # <exe>: from a working directory of its own (the tool writes a log there)
        local exe=$1 name abs
        name=$(basename "$exe" .exe)
        abs=$PWD
        # a setup that fails must still leave a failing rc, never none
        echo 1 > "$LOGDIR/rc-$name"
        mkdir -p "$LOGDIR/work-$name" && cd "$LOGDIR/work-$name" || return 1
        cover "$name" 600 "$(cygpath -w "$abs/$exe")"
        echo "$rc" > "$LOGDIR/rc-$name"
    }
    later=""
    for exe in "$bindir"/test_*.exe; do
        name=$(basename "$exe" .exe)
        suites=$("$exe" --gtest_list_tests 2>/dev/null | tr -d '\r' \
            | sed -nE 's/^([A-Za-z_][A-Za-z0-9_/]*)\.( .*)?$/\1/p')
        [ -n "$suites" ] || continue
        owned="$owned|$(tr '\n' '|' <<<"$suites" | sed 's/|$//')"
        case "$part" in all|gtest) ;; *) continue ;; esac
        if grep -qx "$name.exe" <<<"$serial"; then later="$later $exe"; continue; fi
        # Side by side, as ctest -j runs cases: a process under the tool uses one core
        (cover_one "$exe") &
        while [ "$(jobs -rp | wc -l)" -ge "$gtest_jobs" ]; do wait -n; done
    done
    wait
    for exe in $later; do (cover_one "$exe"); done
    for rcfile in "$LOGDIR"/rc-*; do
        [ -e "$rcfile" ] || continue
        [ "$(cat "$rcfile")" = 0 ] || failed="$failed $(basename "$rcfile" | sed 's/^rc-//')"
    done
    [ -z "$owned" ] || skip="$skip|^(${owned#|})\."
fi
# trap: these fail only under the coverage tool (a module wait runs out, a Ctrl+Break child is killed); the plain suite runs them
left="CliSessionRunTest\.TheStreamNamesEachModulesSession|CliSignalTest\.CtrlBreakEndsTheStreamCleanly"
left="$left|CliElm327RunTest\.TheEmulatorServesAHostAndTheSimulatedCar|CliTogetherTest\.TheRankedPickLeavesOutAnObd2SignalReadBeside"
left="$left|CliRefusedRunTest\.RefusalsPastTheListAreCounted|CliReplayTest\.AReplayReadsWithItsOwnSignalFile"
left="$left|CliViewRunTest\.ColumnsCountEverySampleOnce|TurnScriptsTest\.SelfTest|ShellScriptsTest\.SelfTest"
# trap: msvc_env.sh's cmd and made-up vcvars fail under the tool in the Developer shell; the plain suite runs it
left="$left|MsvcEnvTest\.SelfTest"
skip="^($left)\$$skip"
waived=$("${PYTHON:-python}" -I "$(dirname "$0")/flake_waivers.py" exclude | tr -d '\r')
[ -z "$waived" ] || skip="$skip|$waived"
ctest_args+=(-E "$skip")
skip_cases=$skip
# --part: the gtest binaries alone, or the k-th of n interleaved slices of ctest's
# other cases (ctest -I k,,n), so a runner each can share the work
k=1 n=1
case "$part" in
    all) ;;
    gtest) ctest_skip=1 ;;
    [1-9]*/[1-9]*) k=${part%/*} n=${part#*/} ;;
esac
# trap: one tool serves all its processes from one debugger thread (a start costs about 1 s), so cases side by side under it wait on each other
shares=${COVERAGE_JOBS:-${CTEST_PARALLEL_LEVEL:-3}}
[ -z "$regex" ] || shares=1
PWD_ROOT=$PWD
cover_share() {
    local j=$1
    echo 1 > "$LOGDIR/rc-ctest-$j"
    mkdir -p "$LOGDIR/work-ctest-$j" && cd "$LOGDIR/work-ctest-$j" || return 1
    if [ -z "$regex" ] && [ "$n" -gt 1 ] && [ -z "${ctest_skip:-}" ]; then
        # trap: -I k,,n deals cases out by number, blind to cost, so the 45 s CLI cases can land in one share and time out under the tool; the plan deals them out by cost (every case once across all shares)
        local bin=$((k + n * (j - 1))) list="$LOGDIR/shard-cases-$j.txt"
        "${PYTHON:-python}" -I "$PWD_ROOT/scripts/ctest_shard.py" plan "$(cygpath -m "$PWD_ROOT/$TREE")" RelWithDebInfo \
            "$(cygpath -m "$PWD_ROOT/scripts/ctest_costs.txt")" "$bin" "$((n * shares))" "$(cygpath -m "$list")" "$skip_cases" || return 1
        cover "ctest-$j" 0 "$(cygpath -w "$(command -v ctest)")" --test-dir "$(cygpath -m "$PWD_ROOT/$TREE")" \
            -C RelWithDebInfo --output-on-failure --no-tests=error -j 1 --tests-from-file "$(cygpath -m "$list")"
    else
        cover "ctest-$j" 0 "$(cygpath -w "$(command -v ctest)")" ${ctest_args[@]+"${ctest_args[@]}"} \
            -j 1 -I "$((k + n * (j - 1))),,$((n * shares))"
    fi
    echo "$rc" > "$LOGDIR/rc-ctest-$j"
}
ctest_ran=0
if [ -z "${ctest_skip:-}" ]; then
    for j in $(seq 1 "$shares"); do (cover_share "$j") & done
    wait
    ctest_rc=0
    for j in $(seq 1 "$shares"); do
        [ "$(cat "$LOGDIR/rc-ctest-$j")" = 0 ] || ctest_rc=1
    done
    cat "$LOGDIR"/cover-ctest-*.log > "$LOGDIR/cover-ctest.log"
    ctest_ran=1
fi
cat "$LOGDIR"/cover-test_*.log "$LOGDIR/cover-ctest.log" > "$LOGDIR/coverage.log" 2>/dev/null
dur=$((SECONDS - start))

xml=$LOGDIR/cobertura.xml
if ! ls "$LOGDIR"/raw-*.xml >/dev/null 2>&1; then
    line coverage FAIL "$dur" "no report; see $LOGDIR/coverage.log"
    exit 1
fi
# The tool's report has a package per test binary, each listing the
# sources it links, with paths from the drive root. This rewrites it as
# one package of repo-relative files (what Codecov matches against the
# repo), each line's hits summed over the binaries, and prints the rate
# per area: a file's first two path parts (core/src, core/include), or
# its directory for a file one level down (app, surrogate).
prefix=$(cygpath -m "$PWD" | sed 's|^[A-Za-z]:/||')/
summary=$(awk -v prefix="$prefix" -v out="$xml" '
    match($0, /filename="[^"]*"/) {
        f = substr($0, RSTART + 10, RLENGTH - 11); gsub(/\\/, "/", f)
        if (tolower(substr(f, 1, length(prefix))) == tolower(prefix))
            f = substr(f, length(prefix) + 1)
    }
    match($0, /<line number="[0-9]+" hits="[0-9]+"/) {
        split(substr($0, RSTART, RLENGTH), q, "\"")
        hits[f][q[2] + 0] += q[4]
    }
    END {
        PROCINFO["sorted_in"] = "@ind_str_asc"
        for (f in hits) {
            n = split(f, p, "/"); area = (n > 2) ? p[1] "/" p[2] : p[1]
            for (l in hits[f]) {
                valid[f]++; avalid[area]++; tv++
                if (hits[f][l] > 0) { cov[f]++; acov[area]++; tc++ }
            }
        }
        rate = tv ? tc / tv : 0
        print "<?xml version=\"1.0\" encoding=\"utf-8\"?>" > out
        printf "<coverage line-rate=\"%.4f\" branch-rate=\"0\" lines-covered=\"%d\" lines-valid=\"%d\" branches-covered=\"0\" branches-valid=\"0\" complexity=\"0\" timestamp=\"%d\" version=\"0\">\n", rate, tc, tv, systime() > out
        print "  <sources><source>.</source></sources>" > out
        printf "  <packages><package name=\"havne\" line-rate=\"%.4f\" branch-rate=\"0\" complexity=\"0\"><classes>\n", rate > out
        for (f in hits) {
            n = split(f, p, "/")
            printf "    <class name=\"%s\" filename=\"%s\" line-rate=\"%.4f\" branch-rate=\"0\" complexity=\"0\"><methods/><lines>\n", p[n], f, cov[f] / valid[f] > out
            PROCINFO["sorted_in"] = "@ind_num_asc"
            for (l in hits[f])
                printf "      <line number=\"%d\" hits=\"%d\"/>\n", l, hits[f][l] > out
            PROCINFO["sorted_in"] = "@ind_str_asc"
            print "    </lines></class>" > out
        }
        print "  </classes></package></packages>" > out
        print "</coverage>" > out
        printf "%.1f%% of lines (%d/%d)\n", 100 * rate, tc, tv
        for (a in avalid)
            printf "  %-16s %5.1f%%  %5d/%-5d\n", a, 100 * acov[a] / avalid[a], acov[a], avalid[a]
    }' "$LOGDIR"/raw-*.xml)
tests=$(tr -d '\r' <"$LOGDIR/cover-ctest.log" 2>/dev/null | awk '
    /% tests passed.* out of [0-9]+/ { t += $NF; if (match($0, /[0-9]+ tests failed/)) f += substr($0, RSTART) + 0 }
    END { if (t) printf "%d%% tests passed, %d failed out of %d", 100 * (t - f) / t, f, t }')
gtests=$(cat "$LOGDIR"/cover-test_*.log 2>/dev/null | tr -d '\r' | awk '
    /^\[  PASSED  \] [0-9]+ test/ { p += $4 }
    /^\[  FAILED  \] [0-9]+ test/ { f += $4 }
    END { if (p + f) printf "gtest %d passed, %d failed", p, f }')
# A binary or the ctest leg that left no report is missing from the figure, so the leg fails
# with the line that says so (the ok line would read as a pass above the failure)
missing=""
for name in $failed; do
    [ -e "$LOGDIR/raw-$name.xml" ] || missing="$missing $name"
done
if [ "$ctest_ran" = 1 ]; then
    for j in $(seq 1 "$shares"); do
        [ -e "$LOGDIR/raw-ctest-$j.xml" ] || missing="$missing ctest-$j"
    done
fi
if [ -n "$missing" ]; then
    line coverage FAIL "$dur" "NO REPORT from:$missing (the figure lacks their lines); $(head -n 1 <<<"$summary")"
else
    line coverage ok "$dur" "$(head -n 1 <<<"$summary"); ${gtests:-no gtest summary}; ctest ${tests:-no summary}"
fi
tail -n +2 <<<"$summary"
for name in $failed; do
    echo "FAILED: $name (see $LOGDIR/cover-$name.log)"
    tr -d '\r' <"$LOGDIR/cover-$name.log" | sed -nE 's/^\[  FAILED  \] ([A-Za-z][^ ]*).*/  \1/p' | sort -u | sed -n '1,25p'
done
tr -d '\r' <"$LOGDIR/cover-ctest.log" | awk '/The following tests FAILED:/ { on = 1; next }
    on && !/^[[:space:]]+[0-9]+ - / { on = 0 } on' | sed -n '1,24p'
tr -d '\r' <"$LOGDIR/cover-ctest.log" | awk '
    /^ *[0-9]+\/[0-9]+ Test +#[0-9]+:/ { on = /\*\*\*/ }
    on { print }' | sed -n '1,200p'
echo "slowest cases:"
tr -d '\r' <"$LOGDIR/cover-ctest.log" | sed -nE 's/^ *[0-9]+\/[0-9]+ Test +#[0-9]+: ([^ ]+) \.+ *(\*\*\*)?[A-Za-z]+ +([0-9.]+) sec.*/\3 \1/p' \
    | sort -rn | sed -n '1,15p' | sed 's/^/  /'
echo "report: $LOGDIR/cobertura.xml"
[ -z "$missing" ] || exit 1
if [ "${ctest_rc:-0}" != 0 ] || [ -n "$failed" ]; then
    echo "FAIL: cases failed: ctest rc ${ctest_rc:-0}, binaries:${failed:- none}"
    exit 1
fi
