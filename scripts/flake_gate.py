#!/usr/bin/env python3
import fnmatch
import json
import os
import re
import subprocess
import sys

REPEAT = 20
FAILED = r"^\[  FAILED  \] ([\w/]+\.[\w/]+)"
MACRO = re.compile(r"^\s*(TEST|TEST_F|TEST_P)\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)", re.M)


def cases_in(text):
    marks = [(text.count("\n", 0, m.start()) + 1, m.group(1), m.group(2), m.group(3)) for m in MACRO.finditer(text)]
    return marks


def pattern(kind, suite, case):
    if kind == "TEST_P":
        return "*%s.%s/*" % (suite, case)
    return "%s.%s" % (suite, case)


def changed_cases(diff, read):
    out = set()
    path = None
    lines = {}
    for line in diff.splitlines():
        if line.startswith("+++ b/"):
            path = line[6:]
            lines.setdefault(path, set())
        elif line.startswith("+++ "):
            path = None
        elif line.startswith("@@") and path:
            m = re.match(r"@@ -\S+ \+(\d+)(?:,(\d+))? @@", line)
            start = int(m.group(1))
            count = int(m.group(2)) if m.group(2) is not None else 1
            lines[path].update(range(start, start + max(count, 1)))
    for path, touched in lines.items():
        if not touched or not re.search(r"(^|/)tests/.*\.cpp$", path):
            continue
        text = read(path)
        if text is None:
            continue
        marks = cases_in(text)
        total = text.count("\n") + 1
        for i, (first, kind, suite, case) in enumerate(marks):
            last = marks[i + 1][0] - 1 if i + 1 < len(marks) else total
            if any(first <= n <= last for n in touched):
                out.add(pattern(kind, suite, case))
    return sorted(out)


def listed(build, config):
    cmd = ["ctest", "--test-dir", build, "-N", "--show-only=json-v1"]
    if config != "-":
        cmd += ["-C", config]
    return json.loads(subprocess.run(cmd, check=True, capture_output=True, stdin=subprocess.DEVNULL).stdout)["tests"]


def modify(env, item):
    name, _, rest = item.partition("=")
    op, _, value = rest.partition(":")
    now = env.get(name, os.environ.get(name, ""))
    sep = os.pathsep if op.startswith("path_list") else ";"
    if op == "reset":
        env.pop(name, None)
    elif op == "set":
        env[name] = value
    elif op == "unset":
        env[name] = None
    elif op == "string_append":
        env[name] = (now or "") + value
    elif op == "string_prepend":
        env[name] = value + (now or "")
    elif op.endswith("_append"):
        env[name] = (now + sep if now else "") + value
    elif op.endswith("_prepend"):
        env[name] = value + (sep + now if now else "")


def environment(env):
    out = dict(os.environ)
    for k, v in env:
        if v is None:
            out.pop(k, None)
        else:
            out[k] = v
    return out


def plan(patterns, tests):
    groups = {}
    for t in tests:
        cmd = t.get("command") or []
        if not cmd or not any(a.startswith("--gtest_filter=") for a in cmd):
            continue
        if not any(fnmatch.fnmatchcase(t["name"], p) for p in patterns):
            continue
        env = {}
        cwd = None
        for prop in t.get("properties", []):
            if prop["name"] == "ENVIRONMENT":
                for item in prop["value"]:
                    k, _, v = item.partition("=")
                    env[k] = v
            elif prop["name"] == "ENVIRONMENT_MODIFICATION":
                for item in prop["value"]:
                    modify(env, item)
            elif prop["name"] == "WORKING_DIRECTORY":
                cwd = prop["value"]
        key = (cmd[0], cwd, tuple(sorted(env.items())))
        groups.setdefault(key, []).append(t["name"])
    return groups


def run(groups, repeat):
    bad = []
    for (exe, cwd, env), names in sorted(groups.items(), key=repr):
        cmd = [exe, "--gtest_filter=" + ":".join(names), "--gtest_repeat=%d" % repeat, "--gtest_shuffle"]
        print("flake gate: %s x%d: %s" % (os.path.basename(exe), repeat, " ".join(names)), flush=True)
        r = subprocess.run(cmd, cwd=cwd, env=environment(env), capture_output=True, text=True, stdin=subprocess.DEVNULL)
        if r.returncode != 0:
            failed = sorted(set(re.findall(FAILED, r.stdout, re.M)))
            print(r.stdout[-6000:])
            print(r.stderr[-2000:], file=sys.stderr)
            bad += failed or ["%s (exit %d)" % (os.path.basename(exe), r.returncode)]
    return sorted(set(bad))


def git_read(rev):
    def read(path):
        r = subprocess.run(["git", "show", "%s:%s" % (rev, path)], capture_output=True, text=True, encoding="utf-8", errors="replace", stdin=subprocess.DEVNULL)
        return r.stdout if r.returncode == 0 else None
    return read


def gate(base, head, build, config, repeat):
    diff = subprocess.run(["git", "diff", "-U0", "--no-color", base, head, "--", "tests"],
                          check=True, capture_output=True, text=True, encoding="utf-8", errors="replace", stdin=subprocess.DEVNULL).stdout
    patterns = changed_cases(diff, git_read(head))
    if not patterns:
        print("flake gate: no gtest case added or changed")
        return 0
    groups = plan(patterns, listed(build, config))
    if not groups:
        print("flake gate: %d changed case(s) match no ctest case on this leg: %s" % (len(patterns), " ".join(patterns)))
        return 0
    bad = run(groups, repeat)
    if bad:
        print("flake gate: failed under --gtest_repeat=%d --gtest_shuffle: %s" % (repeat, " ".join(bad)), file=sys.stderr)
        return 1
    print("flake gate: every changed case passed %d shuffled repeats" % repeat)
    return 0


def selftest():
    src = "int x;\nTEST(A, One) {\n  1;\n}\nTEST_F(B, Two) {\n  2;\n}\nTEST_P(C, Three) {\n  3;\n}\n"
    diff = ("+++ b/tests/a.cpp\n@@ -3,0 +3,1 @@\n+  1;\n@@ -8 +8 @@\n-  3;\n+  3;\n"
            "+++ b/core/x.cpp\n@@ -1 +1 @@\n+TEST(Z, Z)\n+++ /dev/null\n")
    assert changed_cases(diff, lambda p: src) == ["*C.Three/*", "A.One"], changed_cases(diff, lambda p: src)
    assert changed_cases("+++ b/tests/a.cpp\n@@ -1,2 +0,0 @@\n", lambda p: src) == []
    assert changed_cases("+++ b/tests/a.cpp\n@@ -1 +1 @@\n+int x;\n", lambda p: src) == []
    assert changed_cases("+++ b/tests/a.cpp\n@@ -3,2 +2,0 @@\n", lambda p: src) == ["A.One"]
    out = "[  FAILED  ] 1 test, listed below:\n[  FAILED  ] A.One\n[  FAILED  ] I/C.Three/0, where GetParam() = 1\n[  FAILED  ] 2 FAILED TESTS\n"
    assert sorted(set(re.findall(FAILED, out, re.M))) == ["A.One", "I/C.Three/0"]
    tests = [
        {"name": "A.One", "command": ["/b/t", "--gtest_filter=A.One"], "properties": [{"name": "ENVIRONMENT", "value": ["K=V"]}]},
        {"name": "C.Three/0", "command": ["/b/t", "--gtest_filter=C.Three/0"], "properties": [{"name": "ENVIRONMENT", "value": ["K=V"]}]},
        {"name": "A.Other", "command": ["/b/t", "--gtest_filter=A.Other"]},
        {"name": "PythonTest.X", "command": ["python", "-m", "pytest"]},
    ]
    groups = plan(["*C.Three/*", "A.One"], tests)
    assert list(groups.values()) == [["A.One", "C.Three/0"]], groups
    assert plan(["A.One"], [tests[3]]) == {}
    mod = [{"name": "A.One", "command": ["/b/t", "--gtest_filter=A.One"],
            "properties": [{"name": "ENVIRONMENT_MODIFICATION", "value": ["DLL=set:/b/f.so", "GONE=unset:"]}]}]
    (key, _), = plan(["A.One"], mod).items()
    assert dict(key[2]) == {"DLL": "/b/f.so", "GONE": None}, key
    assert "GONE" not in environment(key[2]) and environment(key[2])["DLL"] == "/b/f.so"
    print("flake_gate selftest: ok")
    return 0


def main(argv):
    if argv[1:] == ["selftest"]:
        return selftest()
    if len(argv) != 6 or argv[1] != "check":
        print("usage: flake_gate.py selftest | check <base> <head> <build-dir> <config|->", file=sys.stderr)
        return 2
    return gate(argv[2], argv[3], argv[4], argv[5], int(os.environ.get("FLAKE_GATE_REPEAT", REPEAT)))


if __name__ == "__main__":
    sys.exit(main(sys.argv))
