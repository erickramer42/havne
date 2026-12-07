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
           its own objectName (a "prefix" + expr name keys as "prefix*"), else
           its id, else its text or label literal. Instances sharing a key in one file are one feature.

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


def depth_delta(line):
    line = STRING.sub('""', line).split("//")[0]
    return line.count("{") - line.count("}")


def top_lines(body):
    depth, out = 0, []
    for line in body.split("\n"):
        if depth == 0:
            out.append(line)
        depth += depth_delta(line)
    return "\n".join(out)


def block_body(text, start):
    depth, pos = 1, start
    while depth and pos < len(text):
        c = text[pos]
        depth += (c == "{") - (c == "}")
        pos += 1
    return text[start:pos]


def label_of(top):
    m = re.search(r'^\s*(?:text|label): (?:qsTr\()?"([^"]*)"\)?\s*$', top, re.M)
    return m.group(1) if m else None


def split_camel(ident):
    words = re.sub(r"([a-z0-9])([A-Z])", r"\1 \2", ident.split("_")[0]).lower()
    words = re.sub(r" (button|box|field|pill)$", "", words) or words
    return words[:1].upper() + words[1:]


def object_name(expr):
    lit = re.match(r'"([^"]*)"(\s*\+.*)?$', expr)
    if not lit:
        return expr
    return lit.group(1) + ("*" if lit.group(2) else "")


def controls(root):
    found = {}
    for path in sorted((root / QML).glob("*.qml")):
        text = path.read_text(encoding="utf-8")
        for m in OPEN.finditer(text):
            top = top_lines(block_body(text, m.end()))
            label = label_of(top)
            obj = re.search(r"^\s*objectName: (.+?)\s*$", top, re.M)
            ident = re.search(r"^\s*id: (\w+)\s*$", top, re.M)
            if obj:
                field, value = "objectName", object_name(obj.group(1))
            elif ident:
                field, value = "id", ident.group(1)
            elif label:
                field, value = "text", label
            else:
                field, value = "type", m.group(1)
            name = label or split_camel(re.sub(r"\W+", "_", value).strip("_") or value)
            found.setdefault((path.name, field, value), (m.group(1), name))
    return found


def pages(root):
    return {p.name: split_camel(p.stem[: -len("Page")]) for p in sorted((root / QML).glob("*Page.qml")) if p.name.endswith("Page.qml")}


def scan(root):
    return {
        "pages": [{"name": n, "file": f} for f, n in pages(root).items()],
        "controls": [
            {"name": n, "type": t, "file": f, field: v}
            for (f, field, v), (t, n) in controls(root).items()
        ],
    }


def keys(data):
    page = {("page", e["file"]) for e in data["pages"]}
    ctl = set()
    for e in data["controls"]:
        field = next(k for k in ("objectName", "id", "text", "type") if k in e)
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
        field = next(k for k in ("objectName", "id", "text", "type") if k in e)
        names[(e["file"], field, e[field])] = e["name"]
    new = scan(root)
    for e in new["pages"]:
        e["name"] = names.get(("page", e["file"]), e["name"])
    for e in new["controls"]:
        field = next(k for k in ("objectName", "id", "text", "type") if k in e)
        e["name"] = names.get((e["file"], field, e[field]), e["name"])
    (root / MAP).write_text(json.dumps(new, indent=1, ensure_ascii=True) + "\n", encoding="utf-8")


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
