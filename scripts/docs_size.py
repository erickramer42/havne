# File/layer: scripts/docs_size.py | Python 3.8+, no packages
# Testing: UNIT, its own self-test, run with the check by ci.yml's scope
#          job on every event
#
# The cap on committed Markdown: at most FILES tracked .md files and LINES
# lines in each, CHANGELOG.md included. third_party/ is exempt. A cap, not a
# ratchet: a file past it is cut or merged, never listed.
#
#   python3 -P scripts/docs_size.py check
#   python3 -P scripts/docs_size.py selftest

import subprocess
import sys

FILES = 43
LINES = 300
GUIDE_LINES = 500
GUIDES = "docs/guides/"
EXEMPT = ("third_party/", "docs/reference/")


def counted(path):
    return path.endswith(".md") and not path.startswith(EXEMPT)


def cap(path):
    return GUIDE_LINES if path.startswith(GUIDES) else LINES


def judge(sizes):
    """Failures for {path: lines}, each naming its fix"""
    paths = sorted(p for p in sizes if counted(p))
    fails = []
    if len(paths) > FILES:
        fails.append(f"{len(paths)} Markdown files, the cap is {FILES}: merge or delete files")
    for path in paths:
        if sizes[path] > cap(path):
            fails.append(f"{path}: {sizes[path]} lines, the cap is {cap(path)}: cut it or split by purpose")
    return fails


def tracked_sizes():
    listed = subprocess.run(["git", "ls-files", "-z", "--", "*.md"], stdout=subprocess.PIPE, check=True, stdin=subprocess.DEVNULL)
    sizes = {}
    for path in listed.stdout.decode("utf-8", "surrogateescape").split("\0"):
        if counted(path):
            with open(path, "rb") as handle:
                sizes[path] = handle.read().count(b"\n")
    return sizes


def selftest():
    fails = []

    def check(what, got, want):
        if got != want:
            fails.append(f"{what}: got {got!r}, want {want!r}")

    check("empty", judge({}), [])
    check("at the caps", judge({f"d/{i}.md": LINES for i in range(FILES)}), [])
    check("one file too many", len(judge({f"d/{i}.md": 1 for i in range(FILES + 1)})), 1)
    check("one line too many", judge({"CHANGELOG.md": LINES + 1}),
          [f"CHANGELOG.md: {LINES + 1} lines, the cap is {LINES}: cut it or split by purpose"])
    check("guides at their cap", judge({"docs/guides/a.md": GUIDE_LINES}), [])
    check("guide one line too many", judge({"docs/guides/a.md": GUIDE_LINES + 1}),
          [f"docs/guides/a.md: {GUIDE_LINES + 1} lines, the cap is {GUIDE_LINES}: cut it or split by purpose"])
    check("elsewhere keeps 300", len(judge({"docs/a.md": LINES + 1, "docs/guides.md": LINES + 1})), 2)
    check("third_party is exempt", judge({"third_party/wamr/README.md": 5000}), [])
    check("generated pages are exempt", judge({"docs/reference/cli.md": 5000}), [])
    check("not Markdown", judge({"docs/a.txt": 5000, "docs/a.mdx": 5000}), [])
    many = {f"third_party/{i}.md": 1 for i in range(FILES + 1)}
    check("third_party adds no files", judge(many), [])
    for line in fails:
        print("FAIL", line, file=sys.stderr)
    print(f"docs_size selftest: {len(fails)} failure(s)")
    return 1 if fails else 0


def main(argv):
    command = argv[1] if len(argv) == 2 else ""
    if command == "selftest":
        return selftest()
    if command == "check":
        sizes = tracked_sizes()
        fails = judge(sizes)
        for line in fails:
            print("FAIL", line, file=sys.stderr)
        print(f"docs size: {len(sizes)} Markdown files, {sum(sizes.values())} lines, {len(fails)} problem(s)")
        return 1 if fails else 0
    print("usage: docs_size.py check | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
