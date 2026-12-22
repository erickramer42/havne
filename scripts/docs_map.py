#!/usr/bin/env python3
"""The docs map (scripts/docs_map.json): which doc each user-visible path is described in.

  python3 -P scripts/docs_map.py lint                     the map's docs and anchors exist, every surface is mapped
  python3 -P scripts/docs_map.py check <base> <head>      a mapped path changed without its doc (PR_BODY may waive)
  python3 -P scripts/docs_map.py gaps [--baseline FILE] [--write]
  python3 -P scripts/docs_map.py selftest
"""
import fnmatch
import importlib.util
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MAP = os.path.join(HERE, "docs_map.json")
BASELINE = os.path.join(HERE, "docs-gaps-baseline.txt")
WAIVER = re.compile(r"^\s*Docs:\s*none\s*\((?P<why>[^)]*\S[^)]*)\)\s*$", re.MULTILINE)
PUBLIC_HEADERS = ("conditions.h", "core.h", "dump.h", "j2534.h", "j2534_ptypes.h")
HINT = ("update the doc in the same pull request, or say why none is needed with a line "
        "`Docs: none (<why>)` in the pull request body")


def load_module(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def read(path):
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def load_map(path=MAP):
    return json.loads(read(path))["entries"]


def tracked():
    out = subprocess.run(["git", "ls-files", "-z"], stdout=subprocess.PIPE, check=True, stdin=subprocess.DEVNULL).stdout
    return [p for p in out.decode("utf-8", "surrogateescape").split("\0") if p]


def matches(path, patterns):
    return any(fnmatch.fnmatchcase(path, p) for p in patterns)


def doc_file(target):
    return target.split("#", 1)[0]


def schemes(text):
    return sorted(set(re.findall(r'\{"([a-z0-9]+://)"', text)))


def subcommands(text):
    found = set(re.findall(r'\{"([a-z-]+)",\s*cmd_', text))
    found.update(re.findall(r'command == "([a-z][a-z-]*)"', text))
    found.discard("stream")
    return sorted("havne-cli " + c for c in found | {"stream"})


def surfaces(files):
    names = schemes(read("core/src/uri_profile.cpp")) + subcommands(read("cli/main.cpp"))
    paths = ["core/include/ecuio/" + h for h in PUBLIC_HEADERS]
    paths += [p for p in files if re.fullmatch(r"app/qml/[A-Za-z]+Page\.qml", p) or
              re.fullmatch(r"schema/[a-z-]+\.schema\.json", p)]
    return names, sorted(paths)


def lint_entries(entries, files, anchors_of):
    fails = []
    for i, entry in enumerate(entries):
        if not entry.get("paths") or not entry.get("docs"):
            fails.append(f"entry {i}: needs paths and docs")
        for pattern in entry.get("paths", []):
            if not any(fnmatch.fnmatchcase(f, pattern) for f in files):
                fails.append(f"entry {i}: {pattern} matches no tracked file: fix or drop it")
        for target in entry.get("docs", []):
            doc, _, anchor = target.partition("#")
            hits = [f for f in files if fnmatch.fnmatchcase(f, doc)]
            if not hits:
                fails.append(f"entry {i}: {doc} is no tracked file")
            elif anchor and anchor not in anchors_of(hits[0]):
                fails.append(f"entry {i}: {doc} has no heading #{anchor}")
    return fails


def lint_coverage(entries, names, paths):
    covered = {c for e in entries for c in e.get("covers", [])}
    fails = [f"{n} is in no entry's covers: map it to its doc" for n in names if n not in covered]
    fails += [f"{p} is in no entry's paths: map it to its doc" for p in paths
              if not any(matches(p, e["paths"]) for e in entries)]
    return fails


def lint():
    files = tracked()
    docs_only = load_module("docs_only")
    entries = load_map()
    fails = lint_entries(entries, files, lambda f: docs_only.anchors(read(f)))
    fails += lint_coverage(entries, *surfaces(files))
    for line in fails:
        print("FAIL docs map:", line, file=sys.stderr)
    print(f"docs map: {len(entries)} entries, {len(fails)} problem(s)")
    return 1 if fails else 0


def missing_docs(entries, changed):
    """(entry's docs, the changed paths it maps) for each entry touched without any of its docs"""
    out = []
    for entry in entries:
        hit = sorted(p for p in changed if matches(p, entry["paths"]))
        docs = [doc_file(d) for d in entry["docs"]]
        if hit and not any(matches(p, docs) for p in changed):
            out.append((entry["docs"], hit))
    return out


def waiver(body):
    found = WAIVER.search(body or "")
    return found.group("why").strip() if found else None


def changed_paths(base, head):
    out = subprocess.run(["git", "diff", "--name-only", "-z", "--no-renames", f"{base}...{head}"],
                         stdout=subprocess.PIPE, check=True, stdin=subprocess.DEVNULL).stdout
    return [p for p in out.decode("utf-8", "surrogateescape").split("\0") if p]


def check(base, head, body):
    missing = missing_docs(load_map(), changed_paths(base, head))
    why = waiver(body)
    for docs, hit in missing:
        line = f"{', '.join(hit[:3])}{' ...' if len(hit) > 3 else ''} changed; its doc is {' or '.join(docs)}"
        if why:
            print(f"waived ({why}): {line}")
        else:
            print(f"::error title=A change without its doc::{line}: {HINT}")
    return 1 if missing and not why else 0


def main(argv):
    command = argv[0] if argv else ""
    if command == "lint" and len(argv) == 1:
        return lint()
    if command == "check" and len(argv) == 3:
        return check(argv[1], argv[2], os.environ.get("PR_BODY", ""))
    if command == "gaps":
        return load_module("docs_gaps").main(argv[1:], BASELINE, sys.modules[__name__])
    if command == "selftest" and len(argv) == 1:
        return load_module("docs_map_selftest").run(sys.modules[__name__])
    print(__doc__.strip(), file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
