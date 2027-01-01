#!/usr/bin/env python3
"""Clang's syntax-only pass over a tree's compile database, with the warnings
that only Clang finds raised to errors, so a draft PR sees them without a
Clang build.

  check <build dir>     every core/, cli/ and surrogate/ entry of the build
                        dir's compile_commands.json compiled with
                        -fsyntax-only -Werror=unused-lambda-capture on top
                        of its own flags (in CI, with
                        HAVNE_WARNINGS_AS_ERRORS, -Wall -Wextra -Werror); exit 1
                        on a diagnostic, and when the database is missing or
                        holds no such entry
  check <build dir> --changed [<base>]
                        the same for the core, cli and surrogate sources
                        (with the local tree's flags: -Werror only when it
                        was configured with HAVNE_WARNINGS_AS_ERRORS)
                        changed since <base> (default: the merge base with
                        origin/main), working tree included; a header is not
                        compiled. For a push on a developer machine: it names
                        what it skips (no clang, no compile database, nothing
                        changed) and exits 0 then. Where the database holds
                        MSVC commands it compiles with the installed LLVM's
                        clang-cl, and it builds the database from the tree's
                        Ninja files when CMake exported none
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
LAUNCHERS = {"sccache", "ccache"}
SOURCE_ROOTS = re.compile(r"^(?:core|cli|surrogate)/")
DROPPED = {"-c", "-MD", "-MMD"}
DROPPED_WITH_ARG = {"-o", "-MF", "-MT", "-MQ"}


def argv_of(entry):
    argv = entry["arguments"] if "arguments" in entry else shlex.split(entry["command"], posix=os.name != "nt")
    for i, a in enumerate(argv[:8]):
        if Path(a.strip('"')).stem.lower() in LAUNCHERS:
            argv = argv[i + 1:]
            break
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


LLVM_DIRS = ["C:/Program Files/LLVM/bin", "C:/Program Files (x86)/LLVM/bin"]
COMPILE_RULE = re.compile(r"^rule (C(?:XX)?_COMPILER__\S+)$", re.M)
CL_OUTPUT = re.compile(r"[/-](?:Fo|Fd|Fe|Fp|FS$|showIncludes|MP|Zi$|Z7$|ZI$)")


def find_tool(name):
    found = shutil.which(name)
    if found:
        return found
    for d in LLVM_DIRS:
        for cand in (Path(d, name), Path(d, name + ".exe")):
            if cand.is_file():
                return str(cand)
    return None


def ninja_database(build):
    """compile_commands entries from the tree's Ninja files, for a tree CMake
    exported no database for (Ninja Multi-Config cannot)."""
    build = Path(build)
    cache = build / "CMakeCache.txt"
    if not cache.is_file():
        return None
    m = re.search(r"^CMAKE_MAKE_PROGRAM:[A-Z]*=(.*)$", cache.read_text(encoding="utf-8", errors="replace"), re.M)
    ninja = (m.group(1).strip() if m else "") or shutil.which("ninja")
    if not ninja or not (Path(ninja).is_file() or shutil.which(ninja)):
        return None
    config = next((c for c in ("RelWithDebInfo", "Release", "Debug") if (build / f"build-{c}.ninja").is_file()), None)
    top = f"build-{config}.ninja" if config else "build.ninja"
    rules_file = build / "CMakeFiles" / "rules.ninja"
    if not (build / top).is_file() or not rules_file.is_file():
        return None
    rules = COMPILE_RULE.findall(rules_file.read_text(encoding="utf-8"))
    if config:
        rules = [r for r in rules if r.endswith("_" + config)]
    if not rules:
        return None
    r = subprocess.run([ninja, "-f", top, "-t", "compdb", *rules], cwd=build, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    if r.returncode != 0:
        return None
    return json.loads(r.stdout)


def database(build):
    found = entries(build)
    if found is not None:
        return found
    found = ninja_database(build)
    if found is None:
        return None
    return [e for e in found if CHECKED.search(e["file"].replace("\\", "/"))]


def as_clang(argv, tool=find_tool):
    """argv with MSVC's cl swapped for clang-cl and its output options
    dropped; None when the compiler is cl and no clang-cl is installed."""
    if Path(argv[0]).stem.lower() != "cl":
        return argv
    clang_cl = tool("clang-cl")
    if not clang_cl:
        return None
    return [clang_cl, *[a for a in argv[1:] if not CL_OUTPUT.match(a)]]


def changed_sources(base, root="."):
    """core, cli and surrogate source files changed since base, as paths from
    the repository root; None when git cannot say."""
    def git(*a):
        r = subprocess.run(["git", "-C", root, "-c", "core.quotepath=off", *a], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        return r.stdout.splitlines() if r.returncode == 0 else None
    if not base:
        mb = git("merge-base", "HEAD", "origin/main")
        if not mb:
            return None
        base = mb[0]
    tracked = git("diff", "--name-only", "--no-renames", "--diff-filter=d", base, "--")
    untracked = git("ls-files", "--others", "--exclude-standard")
    if tracked is None or untracked is None:
        return None
    return sorted({f for f in tracked + untracked
                   if SOURCE_ROOTS.match(f) and f.endswith((".cpp", ".cc", ".cxx", ".c"))})


def same_file(entry, rel, root):
    path = Path(entry["file"])
    if not path.is_absolute():
        path = Path(entry["directory"]) / path
    try:
        return os.path.samefile(path, Path(root) / rel)
    except OSError:
        return False


def compile_one(entry):
    argv = as_clang(argv_of(entry))
    if argv is None:
        return entry["file"], 1, "no clang-cl to compile an MSVC command with"
    r = subprocess.run(argv, cwd=entry["directory"], capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return entry["file"], r.returncode, r.stdout + r.stderr


def refusal(entry):
    """the ::error line for a refused entry, naming -Werror only when the
    entry's own flags carry it (a tree configured with HAVNE_WARNINGS_AS_ERRORS,
    as CI's is)"""
    argv = argv_of(entry)
    flags = "the tree's -Werror, plus " if ("-Werror" in argv or "/WX" in argv or "-WX" in argv) else ""
    return f"::error file={entry['file']}::Clang refuses this file under {flags}-Werror=unused-lambda-capture"


def report(todo, results):
    bad = [(e, r) for e, r in zip(todo, results) if r[1] != 0]
    for e, (_, _, out) in bad:
        print(out[-4000:])
        print(refusal(e))
    return len(bad)


def check(build, workers=None):
    todo = entries(build)
    if not todo:
        print(f"::error::no core, cli or surrogate entry in {build}/compile_commands.json: nothing was checked")
        return 1
    with ThreadPoolExecutor(workers or os.cpu_count() or 2) as pool:
        results = list(pool.map(compile_one, todo))
    bad = report(todo, results)
    print(f"clang syntax: {len(results)} files, {bad} refused")
    return 1 if bad else 0


def check_changed(build, base=None, root="."):
    """Exit 0 and one line when it cannot run; 1 only on a refused file."""
    def skip(why):
        print(f"clang syntax: skipped, {why}")
        return 0
    if not find_tool("clang++") and not find_tool("clang-cl"):
        return skip("no clang found")
    files = changed_sources(base, root)
    if files is None:
        return skip("git cannot list the changed files")
    if not files:
        return skip("no core, cli or surrogate source changed")
    todo = database(build)
    if todo is None:
        return skip(f"no compile database for {build}")
    mine = [e for e in todo if any(same_file(e, f, root) for f in files)]
    if not mine:
        return skip("none of the changed files is in the compile database")
    if any(as_clang(argv_of(e)) is None for e in mine):
        return skip("the database holds MSVC commands and no clang-cl is installed")
    with ThreadPoolExecutor(os.cpu_count() or 2) as pool:
        results = list(pool.map(compile_one, mine))
    bad = report(mine, results)
    print(f"clang syntax: {len(results)} changed files, {bad} refused")
    return 1 if bad else 0


def selftest_changed():
    fails = []
    if as_clang(["g++", "-c"]) != ["g++", "-c"]:
        fails.append("as_clang must leave a non-cl compiler alone")
    got = as_clang(["cl.exe", "/c", "/Fofoo.obj", "/Fdfoo.pdb", "/MP", "a.cpp"], lambda n: "clang-cl")
    if got != ["clang-cl", "/c", "a.cpp"]:
        fails.append(f"as_clang cl: {got}")
    if as_clang(["cl.exe", "a.cpp"], lambda n: None) is not None:
        fails.append("as_clang without clang-cl must say so")
    for argv, named in ((["g++", "-Werror", "a.cpp"], True), (["cl", "/WX", "a.cpp"], True), (["g++", "a.cpp"], False)):
        if ("the tree's -Werror" in refusal({"file": "a.cpp", "arguments": argv})) != named:
            fails.append(f"refusal must name the tree's -Werror only when {argv} carries it")
    clang = find_tool("clang++")
    if not (clang and shutil.which("git")):
        return fails
    with tempfile.TemporaryDirectory() as d:
        def git(*a):
            return subprocess.run(["git", "-C", d, "-c", "user.name=t", "-c", "user.email=t@t", *a], check=True,
                                  capture_output=True, text=True).stdout.strip()
        git("init", "-q")
        if os.path.realpath(git("rev-parse", "--show-toplevel")) != os.path.realpath(d):
            return fails + ["the selftest's git commands must act on the scratch repository"]
        src = Path(d, "core", "src")
        src.mkdir(parents=True)
        (src / "old.cpp").write_text("int f(int n) { return [n]() { return 1; }(); }\n", encoding="utf-8")
        git("add", ".")
        git("commit", "-q", "-m", "a")
        base = git("rev-parse", "HEAD")
        (src / "bad.cpp").write_text("int g(int n) { return [n]() { return 1; }(); }\n", encoding="utf-8")
        (src / "good.cpp").write_text("int h(int n) { return [n]() { return n; }(); }\n", encoding="utf-8")
        db = [{"directory": d, "file": f"core/src/{n}.cpp",
               "arguments": [clang, "-std=c++17", "-c", f"core/src/{n}.cpp", "-o", "x.o"]}
              for n in ("old", "bad", "good")]
        Path(d, "compile_commands.json").write_text(json.dumps(db), encoding="utf-8")
        with contextlib_stdout():
            if changed_sources(base, d) != ["core/src/bad.cpp", "core/src/good.cpp"]:
                fails.append(f"changed_sources: {changed_sources(base, d)}")
            if check_changed(d, base, d) != 1:
                fails.append("a changed file with an unused lambda capture must fail")
            (src / "bad.cpp").unlink()
            if check_changed(d, base, d) != 0:
                fails.append("a changed clean file must pass, the unchanged old.cpp unchecked")
            (src / "good.cpp").unlink()
            if check_changed(d, base, d) != 0:
                fails.append("nothing changed must skip with exit 0")
    return fails


def selftest():
    saved = {k: os.environ.pop(k) for k in [k for k in os.environ if k.startswith("GIT_")]}
    try:
        return selftest_run()
    finally:
        os.environ.update(saved)


def selftest_run():
    fails = selftest_changed()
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
    if len(argv) in (4, 5) and argv[1] == "check" and argv[3] == "--changed":
        return check_changed(argv[2], argv[4] if len(argv) == 5 else None)
    print("usage: clang_syntax.py check <build dir> [--changed [<base>]] | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
