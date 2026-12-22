#!/usr/bin/env python3
"""MSVC include dependencies of Ninja trees that share one sccache.

  run <source-root> <command...>   compiler launcher: runs the command and
                                   rewrites other checkouts' paths in its
                                   stdout to <source-root>
  check <tree> [--config C]        exit 1 when a recorded dependency lies in
                                   another checkout
  purge <tree> [--config C]        delete the objects check would name
  selftest
"""
import os
import re
import subprocess
import sys
import tempfile


def native(path):
    return os.path.normcase(os.path.abspath(path))


def checkout_roots(anywhere):
    out = subprocess.run(["git", "-C", anywhere, "worktree", "list", "--porcelain"],
                         capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
    return [native(line[9:]) for line in out.splitlines() if line.startswith("worktree ")]


def rewriter(own, roots):
    own_n = native(own)
    roots = sorted({own_n, *(native(r) for r in roots)}, key=len, reverse=True)
    sep = r"[\\/]"
    alts = "|".join(sep.join(re.escape(p) for p in re.split(r"[\\/]", r)) for r in roots)
    pattern = re.compile(r"(?:%s)(?=[\\/])" % alts, re.IGNORECASE)
    own_text = os.path.abspath(own)

    def rewrite(text):
        return pattern.sub(lambda m: own_text, text)

    return rewrite


def launcher(own, command):
    env_roots = os.environ.get("SCCACHE_BASEDIRS", "")
    roots = [r for r in env_roots.split(";") if r] or checkout_roots(own)
    rewrite = rewriter(own, roots)
    done = subprocess.run(command, stdout=subprocess.PIPE, stdin=subprocess.DEVNULL)
    text = done.stdout.decode("latin-1")
    sys.stdout.buffer.write(rewrite(text).encode("latin-1"))
    sys.stdout.buffer.flush()
    return done.returncode


def cache_value(tree, name):
    with open(os.path.join(tree, "CMakeCache.txt"), encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"%s:[A-Z]+=(.*)" % re.escape(name), line)
            if m:
                return m.group(1).strip()
    return ""


def parse_deps(text):
    deps, obj = {}, None
    for line in text.splitlines():
        if line.startswith("    "):
            if obj is not None:
                deps[obj].append(line.strip())
        elif ": #deps" in line:
            obj = line.split(": #deps")[0]
            deps[obj] = []
    return deps


def foreign_objects(tree, deps, own, roots):
    own_n = native(own)
    roots = sorted({own_n, *roots}, key=len, reverse=True)
    found = {}
    for obj, paths in deps.items():
        for p in paths:
            full = native(os.path.join(tree, p))
            owner = next((r for r in roots if full == r or full.startswith(r + os.sep)), None)
            if owner is not None and owner != own_n:
                found[obj] = p
                break
    return found


def tree_offenders(tree, config):
    if not cache_value(tree, "CMAKE_GENERATOR").startswith("Ninja"):
        return {}
    own = cache_value(tree, "CMAKE_HOME_DIRECTORY")
    ninja = cache_value(tree, "CMAKE_MAKE_PROGRAM")
    out = subprocess.run([ninja, "-C", tree, "-f", "build-%s.ninja" % config, "-t", "deps"],
                         capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL).stdout
    return foreign_objects(tree, parse_deps(out), own, checkout_roots(own))


def tree_command(verb, args):
    tree = os.path.abspath(args[0])
    config = args[args.index("--config") + 1] if "--config" in args else "Release"
    bad = tree_offenders(tree, config)
    if verb == "purge":
        for obj in bad:
            try:
                os.remove(os.path.join(tree, obj))
            except FileNotFoundError:
                pass
        if bad:
            print("ninja_deps: removed %d objects that depend on another checkout's headers" % len(bad))
        return 0
    for obj, dep in list(bad.items())[:5]:
        print("ninja_deps: %s depends on %s" % (obj, dep))
    return 1 if bad else 0


def selftest():
    with tempfile.TemporaryDirectory() as tmp:
        main = os.path.join(tmp, "main")
        a, b = os.path.join(main, "wt", "a"), os.path.join(main, "wt", "ab")
        roots = [main, a, b]
        rw = rewriter(b, roots)
        want = os.path.join(b, "core", "x.h")
        cases = [
            (os.path.join(a, "core", "x.h"), want),
            (os.path.join(main.upper(), "core", "x.h"), want),
            (os.path.join(a, "core", "x.h").replace("\\", "/"), b + "/core/x.h"),
            (os.path.join(b, "core", "x.h"), want),
            (os.path.join(tmp, "elsewhere", "x.h"), os.path.join(tmp, "elsewhere", "x.h")),
        ]
        for text, expect in cases:
            got = rw("Note: including file: " + text)
            assert got == "Note: including file: " + expect, (text, got)
        deps = parse_deps("t/x.obj: #deps 2, deps mtime 1 (VALID)\n    ../core/x.h\n"
                          "    ../wt/a/core/y.h\nt/y.obj: #deps 1, deps mtime 1 (VALID)\n    ../core/x.h\n")
        tree = os.path.join(main, "build")
        bad = foreign_objects(tree, deps, main, [native(main), native(a)])
        assert list(bad) == ["t/x.obj"], bad
    print("ninja_deps selftest ok")
    return 0


def main(argv):
    verb = argv[1] if len(argv) > 1 else ""
    if verb == "run" and len(argv) > 3:
        return launcher(argv[2], argv[3:])
    if verb in ("check", "purge") and len(argv) > 2:
        return tree_command(verb, argv[2:])
    if verb == "selftest":
        return selftest()
    sys.stderr.write(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
