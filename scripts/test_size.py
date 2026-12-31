#!/usr/bin/env python3
import argparse
import os
import re
import subprocess
import sys

CODE = (".cpp", ".h", ".c", ".qml", ".py", ".js", ".cmake", ".sh")
TEST_ROOTS = ("tests/", "python/tests/")
TEST_DATA = ("tests/data/", "tests/fixtures/", "tests/golden/")
PRODUCT_ROOTS = ("core/", "app/", "cli/", "surrogate/", "python/")
PRODUCT_SKIP = {
    "python/havne/_ecuio.py",
    "core/src/dtc_titles_table.h",
    "core/src/vin_wmi_table.h",
}

GTEST = re.compile(r"^\s*(?:TEST|TEST_F|TEST_P|TYPED_TEST|TYPED_TEST_P)\s*\(\s*\w+\s*,", re.M)


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, stdin=subprocess.DEVNULL).stdout


def is_code(path):
    return path.endswith(CODE) or path.rsplit("/", 1)[-1] == "CMakeLists.txt"


def is_test(path):
    return path.startswith(TEST_ROOTS) and not path.startswith(TEST_DATA)


def is_product(path):
    return (path.startswith(PRODUCT_ROOTS) and not path.startswith("python/tests/")
            and path not in PRODUCT_SKIP)


def read_tree(ref):
    names = git("ls-tree", "-r", "--name-only", "-z", ref, "--", "tests", "python",
                "core", "app", "cli", "surrogate").decode().split("\0")
    names = [n for n in names if n and is_code(n) and (is_test(n) or is_product(n))]
    out = subprocess.run(["git", "cat-file", "--batch"], check=True, capture_output=True,
                         input="".join(f"{ref}:{n}\n" for n in names).encode()).stdout
    files, pos = {}, 0
    for n in names:
        nl = out.index(b"\n", pos)
        size = int(out[pos:nl].split()[2])
        files[n] = out[nl + 1:nl + 1 + size].decode("utf-8", "replace")
        pos = nl + 2 + size
    return files


def lines(text):
    return text.count("\n") + (0 if not text or text.endswith("\n") else 1)


def foreach_items(head, files):
    m = re.match(r"foreach\s*\(\s*\w+\s+(.*)\)\s*$", head, re.S)
    if not m:
        return 1
    rest = m.group(1).split()
    if rest[:2] == ["IN", "LISTS"]:
        if any("python_tests" in r for r in rest):
            return sum(1 for n in files if re.fullmatch(r"python/tests/test_\w+\.py", n))
        if any("qml_tests" in r for r in rest):
            return sum(1 for n in files if re.fullmatch(r"tests/qml/tst_\w+\.qml", n))
        return 1
    if rest[:2] == ["IN", "ITEMS"]:
        rest = rest[2:]
    return max(1, len(rest))


def strip_cmake(text):
    out, i, n, quoted = [], 0, len(text), False
    while i < n:
        c = text[i]
        if quoted:
            if c == "\\":
                out.append(text[i:i + 2])
                i += 2
                continue
            quoted = c != '"'
            out.append(c if c in '"\n' else "_")
        elif c == '"':
            quoted = True
            out.append(c)
        elif c == "#":
            while i < n and text[i] != "\n":
                i += 1
            continue
        else:
            out.append(c)
        i += 1
    return "".join(out)


def statements(text):
    text = strip_cmake(text)
    head = re.compile(r"([A-Za-z_]\w*)\s*\(")
    i, n = 0, len(text)
    while i < n:
        m = head.search(text, i)
        if not m:
            return
        depth, j = 1, m.end()
        while j < n and depth:
            depth += {"(": 1, ")": -1}.get(text[j], 0)
            j += 1
        yield m.group(1).lower(), text[m.start():j]
        i = j


def cmake_cases(texts, files):
    wrappers, stmts = {}, []
    for text in texts:
        stmts.extend(statements(text))
    body = None
    for name, full in stmts:
        if name == "function":
            body = (re.match(r"function\s*\(\s*(\w+)", full).group(1).lower(), 0)
        elif name == "endfunction":
            if body and body[1]:
                wrappers[body[0]] = body[1]
            body = None
        elif body and name == "add_test":
            body = (body[0], body[1] + 1)
    count, mult, body = 0, [1], False
    for name, full in stmts:
        if name == "function":
            body = True
        elif name == "endfunction":
            body = False
        elif body:
            continue
        elif name == "foreach":
            mult.append(mult[-1] * foreach_items(full, files))
        elif name == "endforeach":
            mult.pop()
        elif name == "add_test":
            count += mult[-1]
        elif name in wrappers:
            count += mult[-1] * wrappers[name]
    return count


def measure(ref):
    files = read_tree(ref)
    tests = {n: t for n, t in files.items() if is_test(n)}
    gtest = sum(len(GTEST.findall(t)) for n, t in tests.items() if n.endswith((".cpp", ".h", ".c")))
    cmake = cmake_cases([t for n, t in sorted(tests.items())
                         if n.endswith((".cmake", "CMakeLists.txt"))], files)
    test_lines = sum(lines(t) for t in tests.values())
    product_lines = sum(lines(t) for n, t in files.items() if is_product(n))
    return {"cases": gtest + cmake, "test_lines": test_lines, "product_lines": product_lines,
            "ratio": f"{test_lines / max(product_lines, 1):.3f}"}


def ctest_count(build):
    out = subprocess.run(["ctest", "--test-dir", build, "-C", "Release", "-N"],
                         check=True, capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
    names = re.findall(r"^\s*Test\s+#\d+: (\S+)", out, re.M)
    if any(n.endswith("_NOT_BUILT") for n in names):
        sys.exit(f"test_size: {build} has unbuilt test targets; build it first")
    return len(names)


def fmt(ref, m):
    return f"ref={ref} " + " ".join(f"{k}={v}" for k, v in m.items())


RATIO_LIMIT = 0.75
MIN_NET_TEST_LINES = 150
TESTS_LINE = re.compile(r"^[ \t]*Tests:[ \t]*(?P<what>\S.*?)[ \t]*$", re.M)
NEW_CASE = re.compile(r"^\+\s*(?:(?:TEST|TEST_F|TEST_P|TYPED_TEST|TYPED_TEST_P)\s*\(\s*(\w+)\s*,\s*(\w+)"
                      r"|(?:(?:async\s+)?def|function)\s+(test_\w+)|\w*add_test\s*\(\s*NAME\s+([\w.]+))")
DIFF_HEAD = re.compile(r"^diff --git a/.* b/(.*)$")
OLD_CASE = re.compile(NEW_CASE.pattern.replace(r"^\+", r"^-"))


def net_lines(numstat):
    """(net test lines, net product lines, paths) from `git diff --numstat -z -M` output"""
    toks = numstat.split("\0")
    test = product = 0
    paths = []
    i = 0
    while i < len(toks):
        parts = toks[i].split("\t")
        i += 1
        if len(parts) < 3:
            continue
        added, deleted, path = parts[0], parts[1], parts[2]
        if not path:
            path = toks[i + 1]
            i += 2
        paths.append(path)
        if not added.isdigit() or not is_code(path):
            continue
        net = int(added) - int(deleted)
        if is_test(path):
            test += net
        elif is_product(path):
            product += net
    return test, product, paths


def case_names(diff):
    """names of the cases a `git diff -U0` adds, not counting one the same file (or rename) removes (a move)"""
    def names(pattern):
        out, path = [], None
        for line in diff.splitlines():
            h = DIFF_HEAD.match(line)
            if h:
                path = h.group(1)
                continue
            m = pattern.match(line)
            if m:
                suite, case, py, ct = m.groups()
                out.append((path, f"{suite}.{case}" if suite else py or ct))
        return out
    removed = set(names(OLD_CASE))
    return [n for p, n in names(NEW_CASE) if (p, n) not in removed]


def judge(test_net, product_net, names, safety, body):
    """(exit code, message lines): over 0.75 and over 150 net test lines needs a `Tests:` line"""
    ratio = test_net / product_net if product_net > 0 else float("inf")
    if test_net <= MIN_NET_TEST_LINES or ratio <= RATIO_LIMIT:
        return 0, [f"test growth: {test_net:+d} test lines, {product_net:+d} product lines: fine"]
    shown = ", ".join(names[:12]) + (f" ... ({len(names)} in all)" if len(names) > 12 else "")
    head = (f"test growth: {test_net:+d} net test lines against {product_net:+d} net product lines "
            f"(over {RATIO_LIMIT} and over {MIN_NET_TEST_LINES}); new cases: {shown or 'none by name'}")
    found = TESTS_LINE.search(body or "")
    if found:
        return 0, [head, f"Tests: {found.group('what')}"]
    hint = ("extend an existing case or table first, kill a mutant by an assertion in an existing case, "
            "a new case only where none fits (docs/testing.md); or say what the new cases pin that no "
            "existing case does with a line `Tests: <what the new cases pin that no existing case does>` "
            "in the pull request body")
    if safety:
        return 0, [head, "warning, a safety change: " + hint]
    return 1, [head, hint]


def untracked_stat(paths, read):
    """(numstat text, pseudo diff of the test files) as if each untracked, not ignored file were added"""
    stat, diff = [], []
    for p in paths:
        data = read(p) if is_code(p) and (is_test(p) or is_product(p)) else b"\0"
        if b"\0" in data:
            stat.append(f"-\t-\t{p}\0")
            continue
        text = data.decode("utf-8", "replace")
        stat.append(f"{lines(text)}\t0\t{p}\0")
        if is_test(p):
            diff.append(f"diff --git a/{p} b/{p}\n")
            diff.extend("+" + ln + "\n" for ln in text.splitlines())
    return "".join(stat), "".join(diff)


def read_file(path):
    """the file's bytes; a nested repository, a dangling symlink or a directory reads as binary"""
    if not os.path.isfile(path):
        return b"\0"
    with open(path, "rb") as f:
        return f.read()


def delta(base, head, body, labels):
    """head None: the merge base against the working tree, untracked files counted as added"""
    merge_base = git("merge-base", base, head or "HEAD").decode().strip()
    end = [head] if head else []
    numstat = git("diff", "--numstat", "-z", "-M", merge_base, *end).decode("utf-8", "surrogateescape")
    extra_diff = ""
    if not head:
        new = [p for p in git("ls-files", "--others", "--exclude-standard", "-z").decode(
            "utf-8", "surrogateescape").split("\0") if p]
        extra_stat, extra_diff = untracked_stat(new, read_file)
        numstat += extra_stat
    test, product, paths = net_lines(numstat)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import verify_scope
    safety = "safety" in labels or any(verify_scope.SAFETY.match(p) for p in paths)
    names = []
    if test > MIN_NET_TEST_LINES:
        diff = git("diff", "-U0", "-M", merge_base, *end, "--", "tests", "python/tests").decode("utf-8", "replace")
        names = case_names(diff + extra_diff)
    code, out = judge(test, product, names, safety, body)
    for n, line in enumerate(out):
        print(("::error title=Test growth::" if code and n == 0 else "") + line)
    return code


def selftest():
    assert len(GTEST.findall("TEST(A, b) {}\n  TEST_F(C, d) {}\nTESTING(x, y)\n")) == 2
    stat = ("200\t10\ttests/core/test_a.cpp\0" "30\t0\tcore/src/a.cpp\0" "9\t0\t\0core/old.cpp\0core/new.cpp\0"
            "-\t-\tpython/tests/x.bin\0" "500\t0\ttests/data/g.txt\0" "40\t0\tpython/havne/_ecuio.py\0")
    assert net_lines(stat) == (190, 39, ["tests/core/test_a.cpp", "core/src/a.cpp", "core/new.cpp",
                                         "python/tests/x.bin", "tests/data/g.txt", "python/havne/_ecuio.py"])
    diff = ("diff --git a/tests/a.cpp b/tests/a.cpp\n+TEST(Foo, Bar) {\n+def test_x():\n-TEST(Foo, Moved) {\n"
            "+TEST(Foo, Moved) {\n+  add_test(NAME Z.y\n+    function test_q()\n-    function test_old()\n"
            "+app_py_add_test(NAME W.SelfTest s.py selftest)\n+async def test_a():\n"
            "diff --git a/tests/b.cpp b/tests/b.cpp\n-def test_x():\n+def test_other():\n"
            "diff --git a/python/tests/c.py b/python/tests/c.py\n+def test_x():\n")
    assert case_names(diff) == ["Foo.Bar", "test_x", "Z.y", "test_q", "W.SelfTest", "test_a",
                                "test_other", "test_x"]
    blobs = {"tests/core/test_n.cpp": b"TEST(N, a) {}\n\n\n", "core/n.cpp": b"x\ny\n",
             "tests/qml/tst_n.qml": b"    function test_n() {}\n", "tests/data/g.bin": b"\0\1",
             "docs/not_read.md": None}
    stat, pseudo = untracked_stat(list(blobs), blobs.__getitem__)
    assert net_lines(stat)[:2] == (4, 2) and case_names(pseudo) == ["N.a", "test_n"]
    assert "docs/not_read.md" in net_lines(stat)[2] and read_file("no/such/dir/") == b"\0"
    assert judge(100, 10, [], False, "")[0] == 0
    assert judge(300, 400, [], False, "")[0] == 0
    assert judge(300, 100, ["A.b"], False, "")[0] == 1
    assert judge(300, -5, ["A.b"], False, "")[0] == 1
    assert judge(300, 100, ["A.b"], False, "x\nTests: pins the retry edge\n")[0] == 0
    assert judge(300, 100, ["A.b"], False, "Tests:  \nnext line")[0] == 1
    code, out = judge(300, 100, ["A.b"], True, "")
    assert code == 0 and "warning" in out[1] and "A.b" in out[0]
    text = "function(w n)\n add_test(NAME x COMMAND x)\nendfunction()\nadd_test(NAME a COMMAND x)\nw(b)\n"
    assert cmake_cases([text], {}) == 2
    assert lines("a\nb") == 2 and lines("a\n") == 1 and lines("") == 0
    print("test_size selftest: ok")
    return 0


def main():
    p = argparse.ArgumentParser(description="The test suite's size against the product's, at a git ref.")
    sub = p.add_subparsers(dest="cmd", required=True)
    pm = sub.add_parser("measure", help="one line: scanned cases, test and product lines, their ratio")
    pm.add_argument("--ref", default="HEAD")
    pm.add_argument("--ctest", metavar="BUILD_DIR", help="add ctest -N -C Release's count of a built tree")
    pd = sub.add_parser("delta", help="net test lines against net product lines since the merge base; "
                                      "over 0.75 and 150 lines it wants a `Tests:` line in PR_BODY")
    pd.add_argument("base")
    pd.add_argument("head", nargs="?", default=None,
                    help="compare with this commit (CI); none: the working tree and untracked files")
    pd.add_argument("--body-file", help="read the pull request body from this file when PR_BODY is unset")
    sub.add_parser("selftest")
    a = p.parse_args()
    if a.cmd == "selftest":
        return selftest()
    if a.cmd == "delta":
        body = os.environ.get("PR_BODY")
        if body is None and a.body_file and os.path.exists(a.body_file):
            with open(a.body_file, encoding="utf-8", errors="replace") as f:
                body = f.read()
        labels = {s.strip() for s in re.split(r"[,\n]", os.environ.get("PR_LABELS", ""))}
        try:
            return delta(a.base, a.head, body or "", labels)
        except (subprocess.CalledProcessError, OSError) as e:
            why = (e.stderr or b"").decode("utf-8", "replace").strip() if hasattr(e, "stderr") else str(e)
            print(f"test_size: could not measure the change: {why.splitlines()[0] if why else e}", file=sys.stderr)
            return 2
    m = measure(a.ref)
    if a.ctest:
        m["ctest_cases"] = ctest_count(a.ctest)
    print(fmt(git("rev-parse", "--short=8", a.ref).decode().strip(), m))
    return 0


if __name__ == "__main__":
    sys.exit(main())
