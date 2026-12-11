#!/bin/sh
set -eu
cli=$(readlink -f "$1")
err=$(mktemp)
trap 'rm -f "$err"' EXIT
prog="usdt:$cli:ecuio:session_start { @start = count(); } usdt:$cli:ecuio:session_close { @close = count(); } usdt:$cli:ecuio:frame { @frames = count(); }"
out=$(bpftrace --no-warnings -e "$prog" \
    -c "$cli stream mock://probes --count 100" 2>"$err") || {
    echo "probe_trace: bpftrace failed:" >&2
    cat "$err" >&2
    exit 1
}
count() {
    printf '%s\n' "$out" | sed -n "s/^@$1: //p"
}
start=$(count start)
close=$(count close)
frames=$(count frames)
echo "session_start ${start:-0}, session_close ${close:-0}, frame ${frames:-0}"
if [ "${start:-0}" != 1 ] || [ "${close:-0}" != 1 ] || [ "${frames:-0}" -lt 100 ]; then
    echo "probe_trace: expected 1, 1 and at least 100" >&2
    exit 1
fi
