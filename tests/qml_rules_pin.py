#!/usr/bin/env python3
import re
import sys
from pathlib import Path

FILE_DIALOG_HOMES = {"DocumentOpenDialog.qml", "DocumentSaveDialog.qml"}

LISTED = re.compile(r"qml/([\w/.-]+\.qml)")
ON_PROPERTY = re.compile(r"\bproperty\s+[\w.<>]+\s+(on[A-Z]\w*)\b")
PAGE_INLINE = re.compile(r"(?<![\w.])(\w+Page)\.([A-Z]\w*)\s*\{")
FILE_DIALOG = re.compile(r"(?<![\w.])(?:\w+\.)*FileDialog\s*\{")
CONTEXT = re.compile(r"setContextProperty|contextProperty\(")


STR = r"Q(?:\\.|[^Q\\@])*Q"
TOKEN = re.compile("|".join([STR.replace("Q", q).replace("@", "" if q == "`" else r"\n") for q in "\"'`"]
                            + [r"//[^\n]*", r"/\*.*?(?:\*/|$)"]), re.S)


def strip(src):
    return TOKEN.sub(lambda m: "" if m.group(0)[:2] == "//" else re.sub(r"[^\n\"'`]", " ", m.group(0)), src)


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


CMAKE_TOKEN = re.compile(r'#\[(=*)\[.*?\]\1\]|"(?:\\.|[^"\\])*"|#[^\n]*', re.S)


def scan_unlisted(files, cmake_text):
    text = CMAKE_TOKEN.sub(lambda m: m.group(0) if m.group(0)[0] == '"' else "", cmake_text)
    listed = set(LISTED.findall(text))
    return ["%s: not listed in app/CMakeLists.txt: add it to qt_add_qml_module, or its type "
            "never registers" % f for f in files if f not in listed]


def scan_context(name, src):
    src = strip(src)
    return ["%s:%d: a context property is invisible to qmllint; register a singleton "
            "(app/bridge/bridgesingleton.h)" % (name, line(src, m.start())) for m in CONTEXT.finditer(src)]


def rel(root, f):
    return f.relative_to(root / "app" / "qml" if f.suffix == ".qml" else root / "app").as_posix()


def scan_root(root):
    root = Path(root)
    qml = sorted((root / "app" / "qml").rglob("*.qml"))
    if not qml:
        return ["no QML files under %s/app/qml" % root]
    out = []
    for f in qml:
        out += scan_qml(rel(root, f), f.read_text(encoding="utf-8", errors="replace"))
    out += scan_unlisted([rel(root, f) for f in qml],
                         (root / "app" / "CMakeLists.txt").read_text(encoding="utf-8"))
    sources = sorted(p for p in (root / "app").rglob("*") if p.suffix in (".cpp", ".h", ".mm"))
    if not sources:
        return out + ["no .cpp, .h or .mm files under %s/app: the context-property scan has nothing "
                      "to read" % root]
    for f in sources:
        out += scan_context(rel(root, f), f.read_text(encoding="utf-8", errors="replace"))
    return out


def selftest():
    def n(src, name="a.qml"):
        return len(scan_qml(name, src))

    for src, want, *name in [
        ("Item { property color onPrimary: x }", 1),
        ("Item { property color onX }", 1),
        ("Item { readonly property color textOnPrimary: x; property bool online: y }", 0),
        ("Item { onClicked: f() }", 0),
        ("Item { // property color onX: 1\n}", 0),
        ('Item { color: "red" // say "hi" property color onX: 1\n}', 0),
        ('Item { // "quoted" FileDialog { }\n}', 0),
        ('Item { url: "http://x" } FileDialog { }', 1),
        ('Item { s: "FileDialog { }" }', 0),
        ('Item { /* "q" */ property color onX: 1 }', 1),
        ("RecordingsPage.Row { }", 1),
        ("Item { required property RecordingsPage host }", 0),
        ("FileDialog { }", 1),
        ("Dialogs.FileDialog { }", 1),
        ("FileDialog { }", 0, "DocumentOpenDialog.qml"),
        ("FileDialog { }", 1, "d/DocumentOpenDialog.qml"),
        ("DocumentOpenDialog { }", 0),
        ("Qt.labs.FileDialog { }", 1),
    ]:
        assert n(src, *name) == want, src
    for src, want in [("e.rootContext()->setContextProperty(a, b);", 1), ("int contextual;", 0),
                      ("// setContextProperty(a)\n", 0), ("#error don't\nx->setContextProperty(a, b);", 1)]:
        assert len(scan_context("m.cpp", src)) == want, src
    for cmake, want in [("qml/a-b.c/A.qml", 0), ("# qml/a-b.c/A.qml\n", 1), ("#[[ x\nqml/a-b.c/A.qml\n]] ", 1),
                        ('f("#x" qml/a-b.c/A.qml)', 0), ('f("a" # qml/a-b.c/A.qml)', 1)]:
        assert len(scan_unlisted(["a-b.c/A.qml", "B.qml"], cmake)) == want + 1, cmake
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "app" / "qml").mkdir(parents=True)
        (Path(tmp) / "app" / "qml" / "A.qml").write_text("Item { }", encoding="utf-8")
        (Path(tmp) / "app" / "CMakeLists.txt").write_text("qml/A.qml", encoding="utf-8")
        assert any("no .cpp" in f for f in scan_root(tmp)), "an empty source set passed"
        (Path(tmp) / "app" / "m.cpp").write_text("int x;", encoding="utf-8")
        assert scan_root(tmp) == []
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
