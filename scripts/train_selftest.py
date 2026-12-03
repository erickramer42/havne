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
echo "$*" >> "$f/log"
case "$1 $2" in
"pr view")
    if [ "$5" = mergeCommit ] && [ -f "$f/slow_commit" ]; then
        rm "$f/slow_commit"
        exit 0
    fi
    if [ "$5" = state ] && [ -s "$f/pr/$3/states" ]; then
        head -1 "$f/pr/$3/states"
        tail -n +2 "$f/pr/$3/states" > "$f/pr/$3/states.next"
        mv "$f/pr/$3/states.next" "$f/pr/$3/states"
        exit 0
    fi
    [ "$5" != labels ] || [ ! -f "$f/labels_fail" ] || exit 1
    [ "$5" != headRefName ] || [ ! -f "$f/headname_fails" ] || exit 0
    [ "$5" != baseRefName ] || [ ! -f "$f/base_fails" ] || exit 0
    cat "$f/pr/$3/$5" 2>/dev/null ;;
"pr edit") echo "$5" > "$f/pr/$3/baseRefName" ;;
"pr merge")
    [ ! -f "$f/merge_fails" ] || exit 1
    [ "$6" = "$(cat "$f/pr/$3/headRefOid")" ] || exit 1
    m="$f/merger"
    git -C "$m" fetch -q origin main "refs/pull/$3/head:refs/pr/$3" || exit 1
    git -C "$m" reset -q --hard origin/main
    if [ -f "$f/push_before_merge" ]; then
        rm "$f/push_before_merge"
        git -C "$m" commit -q --allow-empty -m "someone else's"
        git -C "$m" push -q origin HEAD:main
    fi
    git -C "$m" merge -q --squash "refs/pr/$3" >/dev/null || exit 1
    if [ -f "$f/merge_extra" ]; then
        rm "$f/merge_extra"
        echo extra > "$m/extra.txt"
        git -C "$m" add extra.txt
    fi
    git -C "$m" commit -q -m "$(cat "$f/pr/$3/title") (#$3)" || exit 1
    git -C "$m" push -q origin HEAD:main || exit 1
    git -C "$m" rev-parse HEAD > "$f/pr/$3/mergeCommit"
    echo MERGED > "$f/pr/$3/state"
    if [ -f "$f/merge_lands_late" ]; then
        rm "$f/merge_lands_late"
        printf '\nOPEN\n' > "$f/pr/$3/states"
        exit 1
    fi
    if [ -f "$f/push_after_merge" ]; then
        rm "$f/push_after_merge"
        git -C "$m" commit -q --allow-empty -m "someone else's"
        git -C "$m" push -q origin HEAD:main
    fi ;;
"run list") if [[ "$*" == *"--branch main "* ]]; then echo 98; echo 99; else cat "$f/runs" 2>/dev/null; fi ;;
"run view")
    case "$3" in
    98) cat "$f/main_jobs_docs" ;;
    99) cat "$f/main_jobs" ;;
    *) cat "$f/jobs" ;;
    esac 2>/dev/null ;;
"pr list")
    [ ! -f "$f/list_fails" ] || exit 1
    for d in "$f"/pr/*; do
        [ "$(cat "$d/state")" != OPEN ] || echo "${d##*/} $(cat "$d/headRefOid")"
    done ;;
"api user") echo trainer ;;
"api repos/"*)
    [[ "$*" == *--paginate* ]] || exit 1
    sha=${2#*commits/}
    sha=${sha%/statuses}
    line=$(grep "^api -X POST repos/{owner}/{repo}/statuses/$sha " "$f/log" | tail -1)
    by=$(cat "$f/creator_$sha" 2>/dev/null || echo trainer)
    [ -z "$line" ] || echo "$(sed -n 's/.* -f state=\([^ ]*\) .*/\1/p' <<<"$line") $by ${line##* -f description=}" ;;
"api -X")
    [ ! -f "$f/post_errors" ] || [[ "$*" != *state=success* ]] || exit 1
    [ ! -f "$f/failure_post_errors" ] || [[ "$*" != *state=failure* ]] || exit 1
    if [ -f "$f/failure_post_errors_once" ] && [[ "$*" == *state=failure* ]]; then
        rm "$f/failure_post_errors_once"
        exit 1
    fi
    if [ -f "$f/post_empties_main" ] && [[ "$*" == *state=success* ]]; then
        rm "$f/post_empties_main"
        git --git-dir="$f/../origin.git" update-ref -d refs/heads/main
    fi
    if [ -f "$f/post_moves_main" ] && [[ "$*" == *state=success* ]]; then
        rm "$f/post_moves_main"
        m="$f/merger"
        git -C "$m" fetch -q origin main && git -C "$m" reset -q --hard origin/main
        git -C "$m" commit -q --allow-empty -m "someone else's"
        git -C "$m" push -q origin HEAD:main
    fi ;;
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
    def __init__(self, d, bash):
        self.d, self.bash = d, bash
        self.fake = os.path.join(d, "fake")
        self.origin = os.path.join(d, "origin.git")
        self.repo = os.path.join(d, "repo")
        os.makedirs(os.path.join(self.fake, "pr"))
        gh = os.path.join(self.fake, "gh")
        with open(gh, "w", newline="\n") as fh:
            fh.write(FAKE_GH)
        os.chmod(gh, 0o755)
        self.env = dict(os.environ, FAKE=self.fake.replace("\\", "/"), TRAIN_GH=gh.replace("\\", "/"),
                        TRAIN_RETRY_S="0", GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@invalid",
                        GIT_COMMITTER_NAME="t", GIT_COMMITTER_EMAIL="t@invalid")
        self.git(d, "init", "-q", "--bare", "-b", "main", self.origin)
        self.git(d, "clone", "-q", self.origin, self.repo)
        self.write("a.txt", "a\n")
        self.write("b.txt", "b\n")
        self.git(self.repo, "add", ".")
        self.git(self.repo, "commit", "-q", "-m", "start")
        self.git(self.repo, "push", "-q", "origin", "HEAD:main")
        self.git(d, "clone", "-q", self.origin, os.path.join(self.fake, "merger"))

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
        fields = dict(state=state, isDraft=draft, reviewDecision=review, title="fix(x): change %d" % n,
                      baseRefName=base if base == "main" else "pr-%d" % base,
                      headRefName="pr-%d" % n, headRefOid=self.git(self.repo, "rev-parse", "HEAD"),
                      labels=labels)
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
    w.pr(1, {"a.txt": "a1\n"})
    w.pr(2, {"b.txt": "b2\n"}, review="REVIEW_REQUIRED")
    w.pr(3, {"b.txt": "b3\n"}, draft="true")
    w.pr(4, {"b.txt": "b4\n"}, state="CLOSED")
    w.pr(5, {"c.txt": "c5\n"}, base=1)
    for args, words in ((("build",), "one to 4"), (("build", "1", "1"), "named twice"),
                        (("build", "x"), "not a PR number"),
                        (("build", "1", "5", "6", "7", "8"), "at most 4"),
                        (("build", "2"), "not approved"), (("build", "3"), "a draft"),
                        (("build", "4"), "not open"), (("build", "5"), "stacked on pr-1"),
                        (("build", "5", "1"), "stacked on pr-1")):
        rc, out = w.train(*args)
        expect(rc == 1 and words in out, "build %s refuses: %s" % (args[1:], words), out)
    expect(w.git(w.d, "ls-remote", w.origin, "refs/heads/train/*") == "", "no refusal pushes a train")
    expect(not any(x.startswith("workflow") for x in w.log()), "no refusal dispatches")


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
    expect("workflow run ci.yml --ref train/%s-1 -f all=true -f deep=true" % DAY in w.log(),
           "a safety label dispatches every job", "\n".join(w.log()))
    w.git(w.repo, "push", "-q", "origin", "origin/main:refs/heads/train/%s-5" % DAY)
    rc, out = w.train("build", "3")
    expect(rc == 0 and "train/%s-6" % DAY in out, "the next train is past the day's highest", out)


def built(w, n=2, stacked=False, labels=""):
    w.pr(1, {"a.txt": "a1\n"}, labels=labels)
    w.pr(2, {"b.txt": "b2\n"}, base=1 if stacked else "main")
    rc, out = w.train("build", *[str(i) for i in range(1, n + 1)])
    assert rc == 0, out


def land_refusals(w):
    built(w)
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
    built(w)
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
    built(w, stacked=True, labels="abi")
    heads = [head_of(w, 1), head_of(w, 2)]
    w.run_is("completed/success")
    w.flag("main_jobs_docs", "success scope\nskipped test-size\nskipped core-sanitizers (${{ matrix.shard }}/2)\n"
           "skipped macos-build (${{ matrix.shard }}/2)\nsuccess ci-result\n")
    w.flag("main_jobs", "".join("success %s\n" % j for j in (
        "scope|core-and-tests|core-sanitizers (1/2)|core-sanitizers (2/2)|fuzz|"
        "clang-tidy (1/3)|win-build (1/4)|win-load|win-cross|macos-build (1/2)|macos-build (2/2)|"
        "linux-build (1/2)|linux-appimage (x86_64)|linux-packages (x86_64)|android-build|"
        "ios-build / build|macos-app / build|macos-smoke|ci-result").split("|")) + "skipped test-size\n")
    every = ("scope|test-size|core-and-tests|core-sanitizers (1/2)|core-sanitizers (2/2)|fuzz|"
             "clang-tidy (1/3)|win-build (1/4)|win-load|win-cross|macos-build (1/2)|macos-build (2/2)|"
             "linux-build (1/2)|linux-appimage (x86_64)|linux-packages (x86_64)|android-build|"
             "ios-build / build|macos-app / build|macos-smoke|ci-result").split("|")
    jobs = "".join("success %s\n" % j for j in every) + "skipped win-coverage (gtest, gtest)\n"
    for bad in (jobs.replace("success fuzz\n", "success fuzz-extra\n"),
                jobs.replace("success macos-build (2/2)", "failure macos-build (2/2)"),
                jobs.replace("success ios-build / build\n", ""),
                jobs.replace("success macos-build (2/2)\n", "")):
        w.flag("jobs", bad)
        rc, out = w.train("land", "train/%s-1" % DAY)
        expect(rc == 1 and "did not pass in every leg" in out and posted(w) == [],
               "an abi PR needs every leg of every job to pass", out)
    w.flag("jobs", jobs)
    docs = open(os.path.join(w.fake, "main_jobs_docs")).read()
    w.flag("main_jobs_docs", docs.replace("${{ matrix.shard }}", "1"))
    rc, out = w.train("land", "train/%s-1" % DAY)
    expect(rc == 1 and "passed no leg of core-and-tests" in out and posted(w) == [],
           "a reference run that passed no leg of a job refuses", out)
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
    built(w)
    w.run_is("completed/success")
    w.set(2, "headRefOid", "0" * 40)
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "#2's head changed" in out, "land refuses a head that changed", out)
    expect(merges(w) == ["1"] and len(posted(w)) == 1, "the PR before it lands, nothing is posted on it")


def land_main_moved_between(w):
    built(w)
    w.run_is("completed/success")
    w.flag("push_after_merge")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "main moved during the train (landed: #1)" in out,
           "land refuses when main moves between merges", out)
    expect(merges(w) == ["1"] and len(posted(w)) == 1, "nothing is posted after main moved")


def land_main_moved_under_merge(w):
    built(w)
    w.run_is("completed/success")
    w.flag("push_before_merge")
    rc, out = w.train("land", "%s-1" % DAY)
    landed = open(os.path.join(w.fake, "pr", "1", "mergeCommit")).read().strip()
    expect(rc == 2 and "#1 landed on a main that moved under its merge" in out
           and "git revert --no-edit " + landed in out,
           "land stops when main moved under a merge and says how to take it out", out)
    expect(merges(w) == ["1"] and posted(w) == [head_of(w, 1)], "nothing more is posted or merged")


def land_main_unread(w):
    built(w)
    w.run_is("completed/success")
    w.flag("post_empties_main")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "can't read main before #1's merge" in out and "main moved" not in out,
           "a main that can't be read before a merge stops on its own message", out)
    expect(merges(w) == [] and posted(w, "failure") == [head_of(w, 1)],
           "nothing merges and the post is set back", "\n".join(w.log()))


def land_main_moved_after_post(w):
    built(w)
    w.run_is("completed/success")
    w.flag("post_moves_main")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "main moved before #1's merge" in out, "land reads main right before a merge", out)
    expect(merges(w) == [] and posted(w, "failure") == [head_of(w, 1)],
           "nothing merges and the post is set back", "\n".join(w.log()))


def sweep_sets_back(w):
    built(w)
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
    built(w)
    w.run_is("completed/success")
    w.flag("merge_extra")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 2 and "#1 landed a tree other than the train's" in out and "git revert --no-edit" in out,
           "land checks the landed tree and says how to take it out", out)
    expect(merges(w) == ["1"], "and stops there")
    w.flag("labels_fail")
    rc, out = w.train("build", "2")
    expect(rc == 2 and "can't read #2's labels" in out, "a label that can't be read stops a build", out)


def land_base_elsewhere(w):
    built(w)
    w.run_is("completed/success")
    w.set(2, "baseRefName", "elsewhere")
    rc, out = w.train("land", "%s-1" % DAY)
    expect(rc == 1 and "based on elsewhere, which this train did not land" in out,
           "land refuses a base the train did not land", out)
    expect(merges(w) == ["1"] and "pr edit 2 --base main" not in w.log(), "#2 is left as it was")


def land_merge_fails(w):
    built(w)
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
    os.remove(os.path.join(w.fake, "post_errors"))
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
    os.remove(os.path.join(w.fake, "merge_fails"))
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


CASES = [build_refusals, build_drops, land_refusals, land_foreign, land_lands, land_head_moved,
         land_main_moved_between, land_main_moved_under_merge, land_main_moved_after_post,
         land_main_unread, sweep_sets_back, land_base_elsewhere, land_merge_fails, land_other_tree]


def run_case(case, bash):
    d = tempfile.mkdtemp()
    try:
        case(World(d, bash))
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
    with ThreadPoolExecutor(4) as pool:
        list(pool.map(lambda case: run_case(case, bash), CASES))
    for f in FAILS:
        print("FAIL " + f)
    print("train.sh: %d cases, %d failures" % (len(CASES), len(FAILS)))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
