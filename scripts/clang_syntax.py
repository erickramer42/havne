#!/usr/bin/env python3
"""Clang's syntax-only pass over a tree's compile database, with the warnings
that only Clang finds raised to errors, so a draft PR sees them without a
Clang build.

  check <build dir>     every core/, cli/ and surrogate/ entry of the build
                        dir's compile_commands.json compiled with
                        -fsyntax-only -Werror=unused-lambda-capture; exit 1
                        on a diagnostic, and when the database is missing or
                        holds no such entry
  selftest
"""
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ERRORS = ["-fsyntax-only", "-Wunused-lambda-capture", "-Werror=unused-lambda-capture"]
CHECKED = re.compile(r"(?:^|/)(?:core|cli|surrogate)/")
DROPPED = {"-c", "-MD", "-MMD"}
DROPPED_WITH_ARG = {"-o", "-MF", "-MT", "-MQ"}


def argv_of(entry):
    argv = entry["arguments"] if "arguments" in entry else shlex.split(entry["command"], posix=os.name != "nt")
    out, skip = [], False
    for a in argv:
        if skip:
            skip = False
        elif a in DROPPED_WITH_ARG:
            skip = True
        elif a not in DROPPED:
            out.append(a)
    return out + ERRORS


def entries(build):
    db = Path(build) / "compile_commands.json"
    if not db.is_file():
        return None
    found = json.loads(db.read_text(encoding="utf-8"))
    return [e for e in found if CHECKED.search(e["file"].replace("\\", "/"))]


def compile_one(entry):
    r = subprocess.run(argv_of(entry), cwd=entry["directory"], capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return entry["file"], r.returncode, r.stdout + r.stderr


def check(build, workers=None):
    todo = entries(build)
    if not todo:
        print(f"::error::no core, cli or surrogate entry in {build}/compile_commands.json: nothing was checked")
        return 1
    with ThreadPoolExecutor(workers or os.cpu_count() or 2) as pool:
        results = list(pool.map(compile_one, todo))
    bad = [r for r in results if r[1] != 0]
    for name, _, out in bad:
        print(out[-4000:])
        print(f"::error file={name}::Clang refuses this file under -Werror=unused-lambda-capture")
    print(f"clang syntax: {len(results)} files, {len(bad)} refused")
    return 1 if bad else 0


def selftest():
    fails = []
    with tempfile.TemporaryDirectory() as d:
        entry = {"directory": d, "file": "core/src/a.cpp",
                 "command": "clang++ -std=c++17 -c a.cpp -o a.o -MD -MT a.o -MF a.d -DX=1"}
        got = argv_of(entry)
        if got != ["clang++", "-std=c++17", "a.cpp", "-DX=1"] + ERRORS:
            fails.append(f"argv_of: {got}")
        if argv_of({"arguments": ["c", "-c", "x.c"], "file": "x"}) != ["c", "x.c"] + ERRORS:
            fails.append("argv_of arguments form")
        with contextlib_stdout():
            if check(os.path.join(d, "none")) != 1:
                fails.append("a missing database must fail")
            Path(d, "compile_commands.json").write_text("[]", encoding="utf-8")
            if check(d) != 1:
                fails.append("an empty database must fail")
            other = [{"directory": d, "file": "tests/t.cpp", "command": "clang++ -c t.cpp"}]
            Path(d, "compile_commands.json").write_text(json.dumps(other), encoding="utf-8")
            if check(d) != 1:
                fails.append("a database with no checked entry must fail")
        clang = shutil.which("clang++")
        if clang:
            src = Path(d, "core", "src")
            src.mkdir(parents=True)
            for name, body, want in (("bad.cpp", "int f(int n) { return [n]() { return 1; }(); }\n", 1),
                                     ("good.cpp", "int f(int n) { return [n]() { return n; }(); }\n", 0)):
                (src / name).write_text(body, encoding="utf-8")
                db = [{"directory": d, "file": f"core/src/{name}",
                       "arguments": [clang, "-std=c++17", "-c", f"core/src/{name}", "-o", "x.o"]}]
                Path(d, "compile_commands.json").write_text(json.dumps(db), encoding="utf-8")
                with contextlib_stdout():
                    if check(d, 1) != want:
                        fails.append(f"{name}: want exit {want}")
    for f in fails:
        print("FAIL", f)
    print("clang_syntax selftest:", "failed" if fails else "ok")
    return 1 if fails else 0


class contextlib_stdout:
    def __enter__(self):
        self.keep, sys.stdout = sys.stdout, open(os.devnull, "w")

    def __exit__(self, *exc):
        sys.stdout.close()
        sys.stdout = self.keep


def main(argv):
    if argv[1:] == ["selftest"]:
        return selftest()
    if len(argv) == 3 and argv[1] == "check":
        return check(argv[2])
    print("usage: clang_syntax.py check <build dir> | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
