#!/usr/bin/env bash
set -uo pipefail
here=$(dirname "$0")
py=$(command -v python3 || command -v python)
if [ "${1:-}" = selftest ]; then
    "$py" -I "$here/flake_waivers.py" selftest || exit 1
    work=$(mktemp -d) || exit 1
    trap 'rm -rf "$work"' EXIT
    mkdir -p "$work/bin" "$work/build/Testing/Temporary"
    cat > "$work/bin/ctest" <<'STUB'
#!/usr/bin/env bash
case " $* " in
    *" --rerun-failed "*) exit 0 ;;
esac
[ -n "${STUB_NORUN:-}" ] && exit 1
echo "1:T.flaky" > "$STUB_DIR/build/Testing/Temporary/LastTestsFailed.log"
exit 1
STUB
    chmod +x "$work/bin/ctest"
    STUB_DIR=$work PATH="$work/bin:$PATH" "$0" --test-dir "$work/build" || { echo "ctest_retry selftest: no retry without -C" >&2; exit 1; }
    STUB_DIR=$work PATH="$work/bin:$PATH" "$0" --test-dir "$work/build" -C Release || { echo "ctest_retry selftest: no retry with -C" >&2; exit 1; }
    echo "1:T.stale" > "$work/build/Testing/Temporary/LastTestsFailed.log"
    if STUB_NORUN=1 STUB_DIR=$work PATH="$work/bin:$PATH" "$0" --test-dir "$work/build" 2> /dev/null; then
        echo "ctest_retry selftest: retried a stale log" >&2; exit 1
    fi
    echo "ctest_retry selftest: ok"
    exit 0
fi
"$py" -I "$here/flake_waivers.py" check || exit 1
dir=build cfg=()
args=("$@")
for ((i = 0; i < ${#args[@]}; i++)); do
    case "${args[i]}" in
        --test-dir) dir=${args[i+1]} ;;
        -C) cfg=(-C "${args[i+1]}") ;;
    esac
done
log="$dir/Testing/Temporary/LastTestsFailed.log"
rm -f "$log"
ctest ${args[@]+"${args[@]}"} && exit 0
[ -s "$log" ] || exit 1
count=$(wc -l < "$log")
names=$(cut -d: -f2- "$log" | tr '\n' ' ')
if [ "$count" -gt 5 ]; then
    echo "::error::$count tests failed: no retry past 5"
    exit 1
fi
echo "::warning::retrying once: $names"
ctest --test-dir "$dir" ${cfg[@]+"${cfg[@]}"} --output-on-failure --rerun-failed || exit 1
echo "::warning::passed only on retry (flaky): $names"
{ echo "### Passed only on retry"; echo "$names"; } >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
