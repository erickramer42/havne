#!/usr/bin/env bash
# trap: report-only, a race or a failed case exits 0 unless --strict; only a failed build or pairs judge exits 1
# trap: exitcode=0, so a race fails no case: the pairs file judges the reports after the run
set -uo pipefail
strict=0
if [ "${1:-}" = --strict ]; then strict=1; shift; fi
root=$(cd "$(dirname "$0")/.." && pwd)
dir=${1:-build-tsan}
log=${2:-bridge-tsan.log}
: "${QT_ROOT_DIR:?bridge_tsan: set QT_ROOT_DIR to the Qt kit (.../6.12.0/gcc_64)}"
jobs=${BRIDGE_TSAN_JOBS:-$(nproc)}
san="-fsanitize=thread -fno-omit-frame-pointer"

cmake -S "$root" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
    -DCMAKE_C_FLAGS="$san" -DCMAKE_CXX_FLAGS="$san" \
    -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=thread" -DCMAKE_SHARED_LINKER_FLAGS="-fsanitize=thread" \
    ${BRIDGE_TSAN_CMAKE_ARGS:-} > "$dir.configure.log" 2>&1 \
    || { tail -n 30 "$dir.configure.log"; echo "bridge_tsan: configure failed" >&2; exit 1; }
cmake --build "$dir" --target test_bridge -j "$jobs" || { echo "bridge_tsan: build failed" >&2; exit 1; }

per_process_reports=$(cd "$dir" && pwd)/tsan-reports
rm -rf "$per_process_reports" && mkdir -p "$per_process_reports"
export TSAN_OPTIONS="halt_on_error=0 exitcode=0 second_deadlock_stack=1 print_suppressions=1 log_path=$per_process_reports/r suppressions=$root/scripts/bridge-tsan-waivers.txt"
export LD_LIBRARY_PATH="$QT_ROOT_DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
qt_label_programs_not_built_here='^(QmlTest|CliConsentRunTest)\.'
rc=0
ctest --test-dir "$dir" --output-on-failure --no-tests=error -L qt -E "$qt_label_programs_not_built_here" \
    --timeout "${BRIDGE_TSAN_TIMEOUT:-300}" -j "$jobs" > "$log" 2>&1 || rc=$?

tail -n 15 "$log"
cat "$per_process_reports"/r.* >> "$log" 2> /dev/null
pairs=$root/scripts/bridge-tsan-pairs.txt
judge() {
    python3 -P "$root/scripts/bridge_tsan_pairs.py" "$1" "$pairs" "$log" \
        || { echo "bridge_tsan: scripts/bridge_tsan_pairs.py could not judge the reports" >&2; exit 1; }
}
unwaived=$(judge races) || exit 1
paired=$(judge waived) || exit 1
races=$(printf '%s\n' "$unwaived" | grep -o 'SUMMARY: ThreadSanitizer: .*' | sed "s|$root/||" | sort | uniq -c | sort -rn || true)
waived=$({ grep -E '^ *[0-9]+ +[a-z_]+:' "$log" | awk '{n[$2] += $1} END {for (k in n) print n[k], k}'
    [ -z "$paired" ] || printf '%s\n' "$paired"; } | sort -rn || true)
failed=$(sed -n '/The following tests FAILED:/,/^Errors while running/p' "$log" | grep -E '^\s+[0-9]+ - ' || true)
ran=$(grep -E '^[0-9]+% tests passed' "$log" || true)
{
    echo '### ThreadSanitizer, the bridge tests (report-only)'; echo
    echo "${ran:-ctest printed no total (exit $rc)}"; echo
    echo "Races outside scripts/bridge-tsan-waivers.txt and bridge-tsan-pairs.txt, by site:"; echo '```'; echo "${races:-none}"; echo '```'
    echo "Reports the waivers suppressed, by line:"; echo '```'; echo "${waived:-none}"; echo '```'
    echo "Cases that failed:"; echo '```'; echo "${failed:-none}"; echo '```'
} | tee -a "${GITHUB_STEP_SUMMARY:-/dev/null}"
[ -z "$races" ] || echo "::warning::ThreadSanitizer: a race in the bridge's tests outside the waiver list (the run's summary names it)"
[ -z "$failed" ] || echo "::warning::ThreadSanitizer: a bridge test failed (the run's summary names it)"
[ "$strict" -eq 0 ] && exit 0
[ -z "$races" ] && [ "$rc" -eq 0 ]
