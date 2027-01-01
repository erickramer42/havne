#!/usr/bin/env python3
"""Changed-line mutation gate for a safety pull request (ADR-0073).

  plan <base> <head> <plan.json> [--cap N]   the range's changed core lines,
                                             each with the ctest names that
                                             cite its file
  judge <plan.json> <out.json> [--warn-only] exit 1 on a surviving mutant, or
                                             when the plan has lines and
                                             none was judged; --warn-only
                                             makes each a warning, exit 0
  selftest
"""
import argparse
import contextlib
import io
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent))
import mut_lines  # noqa: E402

PRODUCT = re.compile(r"^core/src/.+\.(?:c|cc|cpp|h|hpp)$")
TEST_SOURCE = re.compile(r"^tests/.+\.(?:c|cc|cpp|h|hpp)$")
HUNK = re.compile(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,(\d+))? @@")
TESTING = re.compile(r"^\s*(?://+|\*|/\*+)\s*Testing:\s*(.*)$")
GOES_ON = re.compile(r"^\s*(?://+|\*)\s{2,}(\S.*)$")
CITED = re.compile(r"(?<![\w.])([A-Z][A-Za-z0-9_]*Test)(?:\.([A-Za-z0-9_]+))?")
MAP = Path(__file__).resolve().parent / "mut_suite_map.json"
MAP_CAP = 12
CONDITIONAL = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)$")
WINDOWS = re.compile(r"^\s*(!?)\s*(?:_WIN32|defined\s*\(\s*_WIN32\s*\))\s*$")
SUITE = re.compile(r"^\s*(?:TYPED_)?TEST(?:_F|_P)?\s*\(\s*(\w+)\s*,", re.M)


def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True, check=True,
                          encoding="utf-8", errors="replace", stdin=subprocess.DEVNULL).stdout


def changed_lines(diff):
    out, path = {}, None
    for line in diff.splitlines():
        if line.startswith("+++ "):
            name = line[4:]
            path = name[2:] if name.startswith("b/") else None
        elif path and (m := HUNK.match(line)):
            start, count = int(m.group(1)), int(m.group(2) or 1)
            out.setdefault(path, []).extend(range(start, start + count))
    return out


def testing_header(text):
    lines = text.splitlines()[:40]
    for i, line in enumerate(lines):
        if m := TESTING.match(line):
            parts = [m.group(1)]
            for more in lines[i + 1:]:
                if not (c := GOES_ON.match(more)):
                    break
                parts.append(c.group(1))
            return " ".join(parts)
    return ""


def cited(text):
    return [f"{s}.{c}" if c else s for s, c in CITED.findall(text)]


def suites(text):
    return SUITE.findall(text)


def includers(stem, tests):
    pat = re.compile(r'#\s*include\s*[<"](?:[\w/]*/)?' + re.escape(stem) + r'\.h[>"]')
    return [s for text in tests.values() if pat.search(text) for s in suites(text)]


def mapped(path, known=None):
    try:
        names = json.loads(MAP.read_text())[path]
    except (OSError, ValueError, KeyError):
        return []
    return [n for n in names if known is None or n in known][:MAP_CAP]


def file_cands(path, show, tests, changed_tests, suite_map=None):
    p = PurePosixPath(path)
    known = {s for text in tests.values() for s in suites(text)}
    names = list((suite_map or (lambda f: mapped(f, known)))(path))
    for own in dict.fromkeys([path, str(p.with_suffix(".h")), str(p.with_suffix(".cpp"))]):
        names += cited(testing_header(show(own)))
    for t in changed_tests:
        names += suites(tests.get(t, ""))
    if not names:
        names = includers(p.stem, tests)
    return sorted(dict.fromkeys(names))


def windows_only(text):
    out, stack = set(), []
    for n, line in enumerate(text, 1):
        m = CONDITIONAL.match(line)
        if not m:
            if any(s is True for s in stack):
                out.add(n)
        elif m.group(1) in ("if", "ifdef", "ifndef"):
            w = WINDOWS.match(m.group(2))
            stack.append((m.group(1) == "ifndef") == bool(w.group(1)) if w else None)
        elif m.group(1) == "else" and stack and stack[-1] is not None:
            stack[-1] = not stack[-1]
        elif m.group(1) == "elif" and stack:
            stack[-1] = None
        elif m.group(1) == "endif" and stack:
            stack.pop()
    return out


def build_plan(by_file, show, tests, changed_tests, cap, unbuilt=None):
    plan, over = [], []
    for path in sorted(by_file):
        if not PRODUCT.match(path):
            continue
        text = show(path).split("\n")
        cands = file_cands(path, show, tests, changed_tests)
        windows = windows_only(text)
        for ln in sorted(set(by_file[path])):
            if ln - 1 < len(text) and mut_lines.mutants_of(text[ln - 1].rstrip("\r")):
                entry = {"file": path, "line": ln, "cands": cands, "remaining": []}
                if ln in windows:
                    if unbuilt is not None:
                        unbuilt.append(entry)
                    continue
                (plan if len(plan) < cap else over).append(entry)
    return plan, over


def plan_cmd(a):
    def show(path):
        try:
            return git("show", f"{a.head}:{path}")
        except subprocess.CalledProcessError:
            return ""
    diff = git("diff", "-U0", "--find-renames", f"{a.base}...{a.head}", "--", "core/src", "tests")
    by_file = changed_lines(diff)
    tracked = git("ls-tree", "-r", "--name-only", a.head, "--", "tests").split()
    tests = {t: show(t) for t in tracked if TEST_SOURCE.match(t)}
    unbuilt = []
    plan, over = build_plan(by_file, show, tests, [f for f in by_file if TEST_SOURCE.match(f)], a.cap, unbuilt)
    with open(a.plan, "w") as fh:
        json.dump(plan, fh, indent=1)
    print(f"{len(plan)} changed core lines to mutate in {len({p['file'] for p in plan})} files")
    for path in sorted({p["file"] for p in unbuilt}):
        n = sum(p["file"] == path for p in unbuilt)
        print(f"::warning file={path}::{n} changed lines under #ifdef _WIN32: this Linux build compiles none of them, "
              "so no mutant of theirs is judged here")
    for p in over:
        print(f"::warning file={p['file']},line={p['line']}::past the gate's cap of {a.cap} lines: not mutated")
    return 0


def verdicts(plan, res):
    survived, unjudged = [], []
    for p in plan:
        e = res.get(f"{p['file']}:{p['line']}")
        if e is None:
            unjudged.append(p)
        elif e.get("mutant") and not e.get("cand_kills") and not e.get("timeouts"):
            survived.append((p, e))
    return survived, unjudged


def survival_reason(p, e):
    ran = e.get("cases_run", 0)
    if ran:
        return f"{ran} cases ran and passed"
    if p["cands"]:
        return "no registered case matches the names cited for this file: " + ", ".join(p["cands"])
    return "no case cites this file"


EQUIVALENTS = Path(__file__).resolve().parent / "mut_equivalents.json"


def file_lines(root, path):
    try:
        return (Path(root) / path).read_text(encoding="utf-8").splitlines()
    except OSError:
        return []


DEF = re.compile(r"^[A-Za-z_][^;{}=]*?([A-Za-z_~][\w:~]*)\s*\(")
NOT_DEF = ("return ", "if ", "if(", "for ", "for(", "while ", "while(", "switch ", "switch(", "else ",
           "catch ", "catch(", "do ", "do{", "try ", "try{", "namespace ", "class ", "struct ", "case ")


def brace_next(lines, i):
    """True when the next non-blank line after lines[i] is a lone "{"."""
    for t in lines[i + 1:]:
        if t.strip():
            return t.strip() == "{"
    return False


def enclosing(lines, n):
    """Name of the nearest function-looking line at or above line n (1-based).

    A line at column 0 counts as written; an indented one (a method in a class or namespace)
    counts only when it opens a body, with "{" at its end or alone on the next non-blank line
    (this repo's style), so an indented call is not mistaken for one.
    """
    for i in range(min(n, len(lines)) - 1, -1, -1):
        raw = lines[i]
        text = raw.strip()
        if raw[:1].isspace() and not text.endswith("{") and not brace_next(lines, i):
            continue
        m = DEF.match(text)
        if m and not text.startswith(NOT_DEF):
            return m.group(1).split("::")[-1]
    return None


def ambiguous_entries(entries, root):
    """Entries whose line text occurs more than once in the file and that name no anchor."""
    return [q for q in entries if not q.get("anchor")
            and sum(t.strip() == q["line"].strip() for t in file_lines(root, q["file"])) > 1]


def sort_survivors(survived, entries, root):
    real, listed = [], []
    for p, e in survived:
        lines = file_lines(root, p["file"])
        text = lines[p["line"] - 1].strip() if 0 < p["line"] <= len(lines) else None
        where = enclosing(lines, p["line"])
        hit = next((q for q in entries if q["file"] == p["file"] and q["line"].strip() == text
                    and (not q.get("anchor") or q["anchor"] == where)
                    and q["mutant"].strip() == (e["mutant"] or "").strip()), None)
        if hit:
            listed.append((p, e, hit))
        else:
            real.append((p, e))
    return real, listed


def stale_entries(entries, root):
    return [q for q in entries
            if q["line"].strip() not in (t.strip() for t in file_lines(root, q["file"]))]


def judge_cmd(a):
    plan = json.load(open(a.plan))
    entries = json.load(open(a.equivalents))
    root = a.root
    try:
        res = json.load(open(a.out))
    except FileNotFoundError:
        res = {}
    survived, unjudged = verdicts(plan, res)
    survived, listed = sort_survivors(survived, entries, root)
    stale = stale_entries(entries, root)
    vague = ambiguous_entries(entries, root)
    level = "warning" if a.warn_only else "error"
    for q in vague:
        print(f"::{level} file={q['file']}::ambiguous equivalent entry: its line occurs more than once; "
              f"add an \"anchor\" (enclosing function name): {q['line'].strip()}")
    for p, e, q in listed:
        print(f"equivalent (listed): {q['reason']} ({p['file']}:{p['line']}: {e['mutant']})")
    for q in stale:
        print(f"::{level} file={q['file']}::stale equivalent entry: remove it ({q['line'].strip()})")
    for p in unjudged:
        print(f"::warning file={p['file']},line={p['line']}::not judged inside the gate's time cap")
    for p, e in survived:
        why = survival_reason(p, e)
        print(f"::{level} file={p['file']},line={p['line']}::surviving mutant ({why}): {e['mutant']}")
        print(f"SURVIVED {p['file']}:{p['line']}: {e['mutant']}")
    print(f"{len(plan)} lines planned, {len(plan) - len(unjudged)} judged, "
          f"{len(unjudged)} unjudged, {len(survived)} survived, {len(listed)} listed equivalent")
    if plan and len(unjudged) == len(plan):
        print(f"::{level}::none of the {len(plan)} planned lines was judged: the shards' verdicts are missing")
        return 0 if a.warn_only else 1
    return 1 if (survived or stale or vague) and not a.warn_only else 0


def selftest():
    diff = ("+++ b/core/src/a.cpp\n@@ -3,0 +4,2 @@\n+x\n+y\n@@ -9 +11 @@\n-z\n+w\n"
            "+++ /dev/null\n@@ -1 +0,0 @@\n-gone\n")
    assert changed_lines(diff) == {"core/src/a.cpp": [4, 5, 11]}
    hdr = "#pragma once\n// Testing: UNIT: FooTest.Bar, BazTest (test_core),\n//   QuxTest\nint x;\n"
    assert cited(testing_header(hdr)) == ["FooTest.Bar", "BazTest", "QuxTest"]
    tests = {"tests/t.cpp": '#include "core/src/thing.h"\nTEST(ThingTest, A) {}\nTEST_F(OtherTest, B) {}\n'}
    assert includers("thing", tests) == ["ThingTest", "OtherTest"]
    src = {"core/src/thing.cpp": "int f() {\n    return a == b;\n}\n", "core/src/thing.h": ""}
    plan, over = build_plan({"core/src/thing.cpp": [1, 2, 3], "app/x.cpp": [1]},
                            lambda p: src.get(p, ""), tests, [], 5)
    assert [p["line"] for p in plan] == [2] and not over
    assert plan[0]["cands"] == ["OtherTest", "ThingTest"]
    ident = {"core/src/operation/operation_identity.cpp": ["SessionIdentityTest", "FlashTest"]}
    got = file_cands("core/src/operation/operation_identity.cpp", lambda p: "", {}, [], lambda f: ident.get(f, []))
    assert got == ["FlashTest", "SessionIdentityTest"]
    assert mapped("core/src/none.cpp") == []
    assert file_cands("core/src/none.cpp", lambda p: "", tests, [], lambda f: []) == []
    _, over = build_plan({"core/src/thing.cpp": [2]}, lambda p: src.get(p, ""), tests, [], 0)
    assert len(over) == 1
    win = ["int a;", "#ifdef _WIN32", "return a == b;", "#ifdef X", "return a > b;", "#endif", "#else",
           "return a != b;", "#endif", "#if defined(_WIN32)", "return a <= b;", "#endif", "#ifndef _WIN32",
           "return a < b;", "#endif"]
    assert windows_only(win) == {3, 5, 11}
    src["core/src/win.cpp"] = "\n".join(win)
    unbuilt = []
    plan, _ = build_plan({"core/src/win.cpp": [3, 5, 8, 11, 14]}, lambda p: src.get(p, ""), tests, [], 5, unbuilt)
    assert [p["line"] for p in plan] == [8, 14] and [p["line"] for p in unbuilt] == [3, 5, 11]
    neg = ["#ifndef _WIN32", "a", "#else", "b", "#endif", "#if !defined(_WIN32)", "c", "#else", "d", "#endif",
           "#ifdef _WIN32", "e", "#elif defined(X)", "f", "#else", "g", "#endif", "#if ! _WIN32", "h", "#elif _WIN32",
           "i", "#endif"]
    assert windows_only(neg) == {4, 9, 12}
    plan = [{"file": "f", "line": n, "cands": ["T"], "remaining": []} for n in (1, 2, 3, 4)]
    res = {"f:1": {"mutant": "m", "cand_kills": ["T.a"]}, "f:2": {"mutant": "m", "cand_kills": []},
           "f:3": {"mutant": None}}
    s, u = verdicts(plan, res)
    assert [p["line"] for p, _ in s] == [2] and [p["line"] for p in u] == [4]
    assert survival_reason(plan[1], {"mutant": "m", "cases_run": 3}) == "3 cases ran and passed"
    assert survival_reason(plan[1], {"mutant": "m", "cases_run": 0}).startswith("no registered case matches")
    assert survival_reason({"cands": []}, {"mutant": "m"}) == "no case cites this file"
    res["f:2"]["timeouts"] = ["T.b"]
    assert verdicts(plan, res)[0] == []
    with tempfile.TemporaryDirectory() as d:
        pf, of = os.path.join(d, "plan.json"), os.path.join(d, "out.json")

        ef = os.path.join(d, "eq.json")

        def judged(plan_, res_, entries=(), root=d, warn_only=False):
            json.dump(list(entries), open(ef, "w"))
            json.dump(plan_, open(pf, "w"))
            if res_ is not None:
                json.dump(res_, open(of, "w"))
            elif os.path.exists(of):
                os.remove(of)
            with contextlib.redirect_stdout(io.StringIO()):
                return judge_cmd(argparse.Namespace(plan=pf, out=of, equivalents=ef, root=root, warn_only=warn_only))
        assert judged(plan, None) == 1, "a plan with no verdicts fails"
        assert judged(plan, {}) == 1, "a plan none of whose lines was judged fails"
        assert judged(plan, {}, warn_only=True) == 0, "warn-only: a plan none of whose lines was judged warns"
        lives = {"f:2": {"mutant": "m", "cand_kills": []}}
        assert judged(plan, lives, warn_only=True) == 0, "warn-only: a surviving mutant warns"
        assert judged(plan, lives) == 1, "a surviving mutant fails"
        assert judged(plan, {"f:1": res["f:1"]}) == 0, "a line past the caps alone warns"
        assert judged([], None) == 0, "an empty plan passes"
        os.remove(pf)
        try:
            judge_cmd(argparse.Namespace(plan=pf, out=of, equivalents=ef, root=d, warn_only=False))
        except FileNotFoundError:
            pass
        else:
            raise AssertionError("a missing plan fails")
        (Path(d) / "f").write_text("a\n    if (i <= n)\n    if (i <= m)\n")
        one = [{"file": "f", "line": 2, "cands": ["T"], "remaining": []}]
        sv = {"f:2": {"mutant": "if (i < n)", "cand_kills": []}}
        eq = {"file": "f", "line": "if (i <= n)", "mutant": "if (i < n)", "reason": "bounded"}
        kill = {"f:2": {"mutant": "x", "cand_kills": ["T.a"]}}
        cases = [
            ("unlisted survivor fails", [], one, sv, 1),
            ("listed survivor passes", [eq], one, sv, 0),
            ("listed line changed fails", [dict(eq, line="if (i <= m)")], one, sv, 1),
            ("listed other mutation fails", [dict(eq, mutant="if (i > n)")], one, sv, 1),
            ("stale entry fails", [dict(eq, line="gone()")], one, kill, 1),
            ("entry for a missing file fails", [dict(eq, file="none")], one, kill, 1),
            ("live entry on a killed line passes", [eq], one, kill, 0),
        ]
        for name, ents, pl, rs, want in cases:
            assert judged(pl, rs, ents) == want, name
            assert judged(pl, rs, ents, warn_only=True) == 0, name + " (warn-only never fails)"
        (Path(d) / "f").write_text("int g() {\n    if (i <= n)\n}\nint h() {\n    if (i <= n)\n}\n")
        twin = {"file": "f", "line": "if (i <= n)", "mutant": "if (i < n)", "reason": "bounded"}
        at = lambda n: [{"file": "f", "line": n, "cands": ["T"], "remaining": []}]
        assert enclosing((Path(d) / "f").read_text().splitlines(), 5) == "h"
        assert judged(at(2), {"f:2": sv["f:2"]}, [twin]) == 1, "a twin line without an anchor fails"
        assert judged(at(2), {"f:2": sv["f:2"]}, [dict(twin, anchor="g")]) == 0, "an anchored twin passes"
        assert judged(at(5), {"f:5": sv["f:2"]}, [dict(twin, anchor="g")]) == 1, "the other twin stays masked-free"
        for empty in ("", None):
            assert judged(at(2), {"f:2": sv["f:2"]}, [dict(twin, anchor=empty)]) == 1, "an empty anchor is unanchored"
        (Path(d) / "f").write_text("class C {\n  void m() {\n    foo(x);\n    if (i <= n)\n  }\n};\n")
        assert enclosing((Path(d) / "f").read_text().splitlines(), 4) == "m", "an indented method is found"
        (Path(d) / "f").write_text("class C {\n  std::string own() const\n\n  {\n    foo(x);\n    if (i <= n)\n  }\n};\n")
        assert enclosing((Path(d) / "f").read_text().splitlines(), 6) == "own", "a brace on the next line counts"
        (Path(d) / "f").write_text("void k() {\n    foo(x);\n    bar(y);\n    if (i <= n)\n}\n")
        assert enclosing((Path(d) / "f").read_text().splitlines(), 4) == "k", "an indented call is not a definition"
    print("mut_gate selftest: ok")
    return 0


def main(argv):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("plan")
    p.add_argument("base")
    p.add_argument("head")
    p.add_argument("plan")
    p.add_argument("--cap", type=int, default=40)
    j = sub.add_parser("judge")
    j.add_argument("plan")
    j.add_argument("out")
    j.add_argument("--equivalents", default=str(EQUIVALENTS))
    j.add_argument("--root", default=".")
    j.add_argument("--warn-only", action="store_true")
    sub.add_parser("selftest")
    a = ap.parse_args(argv[1:])
    if a.cmd == "selftest":
        return selftest()
    return plan_cmd(a) if a.cmd == "plan" else judge_cmd(a)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
