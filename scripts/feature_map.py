"""Check app/feature_map.json against the QML in app/qml/ and the tests.

The map lists every page and every interactive control of the app under the
name a user gives it, where it is and what pressing it does.

Detection rule:
  page     every app/qml/*Page.qml file, and Main.qml as "App frame".
  control  every instance of a Button, MenuItem, CheckBox, Switch, ComboBox,
           SpinBox or TextField type (the Qt ones and the app's wrappers:
           ThemedButton, NavButton, HeaderButton, SegmentButton, SheetButton,
           PlainMenuItem, ThemedCheckBox, NightSwitch, PlainComboBox,
           ThemedTextField, OptionField, ChannelField) in a QML file, keyed by
           its own objectName (literal parts kept, each expression part as "*",
           so "a" + n + "b" keys as "a*b", and (c ? "x" : "y") + n as "x*|y*";
           an objectName with no literal part is ignored), else its id, else
           its text or label literal (a field's placeholderText), else its
           type. Instances sharing a key in one file are one feature. A
           wrapper's own definition (a file's root element, or component X:
           Button {) is not an instance. An entry with both an objectName and
           an id keeps both.

The map, besides what the QML says:
  name     unique, in the user's words, "<where it is>: <what it is>".
  in       the page or place the control is in (a page's or place's name).
  places   the dialogs, panels, menus and bars: each one `in` a page or place
           (a list when it sits in several), opened by the control `via`
           (an objectName in the map) or by a `state` in words, or both.
  effect   safe | connects | writes-module | deletes-file | leaves-app.
           A new control has none until someone judges it: never safe by
           default. The words are in EFFECTS below.
  pages    the page a place is in must be the pages the QML reaches the control
           from (the file's users, up to a page).

usage:
  feature_map.py check             exit 1 when the QML, the map, the names,
                                   the places, the effects or the tests disagree
  feature_map.py update            add new features (name derived from the label
                                   or objectName; edit it to the user's word)
                                   and drop gone ones
  feature_map.py find <words>      the best matches: name, page, way there,
                                   file:line, objectName, effect
  feature_map.py coverage          the controls no case in tests/qml or tests/app
                                   names; --shrink drops baseline lines now covered
  feature_map.py selftest
"""
import itertools
import json
import re
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
QML = "app/qml"
MAP = "app/feature_map.json"
BASELINE = "app/feature_map_untested.txt"
TESTS = ("tests/qml", "tests/app")
FRAME = {"Main.qml": "App frame"}
EFFECTS = {
    "safe": "changes only what the app shows or keeps in memory or in its own settings",
    "connects": "opens, closes or uses the link to an adapter or a car (a connect, a scan, a read request)",
    "writes-module": "sends a write, a clear, an unlock or a start of one to a module",
    "deletes-file": "deletes or overwrites a file or saved user data (a recording, backup, plugin, layout, saved setup)",
    "leaves-app": "opens something outside the app: a browser, a file dialog, the system's settings or folder",
}
TYPES = ("ThemedButton|NavButton|HeaderButton|SegmentButton|SheetButton|AbstractButton|Button|"
         "MenuItem|PlainMenuItem|ThemedCheckBox|CheckBox|Switch|NightSwitch|ComboBox|PlainComboBox|"
         "SpinBox|ThemedTextField|TextField|OptionField|ChannelField|TabButton")
OPEN = re.compile(r"(?:^[ \t]*|: )(%s) \{" % TYPES, re.M)
USE = re.compile(r"(?:^[ \t]*|: )([A-Z]\w*) \{", re.M)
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


def split_top(expr, sep):
    parts, depth, pos, cut = [], 0, 0, 0
    while pos < len(expr):
        m = OPAQUE.match(expr, pos)
        if m:
            pos = m.end()
            continue
        depth += (expr[pos] in "([{") - (expr[pos] in ")]}")
        if expr[pos] == sep and depth == 0:
            parts.append(expr[cut:pos].strip())
            cut = pos + 1
        pos += 1
    parts.append(expr[cut:].strip())
    return parts


def options(part):
    """The literal strings a part of an objectName can be: itself, or both
    branches of a (cond ? "a" : "b"); None when it is an expression."""
    lit = OPAQUE.fullmatch(part)
    if lit:
        return [unescape(part[1:-1])]
    if part.startswith("(") and part.endswith(")") and len(split_top(part[1:-1], "?")) == 2:
        branches = split_top(split_top(part[1:-1], "?")[1], ":")
        got = [OPAQUE.fullmatch(b) for b in branches]
        if len(branches) == 2 and all(got):
            return [unescape(b[1:-1]) for b in branches]
    return None


def object_name(expr):
    parts = [options(p) for p in split_top(expr, "+")]
    keys = []
    for combo in itertools.product(*[p or [None] for p in parts]):
        pieces = []
        for piece in combo:
            if piece is not None:
                pieces.append(piece)
            elif not pieces or pieces[-1] != "*":
                pieces.append("*")
        key = "".join(pieces)
        if not key.strip("*"):
            return None
        if key not in keys:
            keys.append(key)
    return "|".join(keys)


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
            line = text.count("\n", 0, m.start()) + 1
            found.setdefault((path.name, field, value), (m.group(1), name, both, line))
    return found


def pages(root):
    out = {p.name: split_camel(p.stem[: -len("Page")]) for p in sorted((root / QML).glob("*Page.qml")) if p.name.endswith("Page.qml")}
    out.update({f: n for f, n in FRAME.items() if (root / QML / f).exists()})
    return out


def scan(root):
    return {
        "pages": [{"name": n, "file": f} for f, n in pages(root).items()],
        "controls": [
            {"name": n, "type": t, "file": f, field: v, **({"id": i} if i else {})}
            for (f, field, v), (t, n, i, _) in controls(root).items()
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


def parents(place):
    got = place.get("in", [])
    return [got] if isinstance(got, str) else list(got)


def users_of(root):
    files = {p.stem: p.read_text(encoding="utf-8") for p in (root / QML).glob("*.qml")}
    users = {s: set() for s in files}
    for s, t in files.items():
        for o in set(USE.findall(t)):
            if o in files and o != s:
                users[o].add(s)
    return users


def reached_pages(users, page_of_stem, stem, seen=None):
    seen = seen if seen is not None else set()
    if stem in page_of_stem:
        return {page_of_stem[stem]}
    if stem in seen:
        return set()
    seen.add(stem)
    out = set()
    for u in users.get(stem, ()):
        out |= reached_pages(users, page_of_stem, u, seen)
    return out


class Index:
    def __init__(self, data, root):
        self.data = data
        self.pages = {e["name"]: e for e in data["pages"]}
        self.places = {e["name"]: e for e in data.get("places", [])}
        self.by_key = {}
        for e in data["controls"]:
            for alt in e.get("objectName", "").split("|"):
                self.by_key.setdefault(alt, []).append(e)
            if "objectName" in e:
                self.by_key.setdefault(e["objectName"], []).append(e)
        self.users = users_of(root)
        self.page_of_stem = {e["file"][:-4]: e["name"] for e in data["pages"]}

    def pages_of(self, name, seen=()):
        if name in self.pages:
            return {name}
        place = self.places.get(name)
        if place is None or name in seen:
            return set()
        out = set()
        for up in parents(place):
            out |= self.pages_of(up, seen + (name,))
        return out

    def derived(self, file):
        return reached_pages(self.users, self.page_of_stem, file[:-4])

    def ways(self, name, seen=()):
        if name in self.pages:
            page = self.pages[name]
            return [f"{name} page{self.opener(page)}"]
        place = self.places.get(name)
        if place is None or name in seen:
            return []
        out = []
        for up in parents(place):
            for way in self.ways(up, seen + (name,)) or [up]:
                out.append(f"{way} > {name}{self.opener(place)}")
        return out

    def opener(self, entry):
        how = []
        via = entry.get("via")
        if via:
            opener = self.by_key.get(via, [])
            how.append(f'press "{opener[0]["name"]}"' if opener else f"press {via}")
        if entry.get("state"):
            how.append(entry["state"])
        return f" ({'; '.join(how)})" if how else ""


def problems_of(data, root):
    ix = Index(data, root)
    out = []
    names = {}
    for e in data["controls"]:
        names.setdefault(e.get("name"), []).append(e)
    for name, group in sorted(names.items(), key=lambda kv: str(kv[0])):
        if name and len(group) > 1:
            out.append(f"name used by {len(group)} controls: {name!r} ({', '.join(sorted(g['file'] + ' ' + str(g.get('objectName', g.get('id', g.get('text', g.get('type'))))) for g in group))})")
    clash = [n for n in set(ix.pages) & set(ix.places)]
    out += [f"page and place share the name {n!r}" for n in sorted(clash)]
    for e in data.get("places", []):
        if not e.get("name"):
            out.append("place without a name")
    seen_places = {}
    for e in data.get("places", []):
        seen_places[e["name"]] = seen_places.get(e["name"], 0) + 1
    out += [f"place name used twice: {n!r}" for n, k in sorted(seen_places.items()) if k > 1]
    out += [f"page name used twice: {n!r}" for n, k in sorted({e['name']: sum(1 for p in data['pages'] if p['name'] == e['name']) for e in data['pages']}.items()) if k > 1]
    for e in data["controls"]:
        label = f"{e['file']} {e.get('objectName') or e.get('id') or e.get('text') or e['type']}"
        if not e.get("name"):
            out.append(f"control without a name: {label}")
        elif re.search(r"[a-z][A-Z]|_|\*", e["name"].split(": ", 1)[-1]):
            out.append(f"name is an identifier, not the user's words: {e['name']!r}")
        if "objectName" not in e:
            out.append(f"control without an objectName: {label}")
        where = e.get("in")
        if not where:
            out.append(f"control without a place: {label}")
        elif where not in ix.pages and where not in ix.places:
            out.append(f"control in {where!r}, which is no page or place: {label}")
        else:
            if e.get("name") and not e["name"].startswith(where + ": "):
                out.append(f"name does not say where it is ({where!r}): {e['name']!r}")
            want = ix.derived(e["file"])
            have = ix.pages_of(where)
            if want and have and want != have:
                out.append(f"{e['file']} is reached from {sorted(want)} in the QML, but {where!r} is on {sorted(have)}: {e.get('name')!r}")
        effect = e.get("effect")
        if effect is None:
            out.append(f"control without an effect: {label} (one of {', '.join(EFFECTS)})")
        elif effect not in EFFECTS:
            out.append(f"unknown effect {effect!r}: {label} (one of {', '.join(EFFECTS)})")
    for kind, entries in (("page", data["pages"]), ("place", data.get("places", []))):
        for e in entries:
            if not e.get("via") and not e.get("state"):
                out.append(f"{kind} without a way in (via or state): {e['name']}")
            if e.get("via") and e["via"] not in ix.by_key:
                out.append(f"{kind} {e['name']!r} is opened by {e['via']!r}, which is no control in the map")
            if kind == "place":
                if not parents(e):
                    out.append(f"place without a page or place it is in: {e['name']}")
                for up in parents(e):
                    if up not in ix.pages and up not in ix.places:
                        out.append(f"place {e['name']!r} is in {up!r}, which is no page or place")
    out += cycles(ix)
    return out


def cycles(ix):
    out = []

    def edges(name):
        entry = ix.places.get(name) or ix.pages.get(name)
        if entry is None:
            return []
        got = list(parents(entry)) if name in ix.places else []
        for c in ix.by_key.get(entry.get("via"), []):
            if c.get("in"):
                got.append(c["in"])
        return got

    for start in sorted(list(ix.places) + list(ix.pages)):
        stack, seen = [(start, (start,))], set()
        while stack:
            node, trail = stack.pop()
            for nxt in edges(node):
                if nxt == start:
                    out.append(f"{start!r} is opened from inside itself: {' > '.join(trail + (start,))}")
                    stack = []
                    break
                if nxt not in seen:
                    seen.add(nxt)
                    stack.append((nxt, trail + (nxt,)))
    return out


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


def save(root, data):
    (root / MAP).write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")


def update(root):
    old = load(root) if (root / MAP).exists() else {"pages": [], "controls": []}
    names, extra = {}, {}
    for e in old["pages"]:
        names[("page", e["file"])] = e["name"]
        extra[("page", e["file"])] = {k: v for k, v in e.items() if k not in ("name", "file")}
    for e in old["controls"]:
        for field in ("type", "text", "id", "objectName"):
            if field in e:
                names[(e["file"], field, e[field])] = e["name"]
                extra[(e["file"], field, e[field])] = {k: e[k] for k in ("in", "effect") if k in e}
    new = scan(root)
    page_of = {e["file"]: names.get(("page", e["file"]), e["name"]) for e in new["pages"]}
    for e in new["pages"]:
        e["name"] = page_of[e["file"]]
        e.update(extra.get(("page", e["file"]), {}))
    same_file = {}
    for e in new["controls"]:
        field = next(k for k in ("objectName", "id", "text", "type") if k in e)
        e["name"] = names.get((e["file"], field, e[field]), e["name"])
        got = extra.get((e["file"], field, e[field]), {})
        e.update(got)
        if "in" in got:
            same_file.setdefault(e["file"], set()).add(got["in"])
    for e in new["controls"]:
        if "in" in e:
            continue
        home = page_of.get(e["file"]) or (next(iter(same_file[e["file"]])) if len(same_file.get(e["file"], ())) == 1 else None)
        if home:
            e["in"] = home
            if (e["file"], next(k for k in ("objectName", "id", "text", "type") if k in e), e.get("objectName") or e.get("id") or e.get("text") or e["type"]) not in names:
                e["name"] = f"{home}: {e['name']}"
    for e in new["controls"]:
        e.setdefault("in", None)
        if e["in"] is None:
            del e["in"]
    new["places"] = old.get("places", [])
    order = ["name", "type", "file", "objectName", "id", "text", "in", "effect"]
    new["controls"] = [{k: e[k] for k in order if k in e} for e in new["controls"]]
    save(root, {"pages": new["pages"], "places": new["places"], "controls": new["controls"]})


def tests_text(root):
    out = []
    for sub in TESTS:
        for path in sorted((root / sub).rglob("*")):
            if path.is_file():
                out.append(path.read_text(encoding="utf-8", errors="ignore"))
    return "\n".join(out)


def named_in(key, text):
    """Does a test name this objectName? An exact name as a quoted string; a
    name with "*" by its literal parts: the first one right after a quote, any
    other of two characters or more as it stands (the longest when none is)."""
    for alt in key.split("|"):
        if "*" not in alt:
            if re.search(r"[\"']" + re.escape(alt) + r"[\"']", text):
                return True
            continue
        parts = alt.split("*")
        need = []
        if parts[0]:
            need.append(re.compile(r"[\"']" + re.escape(parts[0])))
        rest = [p for p in parts[1:] if p]
        long = [p for p in rest if len(p) >= 2] or sorted(rest, key=len)[-1:]
        need += [re.compile(re.escape(p)) for p in long]
        if need and all(n.search(text) for n in need):
            return True
    return False


def untested(data, root):
    text = tests_text(root)
    return sorted({f"{e['file']} {e['objectName']}" for e in data["controls"]
                   if "objectName" in e and not named_in(e["objectName"], text)})


def baseline(root):
    path = root / BASELINE
    if not path.exists():
        return None
    return [l for l in path.read_text(encoding="utf-8").splitlines() if l.strip()]


def coverage_problems(data, root):
    base = baseline(root)
    if base is None:
        return [f"{BASELINE} is missing: run scripts/feature_map.py coverage --shrink"]
    now = set(untested(data, root))
    out = [f"no case in {' or '.join(TESTS)} names {k}: add one (the baseline in {BASELINE} may only shrink)"
           for k in sorted(now - set(base))]
    out += [f"{BASELINE} lists {k}, which a test now names or which is gone: drop the line (coverage --shrink)"
            for k in sorted(set(base) - now)]
    return out


def coverage(root, shrink=False):
    data = load(root)
    now = untested(data, root)
    base = baseline(root)
    if shrink:
        keep = now if base is None else [k for k in base if k in now]
        (root / BASELINE).write_text("".join(k + "\n" for k in keep), encoding="utf-8")
        print(f"{BASELINE}: {len(keep)} lines")
        return 0
    for k in now:
        print(k + ("" if base is None or k in base else "   (new: needs a test)"))
    print(f"{len(now)} of {len(data['controls'])} controls named by no test")
    return 0


def find(root, words, limit=5):
    data = load(root)
    ix = Index(data, root)
    lines = {(f, v): ln for (f, field, v), (_, _, _, ln) in controls(root).items() if field == "objectName"}
    wanted = [w.lower() for w in words if w]
    scored = []
    for e in data["controls"]:
        ways = ix.ways(e.get("in", ""))
        hay_name = e.get("name", "").lower()
        hay_rest = " ".join([e.get("objectName", ""), e["file"], *ways]).lower()
        score = sum(3 if w in hay_name else 1 if w in hay_rest else 0 for w in wanted)
        if score:
            scored.append((-score, hay_name, e, ways))
    out = []
    for _, _, e, ways in sorted(scored, key=lambda s: s[:2])[:limit]:
        at = lines.get((e["file"], e.get("objectName")))
        out.append(f"{e['name']}  [{e.get('effect', '?')}]\n"
                   f"  where: {' | '.join(ways) or e.get('in', '?')}\n"
                   f"  {QML}/{e['file']}:{at if at else '?'}  objectName: {e.get('objectName', '-')}")
    return out


def check(root):
    data = load(root)
    problems = diff(data, root) + problems_of(data, root) + coverage_problems(data, root)
    for p in problems:
        print(p)
    if problems:
        print("run scripts/feature_map.py update, then name, place and judge the new entries (docs/testing.md)")
    return 1 if problems else 0


def selftest():
    def fill(root, effect="safe"):
        data = load(root)
        for e in data["controls"]:
            e.setdefault("effect", effect)
        for e in data["pages"]:
            e.setdefault("state", "the start")
        save(root, data)

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / QML).mkdir(parents=True)
        for sub in TESTS:
            (root / sub).mkdir(parents=True)
        (root / QML / "HomePage.qml").write_text(
            'Item {\n    ThemedButton {\n        objectName: "connectButton"\n'
            '        text: qsTr("Connect")\n        onClicked: { go() }\n    }\n}\n')
        update(root)
        got = load(root)["controls"][0]
        assert got["name"] == "Home: Connect" and got["in"] == "Home" and "effect" not in got, got
        found = check(root)
        assert found == 1
        msgs = problems_of(load(root), root)
        assert any("without an effect" in m for m in msgs), msgs
        assert any("page without a way in" in m for m in msgs), msgs
        fill(root)
        (root / "tests/qml/tst_a.qml").write_text('x { objectName: "connectButton" }\n')
        assert coverage(root, shrink=True) == 0 and baseline(root) == []
        assert check(root) == 0
        (root / QML / "HomePage.qml").write_text(
            (root / QML / "HomePage.qml").read_text()
            + 'ThemedCheckBox {\n    objectName: "nightMode"\n}\n')
        assert diff(load(root), root) == [f"control in QML, not in {MAP}: HomePage.qml objectName=nightMode"]
        update(root)
        added = [e for e in load(root)["controls"] if e.get("objectName") == "nightMode"][0]
        assert added["name"] == "Home: Night mode" and "effect" not in added, added
        msgs = problems_of(load(root), root) + coverage_problems(load(root), root)
        assert any("without an effect" in m for m in msgs) and any("names HomePage.qml nightMode" in m for m in msgs), msgs
        (root / BASELINE).write_text("HomePage.qml nightMode\nHomePage.qml connectButton\n", encoding="utf-8")
        msgs = coverage_problems(load(root), root)
        assert msgs == [f"{BASELINE} lists HomePage.qml connectButton, which a test now names or which is gone: drop the line (coverage --shrink)"], msgs
        assert coverage(root, shrink=True) == 0 and baseline(root) == ["HomePage.qml nightMode"]
        fill(root)
        assert check(root) == 0
        (root / QML / "HomePage.qml").write_text("Item {}\n")
        assert len(diff(load(root), root)) == 2
        update(root)
        assert load(root)["controls"] == []
        (root / QML / "Keys.qml").write_text(
            'Item {\n    ThemedButton { objectName: "a"; visible: x }\n'
            '    ThemedButton {\n        objectName: n.name + "Go"\n        text: "\\u00D7 {"\n    }\n'
            '    ThemedButton {\n        objectName: "p" + i + "q" + j\n    }\n'
            '    ThemedButton {\n        objectName: model.key\n        text: "Pick"  // }\n    }\n'
            '    ThemedButton {\n        objectName: (s ? "same_" : "other_") + i\n    }\n'
            '    ThemedButton {\n        objectName: "r" + (s ? "x" : f(")")) + i\n    }\n'
            "    ThemedButton {\n        objectName: 'q' + x\n        tip: 'a } + b'\n        alt: `${n} { +`\n    }\n}\n")
        update(root)
        got = {(c.get("objectName") or c.get("text")): c["name"] for c in load(root)["controls"] if c["file"] == "Keys.qml"}
        assert got == {"a": "A", "*Go": "× {", "p*q*": "P", "Pick": "Pick", "same_*|other_*": "Same", "r*": "R", "q*": "Q"}, got
        (root / QML / "Bare.qml").write_text("Item {\n    SegmentButton {\n        checked: true\n    }\n}\n")
        update(root)
        assert [(c["type"], c["name"]) for c in load(root)["controls"] if c["file"] == "Bare.qml"] == [("SegmentButton", "Segment")]
        assert any("without an objectName" in m for m in problems_of(load(root), root))
        (root / QML / "Both.qml").write_text(
            'import QtQuick\n// wrapper\nThemedButton {\n    objectName: "root"\n}\n')
        (root / QML / "Use.qml").write_text(
            'Item {\n    component Mine: ThemedButton {\n        flat: true\n    }\n'
            '    ThemedButton {\n        id: go\n        objectName: "goButton"\n        text: "Go"\n    }\n}\n')
        for stale in ("Keys.qml", "Bare.qml"):
            (root / QML / stale).unlink()
        update(root)
        rows = [c for c in load(root)["controls"] if c["file"] in ("Both.qml", "Use.qml")]
        assert rows == [{"name": "Go", "type": "ThemedButton", "file": "Use.qml", "objectName": "goButton", "id": "go"}], rows
        assert "\\u" not in (root / MAP).read_text(encoding="utf-8")

    selftest_places()
    selftest_names_and_find()
    print("feature_map selftest: ok")
    return 0


def world(tmp):
    """A small app: a page with a button that opens a panel (a file of its own,
    used by the page) which holds another button; a menu in the frame."""
    root = Path(tmp)
    (root / QML).mkdir(parents=True)
    for sub in TESTS:
        (root / sub).mkdir(parents=True)
    (root / QML / "Main.qml").write_text('Item {\n    HomePage {}\n    Nav {}\n}\n')
    (root / QML / "Nav.qml").write_text('Item {\n    ThemedButton {\n        objectName: "navHome"\n        text: "Home"\n    }\n}\n')
    (root / QML / "HomePage.qml").write_text(
        'Item {\n    ThemedButton {\n        objectName: "openPanel"\n        text: "Open"\n    }\n    Panel {}\n}\n')
    (root / QML / "Panel.qml").write_text(
        'Item {\n    ThemedButton {\n        objectName: "wipe"\n        text: "Wipe"\n    }\n'
        '    ThemedButton {\n        objectName: "wipeKeep"\n        text: "Wipe"\n    }\n}\n')
    update(root)
    data = load(root)
    data["places"] = [{"name": "Panel", "in": "Home", "via": "openPanel"}]
    by = {e["objectName"]: e for e in data["controls"]}
    by["navHome"].update({"in": "App frame", "name": "App frame: Home"})
    by["wipe"].update({"in": "Panel", "name": "Panel: Wipe", "effect": "deletes-file"})
    by["wipeKeep"].update({"in": "Panel", "name": "Panel: Keep", "effect": "safe"})
    by["openPanel"]["effect"] = by["navHome"]["effect"] = "safe"
    for e in data["pages"]:
        e["state"] = "the start" if e["name"] == "Home" else "always"
    save(root, data)
    for key in ("navHome", "openPanel", "wipe", "wipeKeep"):
        (root / "tests/app" / f"t_{key}.cpp").write_text(f'x("{key}");\n')
    coverage(root, shrink=True)
    return root


def selftest_places():
    with tempfile.TemporaryDirectory() as tmp:
        root = world(tmp)
        assert check(root) == 0
        data = load(root)

        def broken(mutate, want):
            bad = json.loads(json.dumps(data))
            mutate(bad)
            msgs = problems_of(bad, root)
            assert any(want in m for m in msgs), (want, msgs)

        by = lambda d, k: [e for e in d["controls"] if e["objectName"] == k][0]
        broken(lambda d: by(d, "wipe").pop("in"), "control without a place")
        broken(lambda d: by(d, "wipe").update({"in": "Nowhere"}), "which is no page or place")
        broken(lambda d: d["places"][0].update({"via": "gone"}), "'gone', which is no control in the map")
        broken(lambda d: (d["places"][0].pop("via")), "place without a way in")
        broken(lambda d: d["places"][0].update({"in": "Nowhere"}), "'Nowhere', which is no page or place")
        broken(lambda d: d["places"][0].update({"in": "Settings"}) or d["pages"].append({"name": "Settings", "file": "SettingsPage.qml", "state": "x"}), "is reached from ['Home']")
        broken(lambda d: d["places"][0].update({"via": "wipe"}), "opened from inside itself")
        broken(lambda d: by(d, "navHome").update({"in": "Panel", "name": "Panel: Home"}), "is reached from ['App frame']")
        broken(lambda d: by(d, "wipe").pop("effect"), "without an effect")
        broken(lambda d: by(d, "wipe").update({"effect": "dangerous"}), "unknown effect")
        broken(lambda d: by(d, "wipeKeep").update({"name": "Panel: Wipe"}), "name used by 2 controls")
        broken(lambda d: by(d, "wipeKeep").update({"name": "Keep"}), "does not say where it is")
        broken(lambda d: by(d, "wipeKeep").update({"name": "Panel: wipeKeep"}), "is an identifier")
        broken(lambda d: d["pages"][0].pop("state"), "page without a way in")
        ix = Index(data, root)
        assert ix.ways("Panel") == ['Home page (the start) > Panel (press "Home: Open")'], ix.ways("Panel")
        assert ix.derived("Panel.qml") == {"Home"} and ix.derived("Nav.qml") == {"App frame"}


def selftest_names_and_find():
    with tempfile.TemporaryDirectory() as tmp:
        root = world(tmp)
        out = find(root, ["wipe", "panel"])
        assert out and out[0].splitlines()[0] == "Panel: Wipe  [deletes-file]", out
        assert 'where: Home page (the start) > Panel (press "Home: Open")' in out[0], out[0]
        assert out[0].splitlines()[2].strip() == f"{QML}/Panel.qml:2  objectName: wipe", out[0]
        assert find(root, ["zzz"]) == []
        assert len(find(root, ["panel"], limit=1)) == 1
        data = load(root)
        by = {e["objectName"]: e for e in data["controls"]}
        by["wipe"]["objectName"] = "wipe_*"
        by["wipeKeep"]["objectName"] = "keep_*_x*"
        save(root, data)
        (root / "tests/app/t_wipe.cpp").write_text('a("wipe_" + n); c(" keep_");\n')
        assert untested(load(root), root) == ["Panel.qml keep_*_x*"]
        (root / "tests/app/t_wipeKeep.cpp").write_text('d(n + "keep_" + i + "_xy");\n')
        assert untested(load(root), root) == []
        assert named_in("a_*", 'x("a_" + n)') and not named_in("a_*", 'x(a_ + n)')
        assert named_in("*Dismiss", 'x(n + "Dismiss")') and not named_in("name", 'x(name + 1); "names"')
        assert named_in("same_*|other_*", 'f("other_" + i)') and not named_in("same_*|other_*", 'f("some_" + i)')
        assert named_in("p*q*", 'f("p" + a + "q")') and named_in("plugpage_*_*", '"plugpage_" + i')


def main(argv):
    sys.stdout.reconfigure(encoding="utf-8")
    cmd = argv[1] if len(argv) > 1 else ""
    if cmd == "selftest" and len(argv) == 2:
        return selftest()
    if cmd == "check" and len(argv) == 2:
        return check(ROOT)
    if cmd == "update" and len(argv) == 2:
        update(ROOT)
        return 0
    if cmd == "coverage" and len(argv) in (2, 3) and argv[2:] in ([], ["--shrink"]):
        return coverage(ROOT, shrink=len(argv) == 3)
    if cmd == "find" and len(argv) > 2:
        found = find(ROOT, argv[2:])
        print("\n".join(found) if found else "no match")
        return 0 if found else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
