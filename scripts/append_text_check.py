#!/usr/bin/env python3
import os
import re
import sys
import tempfile

USAGE = "usage: append_text_check.py check [<root>] | selftest"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIRS = ("core", "cli")
EXTENSIONS = (".c", ".cc", ".cpp", ".h", ".hpp", ".mm")
PATTERN = re.compile(r"(?:\+=|[A-Za-z_][\w.]*\s*\+)\s*(?:static_cast\s*<[^>]*>\s*\(\s*)?"
                     r"(?:(?:std\s*)?::\s*)?v?snprintf\s*\(")
FIX = ("an offset that adds up snprintf's returns runs past the buffer once a write truncates: "
       "append with ecuio_append_text (core/src/bounded_text.h)")


def findings(root):
    found = []
    for top in DIRS:
        for folder, dirs, files in os.walk(os.path.join(root, top)):
            dirs.sort()
            for name in sorted(files):
                if not name.endswith(EXTENSIONS):
                    continue
                path = os.path.join(folder, name)
                with open(path, encoding="utf-8", errors="replace") as f:
                    text = f.read()
                rel = os.path.relpath(path, root).replace(os.sep, "/")
                for m in PATTERN.finditer(text):
                    found.append((rel, text.count("\n", 0, m.start()) + 1))
    return found


def check(root):
    found = findings(root)
    for rel, line in found:
        print(f"{rel}:{line}: {FIX}")
    if found:
        return 1
    print("ok: no snprintf return added to an offset in " + " or ".join(d + "/" for d in DIRS))
    return 0


def selftest():
    files = {
        "core/src/chain.h": 'void f(char* out, size_t cap) {\n'
                            '    int n = std::snprintf(out, cap, "a");\n'
                            '    n += std::snprintf(out + n, cap - n, "b");\n}\n',
        "core/src/split.cpp": 'void g(char* t, size_t cap, int at) {\n'
                              '    at +=\n        snprintf(t + at, cap - at, "%d", 1);\n'
                              '    at += vsnprintf(t + at, cap - at, "x", ap);\n'
                              '    at += static_cast<int>(::snprintf(t + at, cap - at, "y"));\n'
                              '    at = static_cast<int>(at + std::snprintf(t + at, cap - at, "z"));\n}\n',
        "cli/clean.cpp": 'void h(char* out, size_t cap) {\n'
                         '    size_t at = 0;\n'
                         '    ecuio_append_text(out, cap, at, "%d", 1);\n'
                         '    const int w = std::snprintf(out, cap, "x");\n'
                         '    at += static_cast<size_t>(w);\n'
                         '    const int need = 1 + std::snprintf(nullptr, 0, "x");\n}\n',
        "cli/notes.txt": 'n += snprintf(out + n, cap - n, "x");\n',
        "app/elsewhere.cpp": 'n += snprintf(out + n, cap - n, "x");\n',
    }
    want = [("core/src/chain.h", 3), ("core/src/split.cpp", 2), ("core/src/split.cpp", 4),
            ("core/src/split.cpp", 5), ("core/src/split.cpp", 6)]
    with tempfile.TemporaryDirectory() as root:
        for rel, text in files.items():
            path = os.path.join(root, *rel.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
        got = findings(root)
    if got != want:
        print(f"selftest: want {want}, got {got}")
        return 1
    print("selftest: ok")
    return 0


def main(argv):
    if argv[1:2] == ["selftest"] and len(argv) == 2:
        return selftest()
    if argv[1:2] == ["check"] and len(argv) <= 3:
        return check(argv[2] if len(argv) == 3 else ROOT)
    print(USAGE, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
