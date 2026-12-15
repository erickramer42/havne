#!/usr/bin/env bash
# scripts/tidy.sh: clang-tidy over core/, surrogate/ and cli/, and app/ in a
# tree with Qt, with .clang-tidy's checks, one summary line; each file's
# output goes to `scripts/out_dirs.sh log tidy`/<path, / as _>.log, and on a warning the warnings
# are printed and the script exits 1. CI's clang-tidy job runs it.
# The size checks' lines (a function past 80 lines or complexity 40) are
# written to size.txt there and judged against the committed baseline
# scripts/tidy-size-baseline.txt (scripts/tidy-size-ratchet.sh): a function
# past a threshold that the baseline doesn't list fails, and so does a
# baseline line that no longer applies or a listed function that grew, so
# the list and its numbers only shrink. It also runs the file-length ratchet
# (scripts/filelength_check.py, scripts/filelength-baseline.txt): a source file
# past 1,000 lines that isn't listed, or a listed one that grew, fails.
#
# Usage: scripts/tidy.sh [<tree>]               (default build-tidy)
#        scripts/tidy.sh --qt <kit> [<tree>]    (default build-tidy-qt)
#        HAVNE_TIDY_SHARD=<k>/<n> scripts/tidy.sh ...   (every n-th file from the k-th, k from 1 to n)
#        scripts/tidy.sh --update-size-baseline ...     (also drops the baseline's lines that no
#            longer apply; never adds one, and not in a shard: a header's function is seen by any shard)
#
# The tree is a Ninja (or Makefile) build with a compile database, which
# the Visual Studio generator doesn't write, configured where cl.exe is
# the compiler. On Windows outside a Developer prompt, the script enters
# one itself (vswhere's newest VC tools, vcvars64), so the configure and
# clang-tidy see one MSVC's headers; and it configures a missing tree:
#
#   cmake -B build-tidy -G Ninja -DHAVNE_BUILD_CORE_ONLY=ON \
#         -DBUILD_TESTING=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
#
# With --qt, the tree is the whole project against that Qt kit (for
# example C:/Qt/6.12.0/msvc2022_64), so app/ is checked too, and the
# script generates the app's moc output (the *_autogen targets, configured
# not to wait for what their targets link) before clang-tidy reads the
# sources; nothing else is built. The app's
# Android-only sources (btstream.cpp, androidsession.cpp) aren't in a
# desktop tree's database, so they aren't checked.
#
# A file's clean result is cached (scripts/tidy_cache.py, keyed on the file
# preprocessed, every file it reads, its command, clang-tidy's version and the
# .clang-tidy files) in $HAVNE_TIDY_CACHE, default `scripts/out_dirs.sh state tidy-cache`; "off"
# runs every file. An entry unused for 14 days is deleted.
#
# Otherwise nothing needs building first. clang-tidy is the pinned version in
# .github/clang-tidy-requirements.txt: $CLANG_TIDY, else the venv below,
# else PATH's. Another version finds other things, so the script refuses
# it unless CLANG_TIDY_ANY=1 (trying a new pin). To get the pinned one
# (build-tidy-venv/ is git-ignored with the trees):
#
#   python -m venv build-tidy-venv
#   build-tidy-venv/Scripts/pip install --require-hashes -r .github/clang-tidy-requirements.txt
set -u
cd "$(dirname "$0")/.." || exit 2
LOGDIR=$(bash scripts/out_dirs.sh log tidy) || exit 2
QT_KIT=
UPDATE=0
if [ "${1:-}" = --update-size-baseline ]; then
    UPDATE=1
    shift
fi
if [ "${1:-}" = --qt ]; then
    QT_KIT=${2:?"--qt takes the Qt kit's folder"}
    shift 2
    TREE=${1:-build-tidy-qt}
else
    TREE=${1:-build-tidy}
fi
DB=$TREE/compile_commands.json

# The file-length ratchet (scripts/filelength_check.py): cheap, needs no
# compiler, and runs before the long part. CI's shards share the tree, so
# shard 1 alone judges it.
case "${HAVNE_TIDY_SHARD:-1/1}" in
    1/*)
        PY=python
        command -v python > /dev/null 2>&1 || PY=python3
        fl=
        [ "$UPDATE" = 1 ] && fl=--update
        if ! "$PY" -I scripts/filelength_check.py $fl; then
            exit 1
        fi ;;
esac

# A Developer environment on Windows: vcvars64's variables, read through
# a cmd of its own and taken into this shell (PATH converted)
if [ -z "${VCINSTALLDIR:-}" ] && command -v cmd.exe > /dev/null 2>&1; then
    vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
    vcvars=$("$vswhere" -latest -products '*' \
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
        -find 'VC\Auxiliary\Build\vcvars64.bat' 2> /dev/null | tr -d '\r' | head -n 1)
    if [ -z "$vcvars" ]; then
        echo "no Developer environment, and vswhere finds no VC tools: run from a Developer prompt" >&2
        exit 2
    fi
    bat=$(mktemp --suffix=.cmd)
    # vcvars64 runs vswhere through PATH, which Git Bash's doesn't hold
    printf '@set "PATH=%%PATH%%;%s"\r\n@call "%s" > nul\r\n@set\r\n' \
        "$(cygpath -w "$(dirname "$vswhere")")" "$vcvars" > "$bat"
    env_out=$(cmd.exe //d //c "$(cygpath -w "$bat")" | tr -d '\r')
    rm -f "$bat"
    while IFS='=' read -r name value; do
        case "$name" in
            PATH|Path) PATH="$(cygpath -u -p "$value"):$PATH"; export PATH ;;
            INCLUDE|LIB|LIBPATH|VCINSTALLDIR|VCToolsInstallDir|VCToolsVersion|WindowsSdkDir|WindowsSDKVersion|UCRTVersion|UniversalCRTSdkDir|VSINSTALLDIR|VSCMD_ARG_TGT_ARCH|Platform)
                export "$name=$value" ;;
        esac
    done <<< "$env_out"
    [ -n "${VCINSTALLDIR:-}" ] || { echo "vcvars64 ($vcvars) set no VCINSTALLDIR" >&2; exit 2; }
fi

if [ -n "$QT_KIT" ] && [ ! -f "$DB" ]; then
    echo "...   configuring $TREE (Ninja, Qt at $QT_KIT, a compile database)" >&2
    cmake -B "$TREE" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DECUIO_TEST_SEAMS=ON \
        -DCMAKE_PREFIX_PATH="$QT_KIT" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DCMAKE_AUTOGEN_ORIGIN_DEPENDS=OFF > /dev/null || {
        echo "configuring $TREE failed: see the top of $0" >&2; exit 2; }
elif [ -n "$QT_KIT" ] && ! grep -q '^CMAKE_AUTOGEN_ORIGIN_DEPENDS:[A-Z]*=OFF$' "$TREE/CMakeCache.txt"; then
    cmake "$TREE" -DCMAKE_AUTOGEN_ORIGIN_DEPENDS=OFF > /dev/null || {
        echo "reconfiguring $TREE failed" >&2; exit 2; }
elif [ ! -f "$DB" ]; then
    echo "...   configuring $TREE (Ninja, core only, a compile database)" >&2
    cmake -B "$TREE" -G Ninja -DHAVNE_BUILD_CORE_ONLY=ON -DBUILD_TESTING=OFF -DECUIO_TEST_SEAMS=ON \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON > /dev/null || {
        echo "configuring $TREE failed: see the top of $0" >&2; exit 2; }
fi
# The app's sources include their moc output, which only a build writes.
# CMAKE_AUTOGEN_ORIGIN_DEPENDS=OFF: else each *_autogen target first builds
# what its target links (core, the CLI: hundreds of objects, unneeded by moc).
if [ -n "$QT_KIT" ]; then
    autogen=$(ninja -C "$TREE" -t targets all | grep -oE '^[A-Za-z0-9_]+_autogen:' |
        tr -d ':' | sort -u)
    if [ -z "$autogen" ]; then
        echo "no *_autogen targets in $TREE: was it configured with Qt?" >&2
        exit 2
    fi
    # shellcheck disable=SC2086
    cmake --build "$TREE" --target $autogen > /dev/null || {
        echo "generating the moc output in $TREE failed" >&2; exit 2; }
fi

if [ -n "${CLANG_TIDY:-}" ]; then TIDY=$CLANG_TIDY
elif [ -x build-tidy-venv/Scripts/clang-tidy.exe ]; then TIDY=build-tidy-venv/Scripts/clang-tidy.exe
elif [ -x build-tidy-venv/bin/clang-tidy ]; then TIDY=build-tidy-venv/bin/clang-tidy
else TIDY=clang-tidy
fi
if ! version=$("$TIDY" --version 2>/dev/null | grep -oE 'version [0-9.]+'); then
    echo "no clang-tidy at '$TIDY' (set CLANG_TIDY)" >&2
    exit 2
fi
pin=$(sed -nE 's/^clang-tidy==([0-9.]+).*/\1/p' .github/clang-tidy-requirements.txt)
if [ "$version" != "version $pin" ]; then
    if [ "${CLANG_TIDY_ANY:-0}" != 1 ]; then
        echo "clang-tidy at '$TIDY' is $version; CI pins $pin" \
            "(.github/clang-tidy-requirements.txt): see the top of $0," \
            "or CLANG_TIDY_ANY=1 to run it anyway" >&2
        exit 2
    fi
    echo "warning: clang-tidy $version, not CI's $pin" >&2
fi
mkdir -p "$LOGDIR"
rm -f "$LOGDIR"/*.log "$LOGDIR"/*.hit
CACHE=${HAVNE_TIDY_CACHE:-$(bash scripts/out_dirs.sh state tidy-cache)}
PY=python
command -v python > /dev/null 2>&1 || PY=python3
salt="$version $(git ls-files -z -- .clang-tidy '*/.clang-tidy' | xargs -0 cat |
    "$PY" -c 'import hashlib,sys; print(hashlib.sha256(sys.stdin.buffer.read()).hexdigest())')"

root=$(pwd -W 2>/dev/null || pwd)
# C and C++ sources in the source tree only (app/ in a tree with Qt): the database also lists
# generated files, such as the version resource in the tree's own
# surrogate/ folder, which clang-tidy can't read. third_party/ is another
# project's code (WAMR's own tree has a core/ folder): never checked, but for
# wamr_port.c, which is Havne's own.
files=$(grep -oE '"file": *"[^"]*"' "$DB" | sed -E 's/"file": *"(.*)"/\1/' |
    tr '\\' '/' | grep -E '/(core|surrogate|cli|app)/|/third_party/wamr_port\.c$' | grep -E '\.(c|cc|cpp|cxx)$' |
    grep -vF "/$TREE/" | grep -vE '/third_party/(wamr/|[^w])' | sort -u)
if [ -z "$files" ]; then
    echo "no core/, surrogate/, cli/ or app/ sources in $DB" >&2
    exit 2
fi
# HAVNE_TIDY_SHARD=<k>/<n> checks every n-th file from the k-th (k from 1 to n),
# so n runners together check the whole tree
if [ -n "${HAVNE_TIDY_SHARD:-}" ]; then
    shard_k=${HAVNE_TIDY_SHARD%/*}
    shard_n=${HAVNE_TIDY_SHARD#*/}
    case "$shard_k$shard_n" in *[!0-9]*|"") shard_k=x ;; esac
    if [ "$shard_k" = x ] || [ "$shard_n" -lt 1 ] || [ "$shard_k" -lt 1 ] || [ "$shard_k" -gt "$shard_n" ]; then
        echo "HAVNE_TIDY_SHARD='$HAVNE_TIDY_SHARD': want <k>/<n>, k from 1 to n" >&2
        exit 2
    fi
    files=$(printf '%s
' "$files" | awk -v k="$shard_k" -v n="$shard_n" '(NR - 1) % n == k - 1')
fi
[ -z "${HAVNE_TIDY_SHARD:-}" ] || [ "$UPDATE" = 0 ] || {
    echo "--update-size-baseline judges the whole tree: not with HAVNE_TIDY_SHARD" >&2; exit 2; }
count=$(printf '%s\n' "$files" | wc -l | tr -d ' ')

start=$SECONDS
jobs=$(nproc 2>/dev/null || echo 4)
if [ "$CACHE" = off ]; then
    printf '%s\n' "$files" | xargs -P "$jobs" -I{} sh -c \
        'rel=${3#"$5"/}; "$1" -p "$2" --quiet "$3" > "$4/$(printf %s "$rel" | tr / _).log" 2>&1' \
        sh "$TIDY" "$TREE" {} "$LOGDIR" "$root"
    rc=$?
else
    printf '%s\n' "$files" | xargs -P "$jobs" -I{} sh -c \
        'rel=${3#"$5"/}; "$6" -I scripts/tidy_cache.py run "$1" "$2" "$3" "$4/$(printf %s "$rel" | tr / _).log" "$7" "$8"' \
        sh "$TIDY" "$TREE" {} "$LOGDIR" "$root" "$PY" "$CACHE" "$salt"
    rc=$?
    find "$CACHE" -name '*.log' -mtime +14 -delete 2> /dev/null
fi
dur=$((SECONDS - start))
cached=$(find "$LOGDIR" -name '*.hit' | wc -l | tr -d ' ')

# A header's warning repeats in every file that includes it: print once.
# The size checks are judged apart (the baseline), listed in size.txt.
all=$(cat "$LOGDIR"/*.log | grep -E '(warning|error): ' | tr '\\' '/' |
    sed "s#^$root/##I" | sort -u)
sized=$(printf '%s\n' "$all" | grep -E '\[readability-function-(size|cognitive-complexity)\]$')
found=$(printf '%s\n' "$all" | grep -vE '\[readability-function-(size|cognitive-complexity)\]$' | grep .)
printf '%s\n' "$sized" | grep . > "$LOGDIR/size.txt"
# The size check's line count is in a note that follows its warning
cat "$LOGDIR"/*.log | grep -E 'note: [0-9]+ lines including whitespace' | tr '\\' '/' |
    sed "s#^$root/##I" | sort -u > "$LOGDIR/size-notes.txt"
nsized=$(grep -c . "$LOGDIR/size.txt")
if [ -n "$found" ]; then
    n=$(printf '%s\n' "$found" | wc -l | tr -d ' ')
    what=warnings
    [ "$n" = 1 ] && what=warning
    printf 'tidy        FAIL  %4s s  %s files, %s %s (%s); see %s/\n' \
        "$dur" "$count" "$n" "$what" "$version" "$LOGDIR"
    printf '%s\n' "$found"
    exit 1
fi
if [ "$rc" != 0 ]; then
    # clang-tidy failed without a diagnostic: a crash, or a bad flag.
    printf 'tidy        FAIL  %4s s  clang-tidy exited %s; see %s/\n' \
        "$dur" "$rc" "$LOGDIR"
    exit 1
fi
printf '%s\n' "$files" | tr '\' '/' | sed "s#^$root/##I" > "$LOGDIR/checked.txt"
sharded=0
[ -z "${HAVNE_TIDY_SHARD:-}" ] || sharded=1
if ! bash scripts/tidy-size-ratchet.sh "$LOGDIR/size.txt" scripts/tidy-size-baseline.txt \
        "$LOGDIR/checked.txt" "$sharded" "$UPDATE" "$LOGDIR/size-notes.txt"; then
    exit 1
fi
printf 'tidy        ok    %4s s  %s files (%s from the cache), no warnings; %s size lines, all allowed by the baseline, see %s/size.txt (%s)\n' \
    "$dur" "$count" "$cached" "$nsized" "$LOGDIR" "$version"
