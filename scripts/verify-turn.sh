#!/bin/bash
usage() {
    cat <<'EOF'
verify-turn.sh: scripts/verify.sh through the machine's build and test locks,
first come first served. A thin wrapper over LLMOrc's `agent_tools turn`
(queue "verify" of the havne profile's lanes.json); run it from the tree to
verify. It takes verify.sh's flags.

  verify-turn.sh [--suite ..|-R ..] [--no-cross] [--no-devices]
      build half (build lock), then the test half (test lock)
  verify-turn.sh --changed ..    the same with verify.sh's scoped plan
  verify-turn.sh --target <name>.. [-R ..|--suite ..] [--build-only]
      verify.sh's touched-only build: only the named targets, no win32 or cross-arch
  verify-turn.sh --whole [args]  verify.sh unsplit, build slot then test lock
  verify-turn.sh --cross-only    build half, then the cross-arch half locked
  verify-turn.sh --tests-only .. the test lock alone, after stale_check.py
      (exit 3 on a stale test binary; VERIFY_TURN_STALE_OK=1 skips it)
  verify-turn.sh --build-only    the build lock alone
  verify-turn.sh --run <cmd..>   one command under the test lock

VERIFY_TURN_DIR (default $TMPDIR/verify-turn) holds noerrdlg.exe. On Windows the
run takes VERIFY_TURN_CLASS as its priority class (default BelowNormal, none leaves it)
and runs under noerrdlg.exe (VERIFY_TURN_NOERRDLG=off skips it). It exports _CL_
(-MP, VERIFY_TURN_CL_JOBS jobs, default 4), MSBUILDDISABLENODEREUSE=1 and
HAVNE_VERIFY_JOBS (default 6).
AGENT_TOOLS_DIR names the LLMOrc checkout (default: LLMOrchestrator beside the main checkout).
VERIFY_TURN_PRIORITY=1/0 forces the priority rule (AGENT_TOOLS_TURN_PRIORITY).
The last run's result goes to `scripts/out_dirs.sh state verify-result`, which
scripts/hooks/pre-push reads; this wrapper adds its `scoped=` line.
EOF
}
case "${1:-}" in -h|--help) usage; exit 0 ;; esac
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
main=$(git rev-parse --path-format=absolute --git-common-dir)/..
TOOLS=${AGENT_TOOLS_DIR:-$main/../LLMOrchestrator}/agent_tools
RESULT=$(bash "$HERE/out_dirs.sh" state verify-result)
[ -z "${VERIFY_TURN_PRIORITY:-}" ] || export AGENT_TOOLS_TURN_PRIORITY=$VERIFY_TURN_PRIORITY
ROOT=${VERIFY_TURN_DIR:-${TMPDIR:-/tmp}/verify-turn}
export _CL_="${_CL_:--MP${VERIFY_TURN_CL_JOBS:-4}}"
export MSBUILDDISABLENODEREUSE=1
export HAVNE_VERIFY_JOBS=${HAVNE_VERIFY_JOBS:-6}
mkdir -p "$ROOT"

windows=0
command -v cmd.exe > /dev/null 2>&1 && windows=1
class=${VERIFY_TURN_CLASS:-BelowNormal}
if [ "$windows" = 1 ] && [ "$class" != none ]; then
    powershell.exe -NoProfile -Command \
        "(Get-Process -Id $(cat /proc/$$/winpid 2> /dev/null || echo $$)).PriorityClass='$class'" > /dev/null 2>&1 || true
fi
NOERR=()
if [ "$windows" = 1 ] && [ "${VERIFY_TURN_NOERRDLG:-}" != off ]; then
    exe=$ROOT/noerrdlg.exe
    [ -x "$exe" ] || bash "$HERE/noerrdlg.sh" "$exe" > /dev/null 2>&1
    if [ -x "$exe" ]; then
        NOERR=("$exe")
    else
        echo "verify-turn: noerrdlg.exe could not be built (scripts/noerrdlg.sh), tests may show error dialogs" >&2
    fi
fi

mode=""
scoped=0
has_target=0
for a in "$@"; do
    case "$a" in
        --whole|--build-only|--tests-only|--run|--cross-only) [ -n "$mode" ] || mode=$a ;;
        --suite|-R|--no-cross|--no-devices|--dry-run|--changed) scoped=1 ;;
        --target) scoped=1; has_target=1 ;;
    esac
done
if [ "$has_target" = 1 ]; then
    for a in "$@"; do
        case "$a" in --changed|--cross-only|--tests-only)
            echo "--target builds the named targets alone: it takes no --changed, --cross-only or --tests-only" >&2
            exit 2 ;;
        esac
    done
fi
case "$mode" in ""|--build-only) [ "$has_target" = 0 ] || mode=--target ;; esac

turn() { ${NOERR[@]+"${NOERR[@]}"} python "$TOOLS" turn --project havne --result "$RESULT" "$@"; }

rm -f "$RESULT"
rc=0
case "$mode" in
    --run)
        shift_args=()
        seen=""
        for a in "$@"; do
            if [ -n "$seen" ]; then shift_args+=("$a"); elif [ "$a" = --run ]; then seen=1; fi
        done
        turn --run -- ${shift_args[@]+"${shift_args[@]}"} || rc=$? ;;
    --cross-only)
        args=()
        for a in "$@"; do [ "$a" = --cross-only ] || args+=("$a"); done
        turn --build-only -- ${args[@]+"${args[@]}"} --cross-only || rc=$?
        [ "$rc" != 0 ] || turn --run -- bash scripts/verify.sh ${args[@]+"${args[@]}"} --cross-only || rc=$? ;;
    --target)
        # trap: the queue's build half drops --target and skips a diff outside its build paths, so the build runs alone in the build lock
        args=()
        bargs=()
        only=0
        skip=0
        nocross=0
        for a in "$@"; do
            if [ "$skip" = 1 ]; then skip=0; bargs+=("$a")
            elif [ "$a" = --target ]; then skip=1; bargs+=("$a")
            elif [ "$a" = --build-only ]; then only=1
            else
                args+=("$a")
                [ "$a" != --no-cross ] || nocross=1
                case "$a" in --no-devices|--dry-run) bargs+=("$a") ;; esac
            fi
        done
        if [ "$only" = 1 ]; then
            turn --build-lock -- bash scripts/verify.sh "$@" || rc=$?
        else
            turn --build-lock -- bash scripts/verify.sh "${bargs[@]}" --build-only || rc=$?
            if [ "$rc" = 0 ]; then
                echo "verify-turn: --target built only the named targets: a test whose binary isn't among them runs as last built"
                [ "$nocross" = 1 ] || args+=(--no-cross)
                turn --tests-only -- ${args[@]+"${args[@]}"} || rc=$?
            fi
        fi ;;
    --tests-only)
        if [ "${VERIFY_TURN_STALE_OK:-}" != 1 ]; then
            python "$HERE/stale_check.py" "$PWD" || exit 3
        fi
        args=()
        for a in "$@"; do [ "$a" = --tests-only ] || args+=("$a"); done
        turn --tests-only -- ${args[@]+"${args[@]}"} || rc=$? ;;
    --whole)
        args=()
        for a in "$@"; do [ "$a" = --whole ] || args+=("$a"); done
        turn --whole -- ${args[@]+"${args[@]}"} || rc=$? ;;
    --build-only)
        args=()
        for a in "$@"; do [ "$a" = --build-only ] || args+=("$a"); done
        turn --build-only -- ${args[@]+"${args[@]}"} || rc=$? ;;
    *) turn -- "$@" || rc=$? ;;
esac
[ ! -f "$RESULT" ] || echo "scoped=$scoped" >> "$RESULT"
exit "$rc"
