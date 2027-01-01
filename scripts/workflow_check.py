#!/usr/bin/env python3
import os
import re
import sys

try:
    import yaml
except ImportError:
    print("workflow_check: PyYAML is not installed", file=sys.stderr)
    sys.exit(2)

USAGE = "usage: workflow_check.py [check [<repo root>] | selftest]"
SHA_USES = re.compile(r"^[^@\s]+@[0-9a-f]{40}$")
TAG_IN_RUN = re.compile(r"\$\{\{[^}]*(?:github\.ref_name|inputs\.tag|env\.TAG|github\.ref)\b[^}]*\}\}")
FAST, FULL = "ci-fast", "ci-result"
NEEDS_SCOPE_EXEMPT = {"scope", FAST, FULL}
ONLY = re.compile(r"--only (\S+)")
IGNORE = re.compile(r"--ignore (\S+)")


def load(path):
    with open(path, encoding="utf-8") as f:
        text = f.read()
    return yaml.safe_load(text), text.splitlines()


def needs_of(job):
    n = job.get("needs", [])
    return [n] if isinstance(n, str) else list(n)


def reaches(jobs, name, target, seen=None):
    seen = seen if seen is not None else set()
    for n in needs_of(jobs[name]):
        if n == target:
            return True
        if n in jobs and n not in seen:
            seen.add(n)
            if reaches(jobs, n, target, seen):
                return True
    return False


def uses_lines(lines):
    for n, line in enumerate(lines, 1):
        m = re.match(r"^\s*(?:-\s+)?uses:\s*(\S+)(.*)$", line)
        if m:
            yield n, m.group(1), m.group(2)


def check_workflow(path, doc, lines, *, ci=False, release=False):
    out = []
    jobs = doc.get("jobs") or {}
    for n, target, rest in uses_lines(lines):
        if target.startswith("./"):
            continue
        if not SHA_USES.match(target):
            out.append(f"{path}:{n}: {target} is not pinned to a full commit SHA")
        elif not re.match(r"^\s*#\s*v?\d", rest):
            out.append(f"{path}:{n}: {target} has no '# vX.Y.Z' comment")
    for name, job in jobs.items():
        if "uses" in job:
            continue
        if "timeout-minutes" not in job:
            out.append(f"{path}: job {name} has no timeout-minutes")
        if release:
            for i, step in enumerate(job.get("steps") or []):
                run = step.get("run")
                if isinstance(run, str) and TAG_IN_RUN.search(run):
                    out.append(f"{path}: job {name} step {i + 1} puts the tag in a run script: pass it through env")
    if ci:
        for name in jobs:
            if name not in NEEDS_SCOPE_EXEMPT and not reaches(jobs, name, "scope"):
                out.append(f"{path}: job {name} does not need scope")
        out += verdict_jobs(path, jobs)
    return out


def verdict_jobs(path, jobs):
    out = [f"{path}: no {name} job" for name in (FAST, FULL) if name not in jobs]
    if FULL in jobs:
        runs = [s.get("run") or "" for s in jobs[FULL].get("steps") or []]
        ignored = {n for m in map(IGNORE.search, runs) if m for n in m.group(1).split(",")}
        missing = sorted(set(jobs) - {FULL} - set(needs_of(jobs[FULL])) - ignored)
        if missing:
            out.append(f"{path}: {FULL} does not need {', '.join(missing)}")
        unknown = sorted(ignored - set(jobs))
        if unknown:
            out.append(f"{path}: {FULL} ignores {', '.join(unknown)}, which is no job")
    if FAST in jobs:
        runs = [s.get("run") or "" for s in jobs[FAST].get("steps") or []]
        only = [set(m.group(1).split(",")) for m in map(ONLY.search, runs) if m]
        if only != [set(needs_of(jobs[FAST]))]:
            out.append(f"{path}: {FAST} judges other jobs than it needs (its --only list)")
    return out


def check(root):
    out = []
    wf = os.path.join(root, ".github/workflows")
    for fn in sorted(os.listdir(wf)):
        if not fn.endswith(".yml"):
            continue
        doc, lines = load(os.path.join(wf, fn))
        out += check_workflow(f".github/workflows/{fn}", doc, lines, ci=fn == "ci.yml", release=fn == "release.yml")
    return out


def selftest():
    good = "jobs:\n  scope:\n    timeout-minutes: 5\n    steps:\n      - uses: a/b@" + "0" * 40 + " # v1.2.3\n"
    sha = "0" * 40
    result = ("  ci-fast:\n    needs: [scope]\n    timeout-minutes: 5\n"
              "    steps:\n      - run: ci_result.py 1 --only scope\n")
    full = "  ci-result:\n    needs: [scope, ci-fast]\n    timeout-minutes: 5\n    steps: []\n"
    cases = [
        (good, {}, []),
        (good.replace(sha, "v4"), {}, ["t.yml:5: a/b@v4 is not pinned to a full commit SHA"]),
        (good.replace(" # v1.2.3", ""), {}, [f"t.yml:5: a/b@{sha} has no '# vX.Y.Z' comment"]),
        (good.replace("    timeout-minutes: 5\n", ""), {}, ["t.yml: job scope has no timeout-minutes"]),
        (
            good + "      - run: echo ${{ github.ref_name }}\n",
            {"release": True},
            ["t.yml: job scope step 2 puts the tag in a run script: pass it through env"],
        ),
        (
            good + "  other:\n    timeout-minutes: 5\n    steps: []\n",
            {"ci": True},
            ["t.yml: job other does not need scope", "t.yml: no ci-fast job", "t.yml: no ci-result job"],
        ),
        (
            good + result + full + "  other:\n    needs: scope\n    timeout-minutes: 5\n    steps: []\n",
            {"ci": True},
            ["t.yml: ci-result does not need other"],
        ),
        (
            good + result + full.replace("ci-fast]", "ci-fast, other]")
            + "  other:\n    needs: scope\n    timeout-minutes: 5\n    steps: []\n",
            {"ci": True},
            [],
        ),
        (
            good + result + full.replace("steps: []", "steps:\n      - run: ci_result.py 1 --ignore other")
            + "  other:\n    needs: scope\n    timeout-minutes: 5\n    steps: []\n",
            {"ci": True},
            [],
        ),
        (
            good + result + full.replace("steps: []", "steps:\n      - run: ci_result.py 1 --ignore other,gone")
            + "  other:\n    needs: scope\n    timeout-minutes: 5\n    steps: []\n",
            {"ci": True},
            ["t.yml: ci-result ignores gone, which is no job"],
        ),
        (
            good + result.replace("--only scope", "--only scope,other") + full,
            {"ci": True},
            ["t.yml: ci-fast judges other jobs than it needs (its --only list)"],
        ),
    ]
    for text, kw, want in cases:
        got = check_workflow("t.yml", yaml.safe_load(text), text.splitlines(), **kw)
        if got != want:
            print(f"selftest: wanted {want}, got {got} for\n{text}", file=sys.stderr)
            return 1
    print("workflow_check selftest ok")
    return 0


def main(argv):
    cmd = argv[1] if len(argv) > 1 else "check"
    if cmd == "selftest":
        return selftest()
    if cmd != "check" or len(argv) > 3:
        print(USAGE, file=sys.stderr)
        return 2
    root = argv[2] if len(argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    problems = check(root)
    for p in problems:
        print(p)
    print(f"workflow_check: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
