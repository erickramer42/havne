#!/usr/bin/env python3
import contextlib
import io
import os
import re
import sys

VENDOR = "cla" + "ude"
PATTERN = re.compile(
    r"generated with \[" + VENDOR + r" code\]\(|\]\(https?://(?:www\.)?" + VENDOR + r"\.(?:com|ai/code)|^\s*co-authored-by\s*:|\.ai/code/session|^\s*[\w.-]*-session\s*:|\U0001F916",
    re.IGNORECASE)


def findings(label, text):
    found = []
    for number, line in enumerate((text or "").splitlines(), 1):
        if PATTERN.search(line):
            found.append((label, number, line.strip()))
    return found


def escape(text):
    return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def report(found):
    for label, number, line in found:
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
    for text in ("Generated with [" + VENDOR.title() + " Code](https://" + VENDOR + ".com/code)",
                 "see [it](https://" + VENDOR + ".ai/code/x)", "Co-Authored-By" + ": A <a@example.com>",
                 "  co-authored-by" + ": A <a@example.com>", "https://example.ai/code/session_1",
                 "Some-Session: abc", "done \U0001F916"):
        assert findings("body", text), text
    for text in ("", None, "Fix the generated code path", "Adds a co-author field",
                 "Titles generated with scripts/dtc_titles.py",
                 "Titles generated with [dtc_titles.py](scripts/dtc_titles.py)", "Rows generated with `a.py`: 3",
                 "Fixes the co-authored-by handling", "session ids stay out", "a session: none",
                 "the multi-session: case"):
        assert not findings("body", text), text
    got = findings("body", "ok\r\nfine\r\n\r\nCo-Authored-By" + ": x\r\n")
    assert got == [("body", 4, "Co-Authored-By" + ": x")], got
    assert findings("title", "feat: robot \U0001F916") == [("title", 1, "feat: robot \U0001F916")]
    assert escape("a%b\nc\r") == "a%25b%0Ac%0D"
    os.environ["PR_TITLE"], os.environ["PR_BODY"] = "fix(ci): add a check", "Body.\nMore."
    assert check_env() == 0
    os.environ["PR_BODY"] = "Body.\nGenerated with [" + VENDOR + " Code](y)"
    assert check_env() == 1
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        report(findings("body", "Generated with [" + VENDOR + " Code](y)"))
    assert "delete that line" in out.getvalue(), out.getvalue()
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
