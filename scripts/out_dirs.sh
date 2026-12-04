#!/usr/bin/env bash
out_dirs_native() {
    if command -v cygpath > /dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi
}

log_dir() {
    local name=${1:?log_dir needs a name} root key dir
    if [ -n "${HAVNE_LOGS:-}" ]; then
        dir=$HAVNE_LOGS
        command -v cygpath > /dev/null 2>&1 && dir=$(cygpath -u "$dir")
        dir=$dir/$name
    else
        root=${TMPDIR:-/tmp}/havne-logs
        key=$(git rev-parse --show-toplevel 2> /dev/null || pwd)
        key=$(printf '%s' "$key" | sed 's#[^A-Za-z0-9.-]#_#g')
        mkdir -p "$root/$key" && touch "$root/$key"
        find "$root" -mindepth 1 -maxdepth 1 -type d -mtime +"${HAVNE_LOG_DAYS:-14}" \
            -exec rm -rf {} + 2> /dev/null
        dir=$root/$key/$name
    fi
    mkdir -p "$dir" && out_dirs_native "$dir"
}

tree_state() {
    local dir
    dir=$(git rev-parse --path-format=absolute --git-path havne) || return 1
    mkdir -p "$dir" && out_dirs_native "$dir${1:+/$1}"
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    case "${1:-}" in
        log) log_dir "${2:-}" ;;
        state) tree_state "${2:-}" ;;
        *) echo "usage: out_dirs.sh log <name> | state [<file>]" >&2; exit 2 ;;
    esac
fi
