#!/usr/bin/env bash
set -uo pipefail

GH=${TRAIN_GH:-gh}
REMOTE=${TRAIN_REMOTE:-origin}
MOST=4
EVERY_JOB='scope test-size core-and-tests core-sanitizers fuzz clang-tidy win-build win-load
    win-cross macos-build linux-build linux-appimage linux-packages android-build ios-build
    macos-app macos-smoke ci-result'
PUSH_SKIPS=' test-size '
RUNS='.[] | "\(.headSha) \(.status)/\(.conclusion) \(.event) \(.databaseId) \(.url)"'
TRAILERS='%H %(trailers:key=Train-PR,valueonly,separator=%x2C) %(trailers:key=Train-Head,valueonly,separator=%x2C)'

usage() {
    cat <<'EOF'
train.sh: approved PRs share one CI run, then land one by one.

  train.sh build <pr>...     train/<yyyymmdd>-<n> from main's tip, each PR
                             squashed onto it in the order given (safety PRs
                             first, a stack in its order); a PR that conflicts
                             is dropped and named, and so is one stacked on a
                             dropped PR. Pushes the train and dispatches ci.yml.
  train.sh land <train>      a train this clone built and pushed, its
                             dispatched run green on that tip (every job when
                             a PR is labeled safety or abi) and main still its
                             base: for each PR in order, with main where the
                             last merge left it and the PR's head the one
                             built, posts ci-result on that head and
                             squash-merges it. A stop after a post sets that
                             head's ci-result back to failure. A merge that
                             landed on another main or another tree stops
                             the train (exit 2) and prints its revert.
  train.sh status [<train>]  each train's base, PRs, heads and run.

Each command first sets back to failure any ci-result pass train.sh left on
an open PR's head.

Exit 0 ok, 1 refused, 2 failed.
EOF
}

refuse() {
    echo "refused: $*" >&2
    exit 1
}
fail() {
    echo "failed: $*" >&2
    exit 2
}

pr_field() { "$GH" pr view "$1" --json "$2" --jq "$3"; }

remote_main() { git ls-remote "$REMOTE" refs/heads/main | cut -f1; }

train_name() {
    case "$1" in
        train/*) echo "$1" ;;
        *) echo "train/$1" ;;
    esac
}

check_numbers() {
    [ $# -ge 1 ] || refuse "build: one to $MOST PR numbers"
    [ $# -le $MOST ] || refuse "build: at most $MOST PRs in a train"
    local seen=" " n
    for n in "$@"; do
        [[ "$n" =~ ^[1-9][0-9]*$ ]] || refuse "build: '$n' is not a PR number"
        [[ "$seen" != *" $n "* ]] || refuse "build: #$n is named twice"
        seen="$seen$n "
    done
}

check_ready() {
    local n=$1 state draft review
    state=$(pr_field "$n" state .state) || fail "build: gh can't read #$n"
    [ "$state" = OPEN ] || refuse "build: #$n is ${state:-unknown}, not open"
    draft=$(pr_field "$n" isDraft .isDraft)
    [ "$draft" = false ] || refuse "build: #$n is a draft"
    review=$(pr_field "$n" reviewDecision .reviewDecision)
    [ "$review" = APPROVED ] || refuse "build: #$n is not approved (${review:-no review})"
}

check_bases() {
    local branches=" " n base
    for n in "$@"; do
        base=$(pr_field "$n" baseRefName .baseRefName)
        [ "$base" = main ] || [[ "$branches" == *" $base "* ]] ||
            refuse "build: #$n is stacked on $base, which no earlier PR in the train is"
        branches="$branches$(pr_field "$n" headRefName .headRefName) "
    done
}

scope_flags() {
    local n labels
    for n in "$@"; do
        labels=$(pr_field "$n" labels '.labels[].name') || fail "can't read #$n's labels"
        if grep -qxE 'safety|abi' <<<"$labels"; then
            echo "-f all=true -f deep=true"
            return
        fi
    done
}

record_of() { echo "$(git rev-parse --git-common-dir)/$1"; }

push_new() {
    local wt=$1 day last i name
    day=$(date +%Y%m%d)
    last=$(git ls-remote --heads "$REMOTE" "train/$day-*" |
        sed -n "s|.*refs/heads/train/$day-\([0-9]*\)$|\1|p" | sort -n | tail -1)
    for i in 1 2 3 4 5; do
        name="train/$day-$((${last:-0} + i))"
        if git -C "$wt" push -q --force-with-lease="refs/heads/$name:" "$REMOTE" \
            "HEAD:refs/heads/$name" 2>/dev/null; then
            mkdir -p "$(dirname "$(record_of "$name")")"
            git -C "$wt" rev-parse HEAD >"$(record_of "$name")"
            echo "$name"
            return
        fi
    done
    fail "build: can't push a train named after train/$day-${last:-0}"
}

squash_one() {
    local wt=$1 n=$2 want=$3 got title
    git -C "$wt" fetch -q "$REMOTE" "refs/pull/$n/head" || fail "build: can't fetch #$n's head"
    got=$(git -C "$wt" rev-parse FETCH_HEAD)
    [ "$got" = "$want" ] || refuse "build: #$n's head moved while the train was built"
    if ! git -C "$wt" merge -q --squash "$got" >/dev/null 2>&1; then
        git -C "$wt" reset -q --hard HEAD
        git -C "$wt" clean -qfd
        echo "dropped #$n: it conflicts with main or an earlier PR in the train"
        return 1
    fi
    if git -C "$wt" diff --cached --quiet; then
        echo "dropped #$n: nothing of it is left to squash"
        return 1
    fi
    title=$(pr_field "$n" title .title)
    git -C "$wt" commit -q -m "$title (#$n)" -m "Train-PR: $n
Train-Head: $got" || fail "build: can't commit #$n"
}

build() {
    check_numbers "$@"
    local n
    for n in "$@"; do check_ready "$n"; done
    check_bases "$@"
    sweep
    git fetch -q "$REMOTE" main || fail "build: can't fetch main"
    local kept="" dropped=" " base head name start flags
    start=$(git rev-parse "$REMOTE/main")
    WT=$(mktemp -d)
    git worktree add -q --detach "$WT" "$start" || fail "build: can't make a worktree"
    trap 'git worktree remove --force "$WT" >/dev/null 2>&1' EXIT
    for n in "$@"; do
        base=$(pr_field "$n" baseRefName .baseRefName)
        head=$(pr_field "$n" headRefName .headRefName)
        if [ "$base" != main ] && [[ "$dropped" == *" $base "* ]]; then
            echo "dropped #$n: it is stacked on a dropped PR's $base"
            dropped="$dropped$head "
            continue
        fi
        if squash_one "$WT" "$n" "$(pr_field "$n" headRefOid .headRefOid)"; then
            kept="$kept $n"
        else
            dropped="$dropped$head "
        fi
    done
    [ -n "$kept" ] || refuse "build: every PR was dropped; nothing pushed"
    # shellcheck disable=SC2086
    flags=$(scope_flags $kept) || exit $?
    name=$(push_new "$WT") || exit $?
    # shellcheck disable=SC2086
    "$GH" workflow run ci.yml --ref "$name" $flags ||
        fail "build: $name pushed, but ci.yml was not dispatched"
    echo "built $name on main ${start:0:8}:${kept// / #}"
}

train_rows() { git log --reverse --format="$TRAILERS" "$1..$2"; }

runs_of() {
    "$GH" run list --workflow ci.yml --branch "$1" --limit 20 \
        --json headSha,status,conclusion,event,databaseId,url --jq "$RUNS"
}

jobs_of() { "$GH" run view "$1" --json jobs --jq '.jobs[] | "\(.conclusion) \(.name)"'; }

legs_of() {
    awk -v j="$1" -v what="${3:-conclusion}" '{ c = $1; sub(/^[^ ]* /, "") }
        $0 == j || index($0, j " (") == 1 || index($0, j " / ") == 1 { print (what == "name" ? $0 : c) }' <<<"$2"
}

legs_pass() {
    local legs
    legs=$(legs_of "$1" "$2")
    [ -n "$legs" ] && ! grep -qvx success <<<"$legs" && [ "$(grep -c . <<<"$legs")" -ge "${3:-1}" ]
}

full_run_jobs() {
    local ids id ref job
    ids=$("$GH" run list --workflow ci.yml --branch main --event push --status success --limit 10 \
        --json databaseId --jq '.[].databaseId') || fail "land: can't list main's green runs"
    for id in $ids; do
        ref=$(jobs_of "$id") || fail "land: can't read the jobs of main's run $id"
        for job in $EVERY_JOB; do
            # shellcheck disable=SC2016
            if legs_of "$job" "$ref" name | grep -qF '${{'; then continue 2; fi
        done
        echo "$ref"
        return
    done
    fail "land: none of main's last green runs expanded every job's matrix"
}

every_job_passed() {
    local id=$1 url=$2 jobs ref job want
    jobs=$(jobs_of "$id") || fail "land: can't read the jobs of $url"
    ref=$(full_run_jobs) || exit $?
    for job in $EVERY_JOB; do
        want=$(legs_of "$job" "$ref" | grep -cx success)
        [ "$want" -gt 0 ] || [[ "$PUSH_SKIPS" == *" $job "* ]] ||
            refuse "land: main's reference run passed no leg of $job, so its leg count is unknown"
        legs_pass "$job" "$jobs" "$want" ||
            refuse "land: a safety or abi PR rides, but $job did not pass in every leg ($want on main) of $url"
    done
}

green_run() {
    local name=$1 tip=$2 every=$3 sha state event id url
    while read -r sha state event id url; do
        [ "$sha" = "$tip" ] && [ "$event" = workflow_dispatch ] || continue
        [ "$state" = completed/success ] || refuse "land: the run on $name is $state: $url"
        [ -z "$every" ] || every_job_passed "$id" "$url"
        echo "$url"
        return
    done < <(runs_of "$name")
    refuse "land: no dispatched ci.yml run on $name's tip ${tip:0:8}"
}

post() {
    local sha=$1 state=$2 url=$3 description=$4
    set -- -f state="$state" -f context=ci-result
    [ -z "$url" ] || set -- "$@" -f target_url="$url"
    "$GH" api -X POST "repos/{owner}/{repo}/statuses/$sha" "$@" -f description="$description" >/dev/null
}

retract() {
    [ -n "$POSTED" ] || return 0
    local i
    for i in 1 2 3; do
        post "$POSTED" failure "$URL" "$NAME stopped before this head merged" && return 0
        sleep $((${TRAIN_RETRY_S:-3} * i))
    done
    echo "failed: ci-result on $POSTED still says success; set it to failure by hand" >&2
    exit 2
}

sweep() {
    local me prs n head latest state creator description
    me=$("$GH" api user --jq .login) || fail "sweep: can't read this token's user"
    prs=$("$GH" pr list --state open --limit 200 --json number,headRefOid \
        --jq '.[] | "\(.number) \(.headRefOid)"') || fail "sweep: can't list the open PRs"
    while read -r n head <&3; do
        [ -n "$n" ] || continue
        latest=$("$GH" api "repos/{owner}/{repo}/commits/$head/statuses" --paginate --jq \
            'first(.[] | select(.context == "ci-result")) | "\(.state) \(.creator.login) \(.description)"') ||
            fail "sweep: can't read #$n's statuses"
        read -r state creator description <<<"${latest%%$'\n'*}"
        [ "$state" = success ] && [ "$creator" = "$me" ] && [[ "$description" == train/* ]] || continue
        post "$head" failure "" "$description did not merge this head" </dev/null ||
            fail "sweep: #$n's head still passes from $description; set it by hand"
        echo "swept #$n: ci-result from $description set to failure"
    done 3<<<"$prs"
}

undo() {
    echo "land: #$1 $3; the train stops. To take #$1 back out of main:" >&2
    echo "  git fetch $REMOTE main && git switch -c revert-$1 $REMOTE/main && git revert --no-edit $2" >&2
    echo "  git push -u $REMOTE revert-$1 && $GH pr create --base main --head revert-$1 --fill" >&2
    fail "land: #$1 $3"
}

merge_commit() {
    local i sha
    for i in 1 2 3 4 5 6 7 8 9 10; do
        sha=$(pr_field "$1" mergeCommit .mergeCommit.oid)
        if [ -n "$sha" ] && [ "$sha" != null ]; then
            echo "$sha"
            return
        fi
        sleep "${TRAIN_RETRY_S:-3}"
    done
    fail "land: #$1 merged, but its commit can't be read"
}

merged_late() {
    local i state=""
    for i in 1 2 3 4 5 6 7 8 9 10; do
        state=$(pr_field "$1" state .state) && [ -n "$state" ] && [ "$state" != OPEN ] && break
        sleep "${TRAIN_RETRY_S:-3}"
    done
    echo "$state"
}

land_one() {
    local n=$1 head=$2 expect=$3 now base
    [ "$(pr_field "$n" state .state)" = OPEN ] || refuse "land: #$n is no longer open"
    now=$(pr_field "$n" headRefOid .headRefOid)
    [ "$now" = "$head" ] || refuse "land: #$n's head changed since $NAME was built (${head:0:8}, now ${now:0:8})"
    [ "$(pr_field "$n" reviewDecision .reviewDecision)" = APPROVED ] || refuse "land: #$n is no longer approved"
    base=$(pr_field "$n" baseRefName .baseRefName) && [ -n "$base" ] || fail "land: can't read #$n's base"
    if [ "$base" != main ]; then
        [[ "$LANDED" == *" $base "* ]] || refuse "land: #$n is based on $base, which this train did not land"
        "$GH" pr edit "$n" --base main >/dev/null || fail "land: can't point #$n at main"
    fi
    POSTED=$head
    post "$head" success "$URL" "$NAME" || fail "land: can't post ci-result on #$n's head"
    now=$(remote_main) && [ -n "$now" ] || fail "land: can't read main before #$n's merge"
    [ "$now" = "$expect" ] || refuse "land: main moved before #$n's merge"
    if ! "$GH" pr merge "$n" --squash --match-head-commit "$head" >/dev/null; then
        now=$(merged_late "$n")
        [ "$now" = MERGED ] || fail "land: #$n's merge failed (state ${now:-unreadable})"
        echo "land: #$n's merge errored, but it merged; checking what landed" >&2
    fi
    POSTED=""
    now=$(pr_field "$n" headRefName .headRefName) && [ -n "$now" ] ||
        fail "land: #$n merged, but its branch name can't be read (landed:$MERGED #$n)"
    LANDED="$LANDED$now "
}

land() {
    [ $# -eq 1 ] || refuse "land: one train"
    local main tip rows commit n head landed expect every="" merged=""
    NAME=$(train_name "$1")
    sweep
    git fetch -q "$REMOTE" main "+refs/heads/$NAME:refs/remotes/$REMOTE/$NAME" ||
        refuse "land: no branch $NAME on $REMOTE"
    main=$(git rev-parse "$REMOTE/main")
    tip=$(git rev-parse "$REMOTE/$NAME")
    [ -f "$(record_of "$NAME")" ] || refuse "land: $NAME was not built from this clone"
    [ "$(cat "$(record_of "$NAME")")" = "$tip" ] || refuse "land: $NAME's tip is not the one train.sh pushed"
    [ "$(git merge-base "$main" "$tip")" = "$main" ] ||
        refuse "land: main moved since $NAME was built; rebuild it"
    rows=$(train_rows "$main" "$tip")
    [ -n "$rows" ] || refuse "land: $NAME holds no PR"
    ! grep -qvE '^[0-9a-f]{40} [0-9]+ [0-9a-f]{40}$' <<<"$rows" ||
        refuse "land: $NAME holds a commit train.sh did not make"
    # shellcheck disable=SC2046
    every=$(scope_flags $(cut -d' ' -f2 <<<"$rows")) || exit $?
    URL=$(green_run "$NAME" "$tip" "$every") || exit $?
    POSTED="" LANDED=" "
    trap retract EXIT
    expect=$main
    while read -r commit n head <&3; do
        [ "$(remote_main)" = "$expect" ] ||
            refuse "land: main moved during the train (landed:${merged:- none}); rebuild the rest"
        MERGED=$merged
        land_one "$n" "$head" "$expect"
        merged="$merged #$n"
        landed=$(merge_commit "$n") || exit $?
        git fetch -q "$REMOTE" main || fail "land: can't fetch main after #$n"
        [ "$(git rev-parse "$landed^")" = "$expect" ] ||
            undo "$n" "$landed" "landed on a main that moved under its merge (landed:$merged)"
        [ "$(git rev-parse "$landed^{tree}")" = "$(git rev-parse "$commit^{tree}")" ] ||
            undo "$n" "$landed" "landed a tree other than the train's (landed:$merged)"
        expect=$landed
    done 3<<<"$rows"
    echo "landed $NAME:$merged"
}

status_one() {
    local name=$1 main tip run commit n head now
    tip=$(git rev-parse -q --verify "$REMOTE/$name") || refuse "status: no branch $name"
    main=$(git rev-parse "$REMOTE/main")
    if [ "$(git merge-base "$main" "$tip")" = "$main" ]; then
        echo "$name on main ${main:0:8}"
    else
        echo "$name: main moved since it was built"
    fi
    run=$(runs_of "$name" | grep "^$tip " | head -1)
    echo "  run: ${run#* }"
    while read -r commit n head <&3; do
        now=$(pr_field "$n" headRefOid .headRefOid)
        if [ "$now" = "$head" ]; then
            echo "  #$n ${head:0:8} $(pr_field "$n" state .state)"
        else
            echo "  #$n ${head:0:8}, head now ${now:0:8}"
        fi
    done 3< <(train_rows "$(git merge-base "$main" "$tip")" "$tip")
}

status() {
    git fetch -q --prune "$REMOTE" main "+refs/heads/train/*:refs/remotes/$REMOTE/train/*" ||
        fail "status: can't fetch"
    sweep
    local name
    if [ $# -ge 1 ]; then
        status_one "$(train_name "$1")"
        return
    fi
    for name in $(git for-each-ref --format='%(refname:lstrip=3)' "refs/remotes/$REMOTE/train/"); do
        status_one "$name"
    done
}

case "${1:-}" in
    build | land | status)
        cmd=$1
        shift
        "$cmd" "$@"
        ;;
    -h | --help | help) usage ;;
    *)
        usage >&2
        exit 1
        ;;
esac
