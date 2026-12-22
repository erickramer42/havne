#!/usr/bin/env python3
"""Cited test names: a backticked `Suite.Case` in a committed .md names a test the tree defines.

  docs_lint.py lint [FILE...]   whole tree (tracked .md) or the given files; exit 1 on findings
  docs_lint.py message FILE...  commit message files (- for stdin): refuse owner attribution; exit 1 on findings
  docs_lint.py names            every known name, one per line
"""
import fnmatch
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

RECORDS = (
    "CHANGELOG.md", "docs/engineering-log.md", "docs/releases/", "docs/bench-sessions/20", "docs/adr/",
)
TEST_DEF_RE = re.compile(r"\bTEST(?:_F|_P)?\(\s*(\w+)\s*,\s*(\w+)\s*\)")
CTEST_NAME_RE = re.compile(r"\bNAME\s+([A-Z]\w*Test)\.([\w${}]+)")
CTEST_PROP_RE = re.compile(r"set_tests_properties\(\s*([A-Z]\w*Test)\.([\w${}]+)")
GOLDEN_RE = re.compile(r"\bapp_cli_golden\(\s*(\w+)")
CITED_RE = re.compile(r"\b([A-Z]\w*Test)\.(\w+)(\*?)")
ELIDED_RE = re.compile(r"^\.((?:[A-Z]|test_)\w*)(\*?)$")


def tracked():
    out = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True, text=True,
                         encoding="utf-8", errors="replace", stdin=subprocess.DEVNULL).stdout
    return out.splitlines()


def read(path):
    try:
        with open(os.path.join(ROOT, path), encoding="utf-8", errors="replace") as fh:
            return fh.read()
    except OSError:
        return ""


def stems(pattern, strip=""):
    return [re.sub("^" + strip, "", os.path.splitext(os.path.basename(p))[0])
            for p in glob.glob(os.path.join(ROOT, pattern))]


def known_tests():
    """Exact names and wildcard patterns (a `${...}` case), from the tree alone"""
    exact, patterns = set(), set()
    for p in tracked():
        if p.startswith("tests/") and p.endswith((".cpp", ".h", ".c")):
            for suite, case in TEST_DEF_RE.findall(read(p)):
                exact.add(f"{suite}.{case}")
        if os.path.basename(p) == "CMakeLists.txt" or p.endswith(".cmake"):
            text = read(p)
            for suite, case in CTEST_NAME_RE.findall(text) + CTEST_PROP_RE.findall(text):
                if "${" in case:
                    patterns.add(f"{suite}.{re.sub(r'\$\{[^}]*\}', '*', case)}")
                else:
                    exact.add(f"{suite}.{case}")
            for table in GOLDEN_RE.findall(text):
                exact.add(f"CliGoldenTest.{table}")
    for stem in stems("python/tests/test_*.py"):
        exact.add(f"PythonTest.{stem}")
    for stem in stems("tests/qml/tst_*.qml", "tst_"):
        exact.add(f"QmlTest.{stem}")
    return exact, patterns


def is_record(path):
    return path.startswith(RECORDS) or path in RECORDS


def is_fence(line):
    return line.lstrip().startswith(("```", "~~~"))


def exists(name, star, tests):
    exact, patterns = tests
    if star:
        return any(n.startswith(name) for n in exact) or any(
            fnmatch.fnmatchcase(name + "x", p) or p.startswith(name) for p in patterns)
    return name in exact or any(fnmatch.fnmatchcase(name, p) for p in patterns)


def check(text, tests):
    """Findings as (line, name). A span that is only `.Case` is read against the line's last suite"""
    suites = {n.split(".")[0] for n in tests[0]} | {p.split(".")[0] for p in tests[1]}
    found, fence = [], False
    for n, line in enumerate(text.splitlines(), 1):
        if is_fence(line):
            fence = not fence
            continue
        if fence or "Amended" in line:
            continue
        last = None
        for span in re.findall(r"`([^`]*)`", line):
            for m in CITED_RE.finditer(span):
                suite, case, star = m.groups()
                if suite not in suites:
                    continue
                last = suite
                if not exists(f"{suite}.{case}", star, tests):
                    found.append((n, f"{suite}.{case}{star}"))
            if span.strip() in suites:
                last = span.strip()
            m = ELIDED_RE.match(span.strip())
            if m and last:
                case, star = m.groups()
                if not exists(f"{last}.{case}", star, tests):
                    found.append((n, f"{last}.{case}{star}"))
    return found


def lint(paths):
    tests = known_tests()
    files = paths or [p for p in tracked() if p.endswith(".md") and not is_record(p)]
    count = 0
    for path in files:
        rel = os.path.relpath(path, ROOT).replace("\\", "/") if os.path.isabs(path) else path
        if not path.endswith(".md") or is_record(rel):
            continue
        full = path if os.path.isabs(path) or os.path.exists(path) else os.path.join(ROOT, path)
        try:
            with open(full, encoding="utf-8", errors="replace") as fh:
                text = fh.read()
        except OSError:
            continue
        for n, name in check(text, tests):
            count += 1
            print(f"{path}:{n}: unknown test: {name}")
    print(f"{count} unknown test name(s) in {len(files)} file(s)")
    return count


def message(paths):
    import importlib.util
    spec = importlib.util.spec_from_file_location("pr_text_check", os.path.join(ROOT, "scripts", "pr_text_check.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    count = 0
    for path in paths:
        text = sys.stdin.read() if path == "-" else read(path)
        for label, n, line in mod.owner_findings(path, text):
            count += 1
            print(f"{label}:{n}: attributes to the owner: {line}: {mod.OWNER_HINT}")
    return count


def main(argv):
    if argv[:1] == ["message"]:
        return 1 if message(argv[1:]) else 0
    if argv[:1] == ["lint"]:
        return 1 if lint(argv[1:]) else 0
    if argv[:1] == ["names"]:
        exact, patterns = known_tests()
        print("\n".join(sorted(exact | patterns)))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
