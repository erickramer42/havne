#!/bin/bash
usage() {
    cat <<'EOF'
verify-turn.sh: scripts/verify.sh through one test lock for every worktree on
the machine, first come first served. Builds run outside the lock, one build
slot at a time. Run it from the tree to verify; it takes verify.sh's flags.

  verify-turn.sh [--suite ..|-R ..] [--no-cross] [--no-devices]
      build half (unlocked), then the test half (locked)
  verify-turn.sh --changed ..    verify.sh's plan first; each half only when
      the plan has it
  verify-turn.sh --whole [args]  verify.sh unsplit under the lock (writes the
      full-run stamp)
  verify-turn.sh --cross-only    build half, then the cross-arch half locked
  verify-turn.sh --tests-only .. the lock alone, after stale_check.py (exit 3
      on a stale test binary; VERIFY_TURN_STALE_OK=1 skips it)
  verify-turn.sh --build-only    a build slot alone
  verify-turn.sh --run <cmd..>   one command under the lock (a mutant's run)

State: VERIFY_TURN_DIR (default $TMPDIR/verify-turn) holds the queue, the
lock, the build slots, noerrdlg.exe and two optional files: verify.priority
(a branch regex whose trees queue first and own build slot 0) and
verify.hold (while it exists, trees outside the priority wait).
VERIFY_TURN_PRIORITY=1/0 overrides the branch's rule. VERIFY_TURN_CLASS sets
the Windows priority class (default Idle, none to leave it).
The last run's result goes to `scripts/out_dirs.sh state verify-result`,
which scripts/hooks/pre-push reads.
EOF
}
case "${1:-}" in -h|--help) usage; exit 0 ;; esac
# trap: bash 3.2 (macOS) reads an empty "${a[@]}" as unset under set -u, so expand arrays as ${a[@]+"${a[@]}"}
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=${VERIFY_TURN_DIR:-${TMPDIR:-/tmp}/verify-turn}
export _CL_="${_CL_:--MP${VERIFY_TURN_CL_JOBS:-4}}"
LOCK=$ROOT/verify.lock
QUEUE=$ROOT/verify.queue
SLOTS=$ROOT/verify.build
HOLD=$ROOT/verify.hold
export MSBUILDDISABLENODEREUSE=1
export HAVNE_VERIFY_JOBS=${HAVNE_VERIFY_JOBS:-6}
mkdir -p "$QUEUE" "$SLOTS"

windows=0
command -v cmd.exe > /dev/null 2>&1 && windows=1

class=${VERIFY_TURN_CLASS:-Idle}
if [ "$windows" = 1 ] && [ "$class" != none ]; then
    powershell.exe -NoProfile -Command \
        "(Get-Process -Id $(cat /proc/$$/winpid)).PriorityClass='$class'" > /dev/null 2>&1 || true
fi

NOERR=()
BASH_BIN=bash
if [ "$windows" = 1 ] && [ "${VERIFY_TURN_NOERRDLG:-}" != off ]; then
    exe=$ROOT/noerrdlg.exe
    [ -x "$exe" ] || bash "$HERE/noerrdlg.sh" "$exe" > /dev/null 2>&1
    if [ -x "$exe" ]; then
        NOERR=("$exe")
        BASH_BIN=$(cygpath -w "$(command -v bash)")
    else
        echo "verify-turn: noerrdlg.exe could not be built (scripts/noerrdlg.sh), tests may show error dialogs" >&2
    fi
fi

alive() { [ -n "$1" ] && kill -0 "$1" 2> /dev/null; }

prio=${VERIFY_TURN_PRIORITY:-}
if [ -z "$prio" ]; then
    prio=0
    re=$(head -1 "$ROOT/verify.priority" 2> /dev/null)
    br=$(git rev-parse --abbrev-ref HEAD 2> /dev/null)
    if [ -n "$re" ] && [ -n "$br" ] && echo "$br" | grep -Eq "$re"; then prio=1; fi
fi
[ "$prio" = 1 ] && echo "verify-turn: priority ($(git rev-parse --abbrev-ref HEAD 2> /dev/null))" >&2

ticket=""
held=""
slot=""
child=""
RESULT=$(bash "$HERE/out_dirs.sh" state verify-result)
STEPS=()
scoped_run=""
dry=""
mode=split

write_result() {
    local rc=$1 dirty=0 st=fail
    [ "$rc" = 0 ] && st=ok
    [ -n "$(git status --porcelain -uno 2> /dev/null)" ] && dirty=1
    {
        echo "sha=$(git rev-parse HEAD 2> /dev/null)"
        echo "tree=$(git write-tree 2> /dev/null)"
        echo "dirty=$dirty"
        if [ -n "$dry" ]; then echo "mode=dry-run"; else echo "mode=$mode"; fi
        echo "scoped=${scoped_run:-0}"
        echo "status=$st"
        echo "rc=$rc"
        [ "${#STEPS[@]}" = 0 ] || printf 'step=%s\n' "${STEPS[@]}"
    } > "$RESULT.tmp" 2> /dev/null && mv -f "$RESULT.tmp" "$RESULT"
}

cleanup() {
    local rc=$?
    write_result "$rc"
    [ -n "$child" ] && kill "$child" 2> /dev/null
    [ -n "$ticket" ] && rm -f "$ticket"
    [ -n "$held" ] && rm -rf "$LOCK"
    [ -n "$slot" ] && rm -rf "$slot"
}
trap cleanup EXIT
trap 'exit 130' INT TERM

first_ticket() {
    local t
    for t in $(ls "$QUEUE" 2> /dev/null | sort); do
        alive "${t##*-}" || { rm -f "$QUEUE/$t"; continue; }
        echo "$t"
        return
    done
}

try_lock() {
    local p
    p=$(cat "$LOCK/pid" 2> /dev/null)
    if [ -d "$LOCK" ] && [ -n "$p" ] && ! alive "$p"; then rm -rf "$LOCK"; fi
    mkdir "$LOCK" 2> /dev/null || return 1
    echo $$ > "$LOCK/pid"
    echo "$(pwd) ${1:-}" > "$LOCK/tree"
    held=1
    rm -f "$ticket"
    ticket=""
}

take_lock() {
    if [ "$prio" = 1 ]; then ticket=$QUEUE/0$(date +%s%N)-$$; else ticket=$QUEUE/$(date +%s%N)-$$; fi
    : > "$ticket"
    local said="" saidhold=""
    while :; do
        if [ "$prio" != 1 ] && [ -e "$HOLD" ]; then
            [ -z "$saidhold" ] && { echo "verify-turn: held for a priority run ($(cat "$HOLD" 2> /dev/null))" >&2; saidhold=1; }
            sleep 5
            continue
        fi
        if [ "$QUEUE/$(first_ticket)" = "$ticket" ] && try_lock "${1:-}"; then return; fi
        if [ -z "$said" ]; then
            echo "verify-turn: waiting for the test lock ($(ls "$QUEUE" | wc -l) in line, held by $(cat "$LOCK/tree" 2> /dev/null))" >&2
            said=1
        fi
        sleep 5
    done
}
drop_lock() { rm -rf "$LOCK"; held=""; }

take_slot() {
    local said="" ns n s p
    while :; do
        ns="1"
        [ "$prio" = 1 ] && ns="0 1"
        for n in $ns; do
            s=$SLOTS/$n
            p=$(cat "$s/pid" 2> /dev/null)
            if [ -d "$s" ] && [ -n "$p" ] && ! alive "$p"; then rm -rf "$s"; fi
            if mkdir "$s" 2> /dev/null; then
                echo $$ > "$s/pid"
                pwd > "$s/tree"
                slot=$s
                return
            fi
        done
        [ -z "$said" ] && { echo "verify-turn: waiting for a build slot" >&2; said=1; }
        sleep 5
    done
}
drop_slot() { rm -rf "$slot"; slot=""; }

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

seed_costs() {
    local mine=build/Testing/Temporary/CTestCostData.txt main
    main=$(git rev-parse --path-format=absolute --git-common-dir)/../build/Testing/Temporary/CTestCostData.txt
    if [ ! -s "$mine" ] && [ -s "$main" ] && [ ! "$mine" -ef "$main" ]; then
        mkdir -p "$(dirname "$mine")" && cp "$main" "$mine"
    fi
}

build_half() {
    take_slot
    echo "== build half (unlocked) =="
    held scripts/verify.sh --build-only "$@"
    local rc=$?
    drop_slot
    return "$rc"
}

test_half() {
    local title=$1
    shift
    take_lock
    echo "== $title (locked) =="
    seed_costs
    held ${NOERR[@]+"${NOERR[@]}"} "$BASH_BIN" scripts/verify.sh "$@"
    local rc=$?
    drop_lock
    return "$rc"
}

run_changed() {
    local plan prc need_build=1 need_tests=1
    plan=$(scripts/verify.sh "$@" --dry-run 2>&1)
    prc=$?
    printf '%s\n' "$plan"
    [ "$prc" = 0 ] || return "$prc"
    grep -Eq '^build +skip' <<< "$plan" && need_build=0
    if grep -Eq '^ctest +skip' <<< "$plan" && ! grep -Eq '^cross-arch +run' <<< "$plan"; then need_tests=0; fi
    if [ "$need_build" = 1 ]; then build_half "$@" || return; fi
    [ "$need_tests" = 0 ] || test_half "test half" --tests-only "$@"
}

run_split() {
    local a build_args=()
    for a in "$@"; do
        case "$a" in --no-devices|--dry-run) build_args+=("$a") ;; esac
    done
    build_half ${build_args[@]+"${build_args[@]}"} || return
    test_half "test half" --tests-only "$@" || return
    [ -n "$scoped_run" ] || echo "verify-turn: a full verify in two halves (no stamp: --whole writes it)"
}

changed=""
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
rm -f "$RESULT"
[ "$mode" = split ] && [ -n "$changed" ] && mode=changed
for a in ${args[@]+"${args[@]}"}; do
    case "$a" in
        --suite|-R|--no-cross|--no-devices) scoped_run=1 ;;
        --dry-run) scoped_run=1; dry=1 ;;
    esac
done

case "$mode" in
    changed) run_changed ${args[@]+"${args[@]}"} ;;
    run)
        [ "${#args[@]}" -gt 0 ] || { echo "verify-turn: --run needs a command" >&2; exit 2; }
        take_lock "(run)"
        [ "${args[0]}" = bash ] && args[0]="$BASH_BIN"
        held ${NOERR[@]+"${NOERR[@]}"} "${args[@]}" ;;
    whole)
        take_lock "(whole)"
        seed_costs
        held ${NOERR[@]+"${NOERR[@]}"} "$BASH_BIN" scripts/verify.sh ${args[@]+"${args[@]}"} ;;
    tests)
        if [ "${VERIFY_TURN_STALE_OK:-}" != 1 ]; then
            python "$HERE/stale_check.py" "$PWD" || exit 3
        fi
        take_lock
        seed_costs
        held ${NOERR[@]+"${NOERR[@]}"} "$BASH_BIN" scripts/verify.sh ${args[@]+"${args[@]}"} ;;
    cross) build_half && test_half "cross-arch half" ${args[@]+"${args[@]}"} ;;
    build)
        take_slot
        held scripts/verify.sh ${args[@]+"${args[@]}"} ;;
    split) run_split ${args[@]+"${args[@]}"} ;;
esac
