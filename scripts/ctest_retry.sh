#!/usr/bin/env bash
set -uo pipefail
if [ "${1:-}" = selftest ]; then
    work=$(mktemp -d) || exit 1
    trap 'rm -rf "$work"' EXIT
    mkdir -p "$work/bin" "$work/build/Testing/Temporary"
    cat > "$work/bin/ctest" <<'STUB'
#!/usr/bin/env bash
case " $* " in
    *" --rerun-failed "*) exit 0 ;;
esac
echo "1:T.flaky" > "$STUB_DIR/build/Testing/Temporary/LastTestsFailed.log"
exit 1
STUB
    chmod +x "$work/bin/ctest"
    STUB_DIR=$work PATH="$work/bin:$PATH" "$0" --test-dir "$work/build" || { echo "ctest_retry selftest: no retry without -C" >&2; exit 1; }
    STUB_DIR=$work PATH="$work/bin:$PATH" "$0" --test-dir "$work/build" -C Release || { echo "ctest_retry selftest: no retry with -C" >&2; exit 1; }
    echo "ctest_retry selftest: ok"
    exit 0
fi
dir=build cfg=()
args=("$@")
for ((i = 0; i < ${#args[@]}; i++)); do
    case "${args[i]}" in
        --test-dir) dir=${args[i+1]} ;;
        -C) cfg=(-C "${args[i+1]}") ;;
    esac
done
ctest ${args[@]+"${args[@]}"} && exit 0
log="$dir/Testing/Temporary/LastTestsFailed.log"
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
