import json
import os
import signal
import subprocess
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

def header_lines(folder, word):
    lines = (folder / "events.log").read_text("utf-8").splitlines()
    return [l for l in lines if l.startswith(word + "  ")]

def the_folder(root):
    found = [p for p in Path(root).iterdir() if p.is_dir()]
    if len(found) != 1:
        raise SystemExit(f"FAIL  {len(found)} folders in the recordings' root")
    return found[0]

def run_text(cli, args, env=None, timeout=180):
    p = subprocess.run([cli] + [str(a) for a in args], capture_output=True, text=True,
                       encoding="utf-8", errors="replace", env=env,
                       stdin=subprocess.DEVNULL, timeout=timeout)
    return p.returncode, p.stdout, p.stderr

def rows_of(text):
    return [json.loads(line) for line in text.splitlines() if line.strip()]

def fingerprint_of(cli, package):
    code, out, err = run_text(cli, ["plugins", "terms", package, "--json"])
    terms = [r for r in rows_of(out) if r.get("type") == "terms"]
    if code != 0 or len(terms) != 1:
        raise SystemExit(f"FAIL  plugins terms --json: exit {code} {err!r}")
    return terms[0]["fingerprint"]

def give_consent(cli, package, store):
    code, _, err = run_text(cli, ["plugins", "consent", package, "--consent-store", store,
                                  "--give", fingerprint_of(cli, package)])
    if code != 0:
        raise SystemExit(f"FAIL  --give: exit {code} {err!r}")

def run(cli, args, env=None, timeout=None):
    done = subprocess.run([cli] + [str(a) for a in args], capture_output=True,
                          env=env, timeout=timeout)
    rows = [json.loads(l) for l in done.stdout.decode("utf-8").splitlines()
            if l.strip()]
    return done.returncode, rows, done.stderr.decode("utf-8", "replace")

def of_type(rows, kind):
    return [r for r in rows if r.get("type") == kind]

class Emulator:

    def __init__(self, cli, uri="mock://sim?values=canned", seconds=60,
                 extra=()):
        self.p = subprocess.Popen(
            [cli, "sim", uri, "--elm327", "tcp:0", "--seconds", str(seconds)] +
            list(extra), stdout=subprocess.PIPE, text=True)
        self.lines = []
        for line in self.p.stdout:
            j = json.loads(line)
            self.lines.append(j)
            if j["type"] == "elm327":
                host, port = j["listen"].rsplit(":", 1)
                assert host == "127.0.0.1", j
                self.port = int(port)
                self.reader = threading.Thread(target=self._read, daemon=True)
                self.reader.start()
                return
            if j["type"] == "error":
                raise AssertionError("the emulator didn't start: %r" % j)
        raise AssertionError("no elm327 line: %r" % self.lines)

    def _read(self):
        for line in self.p.stdout:
            if line.strip():
                self.lines.append(json.loads(line))

    def end(self, wait=False):
        if not wait:
            self.p.terminate()
        self.p.wait(timeout=60)
        self.reader.join(timeout=60)
        return self.lines

    def clients(self):
        return [j for j in self.end()
                if j.get("type") == "client" and j.get("event") == "connected"]

INTERRUPT = signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGINT

def spawn(args, **env):
    kw = {"stdout": subprocess.PIPE, "stderr": subprocess.PIPE,
          "stdin": subprocess.DEVNULL, "env": dict(os.environ, **env)}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
    return subprocess.Popen(args, **kw)

def held_at(p, prefix, wait_s):
    got = []
    reader = threading.Thread(target=lambda: got.append(p.stderr.readline()))
    reader.start()
    reader.join(wait_s)
    if not reader.is_alive() and got and got[0].startswith(prefix):
        return None
    p.kill()
    _, err = p.communicate()
    reader.join()
    return (got[0] if got else b"") + err

def no_console(p, e):
    p.kill()
    p.communicate()
    print(f"skip  no console to send the interrupt through: {e}")
    return "skip"

def send_interrupt(p, timeout):
    try:
        p.send_signal(INTERRUPT)
    except OSError as e:
        return no_console(p, e)
    sent = time.monotonic()
    try:
        out, err = p.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        p.kill()
        p.communicate()
        return f"still running {timeout:.0f} s after the interrupt"
    return out, err, time.monotonic() - sent

def gave_up(what):
    print(f"FAIL  {what}")
    return 1

class Fails:
    def __init__(self):
        self.bad = 0

    def __call__(self, what):
        print(f"FAIL  {what}")
        self.bad += 1

def outcome(mode):
    began = time.monotonic()
    try:
        rc = mode()
    except SystemExit as e:
        rc = e.code
    except Exception as e:
        rc = f"{type(e).__name__}: {e}"
    return rc, time.monotonic() - began

def workers(wanted):
    return max(1, min(wanted, int(os.environ.get("HAVNE_CASES_AT_ONCE") or wanted)))

def run_modes(modes, spec, at_once=1):
    names = spec.split(",")
    unknown = [n for n in names if n not in modes]
    if unknown:
        print("usage: modes from " + ",".join(modes) + f", not {unknown}")
        return 2
    with ThreadPoolExecutor(workers(at_once)) as pool:
        got = dict(zip(names, pool.map(lambda n: outcome(modes[n]), names)))
    for name, (rc, took) in got.items():
        text = "ok   " if not rc else "skip " if rc == 77 else "FAIL "
        print(f"{text} {name} ({took:.1f} s)" + (f": {str(rc).replace('FAIL', '', 1).strip()}" if text == "FAIL " else ""))
    codes = {rc or 0 for rc, _ in got.values()}
    return 1 if codes - {0, 77} else 77 if codes == {77} else 0
