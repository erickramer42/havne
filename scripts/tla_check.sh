#!/usr/bin/env bash
set -euo pipefail

version=1.7.4
sum=936a262061c914694dfd669a543be24573c45d5aa0ff20a8b96b23d01e050e88
root=$(cd "$(dirname "$0")/.." && pwd)
spec=$root/verification/tla
cache=${HAVNE_TLA_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/havne-tla}
jar=$cache/tla2tools-$version.jar
mutants=1
shard=1
shards=1

for arg in "$@"; do
    case $arg in
        --no-mutants) mutants=0 ;;
        --shard=[1-9]/[1-9]) shard=${arg#--shard=}; shards=${shard#*/}; shard=${shard%/*} ;;
        *) echo "usage: tla_check.sh [--no-mutants] [--shard=K/N]" >&2; exit 2 ;;
    esac
done
[ "$shard" -le "$shards" ] || { echo "tla_check: shard $shard of $shards" >&2; exit 2; }

cost() {
    case $1 in
        FlashSequenceRoutine) echo 1100 ;;
        FlashSequence) echo 819 ;;
        FlashRecovery) echo 476 ;;
        FlashRecoveryForeign) echo 312 ;;
        FlashRecoveryLive) echo 151 ;;
        FlashSequenceLive | read-back-unjudged) echo 61 ;;
        check-fail-resumes) echo 44 ;;
        FlashSequenceSplitBoot) echo 40 ;;
        journal-fail-unexcused) echo 37 ;;
        reset-before-check) echo 35 ;;
        check-ends-unread) echo 29 ;;
        FlashRecoveryForeignLabel) echo 28 ;;
        FlashRecoveryForeignLive) echo 26 ;;
        FlashRecoveryLiveClean) echo 19 ;;
        burst-after-unlock) echo 15 ;;
        keyoff-answer-keeps-count) echo 13 ;;
        FlashRecoveryRogueJournal) echo 11 ;;
        journal-wait-forever | keyoff-two-polls) echo 11 ;;
        recovery-skips-helper | wake-never-gives-up) echo 11 ;;
        FlashSequenceWideUnit | end-skips-close) echo 9 ;;
        recovery-needs-the-app) echo 9 ;;
        *) echo 3 ;;
    esac
}

own=" "
deal() {
    local load=() i best c name
    for ((i = 0; i < shards; i++)); do load[i]=0; done
    while read -r c name; do
        best=0
        for ((i = 1; i < shards; i++)); do
            if [ "${load[i]}" -lt "${load[best]}" ]; then best=$i; fi
        done
        load[best]=$((load[best] + c))
        if [ "$best" -eq $((shard - 1)) ]; then own="$own$name "; fi
    done < <(for n in "$@"; do echo "$(cost "$n") $n"; done | LC_ALL=C sort -k1,1nr -k2,2)
    return 0
}

mine() {
    case $own in *" $1 "*) return 0 ;; esac
    return 1
}

sha_of() {
    if command -v sha256sum > /dev/null; then
        sha256sum "$1" | cut -d' ' -f1
    else
        shasum -a 256 "$1" | cut -d' ' -f1
    fi
}

if [ ! -f "$jar" ] || [ "$(sha_of "$jar")" != "$sum" ]; then
    mkdir -p "$cache"
    curl -sSfL -o "$jar.part" \
        "https://github.com/tlaplus/tlaplus/releases/download/v$version/tla2tools.jar"
    got=$(sha_of "$jar.part")
    if [ "$got" != "$sum" ]; then
        rm -f "$jar.part"
        echo "tla_check: tla2tools.jar $version has SHA-256 $got, not $sum" >&2
        exit 1
    fi
    mv "$jar.part" "$jar"
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

tlc() {
    local dir=$1 cfg=$2 out=$3 module=$4
    (cd "$dir" && java -XX:+UseParallelGC -cp "$jar" tlc2.TLC -workers auto \
        -deadlock -cleanup -metadir "$work/states" -config "$cfg" \
        "$module" > "$out" 2>&1) || true
}

module_of() {
    for tla in "$spec"/*.tla; do
        case $1 in "$(basename "$tla" .tla)"*) basename "$tla" .tla; return ;; esac
    done
}

copy_spec() {
    mkdir -p "$1"
    for tla in "$spec"/*.tla; do
        tr -d '\r' < "$tla" > "$1/$(basename "$tla")"
    done
}

names=()
for path in "$spec"/*.cfg; do names+=("$(basename "$path" .cfg)"); done
if [ "$mutants" = 1 ]; then
    for patch in "$spec"/mutants/*.patch; do names+=("$(basename "$patch" .patch)"); done
fi
deal "${names[@]}"

failed=0
copy_spec "$work/spec"
for path in "$spec"/*.cfg; do
    cfg=$(basename "$path" .cfg)
    mine "$cfg" || continue
    tr -d '\r' < "$path" > "$work/spec/$cfg.cfg"
    start=$SECONDS
    tlc "$work/spec" "$cfg.cfg" "$work/$cfg.out" "$(module_of "$cfg")"
    if grep -q "^Model checking completed. No error has been found." \
        "$work/$cfg.out"; then
        states=$(grep -o '[0-9]* distinct states found, 0 states left' \
            "$work/$cfg.out" | cut -d' ' -f1)
        echo "ok    $cfg ($states states, $((SECONDS - start)) s)"
    else
        echo "FAIL  $cfg" >&2
        cat "$work/$cfg.out" >&2
        failed=1
    fi
done

if [ "$mutants" = 1 ]; then
    for patch in "$spec"/mutants/*.patch; do
        name=$(basename "$patch" .patch)
        mine "$name" || continue
        read -r _ property cfg < <(head -n 1 "$patch" | tr -d '\r')
        dir=$work/mutant-$name
        copy_spec "$dir"
        tail -n +2 "$patch" | tr -d '\r' | patch -s -d "$dir" -p1
        temporal=0
        tr -d '\r' < "$spec/$cfg.cfg" | sed -n '/^PROPERTIES$/,$p' |
            grep -qw "$property" && temporal=1
        {
            tr -d '\r' < "$spec/$cfg.cfg" |
                sed '/^INVARIANTS$/,$d; /^PROPERTIES$/,$d'
            if [ "$temporal" = 1 ]; then
                printf 'PROPERTIES\n    %s\n' "$property"
            else
                printf 'INVARIANTS\n    %s\n' "$property"
            fi
        } > "$dir/mutant.cfg"
        caught="Invariant $property is violated"
        [ "$temporal" = 0 ] || caught="Temporal properties were violated"
        start=$SECONDS
        tlc "$dir" mutant.cfg "$dir/out" "$(module_of "$cfg")"
        if grep -q "$caught" "$dir/out"; then
            echo "ok    mutant $name breaks $property ($((SECONDS - start)) s)"
        else
            echo "FAIL  mutant $name: TLC did not report $property" >&2
            tail -n 20 "$dir/out" >&2
            failed=1
        fi
    done
fi

exit "$failed"
