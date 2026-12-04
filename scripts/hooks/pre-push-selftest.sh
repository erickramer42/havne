#!/bin/sh
set -u
hook=$(cd "$(dirname "$0")" && pwd)/pre-push
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
cd "$t" && git init -q . && git -c user.name=t -c user.email=t@t commit -q --allow-empty -m a
sha=$(git rev-parse HEAD)
zero=0000000000000000000000000000000000000000
fails=0
push() { printf 'refs/heads/main %s refs/heads/main %s\n' "$1" "$zero" | sh "$hook" > /dev/null 2>&1; }
want() {
    push "$2"; rc=$?
    if [ "$rc" = "$1" ]; then echo "ok    $3"; else echo "FAIL  $3 (rc=$rc, wanted $1)"; fails=1; fi
}
res() { mkdir -p Testing/verify; printf 'sha=%s\ndirty=%s\nmode=%s\nscoped=%s\nstatus=%s\nrc=0\n' "$sha" "$1" "$2" "$3" "$4" > Testing/verify/result; }
rm -f Testing/verify/result
want 1 "$sha" "no result: refused"
res 0 split 0 ok;      want 0 "$sha" "ok full verify: accepted"
res 0 changed 0 ok;    want 1 "$sha" "--changed verify: refused"
res 0 build 0 ok;      want 1 "$sha" "mode=build: refused"
res 0 run 0 ok;        want 1 "$sha" "mode=run: refused"
res 0 tests 0 ok;      want 1 "$sha" "mode=tests: refused"
res 0 cross 0 ok;      want 1 "$sha" "mode=cross: refused"
res 0 whole 0 ok;      want 0 "$sha" "ok whole verify: accepted"
res 0 split 0 fail;    want 1 "$sha" "failed verify: refused"
res 1 split 0 ok;      want 1 "$sha" "dirty tree: refused"
res 0 tests 1 ok;      want 1 "$sha" "scoped tests: refused"
res 0 split 0 ok;      want 1 "$(printf 'b%.0s' $(seq 40))" "result for another sha: refused"
rm -f Testing/verify/result; mkdir -p Testing/land/merged; : > "Testing/land/merged/$sha"; want 1 "$sha" "land record, no result: refused"
res 0 changed 0 ok;    want 1 "$sha" "land record, --changed verify: refused"
rm -rf Testing/land
printf 'refs/heads/main %s refs/heads/main %s
' "$zero" "$sha" | sh "$hook" > /dev/null 2>&1 && { echo "FAIL  deletion"; fails=1; } || echo "ok    deletion of main: refused"
printf 'refs/heads/feat/x %s refs/heads/feat/x %s\n' "$sha" "$zero" | sh "$hook" > /dev/null 2>&1 && echo "ok    other branch: accepted" || { echo "FAIL  other branch"; fails=1; }
printf 'refs/heads/main %s refs/heads/main %s
' "$sha" "$sha" | sh "$hook" > /dev/null 2>&1 && echo "ok    unchanged main: accepted" || { echo "FAIL  unchanged main"; fails=1; }
rm -rf Testing
git -c user.name=t -c user.email=t@t commit -q --allow-empty -m b
sha=$(git rev-parse HEAD)
git worktree add -q "$t/wt" -b wt > /dev/null 2>&1
cd "$t/wt"
want 1 "$sha" "worktree, no result: refused"
rm -rf "$t/Testing"
mkdir -p "$t/Testing/verify"; printf 'sha=%s
dirty=0
mode=split
scoped=0
status=ok
rc=0
' "$sha" > "$t/Testing/verify/result"
want 0 "$sha" "worktree, verify result in the main checkout: accepted"
mkdir -p Testing/verify; printf 'sha=%s
dirty=0
mode=split
scoped=0
status=fail
rc=1
' "$sha" > Testing/verify/result
want 1 "$sha" "worktree result wins over the main checkout's: refused"
exit $fails
