#!/bin/bash
usage() {
    cat <<'EOF'
verify-turn.sh: scripts/verify.sh through one test lock for every worktree on
the machine, first come first served. Builds run outside the test lock, under
the machine-wide build lock, one at a time. Run it from the tree to verify; it
takes verify.sh's flags.

  verify-turn.sh [--suite ..|-R ..] [--no-cross] [--no-devices]
      build half (build lock), then the test half (test lock)
  verify-turn.sh --changed ..    verify.sh's plan first; each half only when
      the plan has it
  verify-turn.sh --whole [args]  verify.sh unsplit under the build lock and
      then the test lock (writes the full-run stamp)
  verify-turn.sh --cross-only    build half, then the cross-arch half locked
  verify-turn.sh --tests-only .. the test lock alone, after stale_check.py
      (exit 3 on a stale test binary; VERIFY_TURN_STALE_OK=1 skips it)
  verify-turn.sh --build-only    the build lock alone
  verify-turn.sh --run <cmd..>   one command under the test lock (a mutant's
      run)

State: VERIFY_TURN_DIR (default $TMPDIR/verify-turn) holds verify.lock and
verify.queue (the test lock), build.lock and build.queue (the build lock,
shared with LLMOrc's agent_tools turn), noerrdlg.exe and two optional files:
verify.priority (a branch regex whose trees queue first in both lines) and
verify.hold (while it exists, trees outside the priority wait for the test
lock; build.hold does the same for the build lock).
VERIFY_TURN_PRIORITY=1/0 overrides the branch's rule. VERIFY_TURN_CLASS sets
the Windows priority class (default Idle, none to leave it).
A run inside a held build lock (AGENT_TOOLS_BUILD_LOCK names it) takes no
build lock and refuses the test lock (exit 2).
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
BLOCK=$ROOT/build.lock
export MSBUILDDISABLENODEREUSE=1
export HAVNE_VERIFY_JOBS=${HAVNE_VERIFY_JOBS:-6}
mkdir -p "$ROOT"

windows=0
command -v cmd.exe > /dev/null 2>&1 && windows=1
WINPID=$(cat /proc/$$/winpid 2> /dev/null || echo $$)

class=${VERIFY_TURN_CLASS:-Idle}
if [ "$windows" = 1 ] && [ "$class" != none ]; then
    powershell.exe -NoProfile -Command \
        "(Get-Process -Id $WINPID).PriorityClass='$class'" > /dev/null 2>&1 || true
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

winpid_alive() {
    [ -n "$1" ] || return 1
    if [ "$windows" = 1 ]; then
        tasklist //FI "PID eq $1" //NH //FO CSV 2> /dev/null | grep -q "^\"[^\"]*\",\"$1\","
    else
        kill -0 "$1" 2> /dev/null
    fi
}

msys_alive() {
    [ -n "$1" ] || return 1
    if [ "$windows" = 1 ]; then ps -p "$1" > /dev/null 2>&1; else kill -0 "$1" 2> /dev/null; fi
}

holder_alive() {
    local w p
    w=$(head -1 "$1/winpid" 2> /dev/null)
    [ -n "$w" ] && { winpid_alive "$w"; return; }
    p=$(head -1 "$1/pid" 2> /dev/null)
    [ -n "$p" ] || return 0
    msys_alive "$p"
}

ticket_alive() {
    local w
    case "$1" in
        *-w*-*) w=${1#*-w}; winpid_alive "${w%%-*}" ;;
        *-*) msys_alive "${1##*-}" ;;
        *) return 0 ;;
    esac
}

mpath() { if [ "$windows" = 1 ]; then cygpath -m "$1"; else echo "$1"; fi; }
same_path() { [ "$(mpath "$1" | tr 'A-Z\\' 'a-z/')" = "$(mpath "$2" | tr 'A-Z\\' 'a-z/')" ]; }

prio=${VERIFY_TURN_PRIORITY:-}
if [ -z "$prio" ]; then
    prio=0
    re=$(head -1 "$ROOT/verify.priority" 2> /dev/null)
    br=$(git rev-parse --abbrev-ref HEAD 2> /dev/null)
    if [ -n "$re" ] && [ -n "$br" ] && echo "$br" | grep -Eq "$re"; then prio=1; fi
fi
[ "$prio" = 1 ] && echo "verify-turn: priority ($(git rev-parse --abbrev-ref HEAD 2> /dev/null))" >&2

nested=""
marker=${AGENT_TOOLS_BUILD_LOCK:-}
if [ -n "$marker" ]; then
    n=${marker%%@*}
    if [ -n "$n" ] && [ "$n" = "$(head -1 "$BLOCK/nonce" 2> /dev/null)" ] \
        && same_path "${marker#*@}" "$BLOCK" && holder_alive "$BLOCK"; then
        nested=1
    fi
fi

ticket=""
held=""
held_build=""
child=""
RESULT=$(bash "$HERE/out_dirs.sh" state verify-result)
STEPS=()
scoped_run=""
dry=""
mode=split
cmdline="verify-turn $*"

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
    [ -n "$held_build" ] && rm -rf "$BLOCK"
}
trap cleanup EXIT
trap 'exit 130' INT TERM

first_ticket() {
    local t
    for t in $(ls "$1" 2> /dev/null | LC_ALL=C sort); do
        if [ "$1/$t" != "$ticket" ] && ! ticket_alive "$t"; then
            rm -f "$1/$t"
            continue
        fi
        echo "$t"
        return
    done
}

try_lock() {
    local lock=$1
    if [ -d "$lock" ] && ! holder_alive "$lock"; then rm -rf "$lock"; fi
    mkdir "$lock" 2> /dev/null || return 1
    echo "$WINPID" > "$lock/winpid"
    echo $$ > "$lock/pid"
    echo "$(pwd)${2:+ $2}" > "$lock/tree"
    echo "$cmdline" | cut -c1-100 > "$lock/cmd"
}

holder_text() {
    local tree cmd since
    tree=$(head -1 "$1/tree" 2> /dev/null)
    [ -n "$tree" ] || { echo nobody; return; }
    cmd=$(head -1 "$1/cmd" 2> /dev/null)
    since=$(date -r "$1/tree" +%H:%M 2> /dev/null)
    echo "$tree${cmd:+ $cmd}${since:+ since $since}"
}

take_queue() {
    local name=$1 label=${2:-} what="test lock" q lock said="" saidhold="" line
    q=$ROOT/$name.queue
    lock=$ROOT/$name.lock
    [ "$name" = build ] && what="build lock"
    mkdir -p "$q"
    if [ "$prio" = 1 ]; then ticket=$q/0$(date +%s%N)-w$WINPID-$$; else ticket=$q/$(date +%s%N)-w$WINPID-$$; fi
    pwd > "$ticket"
    while :; do
        if [ "$prio" != 1 ] && [ -e "$ROOT/$name.hold" ]; then
            [ -z "$saidhold" ] && { echo "verify-turn: held for a priority run ($(cat "$ROOT/$name.hold" 2> /dev/null))" >&2; saidhold=1; }
        elif [ "$q/$(first_ticket "$q")" = "$ticket" ] && try_lock "$lock" "$label"; then
            rm -f "$ticket"
            ticket=""
            return
        else
            line="waiting for the $what ($(ls "$q" | wc -l | tr -d ' ') in line, held by $(holder_text "$lock"))"
            [ "$line" != "$said" ] && { echo "verify-turn: $line" >&2; said=$line; }
        fi
        sleep 5
    done
}

take_lock() {
    if [ -n "$nested" ]; then
        echo "verify-turn: refused: this run is inside a held build lock (AGENT_TOOLS_BUILD_LOCK); run the test step outside it" >&2
        exit 2
    fi
    take_queue verify "${1:-}"
    held=1
}
drop_lock() { rm -rf "$LOCK"; held=""; }

take_build() {
    [ -n "$nested" ] && return
    take_queue build
    od -An -N16 -tx1 /dev/urandom | tr -d ' \n' > "$BLOCK/nonce.tmp"
    echo >> "$BLOCK/nonce.tmp"
    mv -f "$BLOCK/nonce.tmp" "$BLOCK/nonce"
    held_build="$(head -1 "$BLOCK/nonce")@$(mpath "$BLOCK")"
}
drop_build() {
    [ -n "$held_build" ] || return 0
    rm -rf "$BLOCK"
    held_build=""
}

mark() {
    local f=$1 w=$2 p=$3
    echo "$w" > "$f/winpid.tmp" && mv -f "$f/winpid.tmp" "$f/winpid"
    echo "$p" > "$f/pid.tmp" && mv -f "$f/pid.tmp" "$f/pid"
}

held() {
    if [ -n "$held_build" ]; then
        (export AGENT_TOOLS_BUILD_LOCK=$held_build && exec "$@") &
    else
        "$@" &
    fi
    child=$!
    local w
    w=$(cat "/proc/$child/winpid" 2> /dev/null || echo "$child")
    [ -n "$held_build" ] && mark "$BLOCK" "$w" "$child"
    [ -n "$held" ] && mark "$LOCK" "$w" "$child"
    wait "$child"
    local rc=$?
    child=""
    STEPS+=("$(echo "$*" | cut -c1-100) rc=$rc")
    [ -n "$held_build" ] && mark "$BLOCK" "$WINPID" $$
    [ -n "$held" ] && mark "$LOCK" "$WINPID" $$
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
    take_build
    echo "== build half (build lock) =="
    held scripts/verify.sh --build-only "$@"
    local rc=$?
    drop_build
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
        take_build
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
        take_build
        held scripts/verify.sh ${args[@]+"${args[@]}"} ;;
    split) run_split ${args[@]+"${args[@]}"} ;;
esac
