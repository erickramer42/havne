#!/usr/bin/env python3
import argparse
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
    return subprocess.run(["git", *args], check=True, capture_output=True).stdout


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
                         check=True, capture_output=True, text=True).stdout
    names = re.findall(r"^\s*Test\s+#\d+: (\S+)", out, re.M)
    if any(n.endswith("_NOT_BUILT") for n in names):
        sys.exit(f"test_size: {build} has unbuilt test targets; build it first")
    return len(names)


def fmt(ref, m):
    return f"ref={ref} " + " ".join(f"{k}={v}" for k, v in m.items())


def verdict(status, allowed):
    if status == 0:
        return "ok"
    if status != 1:
        return "error"
    return "allowed" if allowed else "label"


def selftest():
    assert verdict(0, False) == "ok" and verdict(0, True) == "ok"
    assert verdict(1, True) == "allowed"
    assert verdict(1, False) == "label"
    assert verdict(2, False) == "error" and verdict(2, True) == "error"
    base = {"cases": 5, "test_lines": 100}
    for head, grew in (({"cases": 5, "test_lines": 100}, 0), ({"cases": 4, "test_lines": 99}, 0),
                       ({"cases": 6, "test_lines": 100}, 1), ({"cases": 5, "test_lines": 101}, 1)):
        assert (1 if growth(base, head) else 0) == grew, head
    print("test_size selftest: ok")
    return 0


def growth(base, head):
    return [k for k in ("cases", "test_lines") if head[k] > base[k]]


def main():
    p = argparse.ArgumentParser(description="The test suite's size against the product's, at a git ref.")
    sub = p.add_subparsers(dest="cmd", required=True)
    pm = sub.add_parser("measure", help="one line: scanned cases, test and product lines, their ratio")
    pm.add_argument("--ref", default="HEAD")
    pm.add_argument("--ctest", metavar="BUILD_DIR", help="add ctest -N -C Release's count of a built tree")
    pc = sub.add_parser("check", help="exit 1 when HEAD has more cases or test lines than BASE")
    pc.add_argument("base")
    pc.add_argument("head")
    pv = sub.add_parser("verdict", help="ok, allowed, label or error for a check's exit status")
    pv.add_argument("status", type=int)
    pv.add_argument("allowed", choices=("true", "false"))
    sub.add_parser("selftest")
    a = p.parse_args()
    if a.cmd == "selftest":
        return selftest()
    if a.cmd == "verdict":
        print(verdict(a.status, a.allowed == "true"))
        return 0
    if a.cmd == "measure":
        m = measure(a.ref)
        if a.ctest:
            m["ctest_cases"] = ctest_count(a.ctest)
        print(fmt(git("rev-parse", "--short=8", a.ref).decode().strip(), m))
        return 0
    base, head = measure(a.base), measure(a.head)
    grew = growth(base, head)
    for k in ("cases", "test_lines", "product_lines"):
        print(f"{k}: {base[k]} -> {head[k]} ({head[k] - base[k]:+d})")
    if grew:
        print(f"grew: {' and '.join(grew)} over {a.base}")
        return 1
    print("ok: no growth in cases or test lines")
    return 0


if __name__ == "__main__":
    sys.exit(main())
