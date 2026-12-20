#!/usr/bin/env python3
import os
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPT = os.path.join(ROOT, "scripts", "train.sh")
DAY = time.strftime("%Y%m%d")

FAKE_GH = r"""#!/usr/bin/env bash
f=$FAKE
o="$f/../origin.git"
echo "$*" >> "$f/log"
once() {
    [ -f "$f/$1" ] || return 1
    rm "$f/$1"
}
bump() {
    local c
    c=$(git --git-dir="$o" commit-tree "refs/heads/main^{tree}" -p refs/heads/main -m "someone else's") &&
        git --git-dir="$o" update-ref refs/heads/main "$c"
}
out() {
    local l
    while IFS= read -r l || [ -n "$l" ]; do printf '%s\n' "$l"; done < "$1"
}
case "$1 $2" in
"pr view")
    field() {
        case "$1" in
        mergeCommit) [ ! -f "$f/slow_commit" ] || { rm "$f/slow_commit"; return; } ;;
        state)
            if [ -s "$f/pr/$3/states" ]; then
                head -1 "$f/pr/$3/states"
                tail -n +2 "$f/pr/$3/states" > "$f/pr/$3/states.next"
                mv "$f/pr/$3/states.next" "$f/pr/$3/states"
                return
            fi ;;
        labels) [ ! -f "$f/labels_fail" ] || return 1 ;;
        headRefName) [ ! -f "$f/headname_fails" ] || return 0 ;;
        baseRefName) [ ! -f "$f/base_fails" ] || return 0 ;;
        esac
        out "$f/pr/$3/$1" 2>/dev/null
    }
    if [[ "$5" != *,* ]]; then
        field "$5" "" "$3"
        exit
    fi
    row=""
    IFS=, read -r -a names <<<"$5"
    for name in "${names[@]}"; do
        row="$row|$(field "$name" "" "$3")" || exit 1
    done
    echo "${row#|}" ;;
"pr edit") echo "$5" > "$f/pr/$3/baseRefName" ;;
"pr merge")
    [ ! -f "$f/merge_fails" ] || exit 1
    read -r h < "$f/pr/$3/headRefOid"
    [ "$6" = "$h" ] || exit 1
    ! once push_before_merge || bump
    tree=$(git --git-dir="$o" merge-tree --write-tree refs/heads/main "refs/pull/$3/head") || exit 1
    ! once merge_extra || tree=$(git --git-dir="$o" rev-parse "refs/heads/main^{tree}")
    read -r title < "$f/pr/$3/title"
    c=$(git --git-dir="$o" commit-tree "$tree" -p refs/heads/main -m "$title (#$3)") || exit 1
    git --git-dir="$o" update-ref refs/heads/main "$c" || exit 1
    echo "$c" > "$f/pr/$3/mergeCommit"
    echo MERGED > "$f/pr/$3/state"
    if once merge_lands_late; then
        printf '\nOPEN\n' > "$f/pr/$3/states"
        exit 1
    fi
    ! once push_after_merge || bump ;;
"run list") if [[ "$*" == *"--branch main "* ]]; then echo 98; echo 99; else out "$f/runs" 2>/dev/null; fi ;;
"run view")
    case "$3" in
    98) out "$f/main_jobs_docs" ;;
    99) out "$f/main_jobs" ;;
    *) out "$f/jobs" ;;
    esac 2>/dev/null ;;
"pr list")
    [ ! -f "$f/list_fails" ] || exit 1
    for d in "$f"/pr/*; do
        read -r state < "$d/state"
        read -r h < "$d/headRefOid"
        [ "$state" != OPEN ] || echo "${d##*/} $h"
    done ;;
"api user") echo trainer ;;
"api repos/"*)
    [[ "$*" == *--paginate* ]] || exit 1
    sha=${2#*commits/}
    sha=${sha%/statuses}
    line=""
    while IFS= read -r l; do
        [[ "$l" != "api -X POST repos/{owner}/{repo}/statuses/$sha "* ]] || line=$l
    done < "$f/log"
    by=trainer
    [ ! -f "$f/creator_$sha" ] || read -r by < "$f/creator_$sha"
    state=${line#* -f state=}
    [ -z "$line" ] || echo "${state%% *} $by ${line##* -f description=}" ;;
"api -X")
    [ ! -f "$f/post_errors" ] || [[ "$*" != *state=success* ]] || exit 1
    [ ! -f "$f/failure_post_errors" ] || [[ "$*" != *state=failure* ]] || exit 1
    if [ -f "$f/failure_post_errors_once" ] && [[ "$*" == *state=failure* ]]; then
        rm "$f/failure_post_errors_once"
        exit 1
    fi
    [[ "$*" != *state=success* ]] || ! once post_empties_main || git --git-dir="$o" update-ref -d refs/heads/main
    [[ "$*" != *state=success* ]] || ! once post_moves_main || bump ;;
"workflow run") ;;
*) exit 9 ;;
esac
"""


def find_bash():
    if os.name == "nt":
        git = shutil.which("git")
        d = os.path.dirname(git) if git else ""
        while d and d != os.path.dirname(d):
            cand = os.path.join(d, "bin", "bash.exe")
            if os.path.isfile(cand):
                return cand
            d = os.path.dirname(d)
        return None
    return shutil.which("bash")


class World:
    def __init__(self, d, bash, like=None):
        self.d, self.bash = d, bash
        self.fake = os.path.join(d, "fake")
        self.origin = os.path.join(d, "origin.git")
        self.repo = os.path.join(d, "repo")
        gh = os.path.join(self.fake, "gh")
        self.env = dict(os.environ, FAKE=self.fake.replace("\\", "/"), TRAIN_GH=gh.replace("\\", "/"),
                        TRAIN_RETRY_S="0", TRAIN_TRIES="3", GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@invalid",
                        GIT_COMMITTER_NAME="t", GIT_COMMITTER_EMAIL="t@invalid")
        if like:
            shutil.copytree(like.d, d, dirs_exist_ok=True)
            self.git(self.repo, "remote", "set-url", "origin", self.origin)
            return
        os.makedirs(os.path.join(self.fake, "pr"))
        with open(gh, "w", newline="\n") as fh:
            fh.write(FAKE_GH)
        os.chmod(gh, 0o755)
        self.git(d, "init", "-q", "--bare", "-b", "main", self.origin)
        self.git(d, "clone", "-q", self.origin, self.repo)
        self.write("a.txt", "a\n")
        self.write("b.txt", "b\n")
        self.git(self.repo, "add", ".")
        self.git(self.repo, "commit", "-q", "-m", "start")
        self.git(self.repo, "push", "-q", "origin", "HEAD:main")
    def git(self, cwd, *args):
        return subprocess.run(["git", *args], cwd=cwd, env=getattr(self, "env", None), check=True,
                              capture_output=True, text=True).stdout.strip()

    def write(self, name, text):
        with open(os.path.join(self.repo, name), "w", newline="\n") as fh:
            fh.write(text)

    def pr(self, n, files, base="main", review="APPROVED", draft="false", state="OPEN", labels=""):
        self.git(self.repo, "checkout", "-q", "--detach", "origin/" + base if base == "main" else "pr-%d" % base)
        for name, text in files.items():
            self.write(name, text)
        self.git(self.repo, "add", "-A")
        self.git(self.repo, "commit", "-qm", "pr %d" % n)
        self.git(self.repo, "branch", "-qf", "pr-%d" % n)
        self.git(self.repo, "push", "-qf", "origin", "HEAD:refs/heads/pr-%d" % n, "HEAD:refs/pull/%d/head" % n)
        self.fields(n, base, review, draft, state, labels, self.git(self.repo, "rev-parse", "HEAD"))

    def fields(self, n, base="main", review="APPROVED", draft="false", state="OPEN", labels="", oid="0" * 40):
        fields = dict(state=state, isDraft=draft, reviewDecision=review, title="fix(x): change %d" % n,
                      baseRefName=base if base == "main" else "pr-%d" % base,
                      headRefName="pr-%d" % n, headRefOid=oid, labels=labels)
        os.makedirs(os.path.join(self.fake, "pr", str(n)), exist_ok=True)
        for k, v in fields.items():
            with open(os.path.join(self.fake, "pr", str(n), k), "w", newline="\n") as fh:
                fh.write(v + "\n" if v else "")

    def set(self, n, field, value):
        with open(os.path.join(self.fake, "pr", str(n), field), "w", newline="\n") as fh:
            fh.write(value + "\n")

    def train(self, *args):
        p = subprocess.run([self.bash, SCRIPT, *args], cwd=self.repo, env=self.env,
                           capture_output=True, text=True)
        return p.returncode, p.stdout + p.stderr

    def log(self):
        path = os.path.join(self.fake, "log")
        return open(path).read().splitlines() if os.path.exists(path) else []

    def remote(self, ref):
        out = self.git(self.d, "ls-remote", self.origin, ref)
        return out.split()[0] if out else ""

    def run_is(self, state, name="train/%s-1" % DAY):
        with open(os.path.join(self.fake, "runs"), "w", newline="\n") as fh:
            fh.write("%s %s workflow_dispatch 7 https://ci/run/7\n" % (self.remote("refs/heads/" + name), state))

    def flag(self, name, text=""):
        with open(os.path.join(self.fake, name), "w", newline="\n") as fh:
            fh.write(text)

    def main_moves(self):
        self.git(self.repo, "checkout", "-q", "--detach", "origin/main")
        self.git(self.repo, "commit", "-q", "--allow-empty", "-m", "elsewhere")
        self.git(self.repo, "push", "-q", "origin", "HEAD:main")


FAILS = []


def expect(cond, what, out=""):
    if not cond:
        FAILS.append(what + ("\n    " + out.replace("\n", "\n    ") if out else ""))


def posted(w, state="success"):
    return [x.split("statuses/")[1].split()[0] for x in w.log()
            if x.startswith("api -X POST") and "state=" + state in x]


def head_of(w, n):
    return open(os.path.join(w.fake, "pr", str(n), "headRefOid")).read().strip()


def merges(w):
    return [x.split()[2] for x in w.log() if x.startswith("pr merge")]


def build_refusals(w):
    w.fields(3, review="REVIEW_REQUIRED")
    w.fields(4, draft="true")
    w.fields(5, state="CLOSED")
    trains = w.git(w.d, "ls-remote", w.origin, "refs/heads/train/*")
    dispatched = len([x for x in w.log() if x.startswith("workflow")])
    for args, words in ((("build",), "one to 4"), (("build", "1", "1"), "named twice"),
                        (("build", "x"), "not a PR number"),
                        (("build", "1", "5", "6", "7", "8"), "at most 4"),
                        (("build", "3"), "not approved"), (("build", "4"), "a draft"),
                        (("build", "5"), "not open"), (("build", "2"), "stacked on pr-1"),
                        (("build", "2", "1"), "stacked on pr-1")):
        rc, out = w.train(*args)
        expect(rc == 1 and words in out, "build %s refuses: %s" % (args[1:], words), out)
    expect(w.git(w.d, "ls-remote", w.origin, "refs/heads/train/*") == trains, "no refusal pushes a train")
    expect(len([x for x in w.log() if x.startswith("workflow")]) == dispatched, "no refusal dispatches")


def build_drops(w):
    w.pr(1, {"a.txt": "a1\n"})
    w.pr(2, {"b.txt": "b2\n"}, labels="safety")
    w.pr(3, {"a.txt": "a3\n"})
    w.pr(4, {"c.txt": "c4\n"}, base=3)
    rc, out = w.train("build", "1", "2", "3", "4")
    expect(rc == 0 and "dropped #3: it conflicts" in out and "dropped #4: it is stacked" in out,
           "a conflict drops its PR and the PR stacked on it", out)
    rows = w.git(w.repo, "log", "--format=%(trailers:key=Train-PR,valueonly,separator=)",
                 "origin/main..%s" % w.remote("refs/heads/train/%s-1" % DAY))
    expect(rows.split() == ["2", "1"], "the train holds #1 then #2", rows)
    want = "workflow run ci.yml --ref train/%s-1 -f all=true -f deep=true -f mutation_base=%s" % (
        DAY, w.remote("refs/heads/main"))
    expect(want in w.log(), "a safety label dispatches every job and the mutation gate on the train's base",
           "\n".join(w.log()))


def build_names(w):
    w.git(w.repo, "push", "-q", "origin", "origin/main:refs/heads/train/%s-5" % DAY)
    rc, out = w.train("build", "1")
    expect(rc == 0 and "train/%s-6" % DAY in out, "the next train is past the day's highest", out)
    w.flag("labels_fail")
    rc, out = w.train("build", "1")
    expect(rc == 2 and "can't read #1's labels" in out, "a label that can't be read stops a build", out)


def built(w):
    w.pr(1, {"a.txt": "a1\n"})
    w.pr(2, {"b.txt": "b2\n"}, base=1)
    rc, out = w.train("build", "1", "2")
    assert rc == 0, out


def land_refusals(w):
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "no dispatched ci.yml run" in out, "land refuses with no run", out)
    for state in ("in_progress/", "completed/failure"):
        w.run_is(state)
        rc, out = w.train("land", "%s-1" % DAY)
        expect(rc == 1 and "is " + state in out, "land refuses a run that is " + state, out)
    w.run_is("completed/success")
    w.main_moves()
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "main moved since" in out, "land refuses once main moved", out)
    expect(posted(w) == [] and merges(w) == [], "no refusal posts or merges")


def land_foreign(w):
    w.git(w.repo, "fetch", "-q")
    w.git(w.repo, "checkout", "-q", "--detach", "origin/train/%s-1" % DAY)
    w.git(w.repo, "commit", "-q", "--allow-empty", "-m", "by hand",
          "-m", "Train-PR: 2\nTrain-Head: %s" % head_of(w, 2))
    w.git(w.repo, "push", "-q", "origin", "HEAD:refs/heads/train/%s-1" % DAY)
    w.run_is("completed/success")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "not the one train.sh pushed" in out, "land refuses a tip it did not push", out)
    os.remove(os.path.join(w.repo, ".git", "train", "%s-1" % DAY))
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "not built from this clone" in out, "land refuses a train built elsewhere", out)
    expect(posted(w) == [], "no refusal posts")


def land_lands(w):
    w.set(1, "labels", "abi")
    heads = [head_of(w, 1), head_of(w, 2)]
    w.run_is("completed/success")
    w.flag("main_jobs_docs", "success scope\nskipped core-sanitizers (${{ matrix.shard }}/2)\n"
           "skipped macos-build (${{ matrix.shard }}/2)\nsuccess ci-result\n")
    every = ("scope|core-and-tests|abi|core-sanitizers (1/2)|core-sanitizers (2/2)|core-tsan|fuzz|"
             "clang-tidy (1/3)|win-build (1/4)|win-load|win-cross|macos-build (1/2)|macos-build (2/2)|"
             "linux-build (1/2)|linux-appimage (x86_64)|linux-packages (x86_64)|android-build|"
             "ios-build / build|macos-app / build|cited-tests|workflow-check|tla|diff-coverage|ci-result").split("|")
    w.flag("main_jobs", "".join("success %s\n" % j for j in every))
    jobs = "".join("success %s\n" % j for j in every) + "skipped win-coverage (gtest, gtest)\n"
    docs = open(os.path.join(w.fake, "main_jobs_docs")).read()
    gated = jobs + "success mutation-gate (1/4)\nsuccess mutation-gate (2/4)\nsuccess mutation-judge\n"
    gate = "-f all=true -f deep=true -f mutation_base=abc"
    gates = ((jobs, docs, "", ""),
             (jobs.replace("success fuzz\n", "success fuzz-extra\n"), docs, "", "fuzz did not pass"),
             (jobs + "failure win-load (rerun)\n", docs, "", "win-load did not pass"),
             (jobs.replace("success macos-build (2/2)\n", ""), docs, "", "macos-build did not pass in every leg (2"),
             (jobs, docs.replace("${{ matrix.shard }}", "1"), "", "passed no leg of core-and-tests"),
             (jobs.replace("success tla\n", "skipped tla\n"), docs, "", "tla did not pass"),
             (jobs.replace("success cited-tests\n", ""), docs, "", "cited-tests did not pass"),
             (jobs.replace("success workflow-check\n", ""), docs, "", "workflow-check did not pass"),
             (jobs.replace("success core-tsan\n", "skipped core-tsan\n"), docs, "", "core-tsan did not pass"),
             (jobs.replace("success diff-coverage\n", ""), docs, "", "diff-coverage did not pass"),
             (gated, docs, gate, ""),
             (jobs, docs, gate, "mutation-gate did not pass"),
             (gated.replace("success mutation-gate (2/4)", "failure mutation-gate (2/4)"), docs, gate,
              "mutation-gate did not pass"),
             (gated.replace("success mutation-judge", "skipped mutation-judge"), docs, gate,
              "mutation-judge did not pass"))
    for i, (run, ref, flags, _) in enumerate(gates):
        w.flag("jobs.%d" % i, run)
        w.flag("docs.%d" % i, ref)
        w.flag("flags.%d" % i, flags)
    p = subprocess.run([w.bash, "-c", 'source "$1"; for i in $(seq 0 "$2"); do '
                        'cp "$FAKE/jobs.$i" "$FAKE/jobs"; cp "$FAKE/docs.$i" "$FAKE/main_jobs_docs"; '
                        'out=$(every_job_passed 7 u "$(cat "$FAKE/flags.$i")" 2>&1); echo "== $? $out"; done',
                        "gate", SCRIPT, str(len(gates) - 1)],
                       env=w.env, capture_output=True, text=True)
    outs = p.stdout.split("== ")[1:]
    for (_, _, _, words), out in zip(gates, outs):
        expect(out.startswith("0") if not words else out.startswith("1") and words in out,
               "the every-job gate %s" % (words or "passes a full run"), out)
    expect(len(outs) == len(gates), "the gate ran each run", p.stdout + p.stderr)
    w.flag("jobs", jobs)
    w.flag("main_jobs_docs", docs)
    w.flag("slow_commit")
    w.flag("merge_lands_late")
    rc, out = w.train("land", "train/%s-1" % DAY)
    expect(rc == 0 and "landed train/%s-1: #1 #2" % DAY in out, "land merges each PR", out)
    expect("errored, but it merged" in out, "a merge that errored but landed goes on", out)
    expect(posted(w) == heads, "ci-result goes on each built head, in order", "\n".join(w.log()))
    expect(merges(w) == ["1", "2"], "the merges go in the train's order")
    expect("pr edit 2 --base main" in w.log(), "a stacked PR is pointed at main first")
    expect(w.git(w.origin, "show", "main:a.txt") == "a1", "main holds #1")


def land_head_moved(w):
    w.run_is("completed/success")
    w.set(2, "headRefOid", "0" * 40)
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "#2's head changed" in out, "land refuses a head that changed", out)
    expect(merges(w) == ["1"] and len(posted(w)) == 1, "the PR before it lands, nothing is posted on it")


def land_main_moved_between(w):
    w.run_is("completed/success")
    w.flag("push_after_merge")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "main moved during the train (landed: #1)" in out,
           "land refuses when main moves between merges", out)
    expect(merges(w) == ["1"] and len(posted(w)) == 1, "nothing is posted after main moved")


def land_main_moved_under_merge(w):
    w.run_is("completed/success")
    w.flag("push_before_merge")
    rc, out = w.train("land", "%s-1" % DAY)
    landed = open(os.path.join(w.fake, "pr", "1", "mergeCommit")).read().strip()
    expect(rc == 2 and "#1 landed on a main that moved under its merge" in out
           and "git revert --no-edit " + landed in out,
           "land stops when main moved under a merge and says how to take it out", out)
    expect(merges(w) == ["1"] and posted(w) == [head_of(w, 1)], "nothing more is posted or merged")


def land_main_unread(w):
    w.run_is("completed/success")
    w.flag("post_empties_main")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "can't read main before #1's merge" in out and "main moved" not in out,
           "a main that can't be read before a merge stops on its own message", out)
    expect(merges(w) == [] and posted(w, "failure") == [head_of(w, 1)],
           "nothing merges and the post is set back", "\n".join(w.log()))


def land_main_moved_after_post(w):
    w.run_is("completed/success")
    w.flag("post_moves_main")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "main moved before #1's merge" in out, "land reads main right before a merge", out)
    expect(merges(w) == [] and posted(w, "failure") == [head_of(w, 1)],
           "nothing merges and the post is set back", "\n".join(w.log()))


def sweep_sets_back(w):
    w.flag("log", "api -X POST repos/{owner}/{repo}/statuses/%s -f state=success -f context=ci-result "
           "-f description=train/%s-9\n" % (head_of(w, 2), DAY))
    rc, out = w.train("status")
    expect(rc == 0 and "swept #2: ci-result from train/%s-9 set to failure" % DAY in out,
           "status sets a left pass back to failure", out)
    expect(posted(w, "failure") == [head_of(w, 2)], "on that head alone", "\n".join(w.log()))
    rc, out = w.train("status")
    expect("swept" not in out and len(posted(w, "failure")) == 1, "a swept head stays swept", out)
    w.flag("log", "api -X POST repos/{owner}/{repo}/statuses/%s -f state=success -f context=ci-result "
           "-f description=train/%s-9@n" % (head_of(w, 1), DAY))
    w.flag("creator_" + head_of(w, 1), "someone")
    rc, out = w.train("status")
    expect(rc == 0 and "swept" not in out, "another user's pass is left alone", out)
    w.flag("list_fails")
    rc, out = w.train("status")
    expect(rc == 2 and "can't list the open PRs" in out, "a sweep that can't read stops", out)


def land_other_tree(w):
    w.run_is("completed/success")
    w.flag("merge_extra")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "#1 landed a tree other than the train's" in out and "git revert --no-edit" in out,
           "land checks the landed tree and says how to take it out", out)
    expect(merges(w) == ["1"], "and stops there")


def land_base_elsewhere(w):
    w.run_is("completed/success")
    w.set(2, "baseRefName", "elsewhere")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "based on elsewhere, which this train did not land" in out,
           "land refuses a base the train did not land", out)
    expect(merges(w) == ["1"] and "pr edit 2 --base main" not in w.log(), "#2 is left as it was")


def land_merge_fails(w):
    w.run_is("completed/success")
    w.flag("merge_fails")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "#1's merge failed" in out, "a failed merge stops the train", out)
    expect(posted(w, "failure") == [head_of(w, 1)], "its ci-result is set back to failure",
           "\n".join(w.log()))
    os.remove(os.path.join(w.fake, "merge_fails"))
    w.flag("post_errors")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "can't post ci-result on #1's head" in out, "a post gh reports failed stops", out)
    expect(posted(w, "failure") == [head_of(w, 1)] * 2, "and is set back to failure too",
           "\n".join(w.log()))


def land_set_back_fails(w):
    w.run_is("completed/success")
    w.flag("merge_fails")
    w.flag("failure_post_errors")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "ci-result on %s still says success" % head_of(w, 1) in out,
           "a set-back that keeps failing stops naming the head", out)
    os.remove(os.path.join(w.fake, "failure_post_errors"))
    w.flag("failure_post_errors_once")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "#1's merge failed" in out and "still says success" not in out,
           "a set-back that fails once is tried again", out)


def land_reads_fail(w):
    w.run_is("completed/success")
    w.flag("base_fails")
    tried = len(merges(w))
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "can't read #1's base" in out and len(merges(w)) == tried,
           "a base that can't be read stops before any merge", out)
    os.remove(os.path.join(w.fake, "base_fails"))
    w.flag("headname_fails")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "#1 merged, but its branch name can't be read" in out,
           "a branch name that can't be read stops", out)


FRESH = [build_drops]
BUILT = [land_lands, build_refusals, land_merge_fails, land_set_back_fails, land_reads_fail, build_names,
         land_refusals, land_foreign, land_head_moved, land_main_moved_between, land_main_moved_under_merge,
         land_main_moved_after_post, land_main_unread, sweep_sets_back, land_base_elsewhere, land_other_tree]


def run_case(case, bash, like):
    d = tempfile.mkdtemp()
    try:
        case(World(d, bash, like if case in BUILT else None))
    except (AssertionError, subprocess.CalledProcessError) as e:
        FAILS.append("%s: %s %s" % (case.__name__, e, getattr(e, "stderr", "")))
    finally:
        shutil.rmtree(d, ignore_errors=True)


def main():
    if sys.argv[1:] != ["selftest"]:
        print("usage: train_selftest.py selftest", file=sys.stderr)
        return 2
    bash = find_bash()
    if not bash or not shutil.which("git"):
        print("skipped: no bash or git")
        return 77
    d = tempfile.mkdtemp()
    try:
        like = World(d, bash)
        built(like)
        with ThreadPoolExecutor(8) as pool:
            list(pool.map(lambda case: run_case(case, bash, like), BUILT + FRESH))
    except (AssertionError, subprocess.CalledProcessError) as e:
        FAILS.append("the shared train: %s %s" % (e, getattr(e, "stderr", "")))
    finally:
        shutil.rmtree(d, ignore_errors=True)
    for f in FAILS:
        print("FAIL " + f)
    print("train.sh: %d cases, %d failures" % (len(BUILT + FRESH), len(FAILS)))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
