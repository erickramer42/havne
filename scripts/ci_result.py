#!/usr/bin/env python3
import json
import re
import subprocess
import sys
import time

USAGE = ("usage: ci_result.py <run id> [--skip <job name>] [--only <job>,<job>...] [--ignore <job>,<job>...]"
         " | rerun <run id> <attempt> | release-gate <run id>"
         " | release-wait <commit SHA> [--minutes N] | selftest")
APPLE_PREFIXES = ("macos-", "ios-")
RETRY_DELAYS = (8, 16, 32, 64)
MAX_ATTEMPTS = 3
TRANSIENT = re.compile(
    r"HTTP 5\d\d|timeout|timed out|connection (reset|refused|closed)|EOF|dial tcp"
    r"|no such host|could not resolve|TLS handshake|temporary failure|network is unreachable",
    re.IGNORECASE)


class GhError(Exception):
    pass


def jobs_path(run_id):
    return f"repos/{{owner}}/{{repo}}/actions/runs/{run_id}/jobs?filter=latest&per_page=100"


def gh_argv(path, jq=".jobs[]", paginate=True):
    return ["gh", "api", *(["--paginate"] if paginate else []), path, "--jq", jq]


def run_gh(path, jq=".jobs[]", paginate=True):
    return subprocess.run(gh_argv(path, jq, paginate), capture_output=True, text=True, stdin=subprocess.DEVNULL)


def gh_api(path, jq=".jobs[]", paginate=True):
    for tries, delay in enumerate(RETRY_DELAYS + (None,), start=1):
        done = run_gh(path, jq, paginate)
        if done.returncode == 0:
            return done.stdout
        err = " ".join(done.stderr.split()) or f"exit {done.returncode}"
        if not TRANSIENT.search(err):
            raise GhError(err)
        if delay is None:
            raise GhError(f"GitHub still failing after {tries} tries: {err}")
        print(f"ci_result: {err}; try {tries + 1} of {len(RETRY_DELAYS) + 1} in {delay}s",
              file=sys.stderr)
        time.sleep(delay)


def jobs_of(run_id):
    return [json.loads(line) for line in gh_api(jobs_path(run_id)).splitlines() if line.strip()]


def never_ran(job):
    return not job.get("runner_name") and not job.get("steps")


def apple_reason(job):
    if not job["name"].startswith(APPLE_PREFIXES):
        return None
    concl = job.get("conclusion") or ""
    if concl.startswith("cancel"):
        return "canceled"
    if concl == "failure" and never_ran(job):
        return "no runner"
    return None


def verdict(job):
    if job.get("conclusion") in ("success", "skipped"):
        return "ok"
    return "excused" if apple_reason(job) else "bad"


def base_name(name):
    return re.split(r" \(| / ", name, maxsplit=1)[0]


def picked(jobs, skip, only, ignore=()):
    return [j for j in jobs if j["name"] != skip and base_name(j["name"]) not in ignore
            and (only is None or base_name(j["name"]) in only)]


def rerunnable(job):
    return apple_reason(job) is not None and never_ran(job)


def should_rerun(jobs, attempt):
    if attempt >= MAX_ATTEMPTS:
        return False
    unfinished = [j for j in jobs if j.get("conclusion") not in ("success", "skipped")]
    return bool(unfinished) and all(rerunnable(j) for j in unfinished)


def rerun_argv(run_id):
    return ["gh", "run", "rerun", run_id, "--failed"]


def rerun(run_id, attempt):
    try:
        jobs = jobs_of(run_id)
    except (GhError, OSError, ValueError) as e:
        print(f"ci_result: can't read run {run_id}'s jobs: {e}", file=sys.stderr)
        return 2
    if not should_rerun(jobs, attempt):
        print(f"ci_result: run {run_id} attempt {attempt} is not rerun")
        return 0
    done = subprocess.run(rerun_argv(run_id), capture_output=True, text=True, stdin=subprocess.DEVNULL)
    err = " ".join(done.stderr.split())
    print(f"ci_result: rerun of run {run_id} {'requested' if done.returncode == 0 else 'refused: ' + err}")
    return 0 if done.returncode == 0 else 1


def gate_verdict(jobs):
    """(refusals, excused) for a failed run a tag may still pass: ci-result
    succeeded and every other job passed or is an Apple job canceled with no
    runner and no steps"""
    refusals, excused = [], []
    result = [j for j in jobs if j["name"] == "ci-result"]
    if not result or result[0].get("conclusion") != "success":
        refusals.append("ci-result: " + (result[0].get("conclusion") or "unfinished" if result else "missing"))
    for job in jobs:
        concl = job.get("conclusion") or ""
        if job["name"] == "ci-result" or concl in ("success", "skipped"):
            continue
        if job["name"].startswith(APPLE_PREFIXES) and concl.startswith("cancel") and never_ran(job):
            excused.append(job["name"])
        else:
            refusals.append(f"{job['name']}: {concl or job.get('status')}")
    return refusals, excused


def release_gate(run_id):
    try:
        jobs = jobs_of(run_id)
    except (GhError, OSError, ValueError) as e:
        print(f"::error::can't read run {run_id}'s jobs: {e}")
        return 2
    refusals, excused = gate_verdict(jobs)
    for name in excused:
        print(f"::warning::{name} was canceled before any runner took it; its build did not run")
    for line in refusals:
        print(f"::error::{line}")
    return 1 if refusals else 0


WAIT_MINUTES = 100
MISSING_MINUTES = 5
RERUN_MINUTES = 10
POLL_SECONDS = 60


def ci_run_path(sha):
    return (f"repos/{{owner}}/{{repo}}/actions/workflows/ci.yml/runs"
            f"?head_sha={sha}&event=push&branch=main&per_page=1")


def ci_run_of(sha):
    """The newest push run of ci.yml on main at sha, or None"""
    out = gh_api(ci_run_path(sha), ".workflow_runs[0] // empty", paginate=False).strip()
    return json.loads(out) if out else None


def wait_step(run, jobs, waited, since_red, limit):
    """One look at a commit's CI: ("wait", why), ("green", run id),
    ("missing", why) or ("red", why). waited is the minutes since the wait
    began, since_red those since this attempt was first seen finished red
    (None when it isn't). jobs is the run's when it finished failed."""
    if run is None:
        if waited >= MISSING_MINUTES:
            return "missing", f"no push run of ci.yml on main after {MISSING_MINUTES} minutes"
        return "wait", "no CI run yet"
    where = f"run {run['id']} attempt {run.get('run_attempt', 1)} ({run.get('html_url', '')})"
    if run.get("status") != "completed":
        if waited >= limit:
            return "red", f"CI is still {run.get('status')} after {limit} minutes: {where}"
        return "wait", f"CI is {run.get('status')}: {where}"
    concl = run.get("conclusion") or "none"
    if concl == "success":
        return "green", str(run["id"])
    if concl != "failure":
        return "red", f"CI finished {concl}: {where}"
    refusals, _ = gate_verdict(jobs)
    if not refusals:
        return "green", str(run["id"])
    if should_rerun(jobs, run.get("run_attempt", 1)) and since_red < RERUN_MINUTES and waited < limit:
        return "wait", f"CI failed on Apple jobs no runner took; apple-rerun.yml reruns it: {where}"
    return "red", f"CI failed ({'; '.join(refusals)}): {where}"


def release_wait(sha, limit):
    """release.yml's ci-passed: wait for ci.yml's push run on sha and pass
    only on green. Exit 0 and print run_id=<id> on green (the caller checks
    it ran the tests), 3 when no run came, 1 on red, canceled or the limit,
    2 when GitHub can't be read"""
    start = time.monotonic()
    red_seen = {}
    said = None
    while True:
        waited = (time.monotonic() - start) / 60
        try:
            run = ci_run_of(sha)
            failed = run and run.get("status") == "completed" and run.get("conclusion") == "failure"
            jobs = jobs_of(run["id"]) if failed else []
        except (GhError, OSError, ValueError) as e:
            print(f"::error::can't read CI on {sha}: {e}")
            return 2
        key = (run["id"], run.get("run_attempt", 1)) if failed else None
        if key:
            red_seen.setdefault(key, waited)
        verdict_, why = wait_step(run, jobs, waited, waited - red_seen[key] if key else None, limit)
        if verdict_ == "green":
            for job in gate_verdict(jobs)[1]:
                print(f"::warning::{job} was canceled before any runner took it; its build did not run")
            print(f"CI passed on {sha} after {waited:.0f} minutes")
            print(f"run_id={why}")
            return 0
        if verdict_ == "missing":
            print(f"{why}: {sha}")
            return 3
        if verdict_ == "red":
            print(f"::error::{why}")
            return 1
        if why != said:
            print(f"{waited:.0f} min: {why}", file=sys.stderr, flush=True)
            said = why
        time.sleep(POLL_SECONDS)


def selftest():
    import contextlib
    import io
    from unittest import mock

    def done(code, out="", err=""):
        return subprocess.CompletedProcess([], code, out, err)

    def run(replies):
        sleeps, seen = [], []
        replies = list(replies)

        def fake_gh(path, jq=None, paginate=True):
            seen.append(path)
            return replies.pop(0)

        with mock.patch.object(sys.modules[__name__], "run_gh", fake_gh), \
                mock.patch.object(time, "sleep", sleeps.append),                 contextlib.redirect_stderr(io.StringIO()):
            try:
                return gh_api("p"), None, sleeps, seen
            except GhError as e:
                return None, str(e), sleeps, seen

    bad502 = done(1, err="gh: Bad Gateway (HTTP 502)")
    ok = done(0, out="{}\n")
    failures = []

    def check(name, cond):
        if not cond:
            failures.append(name)

    out, err, sleeps, _ = run([bad502, ok])
    check("a 502 then success returns the output after one wait", out == "{}\n" and sleeps == [8])
    out, err, sleeps, seen = run([bad502] * 5)
    check("persistent 502s fail after 5 tries", out is None and len(seen) == 5)
    check("the failure names the tries and the status",
          err == "GitHub still failing after 5 tries: gh: Bad Gateway (HTTP 502)")
    check("the waits total about two minutes", sleeps == [8, 16, 32, 64])
    out, err, sleeps, _ = run([done(1, err='Get "https://api.github.com": dial tcp: i/o timeout'), ok])
    check("a connection error is retried", out == "{}\n" and sleeps == [8])
    out, err, sleeps, seen = run([done(1, err="gh: Not Found (HTTP 404)"), ok])
    check("a 404 fails at once", err == "gh: Not Found (HTTP 404)" and not sleeps and len(seen) == 1)
    out, err, sleeps, seen = run([done(1, err="gh: API rate limit exceeded (HTTP 403)"), ok])
    check("a 403 fails at once", out is None and not sleeps)
    out, err, sleeps, seen = run([done(1), ok])
    check("a silent failure fails at once", err == "exit 1" and not sleeps)
    check("jobs are read 100 a page through every page",
          "per_page=100" in jobs_path(1) and "--paginate" in gh_argv(jobs_path(1)))

    def job(name, concl, runner="r", steps=("s",)):
        return {"name": name, "conclusion": concl, "runner_name": runner, "steps": list(steps)}

    check("success and skipped pass", verdict(job("a", "success")) == "ok" == verdict(job("a", "skipped")))
    check("a failure fails", verdict(job("a", "failure")) == "bad")
    check("an Apple job canceled before a runner is excused",
          verdict(job("macos-build", "canceled", "", ())) == "excused")
    check("an Apple job canceled after a runner is excused", verdict(job("ios-build", "canceled")) == "excused")
    check("an Apple job that failed fails", verdict(job("macos-build", "failure")) == "bad")
    check("a Linux job canceled before a runner fails",
          verdict(job("linux-build", "canceled", "", ())) == "bad")
    check("an Apple job never acquired by a runner is excused",
          verdict(job("macos-build", "failure", "", ())) == "excused")
    check("a Linux job never acquired fails", verdict(job("linux-build", "failure", "", ())) == "bad")
    check("an Apple job that ran and failed fails", verdict(job("ios-build", "failure")) == "bad")
    check("a rerun asks for the failed jobs only", rerun_argv("7") == ["gh", "run", "rerun", "7", "--failed"])
    stuck = job("macos-build", "canceled", "", ())
    check("an Apple job canceled before a runner is rerun", should_rerun([job("a", "success"), stuck], 1))
    check("a rerun stops at the attempt cap", not should_rerun([stuck], MAX_ATTEMPTS))
    check("a canceled Apple job that ran is not rerun", not should_rerun([job("ios-build", "canceled")], 1))
    check("a real failure beside a stuck job is not rerun",
          not should_rerun([stuck, job("linux-build", "failure")], 1))
    check("a Linux job canceled before a runner is not rerun",
          not should_rerun([job("linux-build", "canceled", "", ())], 1))
    check("an Apple job never acquired by a runner is rerun",
          should_rerun([job("a", "success"), job("ios-build", "failure", "", ())], 1))
    check("a Linux job never acquired is not rerun",
          not should_rerun([job("linux-build", "failure", "", ())], 1))
    check("an Apple job that ran and failed is not rerun", not should_rerun([job("macos-build", "failure")], 1))
    check("a run with every job passed is not rerun", not should_rerun([job("a", "success")], 1))
    named = [job(n, "success") for n in ("win-build (1/2)", "ios-build / build", "linux-build", "ci-result")]
    check("--only takes a matrix leg and a called job by their base name",
          [j["name"] for j in picked(named, "ci-result", {"win-build", "ios-build"})]
          == ["win-build (1/2)", "ios-build / build"])
    check("no --only takes every job but the skipped one", len(picked(named, "ci-result", None)) == 3)
    measured = named + [job("mutation-measure / mutation-gate (1/4)", None), job("mutation-measure / mutation-judge", "failure")]
    check("--ignore drops a called workflow's jobs, finished or not",
          [j["name"] for j in picked(measured, "ci-result", None, {"mutation-measure"})]
          == ["win-build (1/2)", "ios-build / build", "linux-build"])
    check("a job not ignored still counts", len(picked(measured, "ci-result", None)) == 5)
    gate = [job("ci-result", "success"), job("linux-build", "success")]
    apple = job("macos-app / build", "canceled", "", ())
    check("a gate run with every job passed has no refusal", gate_verdict(gate) == ([], []))
    check("a gate run excuses an Apple job never acquired by a runner",
          gate_verdict(gate + [apple]) == ([], ["macos-app / build"]))
    check("a gate run refuses an Apple job that ran and failed",
          gate_verdict(gate + [job("macos-build", "failure")])[0] == ["macos-build: failure"])
    check("a gate run refuses an Apple job canceled after a runner took it",
          len(gate_verdict(gate + [job("ios-build", "canceled")])[0]) == 1)
    check("a gate run refuses a non-Apple job canceled before a runner",
          gate_verdict(gate + [job("linux-appimage", "canceled", "", ())])[0] == ["linux-appimage: canceled"])
    skipped_heavy = [job("heavy", "skipped", "", ()), job("heavy / tla (1/4)", "skipped", "", ()),
                     job("heavy / linux-appimage (x86_64)", "skipped", "", ())]
    check("a push run's skipped heavy.yml call and jobs pass", all(verdict(j) == "ok" for j in skipped_heavy))
    check("a gate run passes a push run that skipped heavy.yml's call", gate_verdict(gate + skipped_heavy) == ([], []))
    check("a gate run refuses a heavy.yml job that failed, by its called name",
          gate_verdict(gate + [job("heavy / win-cross", "failure")])[0] == ["heavy / win-cross: failure"])
    check("a gate run refuses a heavy.yml job canceled before a runner",
          gate_verdict(gate + [job("heavy / tla (2/4)", "canceled", "", ())])[0] == ["heavy / tla (2/4): canceled"])
    check("--only and --ignore take a heavy.yml job by the caller's name",
          base_name("heavy / tla (1/4)") == "heavy"
          and [j["name"] for j in picked(skipped_heavy, None, None, {"heavy"})] == [])
    check("a gate run refuses when ci-result failed",
          gate_verdict([job("ci-result", "failure"), apple])[0] == ["ci-result: failure"])
    check("a gate run refuses when ci-result is missing", gate_verdict([apple])[0] == ["ci-result: missing"])

    def ci(status, concl=None, attempt=1):
        return {"id": 9, "status": status, "conclusion": concl, "run_attempt": attempt, "html_url": "u"}

    red = [job("ci-result", "failure"), job("linux-build", "failure")]
    stuck_red = [job("ci-result", "success"), job("linux-build", "success"), job("ios-build", "failure", "", ())]
    check("the wait passes a green run", wait_step(ci("completed", "success"), [], 3, None, 100) == ("green", "9"))
    check("the wait fails a red run at once",
          wait_step(ci("completed", "failure"), red, 3, 0, 100)[0] == "red")
    check("the wait fails a canceled run", wait_step(ci("completed", "canceled"), [], 3, None, 100)[0] == "red")
    check("the wait waits on a running run", wait_step(ci("in_progress"), [], 40, None, 100)[0] == "wait")
    check("the wait fails a run still running at the limit",
          wait_step(ci("in_progress"), [], 100, None, 100)[0] == "red")
    check("the wait waits a while for a missing run", wait_step(None, [], 1, None, 100)[0] == "wait")
    check("a run still missing after the grace is missing", wait_step(None, [], 5, None, 100)[0] == "missing")
    check("the wait passes a failed run the gate excuses",
          wait_step(ci("completed", "failure"), gate + [apple], 3, 0, 100) == ("green", "9"))
    check("the wait waits for apple-rerun.yml's rerun",
          wait_step(ci("completed", "failure"), stuck_red, 30, 2, 100)[0] == "wait")
    check("no rerun within its grace fails",
          wait_step(ci("completed", "failure"), stuck_red, 40, RERUN_MINUTES, 100)[0] == "red")
    check("no rerun past the third attempt",
          wait_step(ci("completed", "failure", MAX_ATTEMPTS), stuck_red, 30, 0, 100)[0] == "red")

    def wait(runs, jobs=()):
        clock, out = [0.0], io.StringIO()
        runs, polls = list(runs), []

        def sleep(s):
            clock[0] += s

        def run_of(sha):
            polls.append(sha)
            return runs.pop(0) if len(runs) > 1 else runs[0]

        with mock.patch.object(sys.modules[__name__], "ci_run_of", run_of), \
                mock.patch.object(sys.modules[__name__], "jobs_of", lambda _id: list(jobs)), \
                mock.patch.object(time, "sleep", sleep), mock.patch.object(time, "monotonic", lambda: clock[0]), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            code = release_wait("abc", 100)
        return code, out.getvalue(), len(polls)

    code, out, polls = wait([None, ci("queued"), ci("in_progress"), ci("completed", "success")])
    check("green after a wait: exit 0 and the run's id", code == 0 and "run_id=9" in out and polls == 4)
    code, out, _ = wait([ci("in_progress"), ci("completed", "failure")], red)
    check("red after a wait: exit 1 naming the failed job", code == 1 and "linux-build: failure" in out)
    code, out, polls = wait([ci("in_progress")])
    check("running past the limit: exit 1 at about the limit", code == 1 and "100 minutes" in out and polls == 101)
    code, out, polls = wait([None])
    check("missing: exit 3 after the grace", code == 3 and polls == MISSING_MINUTES + 1)
    code, out, _ = wait([ci("completed", "failure"), ci("in_progress", None, 2), ci("completed", "success", 2)],
                        stuck_red)
    check("an Apple rerun's green passes", code == 0 and "run_id=9" in out)
    for name in failures:
        print(f"FAIL: {name}", file=sys.stderr)
    print("ci_result selftest: " + ("failed" if failures else "ok"))
    return 1 if failures else 0


def main(argv):
    if argv[1:] == ["selftest"]:
        return selftest()
    if len(argv) == 4 and argv[1] == "rerun" and argv[2].isdigit() and argv[3].isdigit():
        return rerun(argv[2], int(argv[3]))
    if len(argv) == 3 and argv[1] == "release-gate" and argv[2].isdigit():
        return release_gate(argv[2])
    if len(argv) in (3, 5) and argv[1] == "release-wait" and re.fullmatch(r"[0-9a-f]{40}", argv[2]):
        if len(argv) == 5 and (argv[3] != "--minutes" or not argv[4].isdigit()):
            print(USAGE, file=sys.stderr)
            return 2
        return release_wait(argv[2], int(argv[4]) if len(argv) == 5 else WAIT_MINUTES)
    if len(argv) < 2 or not argv[1].isdigit():
        print(USAGE, file=sys.stderr)
        return 2
    skip = argv[argv.index("--skip") + 1] if "--skip" in argv else None
    only = set(argv[argv.index("--only") + 1].split(",")) if "--only" in argv else None
    ignore = set(argv[argv.index("--ignore") + 1].split(",")) if "--ignore" in argv else set()
    try:
        jobs = picked(jobs_of(argv[1]), skip, only, ignore)
    except (GhError, OSError, ValueError) as e:
        print(f"ci_result: can't read run {argv[1]}'s jobs: {e}", file=sys.stderr)
        return 2
    if not jobs:
        print(f"ci_result: run {argv[1]} has no jobs", file=sys.stderr)
        return 2
    bad = 0
    for job in jobs:
        v = verdict(job)
        if v == "excused":
            print(f"excused  {job['name']}: {apple_reason(job)}")
        elif v == "bad":
            bad += 1
            print(f"FAILED   {job['name']}: {job.get('status')} {job.get('conclusion')}")
    print(f"ci_result: run {argv[1]} {'fails' if bad else 'passes'} ({len(jobs)} jobs)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
