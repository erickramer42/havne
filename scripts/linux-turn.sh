#!/bin/bash
usage() {
    cat <<'EOF'
linux-turn.sh: a branch's scoped tests on the Linux host, beside verify-turn.sh's
Windows queue. A thin wrapper over LLMOrc's `agent_tools turn --queue linux`
(the havne profile's lanes.json names the build and test commands); run it from
the branch's worktree. Its arguments are added to the build and the test
command.

  linux-turn.sh [--build-only|--tests-only] [args...]
      e.g. linux-turn.sh -R '^QmlTest\.'

AGENT_TOOLS_DIR names the LLMOrc checkout (default: LLMOrchestrator beside the main checkout).
The old --core and --target flags are gone: the linux queue builds the app.
Not a verify: no MSVC, J2534, surrogate or cross-arch.
EOF
}
case "${1:-}" in -h|--help) usage; exit 0 ;; esac
set -u
main=$(git rev-parse --path-format=absolute --git-common-dir)/..
TOOLS=${AGENT_TOOLS_DIR:-$main/../LLMOrchestrator}/agent_tools
mode=()
case "${1:-}" in --build-only|--tests-only) mode=("$1"); shift ;; esac
exec python "$TOOLS" turn --project havne --queue linux ${mode[@]+"${mode[@]}"} -- "$@"
