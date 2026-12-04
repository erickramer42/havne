import json
import re
import subprocess
import sys
from datetime import date
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FILE = ROOT / "Testing" / "coordination.md"
MAX_LINES = 60
MAX_BYTES = 6000
MAX_LINE = 400
HEADINGS = {"# Coordination (local)", "## Now", "## Branches waiting", "## Sessions",
            "## Owner", "## Open", "## v0.9.1 left"}
BRANCH = re.compile(r"`((?:feat|fix|test|docs|refactor|chore|ci|hotfix|integ)/[\w./-]+?)(?:@[0-9a-f]+)?`")


def git(*args):
    r = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)
    return r.returncode, r.stdout.strip()


def problems(text):
    out = []
    lines = text.splitlines()
    if len(lines) > MAX_LINES:
        out.append(f"{len(lines)} lines (max {MAX_LINES}): move follow-ups to roadmap.md, drop done items")
    if len(text.encode()) > MAX_BYTES:
        out.append(f"{len(text.encode())} bytes (max {MAX_BYTES})")
    for n, line in enumerate(lines, 1):
        if len(line) > MAX_LINE:
            out.append(f"line {n}: {len(line)} chars (max {MAX_LINE}): split or point to a handover file")
        if line.startswith("#"):
            head = re.sub(r"\s*\(.*\)$", "", line) if line.startswith("## ") else line
            if head not in HEADINGS:
                out.append(f"line {n}: heading '{line}' is not one of the fixed sections")
    m = re.search(r"## Now \((\d{4}-\d{2}-\d{2})", text)
    if m and (date.today() - date.fromisoformat(m.group(1))).days > 1:
        out.append(f"'## Now' is dated {m.group(1)}: rewrite it for today")
    for b in sorted(set(BRANCH.findall(text))):
        ref = f"refs/remotes/origin/{b}"
        if git("rev-parse", "-q", "--verify", ref)[0] != 0:
            ref = f"refs/heads/{b}"
            if git("rev-parse", "-q", "--verify", ref)[0] != 0:
                out.append(f"{b}: no such branch here or on origin: drop its line")
                continue
        for trunk in ("main", "dev"):
            rc, _ = git("merge-base", "--is-ancestor", ref, f"origin/{trunk}")
            if rc == 0:
                out.append(f"{b}: merged into {trunk}: drop its line")
                break
    return out


TESTING = ROOT / "Testing"
EVIDENCE = "<evidence>"
CACHE = "<cache>"
ARCHIVE = "<archive>"
MAX_TOP_FILES = 15
MAX_HANDOVER = 25
MAX_FILE_BYTES = 5 * 1024 * 1024
EVIDENCE_DIRS = {"release", "vehicle", "phone", "l20", "shots", "run-shots", "bench-raw", "bench-ab"}
CACHE_DIRS = {"tidy-cache", "coverage", "tidy"}
LIVE_DIRS = {"tools", "verify", "sweeps", "land", "handover", "view-fixtures", "run-settings",
             "verify.queue", "verify.build", "verify.lock", "dist"}


def testing_problems():
    out = []
    files = [p for p in TESTING.iterdir() if p.is_file()]
    if len(files) > MAX_TOP_FILES:
        out.append(f"{len(files)} top-level files (max {MAX_TOP_FILES}): move the ones not live to {ARCHIVE}/")
    for p in sorted(TESTING.iterdir()):
        n = p.name
        if ".bak" in n:
            out.append(f"{n}: backup: move to {ARCHIVE}/")
        elif p.is_file() and n.endswith(".log"):
            out.append(f"{n}: stale log: move to {ARCHIVE}/")
        elif p.is_dir() and n in EVIDENCE_DIRS:
            out.append(f"{n}/: evidence: move to {EVIDENCE}/{n}/")
        elif p.is_dir() and n in CACHE_DIRS:
            out.append(f"{n}/: cache: move to {CACHE}/{n}/")
        elif p.is_dir() and n not in LIVE_DIRS and not n.startswith("."):
            out.append(f"{n}/: not a live directory: move to {ARCHIVE}/ (or {EVIDENCE}/ if it holds evidence)")
    ho = [p for p in (TESTING / "handover").rglob("*") if p.is_file()]
    if len(ho) > MAX_HANDOVER:
        out.append(f"handover/ has {len(ho)} files (max {MAX_HANDOVER}): move briefs whose PR merged or branch is gone to {ARCHIVE}/handover/")
    for p in TESTING.rglob("*"):
        if p.is_file() and p.stat().st_size > MAX_FILE_BYTES:
            rel = p.relative_to(TESTING).as_posix()
            out.append(f"{rel}: {p.stat().st_size // 1024} KB (max {MAX_FILE_BYTES // 1024}): move to {EVIDENCE}/ (evidence) or {ARCHIVE}/")
    return out


def main():
    if "--testing" in sys.argv:
        if "--hook" in sys.argv:
            try:
                path = json.load(sys.stdin).get("tool_input", {}).get("file_path", "")
            except ValueError:
                return 0
            if "testing" not in [p.lower() for p in Path(path).parts]:
                return 0
        found = testing_problems()
        if not found:
            return 0
        print("Testing/ is over its budget:\n- " + "\n- ".join(found), file=sys.stderr)
        return 2
    if "--hook" in sys.argv:
        try:
            path = json.load(sys.stdin).get("tool_input", {}).get("file_path", "")
        except ValueError:
            return 0
        if Path(path).name != "coordination.md":
            return 0
    found = problems(FILE.read_text(encoding="utf-8"))
    if not found:
        return 0
    print("coordination.md is over its limits:\n- " + "\n- ".join(found), file=sys.stderr)
    return 2


sys.exit(main())
