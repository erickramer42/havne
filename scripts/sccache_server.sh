sccache_server() {
    local sc=$1 roots root stats missing=0
    export SCCACHE_DIR=${SCCACHE_DIR:-$HOME/.cache/havne-sccache}
    export SCCACHE_CACHE_SIZE=${SCCACHE_CACHE_SIZE:-30G}
    roots=$(git worktree list --porcelain | sed -n 's/^worktree //p' | while read -r root; do cygpath -m "$root"; done)
    SCCACHE_BASEDIRS=$(printf '%s\n' "$roots" | paste -sd';' -)
    export SCCACHE_BASEDIRS
    stats=$("$sc" --show-stats 2>/dev/null | tr 'A-Z\\' 'a-z/')
    while read -r root; do
        grep -qF "$(printf '%s/' "$root" | tr 'A-Z' 'a-z')" <<< "$stats" || missing=1
    done <<< "$roots"
    grep -qF "$(cygpath -m "$SCCACHE_DIR" | tr 'A-Z' 'a-z')" <<< "$stats" || missing=1
    # trap: a running cl is another tree's build, whose compiles a restart would fail
    if [ "$missing" = 1 ] && ! tasklist //FI "IMAGENAME eq cl.exe" //NH 2>/dev/null | grep -qi '^cl\.exe'; then
        "$sc" --stop-server > /dev/null 2>&1
        "$sc" --start-server || return 1
    fi
    "$sc" --zero-stats > /dev/null
}

free_mb() {
    local kb
    kb=$(sed -n 's/^MemAvailable: *\([0-9]*\) kB$/\1/p' /proc/meminfo 2> /dev/null)
    [ -n "$kb" ] || kb=$(sed -n 's/^MemFree: *\([0-9]*\) kB$/\1/p' /proc/meminfo 2> /dev/null)
    [ -z "$kb" ] || echo $((kb / 1024))
}

jobs_for() {
    local most=$1 each=$2 free fit
    free=$(free_mb)
    [ -n "$free" ] || { echo "$most"; return; }
    fit=$(( (free - ${HAVNE_MEM_RESERVE_MB:-1024}) / each ))
    [ "$fit" -lt "$most" ] || fit=$most
    [ "$fit" -ge 1 ] || fit=1
    echo "$fit"
}

build_jobs() {
    local slots=${HAVNE_BUILD_SLOTS:-2} cores
    cores=$(nproc 2> /dev/null || echo 4)
    echo "${HAVNE_BUILD_JOBS:-$(jobs_for $(( (cores + slots - 1) / slots )) "${HAVNE_BUILD_JOB_MB:-800}")}"
}
