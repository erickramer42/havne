#!/usr/bin/env python3
import json
import re
import subprocess
import sys
import time

USAGE = ("usage: ci_result.py <run id> [--skip <job name>] [--only <job>,<job>...]"
         " | rerun <run id> <attempt> | release-gate <run id> | selftest")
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


def gh_argv(path):
    return ["gh", "api", "--paginate", path, "--jq", ".jobs[]"]


def run_gh(path):
    return subprocess.run(gh_argv(path), capture_output=True, text=True, stdin=subprocess.DEVNULL)


def gh_api(path):
    for tries, delay in enumerate(RETRY_DELAYS + (None,), start=1):
        done = run_gh(path)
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


def picked(jobs, skip, only):
    return [j for j in jobs if j["name"] != skip and (only is None or base_name(j["name"]) in only)]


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


def selftest():
    import contextlib
    import io
    from unittest import mock

    def done(code, out="", err=""):
        return subprocess.CompletedProcess([], code, out, err)

    def run(replies):
        sleeps, seen = [], []
        replies = list(replies)

        def fake_gh(path):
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
    check("a gate run refuses when ci-result failed",
          gate_verdict([job("ci-result", "failure"), apple])[0] == ["ci-result: failure"])
    check("a gate run refuses when ci-result is missing", gate_verdict([apple])[0] == ["ci-result: missing"])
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
    if len(argv) < 2 or not argv[1].isdigit():
        print(USAGE, file=sys.stderr)
        return 2
    skip = argv[argv.index("--skip") + 1] if "--skip" in argv else None
    only = set(argv[argv.index("--only") + 1].split(",")) if "--only" in argv else None
    try:
        jobs = picked(jobs_of(argv[1]), skip, only)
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
