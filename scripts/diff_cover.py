#!/usr/bin/env python3
"""Changed-line coverage gate (ADR-0073's note of 2026-12-15).

  gcov <build dir> <out.json>        every compiled object's line counts
                                     (gcov's JSON), product files only
  judge <base> <head> <report>...    the changed product lines a report
        [--floor 90] [--warn-only]   measures; exit 1 when fewer than the
                                     floor's percent ran. A report is
                                     coverage.sh's cobertura .xml or a
                                     gcov .json from above
  selftest
"""
import argparse
import contextlib
import io
import json
import os
import posixpath
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from mut_gate import changed_lines, git  # noqa: E402

PRODUCT = re.compile(r"^(?:core|cli|app|surrogate)/.+\.(?:c|cc|cpp|h|hpp)$")
PATHSPECS = ["core", "cli", "app", "surrogate"]


def add(hits, path, line, count):
    if PRODUCT.match(path):
        per = hits.setdefault(path, {})
        per[line] = per.get(line, 0) + count


def from_gcov(text, root):
    hits, dec, i = {}, json.JSONDecoder(), 0
    while True:
        while i < len(text) and text[i].isspace():
            i += 1
        if i >= len(text):
            return hits
        doc, i = dec.raw_decode(text, i)
        cwd = doc.get("current_working_directory", root)
        for f in doc.get("files", []):
            path = posixpath.normpath(posixpath.join(cwd, f["file"]))
            rel = posixpath.relpath(path, root)
            for ln in f.get("lines", []):
                add(hits, rel, int(ln["line_number"]), int(ln["count"]))


def from_cobertura(text):
    hits = {}
    for cls in ET.fromstring(text).iter("class"):
        path = cls.get("filename", "").replace("\\", "/")
        for ln in cls.iter("line"):
            add(hits, path, int(ln.get("number")), int(ln.get("hits")))
    return hits


def merge(into, more):
    for path, per in more.items():
        for line, count in per.items():
            add(into, path, line, count)
    return into


def read_report(path):
    text = Path(path).read_text(encoding="utf-8")
    if path.endswith(".xml"):
        return from_cobertura(text)
    return {p: {int(k): v for k, v in per.items()} for p, per in json.loads(text).items()}


def spans(lines):
    out, start, prev = [], None, None
    for n in sorted(lines):
        if start is None:
            start = prev = n
        elif n == prev + 1:
            prev = n
        else:
            out.append(f"{start}-{prev}" if prev > start else str(start))
            start = prev = n
    if start is not None:
        out.append(f"{start}-{prev}" if prev > start else str(start))
    return ",".join(out)


def verdict(changed, hits):
    covered, coverable, missed = 0, 0, {}
    for path, lines in sorted(changed.items()):
        per = hits.get(path)
        if not PRODUCT.match(path) or per is None:
            continue
        measured = [n for n in lines if n in per]
        ran = [n for n in measured if per[n] > 0]
        coverable += len(measured)
        covered += len(ran)
        if len(ran) < len(measured):
            missed[path] = sorted(set(measured) - set(ran))
    return covered, coverable, missed


def gcov_cmd(a):
    root = os.getcwd()
    notes = sorted(str(p) for p in Path(a.build).resolve().rglob("*.gcno"))
    hits = {}
    for k in range(0, len(notes), 200):
        out = subprocess.run(["gcov", "--json-format", "--stdout", *notes[k:k + 200]],
                             capture_output=True, text=True, check=True, cwd=a.build, stdin=subprocess.DEVNULL)
        merge(hits, from_gcov(out.stdout, root))
    Path(a.out).write_text(json.dumps(hits), encoding="utf-8")
    print(f"{len(notes)} objects, {len(hits)} product files measured")
    return 0


def judge_cmd(a):
    if not a.reports:
        print("::error::no coverage report to judge the changed lines against")
        return 1
    hits = {}
    for r in a.reports:
        merge(hits, read_report(r))
    if not any(hits.values()):
        print(f"::{'warning' if a.warn_only else 'error'}::the coverage reports measure no line at all")
        return 0 if a.warn_only else 1
    diff = git("diff", "-U0", "--find-renames", a.base, a.head, "--", *PATHSPECS)
    covered, coverable, missed = verdict(changed_lines(diff), hits)
    level = "warning" if a.warn_only else "error"
    for path, lines in missed.items():
        print(f"::{level} file={path},line={lines[0]}::changed lines no test ran: {spans(lines)}")
    if coverable == 0:
        print("no changed product line is measured by these reports")
        return 0
    rate = 100.0 * covered / coverable
    print(f"changed product lines: {covered} of {coverable} ran ({rate:.1f}%), floor {a.floor}%")
    return 1 if rate < a.floor and not a.warn_only else 0


def selftest():
    root = "/w/havne"
    doc = {"current_working_directory": "/w/havne/build/core",
           "files": [{"file": "/w/havne/core/src/a.cpp", "lines": [
               {"line_number": 4, "count": 2}, {"line_number": 5, "count": 0},
               {"line_number": 6, "count": 0}, {"line_number": 9, "count": 1}]},
               {"file": "../../tests/t.cpp", "lines": [{"line_number": 1, "count": 0}]},
               {"file": "/usr/include/c++/vector", "lines": [{"line_number": 1, "count": 0}]}]}
    g = from_gcov(json.dumps(doc) + "\n" + json.dumps(doc), root)
    assert g == {"core/src/a.cpp": {4: 4, 5: 0, 6: 0, 9: 2}}, g
    xml = ('<coverage><packages><package><classes>'
           '<class filename="core\\src\\a.cpp"><lines><line number="5" hits="3"/></lines></class>'
           '<class filename="app/b.cpp"><lines><line number="1" hits="0"/></lines></class>'
           '<class filename="tests/c.cpp"><lines><line number="1" hits="0"/></lines></class>'
           '</classes></package></packages></coverage>')
    hits = merge(g, from_cobertura(xml))
    assert hits == {"core/src/a.cpp": {4: 4, 5: 3, 6: 0, 9: 2}, "app/b.cpp": {1: 0}}, hits
    changed = {"core/src/a.cpp": [4, 5, 6, 7], "app/b.cpp": [1], "core/src/new.cpp": [1, 2],
               "tests/c.cpp": [1]}
    assert verdict(changed, hits) == (2, 4, {"core/src/a.cpp": [6], "app/b.cpp": [1]})
    assert verdict({"docs/x.md": [1]}, hits) == (0, 0, {})
    assert spans([9, 3, 4, 5, 7]) == "3-5,7,9" and spans([]) == ""
    with tempfile.TemporaryDirectory() as d:
        empty = os.path.join(d, "empty.json")
        Path(empty).write_text("{}", encoding="utf-8")

        def judged(reports, warn_only=False):
            ns = argparse.Namespace(base="a", head="b", reports=reports, floor=90.0, warn_only=warn_only)
            with contextlib.redirect_stdout(io.StringIO()):
                return judge_cmd(ns)
        assert judged([]) == 1, "no report fails"
        assert judged([empty]) == 1, "a report that measures nothing fails"
        assert judged([empty], warn_only=True) == 0, "a report that measures nothing only warns"
        try:
            judged([os.path.join(d, "gone.json")])
        except FileNotFoundError:
            pass
        else:
            raise AssertionError("a missing report fails")
    print("diff_cover selftest: ok")
    return 0


def main(argv):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("gcov")
    g.add_argument("build")
    g.add_argument("out")
    j = sub.add_parser("judge")
    j.add_argument("base")
    j.add_argument("head")
    j.add_argument("reports", nargs="*")
    j.add_argument("--floor", type=float, default=90.0)
    j.add_argument("--warn-only", action="store_true")
    sub.add_parser("selftest")
    a = ap.parse_args(argv[1:])
    if a.cmd == "selftest":
        return selftest()
    return gcov_cmd(a) if a.cmd == "gcov" else judge_cmd(a)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
