"""The feature map's walk and the app's main flows, on the driven app
(docs/testing.md, ADR-0079); run through feature_drive.py.

usage:
  feature_drive.py walk [--exe PATH] [--form desktop|phone|both] [--out DIR] [--only WORDS] [--check-skips]
  feature_drive.py flows [--exe PATH] [--flow WORDS] [--out DIR]
  feature_walk.py selftest

walk: on mock://demo, in each form, goes to every control of
app/feature_map.json by its way there, checks it shows, and presses it when
its effect is safe. It fails on a crash, a hang, a new warning (QML's among
them) or a control it cannot reach; a control it does not press, or cannot
reach for a state the map names only in words, is listed as skipped with
why. Every screen it reaches is shot once per form.

flows: runs app/feature_flows.json, steps in the map's names, each with what
must be seen after it, and a shot after every step.

Both write report.json and the shots under --out (default: a fresh folder
under the temp folder), print one JSON line and exit 0 when nothing failed.
"""
import argparse
import importlib.util
import json
import re
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FLOWS = ROOT / "app" / "feature_flows.json"
SKIPS = ROOT / "app" / "feature_walk_skips.txt"
FORMS = {"desktop": "1280x800", "phone": "412x860"}
FORM_ONLY = {"Side rail": "desktop", "Tab bar": "phone"}
ACTIONS = ("go", "press", "type", "pick", "file", "restart", "exists", "logged")
RECORDINGS = ("tests/fixtures/recording/cruise", "tests/fixtures/recording/findings")
SEE_WAIT = 10.0


def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / "scripts" / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


FD = load("feature_drive")


class Failed(Exception):
    pass


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")[:60] or "window"


class App:
    """One driven app on one run folder, started again on demand."""

    def __init__(self, exe, run, form, fmap):
        self.exe, self.run, self.form, self.map = exe, Path(run), form, fmap
        self.d = None
        self.seen = 0
        self.starts = 0

    def args(self, *argv):
        return FD.parser().parse_args(["--run", str(self.run), *argv])

    def start(self, uri="mock://demo", keep=False):
        self.stop()
        argv = ["start", "--exe", str(self.exe), "--size", FORMS[self.form], "--form", self.form]
        argv += (["--uri", uri] if uri else []) + (["--keep-prefs"] if keep else [])
        for folder in RECORDINGS:
            argv += ["--recording", str(ROOT / folder)]
        out = FD.start(self.args(*argv))
        self.starts += 1
        if not out.get("ok"):
            self.stop()
            out = FD.start(self.args(*argv))
        if not out.get("ok"):
            raise Failed(f"start: {out.get('error')}")
        self.d = FD.Driver(self.args("read", "x"), self.map)
        self.seen = self.log()["warningsSeen"]

    def stop(self):
        FD.stop(self.args("stop"))
        self.d = None

    def log(self):
        answer = self.d.send({"cmd": "log"})
        if not answer.get("ok"):
            raise Failed(f"log: {answer.get('error')}")
        return answer

    def health(self):
        """None while the app runs, answers and logged no new warning; else
        (kind, detail), kind crash, hang or warning."""
        if not FD.ours(self.d.state):
            tail = (self.run / "app.log").read_text(encoding="utf-8", errors="replace")[-400:]
            return "crash", tail.strip()
        ping = FD.talk(self.d.state, {"cmd": "ping"}, 10)
        if not ping.get("ok"):
            return "hang", ping.get("error")
        log = self.log()
        if log["warningsSeen"] > self.seen:
            new = log["warnings"][-(log["warningsSeen"] - self.seen):]
            self.seen = log["warningsSeen"]
            return "warning", " | ".join(FD.short(w, 300) for w in new)
        return None

    def shot(self, file):
        return self.d.send({"cmd": "shot", "file": str(Path(file).resolve())})

    def drive(self, verb, name, *rest, allow=(), text=None, nth=None):
        """One feature_drive command on this app, gated as on the command line."""
        argv = [verb, name, *rest]
        for effect in allow:
            argv += ["--allow", effect]
        if text is not None:
            argv += ["--text", text]
        if nth is not None:
            argv += ["--nth", str(nth)]
        args = self.args(*argv)
        self.d.args = args
        try:
            return FD.command(args, self.d)
        except FD.Refused as r:
            return {"ok": False, "error": f"refused: {r}"}


def places_of(fmap, entry):
    return {s["name"] for chain in fmap.chains(entry) for s in chain}


def needs_of(fmap, entry):
    """The states in words, with no control to open them, on its ways there."""
    out = []
    for chain in fmap.chains(entry):
        for s in chain:
            if s["state"] and not s["via"] and s["name"] not in FORM_ONLY and s["state"] not in out:
                out.append(s["state"])
    return out


def gated_openers(fmap, entry):
    """The gated control that opens a place on every way there, named with
    its effect; "" when a way has none."""
    found = ""
    for chain in fmap.chains(entry):
        hit = ""
        for s in chain:
            if s["via"]:
                e = fmap.opener(s)
                if e.get("effect") in FD.GATED:
                    hit = f"{e['name']} ({e['effect']})"
        if not hit:
            return ""
        found = found or hit
    return found


def load_skips(path=SKIPS):
    """The skip list's lines: [form] <name, * for any text> TAB <why>."""
    out = []
    for n, line in enumerate(Path(path).read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        name, _, why = line.partition("\t")
        form = None
        hit = re.match(r"\[(desktop|phone)\] (.*)", name)
        if hit:
            form, name = hit.groups()
        if not why.strip():
            raise Failed(f"{path}:{n}: no reason after a tab")
        out.append((form, name.strip(), why.strip(), n))
    return out


def skip_of(skips, form, name):
    for f, pattern, why, _ in skips:
        if f in (None, form) and FD.name_matches(pattern.lower(), name.lower()):
            return why
    return ""


def walk_order(fmap):
    def key(e):
        chains = fmap.chains(e)
        return (" > ".join(s["name"] for s in chains[0]) if chains else "~", e["name"])
    return sorted(fmap.controls, key=key)


class Walk:
    def __init__(self, app, out, fmap, skips=()):
        self.app, self.out, self.map, self.skips = app, Path(out), fmap, skips
        self.rows = []
        self.shots = set()
        self.reached_listed = set()
        self.check_skips = False

    def note(self, entry, result, why="", way=""):
        self.rows.append({"form": self.app.form, "name": entry["name"], "result": result,
                          "why": why, "way": way})
        return result

    def unhealthy(self, entry, when):
        bad = self.app.health()
        if bad is None:
            return False
        kind, detail = bad
        self.note(entry, "failed", f"{kind} after {when}: {detail}")
        if kind != "warning":
            self.app.start()
        return True

    def reach(self, entry):
        try:
            return self.app.d.go(entry, {"object": entry["objectName"]})
        except FD.Refused as r:
            return {"ok": False, "error": str(r)}

    def screen(self, entry):
        where = entry["in"] if isinstance(entry["in"], str) else "-".join(entry["in"])
        if where in self.shots:
            return
        self.shots.add(where)
        self.app.shot(self.out / f"{self.app.form}-{slug(where)}.png")

    def visit(self, entry):
        form = self.app.form
        if not entry.get("objectName"):
            return self.note(entry, "skipped", "no objectName in the map")
        only = sorted({FORM_ONLY[p] for p in places_of(self.map, entry) if p in FORM_ONLY})
        if only and form not in only:
            return self.note(entry, "skipped", f"the {only[0]} form only")
        gated = gated_openers(self.map, entry)
        if gated:
            return self.note(entry, "skipped", f"opened by {gated}: not pressed by the walk")
        listed = skip_of(self.skips, form, entry["name"])
        if listed and not self.check_skips:
            return self.note(entry, "skipped", listed)
        there = self.reach(entry)
        if self.unhealthy(entry, "the way there"):
            return "failed"
        if not there.get("ok") and not listed:
            self.app.start()
            there = self.reach(entry)
        if not there.get("ok"):
            if listed:
                return self.note(entry, "skipped", listed)
            needs = needs_of(self.map, entry)
            return self.note(entry, "failed", f"cannot be reached: {there.get('error')}"
                             + (f" (the map's states: {'; '.join(needs)})" if needs else ""))
        if listed:
            self.reached_listed.add(entry["name"])
        way = there.get("way", "")
        self.screen(entry)
        effect = entry.get("effect")
        if effect != "safe":
            return self.note(entry, "shown", f"{effect}: shown, not pressed", way)
        answer = self.press(entry)
        if answer.get("error", "").startswith("outside the window"):
            # trap: a panel that just opened may still grow, so the scroll into view falls short once
            time.sleep(0.5)
            answer = self.press(entry)
        if answer.get("error", "").startswith(("covered", "not shown", "outside the window")):
            # trap: earlier presses (a preset added a page) can leave the control off the current page; fresh state reaches it
            self.app.start()
            self.reach(entry)
            answer = self.press(entry)
        if self.unhealthy(entry, "the press"):
            return "failed"
        error = answer.get("error", "")
        if answer.get("ok"):
            return self.note(entry, "pressed", "", way)
        if error.startswith("disabled"):
            return self.note(entry, "shown", f"disabled on mock://demo: {error}", way)
        if error.startswith("refused"):
            return self.note(entry, "shown", error, way)
        if error.startswith("no answer"):
            self.app.start()
            return self.note(entry, "failed", f"hang: {error}", way)
        return self.note(entry, "failed", f"press: {error}", way)

    def press(self, entry):
        """The first shown control the entry's key names: one press per entry."""
        key = entry["objectName"]
        self.app.d.args.nth = 0
        try:
            req = self.app.d.gated({"object": key, "nth": 0})
        except FD.Refused as r:
            return {"ok": False, "error": f"refused: {r}"}
        finally:
            self.app.d.args.nth = None
        return self.app.d.press_req(req)


def walk(args):
    fmap = FD.Map()
    out = Path(args.out or tempfile.mkdtemp(prefix="havne-walk-"))
    out.mkdir(parents=True, exist_ok=True)
    forms = list(FORMS) if args.form == "both" else [args.form]
    rows, began = [], time.monotonic()
    words = [w.lower() for w in (args.only or "").split()]
    order = [e for e in walk_order(fmap) if all(w in e["name"].lower() for w in words)]
    skips = load_skips()
    reached = []
    for form in forms:
        app = App(exe_of(args), out / f"run-{form}", form, fmap)
        w = Walk(app, out, fmap, skips)
        w.check_skips = args.check_skips
        reached.append(w.reached_listed)
        try:
            app.start()
            app.shot(out / f"{form}-start.png")
            page = None
            for entry in order:
                chains = fmap.chains(entry)
                here = chains[0][0]["name"] if chains else None
                if here != page and page is not None:
                    app.start()
                page = here
                w.visit(entry)
        except Failed as f:
            w.rows.append({"form": form, "name": "(the app)", "result": "failed", "why": str(f), "way": ""})
        finally:
            app.stop()
        rows += w.rows
        rows.append({"form": form, "name": "(starts)", "result": "info", "why": str(app.starts), "way": ""})
    if len(forms) == len(FORMS) and not words and args.check_skips:
        rows += stale_skips(skips, order, reached)
    return report(out, "walk", rows, began)


def stale_skips(skips, order, reached):
    """A line of the skip list that no control needs any more: every control
    it names was reached in every form it is for."""
    out = []
    for form, pattern, why, n in skips:
        named = [e["name"] for e in order if skip_of([(form, pattern, why, n)], form or "desktop", e["name"])]
        sets = [reached[i] for i, f in enumerate(FORMS) if form in (None, f)]
        if not named or all(all(name in s for s in sets) for name in named):
            out.append({"form": form or "-", "name": f"{SKIPS.name}:{n}", "result": "failed",
                        "why": f"{pattern}: " + ("reached: drop the line" if named else "names no control"),
                        "way": ""})
    return out


def report(out, what, rows, began):
    (out / "report.json").write_text(json.dumps(rows, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    counts = {}
    for r in rows:
        counts[r["result"]] = counts.get(r["result"], 0) + 1
    failed = [f"{r['form']}: {r['name']}: {FD.short(r['why'], 200)}" for r in rows if r["result"] == "failed"]
    return {"ok": not failed, what: counts, "seconds": round(time.monotonic() - began),
            "failed": failed[:20], "report": str(out / "report.json")}


def load_flows(path=FLOWS):
    return json.loads(Path(path).read_text(encoding="utf-8"))["flows"]


def action_of(step):
    found = [a for a in ACTIONS if a in step]
    if len(found) != 1:
        raise Failed(f"a step needs one of {', '.join(ACTIONS)}: {step}")
    return found[0]


def flow_problems(fmap, flows):
    """Every name a flow uses is the map's, every effect a step allows is
    gated, every condition is one wait knows."""
    out = []
    for flow in flows:
        for i, step in enumerate(flow["steps"]):
            where = f"{flow['name']} step {i + 1}"
            try:
                act = action_of(step)
            except Failed as f:
                out.append(f"{where}: {f}")
                continue
            names = [step[act]] if act in ("go", "press", "type", "pick") else []
            for name, cond in step.get("see", []):
                names.append(name)
                try:
                    FD.condition(cond)
                except FD.Refused as r:
                    out.append(f"{where}: {r}")
            for name in names:
                try:
                    fmap.resolve(name)
                except FD.Refused as r:
                    out.append(f"{where}: {r}")
            for effect in step.get("allow", []):
                if effect not in FD.GATED:
                    out.append(f"{where}: {effect} is no gated effect")
    return out


def run_step(app, step):
    act = action_of(step)
    if act == "restart":
        app.start(uri=step["restart"] or None, keep=True)
        return {"ok": True}
    if act == "file":
        path = Path(step["file"].replace("{run}", str(app.run)))
        return app.drive("file", str(path if path.is_absolute() else ROOT / path))
    if act == "logged":
        end = time.monotonic() + step.get("timeout", SEE_WAIT)
        while True:
            lines = app.log()["activity"]
            if any(step["logged"] in line for line in lines):
                return {"ok": True}
            if time.monotonic() > end:
                return {"ok": False, "error": f"no activity line has {step['logged']!r}; last: "
                        + FD.short((lines or [''])[-1])}
            time.sleep(0.2)
    if act == "exists":
        hit = sorted(app.run.glob(step["exists"]))
        return {"ok": bool(hit) and all(p.stat().st_size > 0 for p in hit),
                "error": f"no file {step['exists']} in the run's folder"}
    rest = [step["value"]] if act in ("type", "pick") else []
    if act == "type" and step.get("enter"):
        rest.append("--enter")
    return app.drive(act, step[act], *rest, allow=step.get("allow", ()), text=step.get("text"), nth=step.get("nth"))


def run_flow(app, flow, out):
    rows = []
    app.start(uri=flow.get("uri", "mock://demo"))
    for i, step in enumerate(flow["steps"], 1):
        label = f"{flow['name']} {i}: {action_of(step)} {step.get(action_of(step))}"
        answer = run_step(app, step)
        why = "" if answer.get("ok") else answer.get("error", "")
        for name, cond in step.get("see", []) if not why else []:
            seen = app.drive("wait", name, cond, "--timeout", str(step.get("timeout", SEE_WAIT)))
            if not seen.get("ok"):
                why = f"{name} {cond}: {seen.get('error')} {seen.get('read', '')}"
                break
        bad = app.health()
        if bad and not why:
            why = f"{bad[0]}: {bad[1]}"
        if bad is None or bad[0] == "warning":
            app.shot(out / f"flow-{slug(flow['name'])}-{i:02}.png")
        rows.append({"form": app.form, "name": label, "result": "failed" if why else "passed", "why": why, "way": ""})
        if why:
            break
    FD.command(app.args("log", "--out", str(out / f"flow-{slug(flow['name'])}-log.txt")), app.d)
    return rows


def flows(args):
    fmap = FD.Map()
    out = Path(args.out or tempfile.mkdtemp(prefix="havne-flows-"))
    out.mkdir(parents=True, exist_ok=True)
    began = time.monotonic()
    rows = [{"form": "-", "name": "(the flows file)", "result": "failed", "why": p, "way": ""}
            for p in flow_problems(fmap, load_flows())]
    words = [w.lower() for w in (args.flow or "").split()]
    for n, flow in enumerate(load_flows()):
        if not all(w in flow["name"].lower() for w in words):
            continue
        app = App(exe_of(args), out / f"run-flow{n}", flow.get("form", "desktop"), fmap)
        try:
            rows += run_flow(app, flow, out)
        except Failed as f:
            rows.append({"form": app.form, "name": flow["name"], "result": "failed", "why": str(f), "way": ""})
        finally:
            app.stop()
    return report(out, "flows", rows, began)


def exe_of(args):
    return Path(args.exe).resolve() if args.exe else FD.find_exe()


def selftest():
    fmap = FD.Map()
    problems = flow_problems(fmap, load_flows())
    assert not problems, problems
    for form, pattern, why, n in load_skips():
        assert any(skip_of([(form, pattern, why, n)], form or "desktop", e["name"]) for e in fmap.controls), \
            f"{SKIPS.name}:{n}: {pattern} names no control in the map"
    names = {f["name"] for f in load_flows()}
    assert len(names) == len(load_flows()), "two flows share a name"
    rail = next(e for e in fmap.controls if e["name"] == "Side rail: A page")
    tab = next(e for e in fmap.controls if e["name"] == "Tab bar: A page tab")
    assert "Side rail" in places_of(fmap, rail) and "Tab bar" in places_of(fmap, tab)
    held = next(e for e in fmap.controls if e.get("objectName") == "heldBandRecover")
    assert any("recovery is held" in n for n in needs_of(fmap, held)), needs_of(fmap, held)
    bad = [{"name": "x", "steps": [{"press": "no such control at all"}, {"go": "a", "press": "b"},
                                   {"press": "Display settings: Larger", "allow": ["safe"],
                                    "see": [["Display settings: Larger", "shiny"]]}]}]
    got = flow_problems(fmap, bad)
    assert len(got) == 4 and "no control named" in got[0] and "one of" in got[1], got
    assert "unknown condition" in got[2] and "no gated effect" in got[3], got
    run = Path(tempfile.mkdtemp())
    assert FD.dialog_path(str(run / "a.csv"), run) == (run / "a.csv").resolve()
    for outside in (ROOT / "CMakeLists.txt", run.parent / "elsewhere.csv", ROOT / "tests" / "no-such-file"):
        try:
            FD.dialog_path(str(outside), run)
            raise AssertionError(f"{outside} answered a dialog")
        except FD.Refused:
            pass
    assert slug("Signal import panel") == "signal-import-panel" and slug("") == "window"
    order = [e["name"] for e in walk_order(fmap)]
    assert len(order) == len(fmap.controls)
    print("feature_walk selftest ok")
    return 0


def parser():
    p = argparse.ArgumentParser(prog="feature_drive.py", description=__doc__.split("\n")[0])
    sub = p.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("walk")
    w.add_argument("--form", choices=["desktop", "phone", "both"], default="both")
    w.add_argument("--only")
    w.add_argument("--check-skips", action="store_true",
                   help="try the skip list's controls too; with both forms, a line none needs fails")
    f = sub.add_parser("flows")
    f.add_argument("--flow")
    for s in (w, f):
        s.add_argument("--exe")
        s.add_argument("--out")
    return p


def main(argv):
    sys.stdout.reconfigure(encoding="utf-8")
    if argv[1:] == ["selftest"]:
        return selftest()
    args = parser().parse_args(argv[1:])
    try:
        out = walk(args) if args.cmd == "walk" else flows(args)
    except (Failed, FD.Refused) as e:
        out = {"ok": False, "error": str(e)}
    print(json.dumps(out, ensure_ascii=False))
    return 0 if out.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
