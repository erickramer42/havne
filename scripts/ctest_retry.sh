#!/usr/bin/env bash
set -uo pipefail
dir=build cfg=()
args=("$@")
for ((i = 0; i < ${#args[@]}; i++)); do
    case "${args[i]}" in
        --test-dir) dir=${args[i+1]} ;;
        -C) cfg=(-C "${args[i+1]}") ;;
    esac
done
ctest "${args[@]}" && exit 0
log="$dir/Testing/Temporary/LastTestsFailed.log"
[ -s "$log" ] || exit 1
count=$(wc -l < "$log")
names=$(cut -d: -f2- "$log" | tr '\n' ' ')
if [ "$count" -gt 5 ]; then
    echo "::error::$count tests failed: no retry past 5"
    exit 1
fi
echo "::warning::retrying once: $names"
ctest --test-dir "$dir" "${cfg[@]}" --output-on-failure --rerun-failed || exit 1
echo "::warning::passed only on retry (flaky): $names"
{ echo "### Passed only on retry"; echo "$names"; } >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
