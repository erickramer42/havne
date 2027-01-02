#!/usr/bin/env python3
import argparse
import contextlib
import io
import os
import re
import subprocess
import sys
import tempfile
import tokenize

C_LIKE = (".cpp", ".h", ".c", ".qml", ".js")
HASH_LIKE = (".sh", ".cmake")
EXEMPT_PREFIX = ("third_party/", "tests/data/", "tests/fixtures/", "tests/golden/", "Testing/", "build")
EXEMPT_FILES = {
    "python/havne/_ecuio.py",
    "core/src/dtc_titles_table.h",
    "core/src/vin_wmi_table.h",
}
GENERATED = re.compile(r"DO NOT EDIT|@generated|[Gg]enerated by")
DIRECTIVE = re.compile(
    r"^(NOLINT\w*|clang-format\b|clang-tidy\b|qmllint\b|noqa\b|type:\s*ignore|pragma\b|SPDX-|trap:"
    r"|pylint:|pyright:|mypy:|fmt:\s*(off|on|skip)|shellcheck\b|cmake-format\b|cmake_format\b"
    r"|LCOV_EXCL|GCOVR_EXCL|coding[:=]|nosec\b|IWYU\b|vim:|-\*-|!)"
)
ADVICE = ("say it in code: a name, a type, a static_assert or a test; "
          "a real trap is one `// trap:` line (`# trap:` in hash languages)")
RAW_OPEN = re.compile(r'R"([^()\\ ]{0,16})\(')


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, stdin=subprocess.DEVNULL).stdout


def kind(path):
    name = path.rsplit("/", 1)[-1]
    if path in EXEMPT_FILES or path.startswith(EXEMPT_PREFIX):
        return None
    if name == "CMakeLists.txt" or name.endswith(HASH_LIKE):
        return "hash"
    if name.endswith(C_LIKE):
        return "c"
    if name.endswith(".py"):
        return "py"
    return None


def scan_c(text):
    out, i, n, line = [], 0, len(text), 1
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            i += 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append((line, text[i + 2:j].strip()))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j
            for k, part in enumerate(text[i + 2:j].split("\n")):
                out.append((line + k, part.strip().lstrip("*").strip()))
            line += text.count("\n", i, j)
            i = j + 2
        elif c == "R" and text.startswith('R"', i) and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")):
            m = RAW_OPEN.match(text, i)
            if not m:
                i += 1
                continue
            end = text.find(")" + m.group(1) + '"', m.end())
            end = n if end < 0 else end + len(m.group(1)) + 2
            line += text.count("\n", i, end)
            i = end
        elif c in "\"'":
            if c == "'" and i > 0 and text[i - 1].isalnum():
                i += 1
                continue
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            i = j + 1
        else:
            i += 1
    return out


def scan_hash(text):
    out = []
    for no, raw in enumerate(text.split("\n"), 1):
        quote = None
        i = 0
        while i < len(raw):
            c = raw[i]
            if quote:
                if c == "\\":
                    i += 1
                elif c == quote:
                    quote = None
            elif c in "\"'":
                quote = c
            elif c == "#" and (i == 0 or raw[i - 1] in " \t;"):
                out.append((no, raw[i + 1:].strip()))
                break
            i += 1
    return out


def scan_py(text):
    out = []
    try:
        for tok in tokenize.generate_tokens(io.StringIO(text).readline):
            if tok.type == tokenize.COMMENT:
                out.append((tok.start[0], tok.string[1:].strip()))
    except (tokenize.TokenError, IndentationError, SyntaxError):
        pass
    return out


def comments(path, text):
    k = kind(path)
    if k is None or GENERATED.search("\n".join(text.split("\n", 5)[:5])):
        return []
    found = {"c": scan_c, "hash": scan_hash, "py": scan_py}[k](text)
    return [(no, t) for no, t in found if t]


def refused(path, text, wanted=None):
    return [(no, t) for no, t in comments(path, text)
            if (wanted is None or no in wanted) and not DIRECTIVE.match(t)]


def changed_lines(base, head):
    """{path: added line numbers}, {path: (its path at base, removed line numbers)}"""
    args = ["diff", "--unified=0", "--find-renames", "--diff-filter=AMR"]
    args += ["--cached", base] if head is None else [base, head]
    diff = git(*args).decode("utf-8", "replace")
    files, gone, old, cur = {}, {}, None, None
    for row in diff.split("\n"):
        if row.startswith("--- "):
            old = row[6:] if row.startswith("--- a/") else None
        elif row.startswith("+++ "):
            cur = row[6:] if row.startswith("+++ b/") else None
            if cur:
                files[cur] = set()
                gone[cur] = (old, set())
        elif row.startswith("@@") and cur:
            m = re.search(r"-(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))?", row)
            start, cnt = int(m.group(1)), int(m.group(2) or 1)
            gone[cur][1].update(range(start, start + cnt))
            start, cnt = int(m.group(3)), int(m.group(4) or 1)
            files[cur].update(range(start, start + cnt))
    return files, gone


def added_lines(base, head):
    return changed_lines(base, head)[0]


def content(path, head):
    ref = f":{path}" if head is None else f"{head}:{path}"
    return git("show", ref).decode("utf-8", "replace")


def renamed(base, head):
    """the last parts of the paths the range renames"""
    args = ["diff", "--name-status", "-z", "--find-renames", "--diff-filter=R"]
    args += ["--cached", base] if head is None else [base, head]
    rows = git(*args).decode("utf-8", "replace").split("\0")
    return {os.path.basename(p) for i in range(0, len(rows) - 2, 3) for p in rows[i + 1:i + 3]}


def branch_renamed():
    """the last parts of the paths the branch's own commits rename, for a staged check after a moves commit"""
    try:
        fork = git("merge-base", "HEAD", "origin/main").decode().strip()
    except subprocess.CalledProcessError:
        return set()
    return renamed(fork, "HEAD")


PATH = re.compile(r"[\w.-]*(?:/[\w.-]+)+")


def by_name(line, names):
    """line with each path to a renamed file cut to its last part and its spacing folded, so a line that only
    follows a moved file reads the same"""
    def cut(m):
        path = m.group(0).rstrip(".")
        last = path.rsplit("/", 1)[-1]
        return last + m.group(0)[len(path):] if last in names else m.group(0)
    return " ".join(PATH.sub(cut, line).split())


def kept(base, old, lines, names):
    """the removed lines holding a comment, by name: an added line that repeats one keeps its comment"""
    if old is None or not lines or kind(old) is None:
        return []
    text = content(old, base)
    rows = text.splitlines()
    return [by_name(rows[no - 1], names) for no, _ in refused(old, text, lines)]


def cmd_check(base, head):
    bad = 0
    added, gone = changed_lines(base, head)
    names = renamed(base, head) | (branch_renamed() if head is None else set())
    for path, wanted in sorted(added.items()):
        if kind(path) is None or not wanted:
            continue
        before = kept(base, *gone[path], names)
        text = content(path, head)
        rows = text.splitlines()
        for no, t in refused(path, text, wanted):
            line = by_name(rows[no - 1], names)
            if line in before:
                before.remove(line)
                continue
            print(f"{path}:{no}: comment: {t[:70]}")
            bad += 1
    if bad:
        print(f"{bad} added comment line(s) that are not a directive or a trap: line. {ADVICE}")
        return 1
    print("comments: no added comment line beyond directives and trap: lines")
    return 0


def cmd_count(ref):
    total = traps = 0
    areas = {}
    names = [n for n in git("ls-files", "-z").decode().split("\0") if n and kind(n)]
    for n in names:
        if ref:
            text = content(n, ref)
        else:
            with open(n, encoding="utf-8", errors="replace") as f:
                text = f.read()
        cs = comments(n, text)
        total += len(cs)
        traps += sum(1 for _, c in cs if c.startswith("trap:"))
        area = n.split("/", 1)[0] if "/" in n else "(root)"
        areas[area] = areas.get(area, 0) + len(cs)
    for a, v in sorted(areas.items(), key=lambda kv: -kv[1]):
        print(f"{a}: {v}")
    print(f"comment_lines: {total}")
    print(f"trap_lines: {traps}")
    return 0


def selftest():
    saved = {k: os.environ.pop(k) for k in [k for k in os.environ if k.startswith("GIT_")]}
    try:
        return selftest_run()
    finally:
        os.environ.update(saved)


def selftest_run():
    cases = [
        ("a.cpp", 'int a; // why\nconst char* u = "http://x";\n/* one\n two */\nint b;\n',
         [(1, "why"), (3, "one"), (4, "two")]),
        ("a.cpp", '// NOLINT(x)\n// trap: a\nauto s = R"(// not)";\n// clang-format off\n', []),
        ("a.h", "/** doc */\n#pragma once\n", [(1, "doc")]),
        ("a.qml", "Item { // qmllint disable x\n  // note\n}\n", [(2, "note")]),
        ("a.py", "#!/usr/bin/env python3\nx = '# no'\n# note\ny = 1  # noqa: E1\n", [(3, "note")]),
        ("a.sh", "#!/bin/sh\necho $# \"a # b\"\n# note\necho ${#v}\n", [(3, "note")]),
        ("CMakeLists.txt", "# shellcheck\nset(A \"#b\") # why\n", [(2, "why")]),
        ("third_party/x.c", "// x\n", []),
        ("g.h", "// Generated by tool\n// x\n", []),
    ]
    bad = 0
    for path, text, want in cases:
        got = refused(path, text)
        if got != want:
            print(f"selftest {path}: {got} != {want}")
            bad += 1
    with tempfile.TemporaryDirectory() as d:
        def run(*a):
            subprocess.run(["git", "-C", d, "-c", "user.name=t", "-c", "user.email=t@t", *a],
                           check=True, capture_output=True, stdin=subprocess.DEVNULL)

        run("init", "-q")
        with open(d + "/a.cpp", "w") as f:
            f.write("int a;\n")
        run("add", "-A")
        run("commit", "-qm", "a")
        with open(d + "/a.cpp", "w") as f:
            f.write("int a; // old\nint b;\n// trap: x\n// new\n")
        run("add", "-A")
        cwd = os.getcwd()
        os.chdir(d)
        try:
            got = sorted((p, sorted(w)) for p, w in added_lines("HEAD", None).items())
            if got != [("a.cpp", [1, 2, 3, 4])]:
                print("selftest added_lines:", got)
                bad += 1
            nos = [no for no, _ in refused("a.cpp", content("a.cpp", None), {1, 2, 3, 4})]
            if nos != [1, 4]:
                print("selftest staged:", nos)
                bad += 1
            run("commit", "-qm", "b")
            os.makedirs(d + "/sub")
            run("mv", "a.cpp", "sub/a.cpp")
            with open(d + "/sub/a.cpp", "a") as f:
                f.write("// moved\n")
            run("add", "-A")
            got = sorted((p, sorted(w)) for p, w in added_lines("HEAD", None).items())
            if got != [("sub/a.cpp", [5])]:
                print("selftest moved:", got)
                bad += 1
            plain = "".join(f"int v{i};\n" for i in range(12))
            with open(d + "/sub/a.cpp", "w") as f:
                f.write('#include "sub/b.h" // old\n// new\n// see sub/a.cpp\n' + plain)
            with open(d + "/sub/b.h", "w") as f:
                f.write("#pragma once\n")
            run("add", "-A")
            run("commit", "-qm", "c")
            os.makedirs(d + "/sub2")
            run("mv", "sub/a.cpp", "sub2/a.cpp")
            run("mv", "sub/b.h", "sub2/b.h")
            with open(d + "/sub2/a.cpp", "w") as f:
                f.write('#include "sub2/b.h"  // old\n// newer\n// see sub2/a.cpp\n' + plain)
            run("add", "-A")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                cmd_check("HEAD", None)
            got = [r.split(": comment")[0] for r in out.getvalue().splitlines() if ": comment:" in r]
            if got != ["sub2/a.cpp:2"]:
                print("selftest kept:", got)
                bad += 1
            run("commit", "-qm", "d")
            with open(d + "/sub2/a.cpp", "w") as f:
                f.write('#include "sub2/c.h"  // old\n// newer\n// see sub2/a.cpp\n' + plain)
            run("add", "-A")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                cmd_check("HEAD", None)
            got = [r.split(": comment")[0] for r in out.getvalue().splitlines() if ": comment:" in r]
            if got != ["sub2/a.cpp:1"]:
                print("selftest changed code:", got)
                bad += 1
            with open(d + "/r.cpp", "w") as f:
                f.write("int r = a/b; // why\n" + plain)
            run("add", "-A")
            run("commit", "-qm", "e")
            with open(d + "/r.cpp", "w") as f:
                f.write("int r = c/b; // why\n" + plain)
            run("add", "-A")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                cmd_check("HEAD", None)
            got = [r.split(": comment")[0] for r in out.getvalue().splitlines() if ": comment:" in r]
            if got != ["r.cpp:1"]:
                print("selftest changed path-like code:", got)
                bad += 1
        finally:
            os.chdir(cwd)
    print("selftest: ok" if not bad else f"selftest: {bad} failed")
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check")
    c.add_argument("base")
    c.add_argument("head")
    s = sub.add_parser("staged")
    s.add_argument("base", nargs="?", default="HEAD")
    k = sub.add_parser("count")
    k.add_argument("ref", nargs="?")
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "check":
        return cmd_check(a.base, a.head)
    if a.cmd == "staged":
        return cmd_check(a.base, None)
    if a.cmd == "count":
        return cmd_count(a.ref)
    return selftest()


if __name__ == "__main__":
    sys.exit(main())
