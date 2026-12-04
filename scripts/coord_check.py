import json
import os
import re
import subprocess
import sys
from datetime import date
from pathlib import Path

USAGE = "usage: coord_check.py [--file <board>] [--hook] | selftest"
ROOT = Path(__file__).resolve().parents[1]
BOARD_NAME = "coordination.md"
MAX_LINES = 60
MAX_BYTES = 6000
MAX_LINE = 400
HEADINGS = {"# Coordination (local)", "## Now", "## Branches waiting", "## Sessions",
            "## Owner", "## Open"}
LEFT = re.compile(r"## v\d+\.\d+\.\d+ left$")
BRANCH = re.compile(r"`((?:feat|fix|test|docs|refactor|chore|ci|hotfix|integ)/[\w./-]+?)(?:@[0-9a-f]+)?`")


def board_path(explicit=None):
    if explicit:
        return Path(explicit)
    state = os.environ.get("HAVNE_STATE_DIR")
    return Path(state) / BOARD_NAME if state else None


def git(*args):
    r = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)
    return r.returncode, r.stdout.strip()


def heading_ok(line):
    head = re.sub(r"\s*\(.*\)$", "", line) if line.startswith("## ") else line
    return head in HEADINGS or bool(LEFT.match(head))


def shape_problems(text, today):
    out = []
    lines = text.splitlines()
    if len(lines) > MAX_LINES:
        out.append(f"{len(lines)} lines (max {MAX_LINES}): move follow-ups to the roadmap, drop done items")
    if len(text.encode()) > MAX_BYTES:
        out.append(f"{len(text.encode())} bytes (max {MAX_BYTES})")
    for n, line in enumerate(lines, 1):
        if len(line) > MAX_LINE:
            out.append(f"line {n}: {len(line)} chars (max {MAX_LINE}): split or point to a brief")
        if line.startswith("#") and not heading_ok(line):
            out.append(f"line {n}: heading '{line}' is not one of the fixed sections")
    m = re.search(r"## Now \((\d{4}-\d{2}-\d{2})", text)
    if m and (today - date.fromisoformat(m.group(1))).days > 1:
        out.append(f"'## Now' is dated {m.group(1)}: rewrite it for today")
    return out


def branch_problems(text):
    out = []
    for b in sorted(set(BRANCH.findall(text))):
        ref = f"refs/remotes/origin/{b}"
        if git("rev-parse", "-q", "--verify", ref)[0] != 0:
            ref = f"refs/heads/{b}"
            if git("rev-parse", "-q", "--verify", ref)[0] != 0:
                out.append(f"{b}: no such branch here or on origin: drop its line")
                continue
        if git("merge-base", "--is-ancestor", ref, "origin/main")[0] == 0:
            out.append(f"{b}: merged into main: drop its line")
    return out


def problems(text, today=None):
    return shape_problems(text, today or date.today()) + branch_problems(text)


def hook_path():
    try:
        path = json.load(sys.stdin).get("tool_input", {}).get("file_path", "")
    except ValueError:
        return None
    return Path(path) if Path(path).name == BOARD_NAME else None


def selftest():
    today = date(2026, 12, 4)
    good = "# Coordination (local)\n\n## Now (2026-12-04, 14:00)\n- x\n\n## Sessions\n\n## v0.9.1 left\n"
    checks = [
        ("a good board", shape_problems(good, today), []),
        ("a dated Now a day old", shape_problems(good, date(2026, 12, 5)), []),
        ("a stale Now", len(shape_problems(good, date(2026, 12, 6))), 1),
        ("an unknown heading", shape_problems(good + "## Notes\n", today),
         ["line 9: heading '## Notes' is not one of the fixed sections"]),
        ("a release's left section", shape_problems(good + "## v1.2.3 left\n", today), []),
        ("too many lines", len(shape_problems(good + "-\n" * MAX_LINES, today)), 1),
        ("a long line", len(shape_problems(good + "x" * (MAX_LINE + 1) + "\n", today)), 1),
        ("too many bytes", any("bytes" in p for p in shape_problems(good + ("x" * 300 + "\n") * 25, today)), True),
        ("a branch is read from backticks", BRANCH.findall("`fix/a-b@0123abc` and `x/y`"), ["fix/a-b"]),
        ("an explicit board wins", board_path("b.md"), Path("b.md")),
    ]
    bad = [f"{name}: got {got!r}, want {want!r}" for name, got, want in checks if got != want]
    for b in bad:
        print("coord_check selftest: " + b, file=sys.stderr)
    if not bad:
        print("coord_check selftest: ok")
    return 1 if bad else 0


def main(argv):
    if argv[1:] == ["selftest"]:
        return selftest()
    explicit = None
    if "--file" in argv:
        i = argv.index("--file")
        if i + 1 >= len(argv):
            print(USAGE, file=sys.stderr)
            return 2
        explicit = argv[i + 1]
    if "--hook" in argv:
        path = hook_path()
        if path is None:
            return 0
    else:
        path = board_path(explicit)
        if path is None:
            print("coord_check: set HAVNE_STATE_DIR or pass --file", file=sys.stderr)
            return 2
    found = problems(path.read_text(encoding="utf-8"))
    if not found:
        return 0
    print(f"{path.name} is over its limits:\n- " + "\n- ".join(found), file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
