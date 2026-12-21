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
  verify-turn.sh --whole [args]  verify.sh unsplit, build slot then test lock
  verify-turn.sh --cross-only    build half, then the cross-arch half locked
  verify-turn.sh --tests-only .. the test lock alone, after stale_check.py
      (exit 3 on a stale test binary; VERIFY_TURN_STALE_OK=1 skips it)
  verify-turn.sh --build-only    the build lock alone
  verify-turn.sh --run <cmd..>   one command under the test lock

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

mode=""
scoped=0
for a in "$@"; do
    case "$a" in
        --whole|--build-only|--tests-only|--run|--cross-only) [ -n "$mode" ] || mode=$a ;;
        --suite|-R|--no-cross|--no-devices|--dry-run|--changed) scoped=1 ;;
    esac
done

turn() { python "$TOOLS" turn --project havne --result "$RESULT" "$@"; }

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
