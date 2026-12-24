#!/usr/bin/env bash
set -uo pipefail
usage() {
    echo "usage: configure_tree.sh [--build] <tree> <x64|x86> [cmake args | targets]" >&2
    exit 2
}
build=0
[ "${1:-}" = --build ] && { build=1; shift; }
[ $# -ge 2 ] || usage
src=$(cd "$(dirname "$0")/.." && pwd)
tree=$1 arch=$2; shift 2
case "$arch" in x64|x86) ;; *) usage ;; esac
[[ $tree = /* || $tree = ?:* ]] || tree=$PWD/$tree
cd "$src" || exit 1

windows=0
command -v cmd.exe > /dev/null 2>&1 && windows=1
sc=${SCCACHE:-$(command -v sccache sccache.exe 2> /dev/null | head -n 1)}
[ -n "$sc" ] || ! [ -x "$HOME/.local/bin/sccache.exe" ] || sc=$HOME/.local/bin/sccache.exe
[ "$sc" != none ] || sc=

msvc() {
    local env
    env=$(scripts/msvc_env.sh "$arch") && eval "$env" || { echo "configure_tree: no MSVC environment" >&2; exit 1; }
    unset _CL_ CL
}

cache_value() { sed -n "s/^$1:[A-Z]*=//p" "$tree/CMakeCache.txt" | tr -d '\r'; }

if [ $build = 1 ]; then
    [ $# -ge 1 ] || usage
    case "$(cache_value CMAKE_GENERATOR)" in
        Ninja*)
            . scripts/sccache_server.sh
            if [ $windows = 1 ]; then
                msvc
                launcher=$(cache_value CMAKE_CXX_COMPILER_LAUNCHER)
                case "$launcher" in *sccache*) sccache_server "$launcher" || exit 1 ;; esac
            fi
            exec cmake --build "$tree" --config Release --parallel "$(build_jobs)" --target "$@"
            ;;
        *) exec cmake --build "$tree" --config Release --parallel --target "$@" ;;
    esac
fi

if [ $windows = 1 ] && [ -n "$sc" ]; then
    msvc
    sc=$(cygpath -m "$sc")
    exec cmake -S "$src" -B "$tree" -G "Ninja Multi-Config" \
        -DCMAKE_C_COMPILER_LAUNCHER="$sc" -DCMAKE_CXX_COMPILER_LAUNCHER="$sc" \
        -DHAVNE_EMBEDDED_DEBUG_INFO=ON "$@"
fi
win=()
[ "$arch" = x86 ] && [ $windows = 1 ] && win=(-A Win32)
exec cmake -S "$src" -B "$tree" ${win[@]+"${win[@]}"} "$@"
