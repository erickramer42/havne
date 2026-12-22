#!/usr/bin/env python3
"""Source-to-suite map for the mutation gate (ADR-0073's note of 2026-12-15).

  gen <build dir> <out.json> [--top N]   run each ctest suite alone in a
                                         --coverage build and record the
                                         core files it executes; keep, per
                                         file, the N suites that hit the
                                         most of its lines
  check <out.json> <root>                exit 1 on a suite the map lists
                                         that no test source defines, or
                                         a file it maps that the tree lacks
  selftest
"""
import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import diff_cover  # noqa: E402

CORE = re.compile(r"^core/src/")
TOP = 12
FLOOR = 5
SHARE = 0.05
SUITE = re.compile(r"^\s*(?:TYPED_)?TEST(?:_F|_P)?\s*\(\s*(\w+)\s*,", re.M)


def rank(per_suite, top):
    files = {}
    for suite, hits in per_suite.items():
        for path, n in hits.items():
            files.setdefault(path, []).append((-n, suite))
    out = {}
    for path, v in sorted(files.items()):
        floor = max(FLOOR, -min(v)[0] * SHARE)
        if keep := [s for n, s in sorted(v) if -n >= floor][:top]:
            out[path] = keep
    return out


def known_suites(root):
    known = set()
    for p in Path(root, "tests").rglob("*.cpp"):
        known.update(SUITE.findall(p.read_text(encoding="utf-8", errors="replace")))
    return known


def only_known(map_, known):
    out = {p: [s for s in v if s in known] for p, v in map_.items()}
    return {p: v for p, v in out.items() if v}


def stale(map_, root):
    return sorted({s for v in map_.values() for s in v} - known_suites(root))


def gone_files(map_, root):
    return sorted(f for f in map_ if not os.path.isfile(os.path.join(root, f)))


def suite_names(build):
    out = subprocess.run(["ctest", "-N"], cwd=build, capture_output=True, text=True, check=True, stdin=subprocess.DEVNULL).stdout
    names = re.findall(r"^\s*Test\s+#\d+:\s+(\S+)", out, re.M)
    return sorted({n.split(".")[0] for n in names})


def covered(build, root):
    gcda = [str(p) for p in Path(build).rglob("*.gcda")]
    lines = {}
    for i in range(0, len(gcda), 200):
        text = subprocess.run(["gcov", "--json-format", "--stdout", *gcda[i:i + 200]], cwd=build,
                              capture_output=True, text=True, check=True, stdin=subprocess.DEVNULL).stdout
        for path, found in diff_cover.from_gcov(text, root).items():
            if CORE.match(path):
                lines.setdefault(path, set()).update(n for n, c in found.items() if c > 0)
    return {p: len(v) for p, v in lines.items()}


def gen(a):
    build = Path(a.build).resolve()
    root = a.root or os.path.dirname(build)
    per = {}
    for suite in suite_names(build):
        for p in build.rglob("*.gcda"):
            p.unlink()
        subprocess.run(["ctest", "-R", f"^{suite}(\\.|$)", "-j4"], cwd=build, capture_output=True, stdin=subprocess.DEVNULL)
        per[suite] = covered(build, root)
    Path(a.out).write_text(json.dumps(rank(per, a.top), indent=1) + "\n")
    return 0


def selftest():
    per = {"AaTest": {"core/src/x.cpp": 3}, "BbTest": {"core/src/x.cpp": 9, "core/src/y.cpp": 1}}
    per["AaTest"]["core/src/x.cpp"] = 30
    per["BbTest"]["core/src/y.cpp"] = 2
    per["CcTest"] = {"core/src/x.cpp": 40, "core/src/y.cpp": 2, "core/src/z.cpp": 2}
    assert rank(per, 1) == {"core/src/x.cpp": ["CcTest"]}
    assert rank(per, 5) == {"core/src/x.cpp": ["CcTest", "AaTest", "BbTest"]}
    root = Path(__file__).resolve().parent.parent
    assert gone_files({"scripts/mut_suite_map.py": [], "core/src/none.cpp": []}, root) == ["core/src/none.cpp"]
    print("mut_suite_map selftest: ok")
    return 0


def main(argv):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("gen")
    g.add_argument("build")
    g.add_argument("out")
    g.add_argument("--top", type=int, default=TOP)
    g.add_argument("--root")
    c = sub.add_parser("check")
    c.add_argument("map")
    c.add_argument("root")
    sub.add_parser("selftest")
    a = ap.parse_args(argv[1:])
    if a.cmd == "check":
        map_ = json.load(open(a.map))
        gone = stale(map_, a.root)
        for name in gone:
            print(f"{a.map} lists {name}, which no test defines: regenerate it")
        files = gone_files(map_, a.root)
        for name in files:
            print(f"{a.map} maps {name}, which the tree lacks: regenerate it")
        return 1 if gone or files else 0
    return selftest() if a.cmd == "selftest" else gen(a)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
