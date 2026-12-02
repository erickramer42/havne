#!/usr/bin/env python3
import json
import subprocess
import sys

USAGE = "usage: ci_result.py <run id> [--skip <job name>]"
APPLE_PREFIXES = ("macos-", "ios-")


def jobs_of(run_id):
    out = subprocess.run(
        ["gh", "api", "--paginate",
         f"repos/{{owner}}/{{repo}}/actions/runs/{run_id}/jobs?filter=latest&per_page=100",
         "--jq", ".jobs[]"],
        capture_output=True, text=True, check=True).stdout
    return [json.loads(line) for line in out.splitlines() if line.strip()]


def never_ran(job):
    return not job.get("runner_name") and not job.get("steps")


def verdict(job):
    name, concl = job["name"], job.get("conclusion")
    if concl in ("success", "skipped"):
        return "ok"
    if (concl or "").startswith("cancel") and name.startswith(APPLE_PREFIXES) and never_ran(job):
        return "excused"
    return "bad"


def main(argv):
    if len(argv) < 2 or not argv[1].isdigit():
        print(USAGE, file=sys.stderr)
        return 2
    skip = argv[argv.index("--skip") + 1] if "--skip" in argv else None
    try:
        jobs = [j for j in jobs_of(argv[1]) if j["name"] != skip]
    except (subprocess.CalledProcessError, OSError, ValueError) as e:
        print(f"ci_result: can't read run {argv[1]}'s jobs: {e}", file=sys.stderr)
        return 2
    if not jobs:
        print(f"ci_result: run {argv[1]} has no jobs", file=sys.stderr)
        return 2
    bad = 0
    for job in jobs:
        v = verdict(job)
        if v == "excused":
            print(f"excused  {job['name']}: canceled before a runner took it")
        elif v == "bad":
            bad += 1
            print(f"FAILED   {job['name']}: {job.get('status')} {job.get('conclusion')}")
    print(f"ci_result: run {argv[1]} {'fails' if bad else 'passes'} ({len(jobs)} jobs)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
