#!/bin/bash
# Scoped runs and mutant loops on the Linux host (local, never
# committed): the second queue beside verify-turn.sh, so the Windows test
# lock is kept for full verifies. Run it from the lane's worktree.
#
#   linux-turn.sh [--core] [--target t1,t2] [ctest args...]
#       e.g.  linux-turn.sh -R '^QmlTest\.'      linux-turn.sh --target test_bridge -R '^BridgeTest\.'
#
# Each branch has its own tree on the host (~/src/lane-<branch>), synced from
# this worktree (uncommitted changes included) by the linux skill, which
# copies a changed file in at the host's time and under the host's lock, so the
# build never misses it; builds and tests run one at a time there (flock).
# GCC and Qt 6.12, the QML tests offscreen with CI's DejaVu widths
# (~/havne-ci-fonts.conf). Not a verify: no MSVC, J2534, surrogate or
# cross-arch. A J2534, surrogate or fake-DLL change runs its scoped tests
# on Windows.
set -euo pipefail
HOST=${HAVNE_LINUX_HOST:?}
what=app
targets=""
ctest_args=()
while [ $# -gt 0 ]; do
    case "$1" in
        --core) what=core ;;
        --target) targets=${2:-}; shift ;;
        *) ctest_args+=("$1") ;;
    esac
    shift
done
branch=$(git rev-parse --abbrev-ref HEAD)
lane=lane-${branch//\//-}
src="\$HOME/src/$lane"
skill=${HAVNE_LINUX_SYNC:?}

echo "linux-turn: syncing $branch to $HOST:~/src/$lane"
HAVNE_LINUX_HOST=$HOST HAVNE_WSL_SRC=$src HAVNE_SYNC_LOCK='$HOME/havne-turn.lock' bash "$skill" sync

if [ "$what" = core ]; then
    dir=build-core; cfg="-DHAVNE_BUILD_CORE_ONLY=ON"
else
    dir=build; cfg="-DCMAKE_PREFIX_PATH=\$HOME/Qt/6.12.0/gcc_64"
fi
build="cmake --build $dir -j 6"
if [ -n "$targets" ]; then
    for t in ${targets//,/ }; do build="$build --target $t"; done
fi
quoted=""
for a in "${ctest_args[@]}"; do quoted="$quoted $(printf '%q' "$a")"; done

# The remote script: configure once, build, test, under one lock for the machine
ssh -o BatchMode=yes -o ConnectTimeout=10 "$HOST" bash -l <<EOF
set -e
cd $src
exec 9> \$HOME/havne-turn.lock
if ! flock -n 9; then
    echo "linux-turn: waiting for the host (held by \$(cat \$HOME/havne-turn.who 2>/dev/null))"
    flock 9
fi
echo "$lane" > \$HOME/havne-turn.who
start=\$SECONDS
[ -f $dir/CMakeCache.txt ] || cmake -S . -B $dir -G Ninja -DCMAKE_BUILD_TYPE=Release $cfg > $dir-configure.log 2>&1 || { tail -n 20 $dir-configure.log; exit 2; }
$build > $dir/turn-build.log 2>&1 || { grep -E 'error|FAILED' $dir/turn-build.log | head -n 30; echo "linux-turn: build failed, log ~/src/$lane/$dir/turn-build.log"; exit 2; }
echo "linux-turn: built in \$((SECONDS - start)) s"
export FONTCONFIG_FILE=\$HOME/havne-ci-fonts.conf
ctest --test-dir $dir -j 6 --output-on-failure $quoted > $dir/turn-ctest.log 2>&1 && rc=0 || rc=\$?
grep -E '^[0-9]+% tests passed|The following tests FAILED|^\s+[0-9]+ - |Total Test time' $dir/turn-ctest.log || tail -n 15 $dir/turn-ctest.log
echo "linux-turn: $lane on $HOST (GCC), ctest exit \$rc in \$((SECONDS - start)) s, log ~/src/$lane/$dir/turn-ctest.log"
# The login shell's ~/.bash_logout ends on a failed test, which set -e
# would turn into exit 1
set +e
exit \$rc
EOF
