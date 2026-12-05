#!/bin/bash
usage() {
    cat <<'EOF'
linux-turn.sh: a branch's scoped tests on a Linux host, beside verify-turn.sh's
Windows queue. Run it from the branch's worktree.

  linux-turn.sh [--core] [--target t1,t2] [--print] [ctest args...]
      e.g. linux-turn.sh -R '^QmlTest\.'
           linux-turn.sh --target test_bridge -R '^BridgeTest\.'

HAVNE_LINUX_HOST names the host (user@host). HAVNE_LINUX_SYNC names a command
that, given `sync`, copies the worktree to HAVNE_WSL_SRC on HAVNE_LINUX_HOST
under HAVNE_SYNC_LOCK. Each branch has its own tree there (~/src/lane-<branch>);
one build and test run at a time on the host (flock). HAVNE_LINUX_QT names
the host's Qt kit (default ~/Qt/6.12.0/gcc_64); ~/havne-ci-fonts.conf, when
the host has it, gives the QML tests CI's font widths. --print prints the
remote script and runs nothing. Not a verify: no MSVC, J2534, surrogate or
cross-arch.
EOF
}
set -euo pipefail
what=app
targets=""
print=0
user_excl=""
ctest_args=()
while [ $# -gt 0 ]; do
    case "$1" in
        -h|--help) usage; exit 0 ;;
        --core) what=core ;;
        --target) targets=${2:-}; shift ;;
        --print) print=1 ;;
        -E|--exclude-regex) user_excl=${2:-}; shift ;;
        *) ctest_args+=("$1") ;;
    esac
    shift
done
branch=$(git rev-parse --abbrev-ref HEAD)
lane=lane-${branch//\//-}
src="\$HOME/src/$lane"

if [ "$what" = core ]; then
    dir=build-core
    cfg="-DHAVNE_BUILD_CORE_ONLY=ON -DHAVNE_CLI_TEST_SEAMS=ON"
else
    dir=build
    cfg="-DHAVNE_CLI_TEST_SEAMS=ON -DCMAKE_PREFIX_PATH=${HAVNE_LINUX_QT:-\$HOME/Qt/6.12.0/gcc_64}"
fi
build="cmake --build $dir -j 6"
if [ -n "$targets" ]; then
    for t in ${targets//,/ }; do build="$build --target $t"; done
fi
excl="^(RulesCheckTest\.TreeObeysTheRules|TurnScriptsTest\.SelfTest)\$"
[ -z "$user_excl" ] || excl="($user_excl)|$excl"
quoted=" -E $(printf '%q' "$excl")"
for a in ${ctest_args[@]+"${ctest_args[@]}"}; do quoted="$quoted $(printf '%q' "$a")"; done

remote() {
    cat <<EOF
set -e
cd $src
exec 9> \$HOME/havne-turn.lock
if ! flock -n 9; then
    echo "linux-turn: waiting for the host (held by \$(cat \$HOME/havne-turn.who 2>/dev/null))"
    flock 9
fi
echo "$lane" > \$HOME/havne-turn.who
start=\$SECONDS
if [ ! -f $dir/CMakeCache.txt ]; then cmake -S . -B $dir -G Ninja -DCMAKE_BUILD_TYPE=Release $cfg > $dir-configure.log 2>&1 || { tail -n 20 $dir-configure.log; exit 2; }; else cmake -B $dir -DHAVNE_CLI_TEST_SEAMS=ON > $dir-configure.log 2>&1 || { tail -n 20 $dir-configure.log; exit 2; }; fi
$build > $dir/turn-build.log 2>&1 || { grep -E 'error|FAILED' $dir/turn-build.log | head -n 30; echo "linux-turn: build failed, log ~/src/$lane/$dir/turn-build.log"; exit 2; }
echo "linux-turn: built in \$((SECONDS - start)) s"
[ ! -f \$HOME/havne-ci-fonts.conf ] || export FONTCONFIG_FILE=\$HOME/havne-ci-fonts.conf
ctest --test-dir $dir -j 6 --output-on-failure $quoted > $dir/turn-ctest.log 2>&1 < /dev/null && rc=0 || rc=\$?
grep -E '^[0-9]+% tests passed|The following tests FAILED|^\s+[0-9]+ - |Total Test time' $dir/turn-ctest.log || tail -n 15 $dir/turn-ctest.log
echo "linux-turn: skipped RulesCheckTest.TreeObeysTheRules and TurnScriptsTest.SelfTest (the synced tree has no git history and CRLF hooks; they run in CI)"
echo "linux-turn: $lane, ctest exit \$rc in \$((SECONDS - start)) s, log ~/src/$lane/$dir/turn-ctest.log"
set +e
exit \$rc
EOF
}

if [ "$print" = 1 ]; then
    remote
    exit 0
fi
host=${HAVNE_LINUX_HOST:?linux-turn: set HAVNE_LINUX_HOST (user@host)}
sync=${HAVNE_LINUX_SYNC:?linux-turn: set HAVNE_LINUX_SYNC (the command that copies the worktree to the host)}
echo "linux-turn: syncing $branch to $host:~/src/$lane"
HAVNE_LINUX_HOST=$host HAVNE_WSL_SRC=$src HAVNE_SYNC_LOCK='$HOME/havne-turn.lock' bash "$sync" sync
out=$(mktemp)
trap 'rm -f "$out"' EXIT
remote | ssh -o BatchMode=yes -o ConnectTimeout=10 "$host" bash -l 2>&1 | tee "$out" || true
rc=$(sed -n 's/^linux-turn: .*, ctest exit \([0-9][0-9]*\) in .*/\1/p' "$out" | tail -n 1)
if [ -z "$rc" ]; then
    ! grep -q 'build failed' "$out" || exit 2
    echo "linux-turn: the remote output stopped before ctest's exit line; treating the run as failed" >&2
    exit 3
fi
exit "$rc"
