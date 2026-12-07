"""Check app/feature_map.json against the QML in app/qml/.

The map lists every page and every interactive control of the app under the
name a user gives it, with the QML file and the objectName (or id, or label
text when a control has neither) that qtdrive finds it by.

Detection rule:
  page     every app/qml/*Page.qml file.
  control  every instance of a Button, MenuItem, CheckBox, Switch, ComboBox,
           SpinBox or TextField type (the Qt ones and the app's wrappers:
           ThemedButton, NavButton, HeaderButton, SegmentButton, SheetButton,
           PlainMenuItem, ThemedCheckBox, NightSwitch, PlainComboBox,
           ThemedTextField, OptionField, ChannelField) in a QML file, keyed by
           its own objectName (literal parts kept, each expression part as "*",
           so "a" + n + "b" keys as "a*b"; an objectName with no literal
           part is ignored), else its id, else its text or label literal
           (a field's placeholderText), else its type. Instances sharing a
           key in one file are one feature. A wrapper's own definition
           (a file's root element, or component X: Button {) is not an
           instance. An entry with both an objectName and an id keeps both.

usage:
  feature_map.py check      exit 1 when the QML and the map disagree
  feature_map.py update     add new features (name derived from the label or
                            objectName; edit it to the user's word) and drop
                            gone ones
  feature_map.py selftest
"""
import json
import re
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
QML = "app/qml"
MAP = "app/feature_map.json"
TYPES = ("ThemedButton|NavButton|HeaderButton|SegmentButton|SheetButton|AbstractButton|Button|"
         "MenuItem|PlainMenuItem|ThemedCheckBox|CheckBox|Switch|NightSwitch|ComboBox|PlainComboBox|"
         "SpinBox|ThemedTextField|TextField|OptionField|ChannelField|TabButton")
OPEN = re.compile(r"(?:^[ \t]*|: )(%s) \{" % TYPES, re.M)
STRING = re.compile(r'"(?:[^"\\]|\\.)*"')
OPAQUE = re.compile(r"\"(?:[^\"\\]|\\.)*\"|'(?:[^'\\]|\\.)*'|`(?:[^`\\]|\\.)*`")
FIELD = re.compile(r"TextField|OptionField|ChannelField|SpinBox")


def top_level(text, start):
    depth, pos, out = 0, start, []
    while pos < len(text):
        c = text[pos]
        if c in "\"'`":
            m = OPAQUE.match(text, pos)
            end = m.end() if m else pos + 1
            if depth == 0:
                out.append(text[pos:end])
            pos = end
            continue
        if text.startswith("//", pos):
            nl = text.find("\n", pos)
            pos = len(text) if nl < 0 else nl
            continue
        if text.startswith("/*", pos):
            close = text.find("*/", pos)
            pos = len(text) if close < 0 else close + 2
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            if depth == 0:
                return "".join(out)
            depth -= 1
        elif depth == 0:
            out.append("\n" if c == ";" else c)
        pos += 1
    return "".join(out)


def unescape(s):
    return re.sub(r"\\u([0-9A-Fa-f]{4})", lambda m: chr(int(m.group(1), 16)), s)


def label_of(top, kind):
    names = "placeholderText" if FIELD.search(kind) else "text|label"
    m = re.search(r'^[ \t]*(?:%s): (?:qsTr\()?"((?:[^"\\]|\\.)*)"\)?[ \t]*$(?!\s*\+)' % names, top, re.M)
    return unescape(m.group(1)) if m else None


def split_camel(ident):
    words = re.sub(r"([a-z0-9])([A-Z])", r"\1 \2", ident.split("_")[0]).lower()
    words = re.sub(r" (button|box|field|pill)$", "", words) or words
    return words[:1].upper() + words[1:]


def object_name(expr):
    parts, depth, pos, cut = [], 0, 0, 0
    while pos < len(expr):
        m = OPAQUE.match(expr, pos)
        if m:
            pos = m.end()
            continue
        depth += (expr[pos] in "([{") - (expr[pos] in ")]}")
        if expr[pos] == "+" and depth == 0:
            parts.append(expr[cut:pos].strip())
            cut = pos + 1
        pos += 1
    parts.append(expr[cut:].strip())
    pieces = []
    for part in parts:
        lit = OPAQUE.fullmatch(part)
        if lit:
            pieces.append(unescape(part[1:-1]))
        elif not pieces or pieces[-1] != "*":
            pieces.append("*")
    key = "".join(pieces)
    return key if key.strip("*") else None


def is_definition(text, pos):
    head = text[:pos]
    if re.search(r"\bcomponent\s+\w+$", head.rstrip(" \t")):
        return True
    code = re.sub(r"/\*.*?\*/|//[^\n]*|^[ \t]*(?:import|pragma)[^\n]*", "", head, flags=re.S | re.M)
    return not code.strip()


def controls(root):
    found = {}
    for path in sorted((root / QML).glob("*.qml")):
        text = path.read_text(encoding="utf-8")
        for m in OPEN.finditer(text):
            if is_definition(text, m.start()):
                continue
            top = top_level(text, m.end())
            label = label_of(top, m.group(1))
            obj = re.search(r"^\s*objectName: (.+?)\s*$", top, re.M)
            ident = re.search(r"^\s*id: (\w+)\s*$", top, re.M)
            obj_key = object_name(obj.group(1)) if obj else None
            if obj_key:
                field, value = "objectName", obj_key
            elif ident:
                field, value = "id", ident.group(1)
            elif label:
                field, value = "text", label
            else:
                field, value = "type", m.group(1)
            name = label or split_camel(re.sub(r"\W+", "_", value).strip("_") or value)
            both = ident.group(1) if ident and field == "objectName" else None
            found.setdefault((path.name, field, value), (m.group(1), name, both))
    return found


def pages(root):
    return {p.name: split_camel(p.stem[: -len("Page")]) for p in sorted((root / QML).glob("*Page.qml")) if p.name.endswith("Page.qml")}


def scan(root):
    return {
        "pages": [{"name": n, "file": f} for f, n in pages(root).items()],
        "controls": [
            {"name": n, "type": t, "file": f, field: v, **({"id": i} if i else {})}
            for (f, field, v), (t, n, i) in controls(root).items()
        ],
    }


def keys(data):
    page = {("page", e["file"]) for e in data["pages"]}
    ctl = set()
    for e in data["controls"]:
        own = [k for k in ("objectName", "id") if k in e]
        for field in own or [next(k for k in ("text", "type") if k in e)]:
            ctl.add((e["file"], field, e[field]))
    return page, ctl


def diff(data, root):
    have_p, have_c = keys(data)
    want_p, want_c = keys(scan(root))
    out = [f"page in QML, not in {MAP}: {k[1]}" for k in sorted(want_p - have_p)]
    out += [f"page in {MAP}, gone from QML: {k[1]}" for k in sorted(have_p - want_p)]
    out += [f"control in QML, not in {MAP}: {k[0]} {k[1]}={k[2]}" for k in sorted(want_c - have_c)]
    out += [f"control in {MAP}, gone from QML: {k[0]} {k[1]}={k[2]}" for k in sorted(have_c - want_c)]
    out += [f"entry without a name: {e['file']}" for e in data["pages"] + data["controls"] if not e.get("name")]
    return out


def load(root):
    return json.loads((root / MAP).read_text(encoding="utf-8"))


def update(root):
    old = load(root) if (root / MAP).exists() else {"pages": [], "controls": []}
    names = {}
    for e in old["pages"]:
        names[("page", e["file"])] = e["name"]
    for e in old["controls"]:
        for field in ("type", "text", "id", "objectName"):
            if field in e:
                names[(e["file"], field, e[field])] = e["name"]
    new = scan(root)
    for e in new["pages"]:
        e["name"] = names.get(("page", e["file"]), e["name"])
    for e in new["controls"]:
        field = next(k for k in ("objectName", "id", "text", "type") if k in e)
        e["name"] = names.get((e["file"], field, e[field]), e["name"])
    (root / MAP).write_text(json.dumps(new, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")


def check(root):
    problems = diff(load(root), root)
    for p in problems:
        print(p)
    if problems:
        print(f"run scripts/feature_map.py update, then name the new entries as a user would")
    return 1 if problems else 0


def selftest():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / QML).mkdir(parents=True)
        (root / QML / "HomePage.qml").write_text(
            'Item {\n    ThemedButton {\n        objectName: "connectButton"\n'
            '        text: qsTr("Connect")\n        onClicked: { go() }\n    }\n}\n')
        update(root)
        assert check(root) == 0
        assert load(root)["controls"][0]["name"] == "Connect"
        (root / QML / "HomePage.qml").write_text(
            (root / QML / "HomePage.qml").read_text()
            + 'ThemedCheckBox {\n    objectName: "nightMode"\n}\n')
        assert diff(load(root), root) == [f"control in QML, not in {MAP}: HomePage.qml objectName=nightMode"]
        (root / QML / "HomePage.qml").write_text("Item {}\n")
        assert len(diff(load(root), root)) == 1
        (root / QML / "Keys.qml").write_text(
            'Item {\n    ThemedButton { objectName: "a"; visible: x }\n'
            '    ThemedButton {\n        objectName: n.name + "Go"\n        text: "\\u00D7 {"\n    }\n'
            '    ThemedButton {\n        objectName: "p" + i + "q" + j\n    }\n'
            '    ThemedButton {\n        objectName: model.key\n        text: "Pick"  // }\n    }\n'
            "    ThemedButton {\n        objectName: 'q' + x\n        tip: 'a } + b'\n        alt: `${n} { +`\n    }\n}\n")
        update(root)
        got = {(c.get("objectName") or c.get("text")): c["name"] for c in load(root)["controls"] if c["file"] == "Keys.qml"}
        assert got == {"a": "A", "*Go": "× {", "p*q*": "P", "Pick": "Pick", "q*": "Q"}, got
        (root / QML / "Bare.qml").write_text("Item {\n    SegmentButton {\n        checked: true\n    }\n}\n")
        update(root)
        assert [(c["type"], c["name"]) for c in load(root)["controls"] if c["file"] == "Bare.qml"] == [("SegmentButton", "Segment")]
        (root / QML / "Both.qml").write_text(
            'import QtQuick\n// wrapper\nThemedButton {\n    objectName: "root"\n}\n')
        (root / QML / "Use.qml").write_text(
            'Item {\n    component Mine: ThemedButton {\n        flat: true\n    }\n'
            '    ThemedButton {\n        id: go\n        objectName: "goButton"\n        text: "Go"\n    }\n}\n')
        update(root)
        rows = [c for c in load(root)["controls"] if c["file"] in ("Both.qml", "Use.qml")]
        assert rows == [{"name": "Go", "type": "ThemedButton", "file": "Use.qml", "objectName": "goButton", "id": "go"}], rows
        assert check(root) == 0
        assert "\\u" not in (root / MAP).read_text(encoding="utf-8")
    print("feature_map selftest: ok")
    return 0


def main(argv):
    cmd = argv[1] if len(argv) == 2 else ""
    if cmd == "selftest":
        return selftest()
    if cmd == "check":
        return check(ROOT)
    if cmd == "update":
        update(ROOT)
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
