"""Drive the running app by the feature map's names (docs/testing.md, ADR-0079).

A build configured with the grab hook on opens a local command channel when
HAVNE_DRIVE (the channel's name) and HAVNE_DRIVE_TOKEN are set; this is its
client. The app runs offscreen with its own preferences. Every command
prints one JSON line and exits 0 when its "ok" is true, else 1.

usage:
  feature_drive.py start [--exe PATH] [--uri URI] [--size WxH] [--form desktop|phone] [--keep-prefs]
  feature_drive.py go <name>
  feature_drive.py press <name>
  feature_drive.py type <name> <text> [--enter]
  feature_drive.py pick <name> <option>
  feature_drive.py read <name> [text|enabled|checked|visible]
  feature_drive.py wait <name> <condition> [--timeout S]
  feature_drive.py shot [<name>] [--out FILE]
  feature_drive.py log [--out FILE]
  feature_drive.py file <path>  feature_drive.py walk|flows ...   (scripts/feature_walk.py)
  feature_drive.py stop
  feature_drive.py selftest

<name> is a control's name in app/feature_map.json (case aside) or an
objectName one of its keys matches. Where a key matches several shown
controls, --text picks by label and --nth by place. A control whose effect is
writes-module, deletes-file or leaves-app is refused unless --allow names that
effect, judged on the one object really pressed: the entry with its whole
objectName, else every entry whose key matches it. A condition is visible, enabled or checked, ! before one, text=<exact>
or text~<part>. start takes mock://, replay:// or the fake J2534 DLL only,
and the driven app refuses any other address it is told to connect to.
type clears the field first, so "" empties it.
--run DIR (or HAVNE_DRIVE_RUN) holds one run's state; by default one folder
for the user under the temp folder. stop ends the app by its PID, once the
PID's start time is the run's (a reused PID is not the app).
"""
import argparse
import getpass
import importlib.util
import json
import os
import re
import secrets
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GATED = {
    "writes-module": "a module write",
    "deletes-file": "a delete",
    "leaves-app": "leaving the app",
}
FAKE = re.compile(r"^(lib)?fake_j2534\.(dll|so|dylib)$")
STEP_WAIT = 3.0


def load_map_module():
    spec = importlib.util.spec_from_file_location("feature_map", ROOT / "scripts" / "feature_map.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


FM = load_map_module()


def uri_allowed(uri):
    if uri.startswith(("mock://", "replay://")):
        return True
    if not uri.startswith("j2534://"):
        return False
    path = uri[len("j2534://"):].split("?", 1)[0]
    return bool(FAKE.match(re.split(r"[\\/]", path)[-1].lower()))


def name_matches(pattern, name):
    if not pattern or not name:
        return False
    for alt in pattern.split("|"):
        if re.fullmatch(".*".join(re.escape(p) for p in alt.split("*")), name, re.S):
            return True
    return False


def label_matches(label, hint):
    """A label is the hint, starts it, or opens a bracket in it ("Dash" in
    "pick Dashboard (Dash on the tab bar)")."""
    label, hint = (label or "").strip().lower(), (hint or "").strip().lower()
    return bool(label) and (hint == label or hint.startswith(label + " ") or f"({label} " in hint)


class Refused(Exception):
    pass


class Map:
    def __init__(self, root=ROOT):
        self.data = FM.load(root)
        self.pages = {e["name"]: e for e in self.data["pages"]}
        self.places = {e["name"]: e for e in self.data.get("places", [])}
        self.controls = self.data["controls"]

    def resolve(self, name):
        low = name.lower()
        for e in self.controls:
            if e["name"].lower() == low:
                if not e.get("objectName"):
                    raise Refused(f"{e['name']} has no objectName: give it one (docs/testing.md)")
                return e, e["objectName"]
        judged = self.judged(name)
        if judged:
            return judged[0], name
        near = [f.split("  [")[0] for f in FM.find(ROOT, name.split(), limit=3)]
        raise Refused(f"no control named {name!r}" + (f"; near: {' | '.join(near)}" if near else ""))

    def judged(self, name):
        """The entries that judge the object called name: the ones with it as
        a whole objectName (an alternative with no *), else every one with a
        pattern it matches."""
        exact = [e for e in self.controls
                 if name in [a for a in (e.get("objectName") or "").split("|") if "*" not in a]]
        return exact or [e for e in self.controls if name_matches(e.get("objectName", ""), name)]

    def gate_object(self, name, allow):
        """Gates the object really pressed on every entry that judges it."""
        judged = self.judged(name)
        if not judged:
            raise Refused(f"{name} is in no entry of the map")
        for e in judged:
            gate(e, allow)

    def twins(self, entry):
        """The same control in other places, by its name past the place and
        its type: "Menu drawer: A page" for "Side rail: A page", then the tab
        bar's "A page tab"."""
        what = entry["name"].split(": ", 1)[-1]
        same = [e for e in self.controls if e is not entry and e.get("objectName")
                and e.get("type") == entry.get("type") and e["name"].split(": ", 1)[-1] == what]
        tabs = [e for e in self.controls if e is not entry and e.get("objectName")
                and e["name"].split(": ", 1)[-1] == what + " tab" and e.get("type") == "TabButton"]
        return same + tabs

    def by_key(self, key):
        for e in self.controls:
            if e.get("objectName") == key:
                return e
        return None

    def within(self, names, seen=()):
        """The places and pages names are in, themselves among them."""
        out = set(names)
        for n in names:
            if n in self.places and n not in seen:
                out |= self.within(FM.parents(self.places[n]), seen + (n,))
        return out

    def opener(self, step):
        """The entry of the control that opens a step: of those with its
        objectName, one within a place the step's place is in."""
        same = [e for e in self.controls if e.get("objectName") == step["via"]]
        place = self.places.get(step["name"]) or self.pages.get(step["name"]) or {}
        inside = [e for e in same if self.within(FM.parents(e)) & set(FM.parents(place))]
        return (inside or same or [self.resolve(step["via"])[0]])[0]

    def chains(self, entry):
        def up(name, seen):
            if name in self.pages:
                return [[self.step(self.pages[name])]]
            place = self.places.get(name)
            if place is None or name in seen:
                return []
            return [c + [self.step(place)] for parent in FM.parents(place) for c in up(parent, seen + (name,))]
        out = []
        for where in FM.parents(entry):
            out += up(where, ())
        return out

    @staticmethod
    def step(e):
        return {"name": e["name"], "via": e.get("via"), "state": e.get("state")}


def gate(entry, allow):
    effect = entry.get("effect")
    if effect not in FM.EFFECTS:
        raise Refused(f"{entry['name']} has no judged effect in the map")
    if effect in GATED and effect not in (allow or []):
        raise Refused(f"{entry['name']} is {effect} ({GATED[effect]}): pass --allow {effect}")


def run_dir(given):
    path = Path(given or os.environ.get("HAVNE_DRIVE_RUN")
                or Path(tempfile.gettempdir()) / f"havne-drive-{getpass.getuser()}")
    path.mkdir(mode=0o700, parents=True, exist_ok=True)
    return path


def read_state(run):
    try:
        return json.loads((run / "state.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def alive(pid):
    if os.name == "nt":
        import ctypes
        k32 = ctypes.windll.kernel32
        handle = k32.OpenProcess(0x1000, False, pid)
        if not handle:
            return False
        code = ctypes.c_ulong()
        ok = k32.GetExitCodeProcess(handle, ctypes.byref(code))
        k32.CloseHandle(handle)
        return bool(ok) and code.value == 259
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    try:
        waited, _ = os.waitpid(pid, os.WNOHANG)
        return waited == 0
    except ChildProcessError:
        return True


def started(pid):
    """When the process with this PID started, as the OS keeps it; None when
    there is none or it cannot be read."""
    if os.name == "nt":
        import ctypes
        from ctypes import wintypes
        k32 = ctypes.windll.kernel32
        handle = k32.OpenProcess(0x1000, False, pid)
        if not handle:
            return None
        times = [wintypes.FILETIME() for _ in range(4)]
        ok = k32.GetProcessTimes(handle, *(ctypes.byref(t) for t in times))
        k32.CloseHandle(handle)
        return f"{times[0].dwHighDateTime}:{times[0].dwLowDateTime}" if ok else None
    try:
        return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[19]
    except (OSError, IndexError):
        pass
    try:
        ps = subprocess.run(["ps", "-o", "lstart=", "-p", str(pid)], capture_output=True, text=True, timeout=5)
    except (OSError, subprocess.SubprocessError):
        return None
    return ps.stdout.strip() or None


def ours(state):
    """The run's app still runs: its PID is alive and started when the
    run's app did, so a PID the OS gave again is not it."""
    return (bool(state) and state.get("started") is not None and alive(state["pid"])
            and started(state["pid"]) == state["started"])


def talk(state, req, timeout):
    data = (json.dumps(dict(req, token=state["token"])) + "\n").encode()
    got = {}

    def exchange():
        deadline = time.monotonic() + timeout
        while True:
            try:
                if os.name == "nt":
                    with open("\\\\.\\pipe\\" + state["name"], "r+b", buffering=0) as f:
                        f.write(data)
                        got["line"] = read_line(f.read)
                else:
                    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
                        s.settimeout(timeout)
                        s.connect(state["name"])
                        s.sendall(data)
                        got["line"] = read_line(lambda n: s.recv(n))
                return
            except OSError as e:
                if time.monotonic() > deadline or "line" in got:
                    got["error"] = str(e)
                    return
                time.sleep(0.05)

    t = threading.Thread(target=exchange, daemon=True)
    t.start()
    t.join(timeout + 1)
    if "line" in got:
        try:
            return json.loads(got["line"])
        except ValueError:
            return {"ok": False, "error": "a garbled answer"}
    return {"ok": False, "error": got.get("error") or f"no answer in {timeout:g} s"}


def read_line(read):
    buf = b""
    while not buf.endswith(b"\n"):
        chunk = read(65536)
        if not chunk:
            break
        buf += chunk
    return buf.decode("utf-8", "replace")


class Driver:
    def __init__(self, args, fmap):
        self.args = args
        self.map = fmap
        self.run = run_dir(args.run)
        self.state = None

    def send(self, req, timeout=15.0):
        if self.state is None:
            self.state = read_state(self.run)
            if not ours(self.state):
                raise Refused(f"no app running for {self.run}: start one")
        return talk(self.state, req, timeout)

    def target(self, name):
        entry, key = self.map.resolve(name)
        return entry, self.concrete(key, [self.args.text] if self.args.text else [])

    def concrete(self, key, hints):
        req = {"object": key}
        if self.args.nth is not None:
            req["nth"] = self.args.nth
        if "*" not in key or not hints:
            return req
        items = self.send({"cmd": "list", "object": key}).get("items", [])
        shown = [i for i in items if i["visible"]]
        for hint in hints:
            hit = [i for i in shown if label_matches(i["label"], hint)]
            if len(hit) == 1 or (hit and self.args.nth is not None):
                return {"object": hit[self.args.nth or 0]["object"]}
        if self.args.text:
            raise Refused(f"no shown {key} has the label {self.args.text!r}")
        return req

    def pin(self, req):
        """The one object a press, type or pick lands on, by its own name:
        a pattern is listed first, then --nth or the only shown match picks,
        as the app would. Same-named objects keep their place by nth."""
        if "*" not in req["object"]:
            return req
        items = self.send({"cmd": "list", "object": req["object"]}).get("items", [])
        shown = [i for i in items if i.get("visible")]
        pool = shown or items
        nth = req.get("nth")
        if not pool:
            raise Refused(f"not found: {req['object']}")
        if nth is not None and not 0 <= nth < len(pool):
            raise Refused(f"only {len(pool)} match {req['object']}")
        if nth is None and len(shown) > 1:
            names = ", ".join(i["object"] for i in shown[:5])
            raise Refused(f"{len(shown)} shown match {req['object']} ({names}): give --nth or --text")
        hit = pool[nth or 0]
        same = [i for i in pool if i["object"] == hit["object"]]
        out = {"object": hit["object"]}
        if len(same) > 1:
            out["nth"] = next(k for k, i in enumerate(same) if i is hit)
        return out

    def gated(self, req):
        """The request pinned to one object, once the gate passes that
        object, whatever name, pattern, label or --nth found it."""
        req = self.pin(req)
        self.map.gate_object(req["object"], self.args.allow)
        return req

    def shown(self, req):
        answer = self.send(dict(req, cmd="read"))
        return answer.get("ok") and answer.get("visible")

    def press_req(self, req):
        return self.send(dict(req, cmd="press"))

    def go(self, entry, req, depth=0):
        if self.shown(req):
            return {"ok": True, "way": "already shown"}
        last = None
        for chain in self.map.chains(entry):
            way = []
            for i, step in enumerate(chain):
                probe = self.probe(chain[i + 1:], req)
                if probe is not None and self.shown(probe):
                    continue
                if not step["via"]:
                    continue
                answer = self.press_via(step, way, depth)
                if not answer.get("ok"):
                    last = f"{' > '.join(way)}: {answer.get('error')}"
                    break
                self.wait_until(lambda p=probe or req: self.shown(p), STEP_WAIT)
            if self.shown(req):
                return {"ok": True, "way": " > ".join(way) or "already shown"}
            needs = [s["state"] for s in chain if s["state"] and not s["via"]]
            last = last or f"not shown after {' > '.join(way) or 'nothing to press'}" + (
                f"; it needs: {'; '.join(needs)}" if needs else "")
        return {"ok": False, "error": last or f"{entry['name']} has no way there in the map"}

    def press_via(self, step, way, depth):
        """Presses the control that opens a step, else the same control in
        another place the window's form shows (the rail's page button, else
        the drawer's), going there first."""
        opener = self.map.opener(step)
        hints = [h for h in (step["name"], step["state"]) if h]
        answer = {"ok": False, "error": f"{opener['name']} is not shown"}
        for e in [opener] + (self.map.twins(opener) if depth < 2 else []):
            gate(e, self.args.allow)
            if e is opener and depth < 2 and not self.shown({"object": e["objectName"]}):
                there = self.go(e, {"object": e["objectName"]}, depth + 1)
                if there.get("ok") and there["way"] != "already shown":
                    way.append(there["way"])
            if e is not opener:
                there = self.go(e, {"object": e["objectName"]}, depth + 1)
                if not there.get("ok"):
                    continue
                if there["way"] != "already shown":
                    way.append(there["way"])
            via = self.concrete(e["objectName"], hints)
            if e is opener and not self.shown(via):
                continue
            try:
                via = self.pin(via)
            except Refused as r:
                # trap: a place opened by any of several alike (a recording row, a gauge kind) opens from the first; a page never
                if "give --nth" not in str(r) or step["name"] in self.map.pages:
                    answer = {"ok": False, "error": str(r)}
                    continue
                via = self.pin(dict(via, nth=0))
            self.map.gate_object(via["object"], self.args.allow)
            answer = self.press_req(via)
            if "shown match" in (answer.get("error") or "") and "nth" not in via and step["name"] not in self.map.pages:
                via = dict(via, nth=0)
                answer = self.press_req(via)
            way.append(f"{e['name']} ({via['object']})")
            if answer.get("ok"):
                return answer
        return answer

    def probe(self, rest, req):
        for step in rest:
            if step["via"]:
                try:
                    return self.concrete(step["via"], [h for h in (step["name"], step["state"]) if h])
                except Refused:
                    return {"object": step["via"]}
        return None

    @staticmethod
    def wait_until(test, timeout):
        end = time.monotonic() + timeout
        while True:
            if test():
                return True
            if time.monotonic() > end:
                return False
            time.sleep(0.1)


def condition(cond):
    if cond.startswith("text="):
        return lambda r: r.get("text") == cond[5:]
    if cond.startswith("text~"):
        return lambda r: cond[5:] in (r.get("text") or "")
    neg = cond.startswith("!")
    prop = cond[1:] if neg else cond
    if prop not in ("visible", "enabled", "checked"):
        raise Refused(f"unknown condition {cond!r}: visible, enabled, checked, !<one>, text=, text~")
    return lambda r: bool(r.get(prop)) != neg


def find_exe():
    for rel in ("build/app/havne.exe", "build/app/Release/havne.exe", "build/app/havne",
                "build/app/havne.app/Contents/MacOS/havne"):
        if (ROOT / rel).is_file():
            return ROOT / rel
    raise Refused("no app build found: pass --exe (a tree configured with the grab hook on)")


def offscreen_env(exe, env):
    """Qt's offscreen plugin when the build does not ship one beside the app
    (the Qt kit its tree's CMakeCache names), and Windows' fonts folder,
    which the offscreen platform does not find by itself."""
    out = {}
    if os.name == "nt" and not env.get("QT_QPA_FONTDIR"):
        out["QT_QPA_FONTDIR"] = os.path.join(os.environ.get("SystemRoot", "C:/Windows"), "Fonts")
    plugin = "qoffscreen.dll" if os.name == "nt" else "libqoffscreen.so" if sys.platform != "darwin" else "libqoffscreen.dylib"
    if (exe.parent / "platforms" / plugin).exists() or env.get("QT_QPA_PLATFORM_PLUGIN_PATH"):
        return out
    for tree in exe.parents:
        cache = tree / "CMakeCache.txt"
        if cache.is_file():
            kit = re.search(r"^Qt6_DIR:\w+=(.+)$", cache.read_text(encoding="utf-8", errors="replace"), re.M)
            folder = Path(kit.group(1)).parents[2] / "plugins" / "platforms" if kit else None
            if folder and (folder / plugin).exists():
                out["QT_QPA_PLATFORM_PLUGIN_PATH"] = str(folder)
            break
    return out


def start(args):
    run = run_dir(args.run)
    old = read_state(run)
    if ours(old):
        raise Refused(f"an app is running for {run} (pid {old['pid']}): stop it first")
    if args.uri and not uri_allowed(args.uri):
        raise Refused(f"refused {args.uri!r}: only mock://, replay:// or the fake J2534 DLL")
    exe = Path(os.path.abspath(args.exe)) if args.exe else find_exe()
    if not exe.is_file():
        raise Refused(f"no app at {exe}")
    prefs = run / "prefs"
    if prefs.exists() and not args.keep_prefs:
        shutil.rmtree(prefs)
    prefs.mkdir(exist_ok=True)
    for folder in args.recording or []:
        shutil.copytree(folder, prefs / "recordings" / Path(folder).name, dirs_exist_ok=True)
    name = (str(run / "drive.sock") if os.name != "nt"
            else f"havne-drive-{secrets.token_hex(8)}")
    token = secrets.token_hex(16)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("HAVNE_GRAB_", "HAVNE_DRIVE"))}
    env.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software",
               HAVNE_SETTINGS_DIR=str(prefs), HAVNE_DRIVE=name, HAVNE_DRIVE_TOKEN=token,
               HAVNE_DRIVE_SIZE=args.size, HAVNE_DRIVE_FORM=args.form)
    env.update(offscreen_env(exe, env))
    log = open(run / "app.log", "wb")
    extra = ({"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW}
             if os.name == "nt" else {"start_new_session": True})
    proc = subprocess.Popen([str(exe)], env=env, cwd=str(run), stdin=subprocess.DEVNULL,
                            stdout=log, stderr=subprocess.STDOUT, **extra)
    log.close()
    state = {"pid": proc.pid, "started": started(proc.pid), "name": name, "token": token, "exe": str(exe)}
    (run / "state.json").write_text(json.dumps(state), encoding="utf-8")
    end = time.monotonic() + args.timeout
    while True:
        if proc.poll() is not None:
            tail = (run / "app.log").read_text(encoding="utf-8", errors="replace")[-300:]
            return {"ok": False, "error": f"the app exited ({proc.returncode}): {tail.strip()}"}
        answer = talk(state, {"cmd": "ping"}, 2)
        if answer.get("ok") and answer.get("window"):
            break
        if time.monotonic() > end:
            stop_pid(state)
            return {"ok": False, "error": f"no channel in {args.timeout:g} s (built with the grab hook on?)"}
        time.sleep(0.2)
    out = {"ok": True, "pid": proc.pid, "run": str(run)}
    if args.uri:
        time.sleep(1.5)   # trap: a connect while the Connect list's first refresh runs destroyed the list inside its own handler (a crash in the phone form); open: not reproduced without the wait (37 starts, 0 crashes), so the app is unfixed
        answer = talk(state, {"cmd": "connect", "uri": args.uri}, 30)
        out.update(ok=bool(answer.get("ok")), uri=args.uri)
        if not answer.get("ok"):
            out["error"] = answer.get("error")
    return out


def stop_pid(state):
    if not ours(state):
        return False
    talk(state, {"cmd": "quit"}, 3)
    end = time.monotonic() + 5
    while ours(state) and time.monotonic() < end:
        time.sleep(0.1)
    if ours(state):
        os.kill(state["pid"], signal.SIGTERM)
        end = time.monotonic() + 5
        while ours(state) and time.monotonic() < end:
            time.sleep(0.1)
    return True


def stop(args):
    run = run_dir(args.run)
    state = read_state(run)
    if state is None:
        return {"ok": True, "stopped": False}
    was = stop_pid(state)
    if ours(state):
        return {"ok": False, "error": f"pid {state['pid']} still runs"}
    (run / "state.json").unlink(missing_ok=True)
    return {"ok": True, "stopped": was, "pid": state["pid"]}


def dialog_path(path, run):
    """The answer for an open file dialog: inside the run's folder, or a file
    under tests/ to read; anything else could be a user's file overwritten."""
    p = Path(path).resolve()
    if Path(run).resolve() in p.parents or (p.is_file() and ROOT / "tests" in p.parents):
        return p
    raise Refused(f"{path} is outside the run's folder and no file under tests/")


def short(text, n=160):
    text = text or ""
    return text if len(text) <= n else text[: n - 3] + "..."


def command(args, d=None):
    if args.cmd == "start":
        return start(args)
    if args.cmd == "stop":
        return stop(args)
    d = d or Driver(args, Map())
    if args.cmd == "log":
        answer = d.send({"cmd": "log"})
        if not answer.get("ok"):
            return answer
        out = Path(args.out or d.run / "log.txt")
        out.write_text("\n".join(["# warnings"] + answer["warnings"] + ["# activity"] + answer["activity"]) + "\n",
                       encoding="utf-8")
        return {"ok": True, "warnings": answer["warningsSeen"], "activity": answer["activitySeen"],
                "file": str(out), "last_warning": short((answer["warnings"] or [""])[-1]),
                "last_activity": short((answer["activity"] or [""])[-1])}
    if args.cmd == "file":
        return d.send({"cmd": "file", "file": str(dialog_path(args.path, d.run))})
    if args.cmd == "shot" and not args.name:
        out = Path(args.out or d.run / "window.png").resolve()
        return d.send({"cmd": "shot", "file": str(out)})
    entry, req = d.target(args.name)
    if args.cmd in ("press", "type", "pick"):
        gate(entry, args.allow)
        req = d.gated(req)
    if args.cmd == "go":
        return d.go(entry, req)
    if args.cmd == "press":
        return d.press_req(req)
    if args.cmd == "type":
        return d.send(dict(req, cmd="type", text=args.value, enter=args.enter))
    if args.cmd == "pick":
        return d.send(dict(req, cmd="pick", option=args.value), timeout=15)
    if args.cmd == "shot":
        out = Path(args.out or d.run / f"{req['object'].replace('*', '_')}.png").resolve()
        return d.send(dict(req, cmd="shot", file=str(out)))
    if args.cmd == "read":
        answer = d.send(dict(req, cmd="read"))
        if args.value and answer.get("ok"):
            return {"ok": True, "object": answer.get("object", req["object"]), args.value: answer.get(args.value)}
        return answer
    if args.cmd == "wait":
        test = condition(args.value)
        start_at = time.monotonic()
        answer = {}
        while True:
            answer = d.send(dict(req, cmd="read"))
            if answer.get("ok") and test(answer):
                return dict(answer, waited=round(time.monotonic() - start_at, 1))
            if time.monotonic() - start_at > args.timeout:
                return {"ok": False, "error": f"gave up after {args.timeout:g} s: {args.value} not met",
                        "read": {k: answer.get(k) for k in ("visible", "enabled", "checked", "text")}}
            time.sleep(0.1)
    raise Refused(f"unknown command {args.cmd}")


def parser():
    p = argparse.ArgumentParser(prog="feature_drive.py", description=__doc__.split("\n")[0])
    p.add_argument("--run")
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("start")
    s.add_argument("--exe")
    s.add_argument("--uri")
    s.add_argument("--size", default="1280x800")
    s.add_argument("--form", choices=["desktop", "phone"], default="desktop")
    s.add_argument("--timeout", type=float, default=60)
    s.add_argument("--keep-prefs", action="store_true")
    s.add_argument("--recording", action="append", help="a recording folder to copy into the run's own")
    sub.add_parser("stop")
    lg = sub.add_parser("log")
    lg.add_argument("--out")
    sub.add_parser("file").add_argument("path")
    for cmd, value in (("go", None), ("press", None), ("type", "text"), ("pick", "option"),
                       ("read", "prop?"), ("wait", "condition"), ("shot", None)):
        c = sub.add_parser(cmd)
        c.add_argument("name", nargs="?" if cmd == "shot" else None)
        if value == "prop?":
            c.add_argument("value", nargs="?", choices=["text", "enabled", "checked", "visible"])
        elif value:
            c.add_argument("value", metavar=value)
        c.add_argument("--text")
        c.add_argument("--nth", type=int)
        c.add_argument("--allow", action="append", choices=sorted(GATED))
        c.add_argument("--enter", action="store_true")
        c.add_argument("--timeout", type=float, default=10)
        c.add_argument("--out")
    return p


class FakeApp(Driver):
    """A driver whose app shows the given objects, every one shown."""
    def __init__(self, argv, fmap, objects):
        super().__init__(parser().parse_args(["--run", tempfile.mkdtemp()] + argv), fmap)
        self.objects, self.pressed = objects, []

    def send(self, req, timeout=15.0):
        if req["cmd"] == "list":
            return {"ok": True, "items": [{"object": o, "label": label, "visible": True}
                                          for o, label in self.objects if name_matches(req["object"], o)]}
        if req["cmd"] != "read":
            self.pressed.append(req["object"])
        return {"ok": True, "visible": True}


def gates_pressed(fmap):
    """The gate judges the object really pressed, whatever found it."""
    presets = [("preset_blank", "Blank page"), ("preset_sport", "Sport"),
               ("preset_file", "From a file..."), ("preset_cancel", "Cancel")]

    def drive(argv, m=fmap, objects=presets):
        d = FakeApp(argv, m, objects)
        try:
            out = command(d.args, d)
        except Refused as r:
            out = r
        return out, d.pressed

    assert fmap.resolve("preset_file")[0]["name"] == "Page presets: From a file..."
    for argv in (["press", "preset_file"],
                 ["press", "Page presets: A preset", "--text", "From a file..."],
                 ["press", "Page presets: A preset", "--nth", "2"],
                 ["press", "preset_*", "--nth", "2"]):
        out, pressed = drive(argv)
        assert isinstance(out, Refused) and "--allow leaves-app" in str(out) and not pressed, (argv, out, pressed)
        out, pressed = drive(argv + ["--allow", "leaves-app"])
        assert out.get("ok") and pressed == ["preset_file"], (argv, out, pressed)
    out, pressed = drive(["press", "Page presets: A preset", "--text", "Sport"])
    assert out.get("ok") and pressed == ["preset_sport"], (out, pressed)
    out, pressed = drive(["press", "preset_*"])
    assert isinstance(out, Refused) and "give --nth" in str(out) and not pressed, (out, pressed)
    step = {"name": "From a file...", "via": "preset_*", "state": None}
    d = FakeApp(["go", "Page presets: From a file..."], fmap, presets)
    try:
        d.press_via(step, [], 2)
        raise AssertionError("a step's opener was pressed past its gate")
    except Refused as r:
        assert "--allow leaves-app" in str(r) and not d.pressed, (r, d.pressed)
    two = Map()
    two.controls = [{"name": "A: a foo", "objectName": "foo_*", "effect": "safe"},
                    {"name": "B: a bar", "objectName": "*_bar", "effect": "deletes-file"}]
    out, pressed = drive(["press", "foo_bar"], two, [("foo_bar", "")])
    assert isinstance(out, Refused) and "--allow deletes-file" in str(out) and not pressed, (out, pressed)
    out, pressed = drive(["press", "foo_bar", "--allow", "deletes-file"], two, [("foo_bar", "")])
    assert out.get("ok") and pressed == ["foo_bar"], (out, pressed)


def reused_pid():
    """A run whose PID now names another process (this one) is stale: start
    and the commands go past it and stop only drops its state."""
    me = os.getpid()
    assert ours({"pid": me, "started": started(me)})
    run = Path(tempfile.mkdtemp())
    (run / "state.json").write_text(json.dumps({"pid": me, "started": "another start", "name": "none",
                                                "token": "x"}), encoding="utf-8")
    try:
        start(parser().parse_args(["--run", str(run), "start", "--uri", "elm327://COM5"]))
        raise AssertionError("a real adapter's URI started")
    except Refused as r:
        assert "only mock://" in str(r), r
    try:
        Driver(parser().parse_args(["--run", str(run), "read", "x"]), None).send({"cmd": "ping"})
        raise AssertionError("a stale run was talked to")
    except Refused as r:
        assert "no app running" in str(r), r
    out = stop(parser().parse_args(["--run", str(run), "stop"]))
    assert out == {"ok": True, "stopped": False, "pid": me} and not (run / "state.json").exists(), out


def selftest():
    for ok in ("mock://demo", "replay://C:/r/a.havnerec", "j2534://C:/b/tests/Release/fake_j2534.dll?x=1",
               "j2534:///b/libfake_j2534.so", "j2534://C:/b/Fake_J2534.DLL"):
        assert uri_allowed(ok), ok
    for bad in ("", "elm327://COM5", "j2534://C:/OBDX/obdx.dll", "j2534://C:/x/obdx.dll?fake_j2534.dll",
                "j2534://C:/x/notfake_j2534.dll", "socketcan://vcan0", " mock://demo"):
        assert not uri_allowed(bad), bad
    assert name_matches("rail_*", "rail_live") and name_matches("a*b|c*", "cx")
    assert not name_matches("a*b", "ab_") and not name_matches("exact", "exactly")
    assert label_matches("Live", "Live view") and label_matches("Display", "Display")
    assert not label_matches("Live", "Liveview") and not label_matches("", "x")
    fmap = Map()
    e, key = fmap.resolve("dashboard page menu: reset all pages")
    assert e["name"] == "Dashboard page menu: Reset all pages", e
    e2, key2 = fmap.resolve("rail_live")
    assert e2["objectName"] == "rail_*" and key2 == "rail_live"
    try:
        fmap.resolve("no such control at all")
        raise AssertionError("an unknown name resolved")
    except Refused:
        pass
    for effect in GATED:
        entry = next(c for c in fmap.controls if c.get("effect") == effect and c.get("objectName"))
        try:
            gate(entry, [])
            raise AssertionError(f"{effect} passed without --allow")
        except Refused as r:
            assert f"--allow {effect}" in str(r), r
        gate(entry, [effect])
        args = parser().parse_args(["--run", tempfile.mkdtemp(), "press", entry["objectName"].replace("*", "x")])
        try:
            command(args)
            raise AssertionError(f"{effect} reached the app")
        except Refused as r:
            assert "--allow" in str(r), r
    for effect in ("safe", "connects"):
        gate(next(c for c in fmap.controls if c.get("effect") == effect), [])
    try:
        gate({"name": "x"}, list(GATED))
        raise AssertionError("an unjudged control passed")
    except Refused:
        pass
    menu = next(c for c in fmap.controls if c["name"] == "Dashboard page menu: Reset all pages")
    steps = [[s["name"] for s in c] for c in fmap.chains(menu)]
    assert ["Dashboard", "Dashboard bar", "Dashboard edit bar", "Dashboard page menu"] in steps \
        or ["Dashboard", "Dashboard edit bar", "Dashboard page menu"] in steps, steps
    rail = next(c for c in fmap.controls if c["name"] == "Side rail: A page")
    assert [t["name"] for t in fmap.twins(rail)] == ["Menu drawer: A page", "Tab bar: A page tab"], fmap.twins(rail)
    assert label_matches("Dash", "pick Dashboard (Dash on the tab bar)") and not label_matches("Dash", "Dashboard")
    assert condition("!visible")({"visible": False}) and condition("text~ab")({"text": "xaby"})
    assert not condition("enabled")({"enabled": False}) and condition("text=a")({"text": "a"})
    gates_pressed(fmap)
    args = parser().parse_args(["--run", tempfile.mkdtemp(), "start", "--uri", "elm327://COM5"])
    try:
        start(args)
        raise AssertionError("a real adapter's URI started")
    except Refused as r:
        assert "only mock://" in str(r), r
    reused_pid()
    print("feature_drive selftest ok")
    return 0


def main(argv):
    sys.stdout.reconfigure(encoding="utf-8")
    if argv[1:] == ["selftest"]:
        return selftest()
    if argv[1:2] in (["walk"], ["flows"]):
        spec = importlib.util.spec_from_file_location("feature_walk", ROOT / "scripts" / "feature_walk.py")
        walk = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(walk)
        return walk.main(argv)
    args = parser().parse_args(argv[1:])
    try:
        out = command(args)
    except Refused as r:
        out = {"ok": False, "error": f"refused: {r}" if not str(r).startswith("refused") else str(r)}
    print(json.dumps(out, ensure_ascii=False))
    return 0 if out.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
