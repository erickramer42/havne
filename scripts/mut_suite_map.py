#!/usr/bin/env python3
"""Source-to-suite map for the mutation gate (ADR-0073's note of 2026-12-15).

  gen <build dir> <out.json> [--top N]   run each ctest suite alone in a
                                         --coverage build and record the
                                         core files it executes; keep, per
                                         file, the N suites that hit the
                                         most of its lines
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


def rank(per_suite, top):
    files = {}
    for suite, hits in per_suite.items():
        for path, n in hits.items():
            files.setdefault(path, []).append((-n, suite))
    return {p: [s for _, s in sorted(v)[:top]] for p, v in sorted(files.items())}


def suite_names(build):
    out = subprocess.run(["ctest", "-N"], cwd=build, capture_output=True, text=True, check=True).stdout
    names = re.findall(r"^\s*Test\s+#\d+:\s+(\S+)", out, re.M)
    return sorted({n.split(".")[0] for n in names})


def covered(build, root):
    gcda = [str(p) for p in Path(build).rglob("*.gcda")]
    hits = {}
    for i in range(0, len(gcda), 200):
        text = subprocess.run(["gcov", "--json-format", "--stdout", *gcda[i:i + 200]], cwd=build,
                              capture_output=True, text=True, check=True).stdout
        for path, lines in diff_cover.from_gcov(text, root).items():
            if CORE.match(path):
                hits[path] = hits.get(path, 0) + sum(1 for c in lines.values() if c > 0)
    return hits


def gen(a):
    build = Path(a.build).resolve()
    root = a.root or os.path.dirname(build)
    per = {}
    for suite in suite_names(build):
        for p in build.rglob("*.gcda"):
            p.unlink()
        subprocess.run(["ctest", "-R", f"^{suite}(\\.|$)", "-j4"], cwd=build, capture_output=True)
        per[suite] = covered(build, root)
    Path(a.out).write_text(json.dumps(rank(per, a.top), indent=1) + "\n")
    return 0


def selftest():
    per = {"AaTest": {"core/src/x.cpp": 3}, "BbTest": {"core/src/x.cpp": 9, "core/src/y.cpp": 1}}
    assert rank(per, 1) == {"core/src/x.cpp": ["BbTest"], "core/src/y.cpp": ["BbTest"]}
    assert rank(per, 5)["core/src/x.cpp"] == ["BbTest", "AaTest"]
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
    sub.add_parser("selftest")
    a = ap.parse_args(argv[1:])
    return selftest() if a.cmd == "selftest" else gen(a)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
