import hashlib
import json
import os
import signal
import subprocess
import sys
import tempfile
import threading


def run(cli, args, env=None):
    p = subprocess.run([cli] + args, capture_output=True, text=True, env=env,
                       stdin=subprocess.DEVNULL, timeout=120)
    return p.returncode, p.stdout, p.stderr


def rows_of(text):
    return [json.loads(line) for line in text.splitlines() if line.strip()]


def of_type(rows, kind):
    return [r for r in rows if r.get("type") == kind]


def fingerprint_of(cli, package):
    code, out, err = run(cli, ["plugins", "terms", package, "--json"])
    if code != 0:
        raise SystemExit(f"FAIL  plugins terms: exit {code} {err!r}")
    return next(r["fingerprint"] for r in rows_of(out)
                if r.get("type") == "terms")


def consent(cli, package, store):
    code, _, err = run(cli, ["plugins", "consent", package, "--consent-store",
                             store, "--give", fingerprint_of(cli, package)])
    if code != 0:
        raise SystemExit(f"FAIL  --give: exit {code} {err!r}")


class Sim:
    def __init__(self, cli, uri):
        self.p = subprocess.Popen(
            [cli, "sim", uri, "--elm327", "tcp:0", "--seconds", "120"],
            stdout=subprocess.PIPE, text=True)
        self.port = None
        for line in self.p.stdout:
            j = json.loads(line)
            if j["type"] == "elm327":
                self.port = int(j["listen"].rsplit(":", 1)[1])
                break
        if self.port is None:
            raise SystemExit("FAIL  the emulator wrote no elm327 line")
        threading.Thread(target=self.p.stdout.read, daemon=True).start()

    def end(self):
        self.p.terminate()
        self.p.wait(timeout=60)


def elm_uri(port):
    return (f"elm327://127.0.0.1:{port}?profile=plugin.talker.base"
            "&identify=0&diagnose=0&probe=0")


def dump_args(uri, package, d, extra=(), out="out", yes=True):
    return (["dump", uri, "--plugin", package, "--out", os.path.join(d, out),
             "--consent-store", os.path.join(d, "consent.json"),
             "--security-store", os.path.join(d, "security.json"),
             "--vehicle", "bench"] + (["--yes"] if yes else []) +
            list(extra))


def kept(d):
    folder = os.path.join(d, "out")
    return sorted(os.listdir(folder)) if os.path.isdir(folder) else []


def verify(cli, paths):
    code, out, err = run(cli, ["dumps", "verify"] + paths)
    rows = rows_of(out)
    return code, of_type(rows, "copy"), of_type(rows, "compare"), err


def read_back(cli, path):
    with open(path, "rb") as f:
        whole = f.read()
    name = os.path.basename(path)
    if not name.endswith(".havnedump") or             hashlib.sha256(whole).hexdigest() != name[-74:-10]:
        return f"the name doesn't hold the file's checksum: {name}"
    code, copies, compares, err = verify(cli, [path])
    if code != 0 or compares or [c.get("ok") for c in copies] != [True] or             copies[0]["name"] != name or copies[0]["sha256"] != name[-74:-10]:
        return f"dumps verify: exit {code} {copies!r} {err!r}"
    return None


def verify_case(cli, path, d):
    twin = os.path.join(d, "twin", os.path.basename(path))
    bad = os.path.join(d, "bad", os.path.basename(path))
    with open(path, "rb") as f:
        whole = bytearray(f.read())
    os.makedirs(os.path.dirname(twin))
    with open(twin, "wb") as f:
        f.write(whole)
    whole[128] ^= 0xFF
    os.makedirs(os.path.dirname(bad))
    with open(bad, "wb") as f:
        f.write(whole)
    code, copies, compares, err = verify(cli, [path, twin])
    if code != 0 or compares != [{"type": "compare", "files": 2, "verified": 2,
                                  "contents": 1, "identical": True}] or             copies[0]["image_sha256"] != copies[1]["image_sha256"]:
        return f"twins: exit {code} {copies!r} {compares!r} {err!r}"
    code, copies, compares, err = verify(cli, [path, bad])
    if code != 3 or [c["ok"] for c in copies] != [True, False] or             not copies[1]["words"] or copies[1]["sha256"] is not None or             not compares or compares[0]["identical"] or             "doesn't verify" not in err:
        return f"tampered: exit {code} {copies!r} {compares!r} {err!r}"
    return None


def saved_case(cli, plain, d):
    sim = Sim(cli, "mock://sim?values=parked")
    try:
        code, out, err = run(cli, dump_args(elm_uri(sim.port), plain, d,
                                            ["--parked"]))
    finally:
        sim.end()
    rows = rows_of(out)
    dumps = of_type(rows, "dump")
    if code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved" \
            or dumps[0].get("verified") is not True \
            or rows[-1] != {"type": "end", "reason": "saved"}:
        return f"saved: exit {code} {dumps!r} {err!r}"
    if [r.get("id") for r in of_type(rows, "operation")] != ["copy"]:
        return f"saved: the plan's line {of_type(rows, 'operation')!r}"
    phases = [p["phase"] for p in of_type(rows, "phase")]
    for want in ("reading", "done"):
        if want not in phases:
            return f"saved: no {want} phase in {phases!r}"
    if kept(d) != [dumps[0]["name"]] or dumps[0]["sha256"] not in \
            dumps[0]["name"] or dumps[0]["bytes"] != 2048:
        return f"saved: the folder holds {kept(d)!r} for {dumps[0]!r}"
    return read_back(cli, dumps[0]["path"]) or         verify_case(cli, dumps[0]["path"], d)


def refusals_case(cli, plain, kernel, d):
    sim = Sim(cli, "mock://sim?values=canned")
    try:
        code, out, err = run(cli, dump_args(elm_uri(sim.port), plain, d))
        if code != 2 or out or "--parked" not in err:
            return f"not parked: exit {code} {out!r} {err!r}"
        code, out, err = run(cli, dump_args(elm_uri(sim.port), plain, d,
                                            ["--parked"]))
        if code != 4 or of_type(rows_of(out), "dump")[0].get("end") != \
                "engine_running" or kept(d):
            return f"engine running: exit {code} {out!r} {err!r}"
        code, out, err = run(cli, dump_args(elm_uri(sim.port), kernel, d,
                                            ["--parked"]))
        errors = of_type(rows_of(out), "error")
        if code != 3 or not errors or "J2534" not in err:
            return f"a kernel read on ELM327: exit {code} {out!r} {err!r}"
    finally:
        sim.end()
    return None


def cancel_run(cli, plain, d, at, out):
    sim = Sim(cli, "mock://sim?values=parked")
    env = dict(os.environ, HAVNE_CLI_DUMP_CANCEL_AT=at)
    try:
        code, text, err = run(cli, dump_args(elm_uri(sim.port), plain, d,
                                             ["--parked"], out), env)
    finally:
        sim.end()
    return code, rows_of(text), err


def abort_case(cli, plain, d):
    code, rows, err = cancel_run(cli, plain, d, "run", "out")
    dumps = of_type(rows, "dump")
    if code != 4 or len(dumps) != 1 or dumps[0].get("end") != "canceled"             or kept(d) or "stopping" not in err:
        return f"abort: exit {code} {dumps!r} {kept(d)!r} {err!r}"
    return None


def before_case(cli, plain, d):
    code, rows, err = cancel_run(cli, plain, d, "start", "before")
    dumps = of_type(rows, "dump")
    if code != 4 or [x.get("end") for x in dumps] != ["canceled"]             or of_type(rows, "phase") or "nothing was asked" not in err             or os.path.exists(os.path.join(d, "before")):
        return f"before the start: exit {code} {rows!r} {err!r}"
    return None


def late_run(cli, plain, d, sim_uri, window_ms=None):
    sim = Sim(cli, sim_uri)
    env = dict(os.environ)
    if window_ms is not None:
        env["HAVNE_CLI_CONNECT_MS"] = window_ms
    uri = (f"elm327://127.0.0.1:{sim.port}?profile=plugin.talker.base"
           "&diagnose=0&probe=0")
    try:
        code, text, err = run(cli, dump_args(uri, plain, d, ["--parked"]),
                              env)
    finally:
        sim.end()
    return code, rows_of(text), err


def late_case(cli, plain, d):
    code, rows, err = late_run(cli, plain, d, "mock://sim?values=parked")
    dumps = of_type(rows, "dump")
    if code != 0 or of_type(rows, "error") or len(dumps) != 1 \
            or dumps[0].get("end") != "saved" \
            or kept(d) != [dumps[0]["name"]] \
            or err.count("waiting for the module's identity") != 1:
        return f"late identity: exit {code} {rows!r} {err!r}"
    return None


def late_out_case(cli, plain, d):
    code, rows, err = late_run(
        cli, plain, d, "mock://sim?values=parked&faults=pending:1@7E8"
        "&pending_ms=1500:22", "6000")
    errors = of_type(rows, "error")
    if code != 3 or len(errors) != 1 or errors[0].get("code") != 22 \
            or "identity" not in errors[0].get("detail", "") \
            or of_type(rows, "phase") or kept(d):
        return f"late identity past the window: exit {code} {rows!r} {err!r}"
    return None


def wire_of(logs):
    wire = ""
    for name in sorted(os.listdir(logs)):
        if name.startswith("ecuio-elm327"):
            with open(os.path.join(logs, name), encoding="utf-8",
                      errors="replace") as f:
                wire += f.read()
    return wire


def asked_run(cli, args, env, answers):
    p = subprocess.run([cli] + args, capture_output=True, text=True, env=env,
                       input=answers, timeout=120)
    return p.returncode, p.stdout, p.stderr


def with_store(args, store):
    args = list(args)
    args[args.index("--consent-store") + 1] = store
    return args


def clear_case(cli, writer, d):
    """A plan that ends by clearing the module's codes. A script: without
    --yes refused before any connection, and a --consent prefix that isn't
    the plugin's exit 2. A terminal with no record: one yes gives the
    consent and a second covers the run, parked and the clear, which goes
    after the copy is kept"""
    package = os.path.join(d, "clear.json")
    done = subprocess.run([writer, "--clear", package], capture_output=True)
    if done.returncode != 0:
        return f"the clear fixture: {done.stderr!r}"
    consent(cli, package, os.path.join(d, "consent.json"))
    nowhere = "elm327://127.0.0.1:1?profile=plugin.talker.base"
    code, out, err = run(cli, dump_args(nowhere, package, d, ["--parked"],
                                        yes=False))
    if (code != 2 or out or "--yes" not in err
            or "the clear of trouble codes" not in err):
        return f"no --yes: exit {code} {out!r} {err!r}"
    fresh = os.path.join(d, "fresh.json")
    print_ = fingerprint_of(cli, package)
    wrong = ("1" if print_[0] == "0" else "0") + print_[1:8]
    code, out, err = run(cli, with_store(dump_args(nowhere, package, d,
                                                   ["--consent", wrong]),
                                         fresh))
    if code != 2 or out or "does not match" not in err:
        return f"a wrong --consent: exit {code} {out!r} {err!r}"
    logs = tempfile.mkdtemp(prefix="wire-", dir=d)
    env = dict(os.environ, TMP=logs, TEMP=logs, TMPDIR=logs,
               HAVNE_CLI_ASK_TERMINAL="1")
    sim = Sim(cli, "mock://sim?values=parked")
    try:
        code, out, err = asked_run(cli, with_store(
            dump_args(elm_uri(sim.port), package, d, yes=False), fresh),
            env, "yes\nyes\n")
    finally:
        sim.end()
    rows = rows_of(out)
    dumps = of_type(rows, "dump")
    lines = [r.get("line") for r in of_type(rows, "confirm")]
    wire = wire_of(logs)
    if (code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved"
            or "clear-module" not in lines or "allowed" not in err
            or "run closing  7E8  04  answered" not in wire):
        closing = [x for x in wire.splitlines() if "run closing" in x]
        return f"cleared: exit {code} {dumps!r} {lines!r} {closing!r} {err!r}"
    code, out, _ = run(cli, ["plugins", "consent", "--list",
                             "--consent-store", fresh])
    if code != 0 or print_ not in out:
        return f"the store after a given consent: exit {code} {out!r}"
    return None


def fake_env(dll_knobs):
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("ECUIO_FAKE_")}
    env.update(dll_knobs)
    return env


def kernel_case(cli, kernel, claimed, dll, d):
    uri = f"j2534://{dll}?profile=plugin.talker.base&identify=0&diagnose=0"
    knobs = {"ECUIO_FAKE_ENGINE_OFF": "1", "ECUIO_FAKE_KERNEL": "1",
             "ECUIO_FAKE_VBATT": "11700"}
    code, out, err = run(cli, dump_args(uri, kernel, d, ["--parked"]),
                         fake_env(knobs))
    rows = rows_of(out)
    dumps = of_type(rows, "dump")
    warned = [w["check"] for w in of_type(rows, "warning")]
    if code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved" \
            or dumps[0].get("bytes") != 4096 or warned.count("volts_low") != 1 \
            or "11.7 V" not in err:
        return f"kernel: exit {code} {dumps!r} {warned!r} {err!r}"
    why = read_back(cli, dumps[0]["path"])
    if why:
        return why
    knobs = {"ECUIO_FAKE_ENGINE_OFF": "1", "ECUIO_FAKE_KERNEL": "1",
             "ECUIO_FAKE_VBATT_SAG": "10900:3"}
    code, out, err = run(cli, dump_args(uri, kernel, d, ["--parked"], "sag"),
                         fake_env(knobs))
    rows = rows_of(out)
    warned = [w["check"] for w in of_type(rows, "warning")]
    if code != 0 or warned.count("volts_sag") != 1 or \
            "the car may not start" not in err:
        return f"kernel sag: exit {code} {warned!r} {err!r}"
    return claimed_case(cli, claimed, uri, d)


def claimed_case(cli, claimed, uri, d):
    code, out, err = run(cli, ["plugins", "check", claimed])
    plans = of_type(rows_of(out), "operation")
    steps = plans[0]["steps"] if plans else []
    if code != 0 or len(steps) < 2 or steps[0].get("dfi") != "01" \
            or steps[1].get("option") != "A55A0FF0" or "option" in steps[0]:
        return f"claimed check: exit {code} {steps!r} {err!r}"
    knobs = {"ECUIO_FAKE_ENGINE_OFF": "1", "ECUIO_FAKE_KERNEL": "1"}
    code, out, err = run(cli, dump_args(uri, claimed, d, ["--parked"],
                                        "claimed"), fake_env(knobs))
    rows = rows_of(out)
    dumps = of_type(rows, "dump")
    warned = [w["check"] for w in of_type(rows, "warning")]
    if code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved" \
            or dumps[0].get("routine_status") != "10" \
            or warned.count("dfi_claimed") != 1 \
            or "(dfi 01); Havne cannot check its contents" not in err:
        return f"claimed: exit {code} {dumps!r} {warned!r} {err!r}"
    return None


HELD_SIM = ("mock://sim?values=parked&kernel=1&mem=block:82"
            "&faults=pending:40&pending_ms=6000:36")


class BusSim:
    """havne-cli sim on a vcan interface, its newest counts kept"""

    def __init__(self, cli, uri, iface):
        self.p = subprocess.Popen([cli, "sim", uri, "--on", iface,
                                   "--seconds", "600"],
                                  stdout=subprocess.PIPE, text=True)
        self.stats = {}
        for line in self.p.stdout:
            j = json.loads(line)
            if j["type"] == "error":
                raise SystemExit(f"FAIL  sim: {j!r}")
            if j["type"] == "sim":
                break
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.p.stdout:
            j = json.loads(line)
            if j["type"] in ("sim_stats", "end"):
                self.stats = j

    def end(self):
        self.p.terminate()
        self.p.wait(timeout=10)


def held_run(cli, package, iface, d, out):
    sim = BusSim(cli, HELD_SIM, iface)
    try:
        uri = (f"socketcan://{iface}?profile=plugin.talker.base"
               "&identify=0&diagnose=0")
        code, text, err = run(cli, dump_args(uri, package, d, ["--parked"],
                                             out))
    finally:
        sim.end()
    return code, of_type(rows_of(text), "dump"), err, sim.stats


def held_case(cli, long_read, bare, d):
    """A programming session over an upload whose blocks wait 6 s each
    now and then, past the module's S3: kept by the 3E 80 alone, and
    lost without it"""
    iface = os.environ.get("ECUIO_VCAN_IF", "vcan0")
    if not os.path.exists(f"/sys/class/net/{iface}"):
        if os.environ.get("ECUIO_VCAN_REQUIRED") == "1":
            return f"no {iface}"
        print(f"skipped: no {iface}")
        sys.exit(77)
    code, dumps, err, stats = held_run(cli, long_read, iface, d, "held")
    if code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved" \
            or dumps[0].get("bytes") != 16384 or stats.get("pending", 0) < 2:
        return f"held: exit {code} {dumps!r} {stats!r} {err!r}"
    why = read_back(cli, dumps[0]["path"])
    if why:
        return why
    code, dumps, err, stats = held_run(cli, bare, iface, d, "bare")
    folder = os.path.join(d, "bare")
    left = os.listdir(folder) if os.path.isdir(folder) else []
    if code != 4 or len(dumps) != 1 or dumps[0].get("end") == "saved" \
            or left:
        return f"bare: exit {code} {dumps!r} {left!r} {stats!r} {err!r}"
    return None


def sim_code(n):
    word = b"HAVNE"
    out = bytearray(n)
    for i in range(n):
        a = 0x00080000 + i
        x = (a * 0x9E3779B1) & 0xFFFFFFFF
        out[i] = ((x >> 24) ^ (x >> 11) ^ word[a % 5]) & 0xFF
    return bytes(out)


def image_of(dump):
    with open(dump["path"], "rb") as f:
        return f.read()[128:128 + dump["bytes"]]


def read_until(cli, args, env, wanted, lost=lambda rows: False):
    p = subprocess.Popen([cli] + args, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, stdin=subprocess.DEVNULL,
                         text=True, env=env)
    err = []
    drain = threading.Thread(target=lambda: err.append(p.stderr.read()))
    drain.start()
    rows, found, asked = [], None, False
    timer = threading.Timer(30, p.kill)
    timer.start()
    for line in p.stdout:
        rows.append(json.loads(line))
        if found is None and wanted(rows):
            found = rows[-1]
        if not asked and (found is not None or lost(rows)):
            asked = True
            p.send_signal(signal.SIGINT)
    timer.cancel()
    code = p.wait(timeout=60)
    drain.join()
    return code, rows, "".join(err), found


def gated_value(rows):
    ids = {s["id"] for r in of_type(rows, "signals")
           for s in r["signals"] if s["name"] == "Gated"}
    return any(v.get("id") in ids and v.get("value") is not None
               for v in rows[-1].get("values", []))


def gated_refused(rows):
    return any(s.get("reply") == "7F 22 31" and s.get("request") == "22 D2 10"
               for s in rows[-1].get("signals", [])
               if rows[-1].get("type") == "refused")


def codes_on(cli, iface):
    code, _, err, diag = read_until(
        cli, ["stream", f"socketcan://{iface}?profile=obd2"], None,
        lambda rows: rows[-1].get("type") == "diagnostics")
    if code != 0 or diag is None:
        return None, f"codes: exit {code} {err!r}"
    return diag["readiness"].get("dtc_count"), None


def chain_reads(cli, package, uri, store, security, env):
    code, rows, err, gated = read_until(cli, [
        "stream", uri, "--plugin", package, "--consent-store", store,
        "--unlock", "pcm:01", "--security-store", security,
        "--vehicle", "bench", "--values"], env, gated_value, gated_refused)
    refused = [r for r in of_type(rows, "refused") if gated_refused([r])]
    if refused:
        return f"read: D210 dropped on its 31: {refused[-1]!r}"
    session = (of_type(rows, "session") or [{}])[0]
    talk = of_type(rows, "conversation")
    if code != 0 or gated is None or not session.get("consent") \
            or [w.get("outcome") for w in of_type(rows, "unlock")] != \
            ["asked"] or not any(t.get("unlock") == "unlocked" for t in talk):
        return f"read: exit {code} {session!r} {talk!r} {rows[-3:]!r} {err!r}"
    return None


def chain_case(cli, writer, d):
    iface = os.environ.get("ECUIO_VCAN_IF", "vcan0")
    if not os.path.exists(f"/sys/class/net/{iface}"):
        if os.environ.get("ECUIO_VCAN_REQUIRED") == "1":
            return f"no {iface}"
        print(f"skipped: no {iface}")
        sys.exit(77)
    package = os.path.join(d, "chain.json")
    done = subprocess.run([writer, "--chain", package], capture_output=True)
    if done.returncode != 0:
        return f"the chain fixture: {done.stderr!r}"
    store = os.path.join(d, "chain-consent.json")
    security = os.path.join(d, "chain-security.json")
    env = dict(os.environ, ECUIO_SOCKETCAN_TEST_VCAN_AS_CAN="1")
    own = f"socketcan://{iface}?profile=plugin.talker.base&diagnose=0"
    dump = ["dump", own, "--plugin", package, "--consent-store", store,
            "--security-store", security, "--vehicle", "bench", "--parked",
            "--yes", "--out", os.path.join(d, "backups")]
    code, out, err = run(cli, dump, env)
    if code != 2 or out or "--consent" not in err:
        return f"no consent: exit {code} {out!r} {err!r}"
    consent(cli, package, store)
    sim = BusSim(cli, "mock://sim?values=parked", iface)
    try:
        before, why = codes_on(cli, iface)
        why = why or chain_reads(cli, package, own, store, security, env)
        if why:
            return why
        code, text, err = run(cli, dump, env)
        after, why = codes_on(cli, iface)
        if why or not before or after != 0:
            return why or f"codes before {before}, after {after}"
    finally:
        sim.end()
    rows = rows_of(text)
    dumps = of_type(rows, "dump")
    lines = [r.get("line") for r in of_type(rows, "confirm")]
    if code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved" \
            or dumps[0].get("verified") is not True \
            or "clear-modules" not in lines or "the closing" in err \
            or image_of(dumps[0]) != sim_code(8192):
        return f"dump: exit {code} {dumps!r} {lines!r} {err!r}"
    return read_back(cli, dumps[0]["path"])


def fixtures(writer, d, held=False):
    plain = os.path.join(d, "plain.json")
    kernel = os.path.join(d, "kernel.json")
    claimed = os.path.join(d, "claimed.json")
    more = [os.path.join(d, "long.json"), os.path.join(d, "bare.json")]         if held else []
    done = subprocess.run([writer, plain, kernel, claimed] + more,
                          capture_output=True)
    if done.returncode != 0:
        raise SystemExit(f"FAIL  the fixture writer: {done.stderr!r}")
    return [plain, kernel, claimed] + more


def main(argv):
    if len(argv) < 4:
        print("usage: cli_dump.py saved|refusals|abort|before|late|late-out|"
              "clear|kernel|held|chain "
              "<havne-cli> <cli_dump_fixture> [<fake_j2534.dll>]")
        return 2
    case, cli, writer = argv[1], argv[2], argv[3]
    with tempfile.TemporaryDirectory(prefix="havne-cli-dump-") as d:
        if case == "chain":
            why = chain_case(cli, writer, d)
            print(f"FAIL  {why}" if why else "ok    chain")
            return 1 if why else 0
        packages = fixtures(writer, d, case == "held")
        plain, kernel, claimed = packages[0], packages[1], packages[2]
        for package in packages:
            consent(cli, package, os.path.join(d, "consent.json"))
        if case == "saved":
            why = saved_case(cli, plain, d)
        elif case == "refusals":
            store = os.path.join(d, "none.json")
            code, out, err = run(cli, ["dump", "elm327://127.0.0.1:1"
                                       "?profile=plugin.talker.base", "--plugin",
                                       plain, "--out", d, "--consent-store",
                                       store, "--parked"])
            why = None if code == 2 and not out and "--consent" in err else \
                f"no consent: exit {code} {out!r} {err!r}"
            why = why or refusals_case(cli, plain, kernel, d)
        elif case == "abort":
            why = abort_case(cli, plain, d)
        elif case == "before":
            why = before_case(cli, plain, d)
        elif case == "late":
            why = late_case(cli, plain, d)
        elif case == "late-out":
            why = late_out_case(cli, plain, d)
        elif case == "clear":
            why = clear_case(cli, writer, d)
        elif case == "kernel" and len(argv) > 4:
            why = kernel_case(cli, kernel, claimed, argv[4], d)
        elif case == "held":
            why = held_case(cli, packages[3], packages[4], d)
        else:
            print(f"FAIL  unknown case {case}")
            return 2
    if why:
        print(f"FAIL  {why}")
        return 1
    print(f"ok    {case}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
