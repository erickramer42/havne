#!/usr/bin/env python3
import re
import sys
from pathlib import Path

FILE_DIALOG_HOMES = {"DocumentOpenDialog.qml", "DocumentSaveDialog.qml"}

LISTED = re.compile(r"qml/(\w+\.qml)")
ON_PROPERTY = re.compile(r"\bproperty\s+[\w.<>]+\s+(on[A-Z]\w*)\s*:")
PAGE_INLINE = re.compile(r"(?<![\w.])(\w+Page)\.([A-Z]\w*)\s*\{")
FILE_DIALOG = re.compile(r"(?<![\w.])FileDialog\s*\{")
CONTEXT = re.compile(r"setContextProperty|contextProperty\(")


def strip(src):
    out = []
    i = 0
    n = len(src)
    while i < n:
        c = src[i]
        two = src[i:i + 2]
        if c in "\"'`":
            j = i + 1
            while j < n and src[j] != c:
                j += 2 if src[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(src[i:j])
            i = j
        elif two == "//":
            j = src.find(chr(10), i)
            i = n if j < 0 else j
        elif two == "/*":
            j = src.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", src[i:j]))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def line(src, pos):
    return src.count("\n", 0, pos) + 1


def scan_qml(name, src):
    clean = strip(src)
    out = []
    for m in ON_PROPERTY.finditer(clean):
        out.append("%s:%d: property %s starts with 'on': QML reads it as a signal handler; "
                   "rename it (textOnPrimary, not onPrimary)" % (name, line(clean, m.start()), m.group(1)))
    for m in PAGE_INLINE.finditer(clean):
        out.append("%s:%d: %s.%s makes the page's inline component: a cyclic dependency "
                   "qmllint does not report; give the component its own file"
                   % (name, line(clean, m.start()), m.group(1), m.group(2)))
    if name not in FILE_DIALOG_HOMES:
        for m in FILE_DIALOG.finditer(clean):
            out.append("%s:%d: FileDialog used directly; use DocumentOpenDialog or "
                       "DocumentSaveDialog (Android's FileDialog refuses names with parentheses "
                       "and cannot tell a made document from a replaced one)"
                       % (name, line(clean, m.start())))
    return out


def scan_unlisted(files, cmake_text):
    listed = set(LISTED.findall(cmake_text))
    return ["%s: not listed in app/CMakeLists.txt: add it to qt_add_qml_module, or its type "
            "never registers" % f for f in files if f not in listed]


def scan_context(name, src):
    return ["%s:%d: a context property is invisible to qmllint; register a singleton "
            "(app/bridgesingleton.h)" % (name, line(src, m.start())) for m in CONTEXT.finditer(src)]


def scan_root(root):
    root = Path(root)
    qml = sorted((root / "app" / "qml").glob("*.qml"))
    if not qml:
        return ["no QML files under %s/app/qml" % root]
    out = []
    for f in qml:
        out += scan_qml(f.name, f.read_text(encoding="utf-8"))
    out += scan_unlisted([f.name for f in qml],
                         (root / "app" / "CMakeLists.txt").read_text(encoding="utf-8"))
    for f in sorted((root / "app").glob("*.cpp")) + sorted((root / "app").glob("*.h")):
        out += scan_context(f.name, f.read_text(encoding="utf-8"))
    return out


def selftest():
    def n(src, name="a.qml"):
        return len(scan_qml(name, src))

    assert n("Item { property color onPrimary: x }") == 1
    assert n("Item { readonly property color textOnPrimary: x; property bool online: y }") == 0
    assert n("Item { onClicked: f() }") == 0
    assert n("Item { // property color onX: 1\n}") == 0
    assert n('Item { color: "red" // say "hi" property color onX: 1\n}') == 0
    assert n('Item { // "quoted" FileDialog { }\n}') == 0
    assert n('Item { url: "http://x" } FileDialog { }') == 1
    assert n('Item { /* "q" */ property color onX: 1 }') == 1
    assert n("RecordingsPage.Row { }") == 1
    assert n("Item { required property RecordingsPage host }") == 0
    assert n("FileDialog { }") == 1
    assert n("FileDialog { }", "DocumentOpenDialog.qml") == 0
    assert n("DocumentOpenDialog { }") == 0
    assert n("Qt.labs.FileDialog { }") == 0
    assert scan_unlisted(["A.qml", "B.qml"], "qml/A.qml") == [
        "B.qml: not listed in app/CMakeLists.txt: add it to qt_add_qml_module, "
        "or its type never registers"]
    assert len(scan_context("m.cpp", "e.rootContext()->setContextProperty(a, b);")) == 1
    assert scan_context("m.cpp", "int contextual;") == []
    print("ok")


def main(argv):
    if len(argv) == 2 and argv[1] == "--selftest":
        selftest()
        return 0
    if len(argv) != 2:
        print("usage: qml_rules_pin.py <source root> | --selftest")
        return 2
    findings = scan_root(argv[1])
    for f in findings:
        print(f)
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
