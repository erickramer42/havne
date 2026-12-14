#!/usr/bin/env python3
import contextlib
import io
import os
import re
import sys

ROBOT = chr(0x1F916)
PATTERN = re.compile(
    r"generated with \[[^\]]*\]\(https?://|^\s*co-authored-by\s*:|/code/session_|^\s*[\w.-]*-session\s*:|" + ROBOT,
    re.IGNORECASE)

OWNER_VERBS = "merges|merged|arms|armed|accepts|accepted|decides|decided|asks|asked|approves|approved|wants|said|runs"
OWNER_PATTERN = re.compile(
    r"\(owner(?:,|\s+20\d\d)|\bowner(?:'s)?\s+(?:decision|rule|call|request|approval)\b|\bowner-(?:approved|accepted)\b|"
    r"\bthe owner\s+(?:" + OWNER_VERBS + r")\b|\b(?:accepted|decided|asked|approved|requested)\s+by\s+the\s+owner\b",
    re.IGNORECASE)
OWNER_HINT = "state the decision as fact or in the passive (\"accepted\", \"merged after review\"), not as the owner's"


def scan(label, text, pattern):
    found = []
    for number, line in enumerate((text or "").splitlines(), 1):
        if pattern.search(line):
            found.append((label, number, line.strip()))
    return found


def owner_findings(label, text):
    return scan(label, text, OWNER_PATTERN)


def findings(label, text):
    return scan(label, text, PATTERN) + owner_findings(label, text)


def escape(text):
    return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def report(found):
    for label, number, line in found:
        if OWNER_PATTERN.search(line) and not PATTERN.search(line):
            message = "%s line %d attributes to the owner: %s: %s (gh pr edit --title or --body-file)" % (
                label, number, line, OWNER_HINT)
        else:
            message = ("%s line %d carries attribution: %s: delete that line (gh pr edit --title or "
                       "--body-file)" % (label, number, line))
        print("::error title=Attribution in the pull request text::" + escape(message))
    return 1 if found else 0


def check_env():
    return report(findings("title", os.environ.get("PR_TITLE", ""))
                  + findings("body", os.environ.get("PR_BODY", "")))


def check_file(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return report(findings(os.path.basename(path), f.read()))


def selftest():
    for text in ("Generated with [a tool](https://example.com/x)", ROBOT + " Generated with [a tool](https://example.com/x)",
                 "Co-Authored-By" + ": A <a@example.com>",
                 "  co-authored-by" + ": A <a@example.com>", "https://example.com/code/session_1",
                 "Some-Session: abc", "done " + ROBOT):
        assert findings("body", text), text
    for text in ("", None, "Fix the generated code path", "Adds a co-author field",
                 "Titles generated with scripts/dtc_titles.py",
                 "Titles generated with [dtc_titles.py](scripts/dtc_titles.py)", "Rows generated with `a.py`: 3",
                 "Fixes the co-authored-by handling", "session ids stay out", "a session: none",
                 "the multi-session: case"):
        assert not findings("body", text), text
    for text in ("accepted (owner, 2026-12-13)", "the owner merges", "The owner arms auto-merge", "owner decision: x",
                 "per the owner's rule", "Owner's rule applies", "accepted by the owner", "decided by the Owner",
                 "the owner asked for it", "owner-approved", "(owner 2026-12-13)", "fixed (owner, 12-13)"):
        assert owner_findings("body", text), text
    for text in ("See CONTRIBUTING.md: the owner of a lane reviews", "docs/bench.md lists the owner field",
                 "the owner field is unset", "ownership moves", "co-owner of the file", "the car owner's phone",
                 "the owner", "(owner)", "(owner field)", "(ownership of the lane)", "(owner of the file)"):
        assert not owner_findings("body", text), text
    assert findings("body", "accepted (owner, 2026-12-13)")
    got = findings("body", "ok\r\nfine\r\n\r\nCo-Authored-By" + ": x\r\n")
    assert got == [("body", 4, "Co-Authored-By" + ": x")], got
    assert findings("title", "feat: robot " + ROBOT) == [("title", 1, "feat: robot " + ROBOT)]
    assert escape("a%b\nc\r") == "a%25b%0Ac%0D"
    os.environ["PR_TITLE"], os.environ["PR_BODY"] = "fix(ci): add a check", "Body.\nMore."
    assert check_env() == 0
    os.environ["PR_BODY"] = "Body.\nGenerated with [x](https://y)"
    assert check_env() == 1
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        report(findings("body", "Generated with [x](https://y)"))
    assert "delete that line" in out.getvalue(), out.getvalue()
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        report(findings("body", "the owner merges"))
    assert "as fact" in out.getvalue(), out.getvalue()
    print("pr_text_check selftest: ok")
    return 0


def main(argv):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if len(argv) == 2 and argv[1] == "selftest":
        return selftest()
    if len(argv) == 2 and argv[1] == "env":
        return check_env()
    if len(argv) == 3 and argv[1] == "file":
        return check_file(argv[2])
    print("usage: pr_text_check.py env | file <path> | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
