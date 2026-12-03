#!/usr/bin/env bash
set -uo pipefail

GH=${TRAIN_GH:-gh}
REMOTE=${TRAIN_REMOTE:-origin}
MOST=4
TRAILERS='%(trailers:key=Train-PR,valueonly,separator=%x2C) %(trailers:key=Train-Head,valueonly,separator=%x2C)'

usage() {
    cat <<'EOF'
train.sh: approved PRs share one CI run, then land one by one.

  train.sh build <pr>...     train/<yyyymmdd>-<n> from main's tip, each PR
                             squashed onto it in the order given (safety PRs
                             first, a stack in its order); a PR that conflicts
                             is dropped and named, and so is one stacked on a
                             dropped PR. Pushes the train and dispatches ci.yml.
  train.sh land <train>      the train's run green on its tip and main still
                             its base: for each PR in order, with main where
                             the last merge left it and the PR's head the one
                             built, posts ci-result on that head and
                             squash-merges it.
  train.sh status [<train>]  each train's base, PRs, heads and run.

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
    local n
    for n in "$@"; do
        if pr_field "$n" labels '.labels[].name' | grep -qxE 'safety|abi'; then
            echo "-f all=true -f deep=true"
            return
        fi
    done
}

next_name() {
    local day count
    day=$(date +%Y%m%d)
    count=$(git ls-remote --heads "$REMOTE" "train/$day-*" | wc -l)
    echo "train/$day-$((count + 1))"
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
    git fetch -q "$REMOTE" main || fail "build: can't fetch main"
    local kept=() dropped=" " base head name start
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
            kept+=("$n")
        else
            dropped="$dropped$head "
        fi
    done
    [ ${#kept[@]} -gt 0 ] || refuse "build: every PR was dropped; nothing pushed"
    name=$(next_name)
    git -C "$WT" push -q "$REMOTE" "HEAD:refs/heads/$name" || fail "build: can't push $name"
    # shellcheck disable=SC2046
    "$GH" workflow run ci.yml --ref "$name" $(scope_flags "${kept[@]}") ||
        fail "build: $name pushed, but ci.yml was not dispatched"
    echo "built $name on main ${start:0:8}: #${kept[*]}"
}

train_rows() { git log --reverse --format="$TRAILERS" "$1..$2"; }

green_run() {
    local name=$1 tip=$2 sha status conclusion url
    while read -r sha status conclusion url; do
        [ "$sha" = "$tip" ] || continue
        [ "$status" = completed ] || refuse "land: the run on $name is $status: $url"
        [ "$conclusion" = success ] || refuse "land: the run on $name ended $conclusion: $url"
        echo "$url"
        return
    done < <("$GH" run list --workflow ci.yml --branch "$name" --limit 20 \
        --json headSha,status,conclusion,url \
        --jq '.[] | "\(.headSha) \(.status) \(.conclusion) \(.url)"')
    refuse "land: no ci.yml run on $name's tip ${tip:0:8}"
}

land_one() {
    local name=$1 n=$2 head=$3 url=$4 now base
    [ "$(pr_field "$n" state .state)" = OPEN ] || refuse "land: #$n is no longer open"
    now=$(pr_field "$n" headRefOid .headRefOid)
    [ "$now" = "$head" ] || refuse "land: #$n's head changed since $name was built (${head:0:8}, now ${now:0:8})"
    [ "$(pr_field "$n" reviewDecision .reviewDecision)" = APPROVED ] || refuse "land: #$n is no longer approved"
    base=$(pr_field "$n" baseRefName .baseRefName)
    if [ "$base" != main ]; then
        "$GH" pr edit "$n" --base main >/dev/null || fail "land: can't point #$n at main"
    fi
    "$GH" api -X POST "repos/{owner}/{repo}/statuses/$head" -f state=success \
        -f context=ci-result -f target_url="$url" -f description="$name" >/dev/null ||
        fail "land: can't post ci-result on #$n's head"
    "$GH" pr merge "$n" --squash --match-head-commit "$head" >/dev/null ||
        fail "land: #$n's merge failed (its ci-result is posted)"
}

land() {
    [ $# -eq 1 ] || refuse "land: one train"
    local name main tip url rows n head expect merged=""
    name=$(train_name "$1")
    git fetch -q "$REMOTE" main "+refs/heads/$name:refs/remotes/$REMOTE/$name" ||
        refuse "land: no branch $name on $REMOTE"
    main=$(git rev-parse "$REMOTE/main")
    tip=$(git rev-parse "$REMOTE/$name")
    [ "$(git merge-base "$main" "$tip")" = "$main" ] ||
        refuse "land: main moved since $name was built; rebuild it"
    rows=$(train_rows "$main" "$tip")
    [ -n "$rows" ] || refuse "land: $name holds no PR"
    ! grep -qvE '^[0-9]+ [0-9a-f]{40}$' <<<"$rows" || refuse "land: $name holds a commit train.sh did not make"
    url=$(green_run "$name" "$tip") || exit $?
    expect=$main
    while read -r n head <&3; do
        [ "$(remote_main)" = "$expect" ] ||
            refuse "land: main moved during the train (landed:${merged:- none}); rebuild the rest"
        land_one "$name" "$n" "$head" "$url"
        merged="$merged #$n"
        expect=$(pr_field "$n" mergeCommit .mergeCommit.oid)
        [ -n "$expect" ] || fail "land: #$n merged, but its commit can't be read"
    done 3<<<"$rows"
    echo "landed $name:$merged"
}

status_one() {
    local name=$1 main tip run n head now
    tip=$(git rev-parse -q --verify "$REMOTE/$name") || refuse "status: no branch $name"
    main=$(git rev-parse "$REMOTE/main")
    if [ "$(git merge-base "$main" "$tip")" = "$main" ]; then
        echo "$name on main ${main:0:8}"
    else
        echo "$name: main moved since it was built"
    fi
    run=$("$GH" run list --workflow ci.yml --branch "$name" --limit 20 \
        --json headSha,status,conclusion,url \
        --jq '.[] | "\(.headSha) \(.status) \(.conclusion) \(.url)"' | grep "^$tip " | head -1)
    echo "  run: ${run#* }"
    while read -r n head <&3; do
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
