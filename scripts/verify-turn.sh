#!/bin/bash
# One test phase at a time across every worktree, first come first served
# (local, never committed). Run it from the tree to verify, in place of
# scripts/verify.sh; it takes the same arguments, plus --whole.
#
# Parallel test phases made test programs fail to start (0xc0000142
# popups, 2026-11-08), so ctest and cross-arch run under one lock. The
# build half runs outside it, one tree at a time (two ran the machine out of memory), with MSBuild's
# shared worker nodes off (two builds sharing them failed "file in use").
#
#   verify-turn.sh [--suite ..|-R ..] [--no-cross] [--no-devices]
#       build (unlocked) then tests (locked): verify.sh --build-only, then
#       verify.sh --tests-only with the arguments. With no scope it is a full
#       verify in two halves: give both halves' lines in a handover.
#   verify-turn.sh --whole [args]   verify.sh unsplit under the lock: the
#       full-run stamp the release preflight reads (dev's tip before a PR)
#   verify-turn.sh --cross-only     build half (unlocked), then verify.sh --cross-only
#       under the lock (its builds are up to date by then): a branch's desktop half
#   verify-turn.sh --tests-only ..  the lock alone, after tools/stale_check.py (exit 3 when a test binary is
#       older than a source it was built from; VERIFY_TURN_STALE_OK=1 skips); --build-only a build slot alone
#   verify-turn.sh --changed ..     verify.sh's plan (--dry-run) first, then its
#       build half (unlocked) and its tests half (locked), each only when the
#       plan has that step: a docs-only change takes no slot and no lock. It
#       writes no stamp (--whole --changed is the unsplit run that does)
#
# A mutant loop takes the lock for each mutant's test run, never across the
# loop: wrap the test command in `verify-turn.sh --run <command...>`.
#
# Priority (the release in flight first): a tree whose branch matches the
# regex in verify.priority (dev and the release's branches) queues ahead of
# every other ticket and has build slot 0 to itself. While verify.hold
# exists (the coordinator makes it when a priority run is near), other trees don't
# take the lock at all; their builds still run. VERIFY_TURN_PRIORITY=1/0
# overrides the branch's rule.
set -u
ROOT=${VERIFY_TURN_ROOT:?}
# cl appends _CL_ after the root CMakeLists.txt's bare /MP, so this caps each project's compilers (-MP: MSYS rewrites a leading / to a path)
export _CL_="${_CL_:--MP${VERIFY_TURN_CL_JOBS:-4}}"
LOCK=$ROOT/verify.lock
QUEUE=$ROOT/verify.queue
SLOTS=$ROOT/verify.build
export MSBUILDDISABLENODEREUSE=1
export HAVNE_VERIFY_JOBS=${HAVNE_VERIFY_JOBS:-6}
HOLD=$ROOT/verify.hold
mkdir -p "$QUEUE" "$SLOTS"

# Builds and tests inherit this shell's class: the desktop stays responsive
powershell.exe -NoProfile -Command "(Get-Process -Id $(cat /proc/$$/winpid)).PriorityClass='${VERIFY_TURN_CLASS:-Idle}'" >/dev/null 2>&1 || true

# Test runs go under noerrdlg.exe (Windows hard-error and crash dialogs off:
# a load failure then just fails with its exit code); see Testing/tools/
NOERR=()
BASH_BIN=bash
if command -v cmd.exe > /dev/null 2>&1; then
    if [ -x "$ROOT/tools/noerrdlg.exe" ]; then NOERR=("$ROOT/tools/noerrdlg.exe")
        # a Windows program finds WSL's bash.exe by the bare name: give it Git Bash's path
        BASH_BIN=$(cygpath -w "$(command -v bash)")
    else echo "verify-turn: tools/noerrdlg.exe missing, tests may show error dialogs (bash tools/build.sh)" >&2; fi
fi

alive() { [ -n "$1" ] && kill -0 "$1" 2>/dev/null; }

# A priority ticket starts with 0, so it sorts before every <ns> ticket
prio=${VERIFY_TURN_PRIORITY:-}
if [ -z "$prio" ]; then
    prio=0
    re=$(cat "$ROOT/verify.priority" 2>/dev/null | head -1)
    br=$(git rev-parse --abbrev-ref HEAD 2>/dev/null)
    if [ -n "$re" ] && [ -n "$br" ] && echo "$br" | grep -Eq "$re"; then prio=1; fi
fi
[ "$prio" = 1 ] && echo "verify-turn: priority ($(git rev-parse --abbrev-ref HEAD 2>/dev/null))" >&2

ticket=""
held=""
slot=""
child=""
RESULT=$PWD/Testing/verify/result
STEPS=()
scoped_run=""
write_result() {
    local rc=$1 dirty=0 st=fail
    [ "$rc" = 0 ] && st=ok
    [ -n "$(git status --porcelain -uno 2>/dev/null)" ] && dirty=1
    mkdir -p "$(dirname "$RESULT")"
    {
        echo "sha=$(git rev-parse HEAD 2>/dev/null)"
        echo "tree=$(git write-tree 2>/dev/null)"
        echo "dirty=$dirty"
        echo "mode=$mode"
        echo "scoped=${scoped_run:-0}"
        echo "status=$st"
        echo "rc=$rc"
        [ "${#STEPS[@]}" = 0 ] || printf 'step=%s
' "${STEPS[@]}"
    } > "$RESULT.tmp" 2>/dev/null && mv -f "$RESULT.tmp" "$RESULT"
}
cleanup() {
    local rc=$?
    write_result "$rc"
    [ -n "$child" ] && kill "$child" 2>/dev/null
    [ -n "$ticket" ] && rm -f "$ticket"
    [ -n "$held" ] && rm -rf "$LOCK"
    [ -n "$slot" ] && rm -rf "$slot"
}
trap cleanup EXIT
trap 'exit 130' INT TERM

# The lock, in ticket order: a ticket is <ns>-<pid>; a dead pid's is dropped
take_lock() {
    if [ "$prio" = 1 ]; then ticket=$QUEUE/0$(date +%s%N)-$$; else ticket=$QUEUE/$(date +%s%N)-$$; fi
    : > "$ticket"
    local said="" saidhold=""
    while :; do
        if [ "$prio" != 1 ] && [ -e "$HOLD" ]; then
            [ -z "$saidhold" ] && { echo "verify-turn: held for a priority run ($(cat "$HOLD" 2>/dev/null))" >&2; saidhold=1; }
            sleep 5; continue
        fi
        local first=""
        for t in $(ls "$QUEUE" 2>/dev/null | sort); do
            alive "${t##*-}" || { rm -f "$QUEUE/$t"; continue; }
            first=$t; break
        done
        if [ "$QUEUE/$first" = "$ticket" ]; then
            # A holder whose shell is gone leaves its lock behind: take it over
            local p
            p=$(cat "$LOCK/pid" 2>/dev/null)
            if [ -d "$LOCK" ] && [ -n "$p" ] && ! alive "$p"; then rm -rf "$LOCK"; fi
            if mkdir "$LOCK" 2>/dev/null; then
                echo $$ > "$LOCK/pid"
                echo "$(pwd) ${1:-}" > "$LOCK/tree"
                held=1
                rm -f "$ticket"; ticket=""
                return
            fi
        fi
        if [ -z "$said" ]; then
            echo "verify-turn: waiting for the test lock ($(ls "$QUEUE" | wc -l) in line, held by $(cat "$LOCK/tree" 2>/dev/null))" >&2
            said=1
        fi
        sleep 5
    done
}
drop_lock() { rm -rf "$LOCK"; held=""; }

# One build slot (a priority run may take slot 0 beside it)
take_slot() {
    local said=""
    while :; do
        local ns="1"
        [ "$prio" = 1 ] && ns="0 1"
        for n in $ns; do
            local s=$SLOTS/$n p
            p=$(cat "$s/pid" 2>/dev/null)
            if [ -d "$s" ] && [ -n "$p" ] && ! alive "$p"; then rm -rf "$s"; fi
            if mkdir "$s" 2>/dev/null; then
                echo $$ > "$s/pid"; pwd > "$s/tree"; slot=$s; return
            fi
        done
        [ -z "$said" ] && { echo "verify-turn: waiting for a build slot" >&2; said=1; }
        sleep 5
    done
}
drop_slot() { rm -rf "$slot"; slot=""; }

# The slot and the lock name the build or test process itself, so a killed
# waiter leaves them held until that process ends
held() {
    "$@" &
    child=$!
    [ -n "$slot" ] && echo "$child" > "$slot/pid"
    [ -n "$held" ] && echo "$child" > "$LOCK/pid"
    wait "$child"
    local rc=$?
    child=""
    STEPS+=("$(echo "$*" | cut -c1-100) rc=$rc")
    [ -n "$slot" ] && echo $$ > "$slot/pid"
    [ -n "$held" ] && echo $$ > "$LOCK/pid"
    return "$rc"
}

# ctest starts the costliest tests first only with a cost history: a fresh
# tree has none, so its QML files start last and the run waits on them
seed_costs() {
    local mine=build/Testing/Temporary/CTestCostData.txt
    local main=$(git rev-parse --git-common-dir)/../build/Testing/Temporary/CTestCostData.txt
    if [ ! -s "$mine" ] && [ -s "$main" ] && [ ! "$mine" -ef "$main" ]; then
        mkdir -p "$(dirname "$mine")" && cp "$main" "$mine"
    fi
}

mode=split
changed=""
rm -f "$RESULT"
args=()
for a in "$@"; do
    case "$a" in
        --whole) mode=whole ;;
        --tests-only) mode=tests; args+=("$a") ;;
        --build-only) mode=build; args+=("$a") ;;
        --changed) changed=1; args+=("$a") ;;
        --run) mode=run ;;
        --cross-only) mode=cross; args+=("$a") ;;
        *) args+=("$a") ;;
    esac
done

[ "$mode" = split ] && [ -n "$changed" ] && mode=changed
for a in "${args[@]}"; do case "$a" in --suite|-R|--no-cross) scoped_run=1 ;; esac; done

case "$mode" in
    changed)
        # The plan decides which halves exist; a plan that can't be read is an error
        plan=$(scripts/verify.sh "${args[@]}" --dry-run 2>&1)
        prc=$?
        printf '%s\n' "$plan"
        [ "$prc" = 0 ] || exit "$prc"
        need_build=1; need_tests=1
        grep -Eq '^build +skip' <<< "$plan" && need_build=0
        if grep -Eq '^ctest +skip' <<< "$plan" && ! grep -Eq '^cross-arch +run' <<< "$plan"; then need_tests=0; fi
        if [ "$need_build" = 1 ]; then
            take_slot
            echo "== build half (unlocked) =="
            held scripts/verify.sh --build-only "${args[@]}"
            rc=$?
            drop_slot
            [ "$rc" = 0 ] || exit "$rc"
        fi
        if [ "$need_tests" = 1 ]; then
            take_lock
            echo "== test half (locked) =="
            seed_costs
            held "${NOERR[@]}" "$BASH_BIN" scripts/verify.sh --tests-only "${args[@]}"
            rc=$?
            drop_lock
            exit "$rc"
        fi
        exit 0 ;;
    run)
        take_lock "(run)"
        [ "${args[0]}" = bash ] && args[0]="$BASH_BIN"
        held "${NOERR[@]}" "${args[@]}"
        exit $? ;;
    whole)
        take_lock "(whole)"
        seed_costs
        held "${NOERR[@]}" "$BASH_BIN" scripts/verify.sh "${args[@]}"
        exit $? ;;
    tests)
        if [ "${VERIFY_TURN_STALE_OK:-}" != 1 ]; then
            python "$ROOT/tools/stale_check.py" "$PWD" || exit 3
        fi
        take_lock
        seed_costs
        held "${NOERR[@]}" "$BASH_BIN" scripts/verify.sh "${args[@]}"
        exit $? ;;
    cross)
        take_slot
        echo "== build half (unlocked) =="
        held scripts/verify.sh --build-only
        rc=$?
        drop_slot
        [ "$rc" = 0 ] || exit "$rc"
        take_lock
        echo "== cross-arch half (locked) =="
        seed_costs
        held "${NOERR[@]}" "$BASH_BIN" scripts/verify.sh "${args[@]}"
        rc=$?
        drop_lock
        exit "$rc" ;;
    build)
        take_slot
        held scripts/verify.sh "${args[@]}"
        exit $? ;;
esac

# Split: the build's own flags are the ones --build-only takes
build_args=()
for a in "${args[@]}"; do
    case "$a" in --no-devices) build_args+=("$a") ;; esac
done
take_slot
echo "== build half (unlocked) =="
held scripts/verify.sh --build-only "${build_args[@]}"
rc=$?
drop_slot
[ "$rc" = 0 ] || exit "$rc"
take_lock
echo "== test half (locked) =="
seed_costs
held "${NOERR[@]}" "$BASH_BIN" scripts/verify.sh --tests-only "${args[@]}"
rc=$?
drop_lock
scoped=""
for a in "${args[@]}"; do case "$a" in --suite|-R|--no-cross) scoped=1 ;; esac; done
[ -z "$scoped" ] && [ "$rc" = 0 ] && echo "verify-turn: a full verify in two halves (no stamp: --whole writes it)"
exit "$rc"
