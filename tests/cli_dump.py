import hashlib
import json
import os
import re
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading

sys.dont_write_bytecode = True
from cli_kit import Emulator, fingerprint_of, give_consent, of_type, rows_of, run_modes, run_text as run  # noqa: E402



def elm_uri(port):
    return (f"elm327://127.0.0.1:{port}?profile=plugin.talker.base"
            "&identify=0&diagnose=0&probe=0")


def dump_args(uri, package, d, extra=(), out="out", yes=True):
    return (["dump", uri, "--plugin", package] +
            (["--out", os.path.join(d, out)] if out else []) +
            ["--consent-store", os.path.join(d, "consent.json"),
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
    name = os.path.basename(path)
    code, copies, compares, err = verify(cli, [path])
    if code != 0 or compares or [c.get("ok") for c in copies] != [True] or \
            copies[0]["name"] != name or copies[0]["sha256"] != name[-74:-10]:
        return f"dumps verify: exit {code} {copies!r} {err!r}"
    return None


def resealed(path, d, folder, change=None, flip=False):
    with open(path, "rb") as f:
        whole = bytearray(f.read())
    name = os.path.basename(path)
    if change:
        n = struct.unpack_from("<Q", whole, 16)[0]
        record = json.loads(whole[128 + n:])
        change(record["ranges"][0], record["module"])
        text = json.dumps(record).encode()
        whole = whole[:128 + n] + text
        struct.pack_into("<I", whole, 24, len(text))
        whole[64:96] = hashlib.sha256(text).digest()
        name = name[:-74] + hashlib.sha256(whole).hexdigest() + ".havnedump"
    whole[128] ^= 0xFF if flip else 0
    os.makedirs(os.path.join(d, folder))
    with open(os.path.join(d, folder, name), "wb") as f:
        f.write(whole)
    return os.path.join(d, folder, name)


def verify_case(cli, path, d):
    twin = resealed(path, d, "twin")
    moved = resealed(path, d, "moved",
                     lambda r, m: r.update(address="00F00000"))
    other = resealed(path, d, "other", lambda r, m: m.update(tx="7E1"))
    bad = resealed(path, d, "bad", flip=True)
    for paths, want, said in (([path, twin], [0, 2, 2, 1, 1, True], "one read"),
                              ([path, moved, other], [0, 3, 3, 3, 3, False],
                               "3 different images"),
                              ([path, bad], [3, 2, 1, 1, 1, False],
                               "doesn't verify")):
        code, copies, compares, err = verify(cli, paths)
        got = [code] + [compares[0][k] for k in (
            "files", "verified", "distinct", "contents", "identical")]
        if got != want or said not in err:
            return f"verify {paths!r}: {got!r} {copies!r} {err!r}"
    return None


def run_wire(wire):
    lines = wire.splitlines()
    at = next((k for k, x in enumerate(lines) if "run envelope" in x), 0)
    return "\n".join(lines[at:at + 40])


def sim_run(cli, plain, d, sim_uri, env=(), out="out", identify=False,
            wires=None):
    sim = Emulator(cli, sim_uri, 120)
    uri = elm_uri(sim.port)
    logs = tempfile.mkdtemp(prefix="wire-", dir=d)
    env = dict(os.environ, TMP=logs, TEMP=logs, TMPDIR=logs,
               ECUIO_SUR_LOG_FRAMES="1", **dict(env))
    try:
        code, text, err = run(cli, dump_args(
            uri.replace("&identify=0", "") if identify else uri, plain, d,
            ["--parked"], out), env)
    finally:
        sim.end()
    if "unlock_refused" in text:
        err += "\nthe run's wire:\n" + run_wire(wire_of(logs))
    if wires is not None:
        wires.append(wire_of(logs))
    return code, rows_of(text), err


def saved_case(cli, plain, d):
    settings = os.path.join(d, "settings")
    os.makedirs(settings)
    code, rows, err = sim_run(cli, plain, d, "mock://sim?values=parked",
                              env={"HAVNE_SETTINGS_DIR": settings})
    dumps = of_type(rows, "dump")
    if code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved" \
            or dumps[0].get("verified") is not True \
            or rows[-1] != {"type": "end", "reason": "saved"}:
        return f"saved: exit {code} {dumps!r} {err!r}"
    if os.path.exists(os.path.join(settings, "backups")) \
            or "no flash journal was checked" not in err:
        return f"saved: the dump made the backups folder {err!r}"
    if [r.get("id") for r in of_type(rows, "operation")] != ["copy"]:
        return f"saved: the plan's line {of_type(rows, 'operation')!r}"
    phases = [p["phase"] for p in of_type(rows, "phase")]
    for want in ("reading", "done"):
        if want not in phases:
            return f"saved: no {want} phase in {phases!r}"
    if kept(d) != [dumps[0]["name"]] or dumps[0]["sha256"] not in \
            dumps[0]["name"] or dumps[0]["bytes"] != 2048:
        return f"saved: the folder holds {kept(d)!r} for {dumps[0]!r}"
    return read_back(cli, dumps[0]["path"]) or \
        verify_case(cli, dumps[0]["path"], d) or \
        default_out_case(cli, plain, d, settings)


def default_out_case(cli, plain, d, settings):
    code, rows, err = sim_run(cli, plain, d, "mock://sim?values=parked",
                              env={"HAVNE_SETTINGS_DIR": settings}, out=None)
    dumps = of_type(rows, "dump")
    kept_line = [x for x in err.splitlines() if "the copy is kept" in x]
    back = [x for x in err.splitlines() if "to put it back" in x]
    folder = os.path.join(settings, "backups")
    if code != 0 or len(dumps) != 1 or len(kept_line) != 1 \
            or len(back) != 1 or os.listdir(folder) != [dumps[0]["name"]] \
            or chr(92) in kept_line[0] \
            or not back[0].endswith(dumps[0]["name"]) \
            or "--folder" in back[0]:
        return f"default out: exit {code} {dumps!r} {err!r}"
    return None


def refusals_case(cli, plain, kernel, d):
    code, out, err = run(cli, dump_args("mock://?profile=plugin.talker.base",
                                        plain, d))
    if code != 3 or "a simulated one runs none" not in err:
        return f"a dump on mock://: exit {code} {out!r} {err!r}"
    sim = Emulator(cli, "mock://sim?values=canned", 120)
    try:
        code, out, err = run(cli, dump_args(elm_uri(sim.port), plain, d))
        if code != 4 or of_type(rows_of(out), "dump")[0].get("end") != \
                "engine_running" or kept(d):
            return f"engine running, not parked: exit {code} {out!r} {err!r}"
        code, out, err = run(cli, dump_args(elm_uri(sim.port), kernel, d,
                                            ["--parked"]))
        errors = of_type(rows_of(out), "error")
        if code != 3 or not errors or "J2534" not in err:
            return f"a kernel read on ELM327: exit {code} {out!r} {err!r}"
        code, out, err = run(cli, dump_args(elm_uri(sim.port), kernel, d))
        if (code, out) != (2, "") or "give --parked" not in err:
            return f"a kernel read unparked: exit {code} {out!r} {err!r}"
    finally:
        sim.end()
    return None


def abort_case(cli, plain, d):
    code, rows, err = sim_run(cli, plain, d, "mock://sim?values=parked",
                              {"HAVNE_CLI_DUMP_CANCEL_AT": "run"})
    dumps = of_type(rows, "dump")
    if code != 4 or len(dumps) != 1 or dumps[0].get("end") != "canceled"             or kept(d) or "stopping" not in err:
        return f"abort: exit {code} {dumps!r} {kept(d)!r} {err!r}"
    return None


def before_case(cli, plain, d):
    code, rows, err = sim_run(cli, plain, d, "mock://sim?values=parked",
                              {"HAVNE_CLI_DUMP_CANCEL_AT": "start"}, "before")
    dumps = of_type(rows, "dump")
    if code != 4 or [x.get("end") for x in dumps] != ["canceled"]             or of_type(rows, "phase") or "nothing was asked" not in err             or os.path.exists(os.path.join(d, "before")):
        return f"before the start: exit {code} {rows!r} {err!r}"
    return None


def declined_case(cli, plain, d):
    """The terminal's question answered no, or by an end of input: the lines
    are out already, so it ends as an interrupt before the start does (a
    canceled dump line, an end line, exit 4, nothing asked, nothing kept),
    never a usage exit"""
    env = dict(os.environ, HAVNE_CLI_ASK_TERMINAL="1")
    for answers in ("no\n", ""):
        sim = Emulator(cli, "mock://sim?values=parked", 120)
        try:
            code, out, err = asked_run(cli, dump_args(
                elm_uri(sim.port), plain, d, ["--parked"], yes=False), env,
                answers)
        finally:
            sim.end()
        rows = rows_of(out)
        dumps = of_type(rows, "dump")
        if code != 4 or [x.get("end") for x in dumps] != ["canceled"] \
                or rows[-1] != {"type": "end", "reason": "canceled"} \
                or of_type(rows, "phase") or kept(d) \
                or "not confirmed: nothing was asked" not in err:
            return f"declined {answers!r}: exit {code} {rows!r} {err!r}"
    return None


def sent(wire):
    return [x.split("] > ", 1)[1].strip() for x in wire.splitlines()
            if "] > " in x]


def late_case(cli, plain, d):
    wires = []
    code, rows, err = sim_run(cli, plain, d, "mock://sim?values=parked",
                              identify=True, wires=wires)
    dumps = of_type(rows, "dump")
    if code != 0 or of_type(rows, "error") or len(dumps) != 1 \
            or dumps[0].get("end") != "saved" \
            or kept(d) != [dumps[0]["name"]] \
            or err.count("waiting for the module's identity") != 1:
        return f"late identity: exit {code} {rows!r} {err!r}"
    asked = sent(wires[0])
    if any(x.startswith("22F40D") for x in asked) or "0902" not in asked \
            or not any(x.startswith("22F18C") for x in asked):
        return f"an operation asks its identity and no row: {asked!r}"
    return None


def late_out_case(cli, plain, d):
    code, rows, err = sim_run(
        cli, plain, d, "mock://sim?values=parked&faults=pending:1@7E8"
        "&pending_ms=500:22", {"HAVNE_CLI_CONNECT_MS": "2000"}, identify=True)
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
    --yes refused before any connection, and a --consent that isn't the
    plugin's, or is with no record, exit 2 with no store written. A
    terminal with no record: one yes gives the consent and a second covers
    the run, parked and the clear, which goes after the copy is kept"""
    package = os.path.join(d, "clear.json")
    done = subprocess.run([writer, "--clear", package], capture_output=True)
    if done.returncode != 0:
        return f"the clear fixture: {done.stderr!r}"
    give_consent(cli, package, os.path.join(d, "consent.json"))
    nowhere = "elm327://127.0.0.1:1?profile=plugin.talker.base"
    code, out, err = run(cli, dump_args(nowhere, package, d, ["--parked"],
                                        yes=False))
    if (code != 2 or out or "--yes" not in err
            or "the clear of trouble codes" not in err):
        return f"no --yes: exit {code} {out!r} {err!r}"
    fresh = os.path.join(d, "fresh.json")
    print_ = fingerprint_of(cli, package)
    wrong = ("1" if print_[0] == "0" else "0") + print_[1:]
    code, out, err = run(cli, with_store(dump_args(nowhere, package, d,
                                                   ["--consent", wrong]),
                                         fresh))
    if code != 2 or out or "does not match" not in err:
        return f"a wrong --consent: exit {code} {out!r} {err!r}"
    code, out, err = run(cli, with_store(dump_args(nowhere, package, d,
                                                   ["--consent", print_]),
                                         fresh))
    if (code != 2 or out or "plugins consent" not in err
            or os.path.exists(fresh)):
        return f"--consent gave a consent: exit {code} {out!r} {err!r}"
    logs = tempfile.mkdtemp(prefix="wire-", dir=d)
    env = dict(os.environ, TMP=logs, TEMP=logs, TMPDIR=logs,
               HAVNE_CLI_ASK_TERMINAL="1")
    sim = Emulator(cli, "mock://sim?values=parked", 120)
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
            or "blurb-read" not in lines or "allowed" not in err
            or "confirm the vehicle is parked" in err
            or not any(r.get("check") == "not_parked" for r in of_type(rows, "warning"))
            or "run closing  7E8  04  answered" not in wire):
        closing = [x for x in wire.splitlines() if "run closing" in x]
        return f"cleared: exit {code} {dumps!r} {lines!r} {closing!r} {err!r}"
    code, out, _ = run(cli, ["plugins", "consent", "--list",
                             "--consent-store", fresh])
    if code != 0 or print_ not in out:
        return f"the store after a given consent: exit {code} {out!r}"
    return None


def keyoff_case(cli, writer, d):
    """An ignition-off close: the question on stderr and as a phase, the
    module's third unanswered 10 01 in a row ends it, then the clears in order, the
    silent module's unanswered, no 10 01 after the 14, and the copy saved"""
    package = os.path.join(d, "keyoff.json")
    done = subprocess.run([writer, "--keyoff", package], capture_output=True)
    if done.returncode != 0:
        return f"the key-off fixture: {done.stderr!r}"
    give_consent(cli, package, os.path.join(d, "consent.json"))
    wires = []
    code, rows, err = sim_run(
        cli, package, d, "mock://sim?values=parked&boot=keyoff:300",
        wires=wires)
    dumps = of_type(rows, "dump")
    closing = [x.split("run closing  ", 1)[1].strip()
               for x in wires[0].splitlines() if "run closing  " in x]
    want = ["7E8  10 01  unanswered: the ignition is off",
            "7E8  04  unanswered",
            "7E8  14 FF FF FF  unanswered"]
    at = [closing.index(w) if w in closing else -1 for w in want]
    sent = [x.rsplit("> ", 1)[1].strip() for x in wires[0].splitlines()
            if "] > " in x]
    if "14FFFFFF" not in sent or "1001" in sent[sent.index("14FFFFFF"):]:
        return f"key off: a 10 01 after the 14: {sent[-4:]!r}"
    if (code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved"
            or "ignition_off" not in [p["phase"] for p in of_type(rows, "phase")]
            or err.count("turn the ignition off now") != 1
            or "Ctrl+C here asks to stop without that clear" not in err
            or -1 in at or at != sorted(at)):
        return f"key off: exit {code} {dumps!r} {closing!r} {err!r}"
    wires = []
    code, rows, err = sim_run(
        cli, package, d, "mock://sim?values=parked&boot=keyoff:3000",
        {"HAVNE_CLI_DUMP_CANCEL_AT": "ignition_off"}, "stopped", wires=wires)
    sent = [x.rsplit("> ", 1)[1].strip() for x in wires[0].splitlines()
            if "] > " in x]
    if ("stopping at the ignition-off question: a read writes nothing"
            not in err or "nothing was written" in err
            or "14FFFFFF" in sent):
        return f"key off, stopped: exit {code} {sent[-4:]!r} {err!r}"
    return None


def surrogate_wire(logs):
    wire = ""
    for name in sorted(os.listdir(logs)):
        if name.startswith("ecuio-surrogate"):
            with open(os.path.join(logs, name), encoding="utf-8",
                      errors="replace") as f:
                wire += f.read()
    return wire


def candump_of(wire):
    """The surrogate's logged messages as a candump -L log of single frames"""
    out = []
    for line in wire:
        m = re.search(r"\[surrogate (\d+):(\d+):(\d+)\.(\d+)\] OP_(READ|WRITE) "
                      r"frame: .*?: ((?:[0-9A-F]{2} ?)+)(\(indication)?", line)
        if not m or m.group(7):
            continue
        h, mi, sec, ms = (int(m.group(k)) for k in range(1, 5))
        raw = bytes.fromhex(m.group(6).replace(" ", ""))
        if 4 < len(raw) <= 11:
            out.append("(%.6f) can0 %03X#%02X%s" % (
                h * 3600 + mi * 60 + sec + ms / 1000 + len(out) * 1e-6,
                int.from_bytes(raw[:4], "big"), len(raw) - 4, raw[4:].hex().upper()))
    return out


def closing_capture_says(wire, d):
    log = os.path.join(d, "keyoff.candump")
    with open(log, "w", encoding="ascii") as f:
        f.write("\n".join(candump_of(wire)) + "\n")
    script = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                          "scripts", "closing_capture.py")
    done = subprocess.run([sys.executable, "-I", script, "check", "--close",
                           "ignition_off", "--rx", "7E8", log],
                          capture_output=True, text=True)
    return None if done.returncode == 0 else done.stdout + done.stderr


def dll_keyoff_run(cli, writer, dll, d, knobs=None):
    package = os.path.join(d, "keyoff.json")
    done = subprocess.run([writer, "--keyoff", package], capture_output=True)
    if done.returncode != 0:
        return f"the key-off fixture: {done.stderr!r}"
    give_consent(cli, package, os.path.join(d, "consent.json"))
    logs = tempfile.mkdtemp(prefix="wire-", dir=d)
    env = fake_env(dict({"ECUIO_FAKE_ENGINE_OFF": "1",
                         "ECUIO_FAKE_KEY_OFF_MS": "300"}, **(knobs or {})))
    env.update(TMP=logs, TEMP=logs, TMPDIR=logs, ECUIO_SUR_LOG_FRAMES="1")
    uri = f"j2534://{dll}?profile=plugin.talker.base&identify=0&diagnose=0"
    code, out, err = run(cli, dump_args(uri, package, d, ["--parked"]), env)
    wire = surrogate_wire(logs).splitlines()
    closing = [x.split("run closing  ", 1)[1].strip()
               for x in wire if "run closing  " in x]
    sent = [x.rsplit(": ", 1)[1].strip() for x in wire
            if "OP_WRITE frame" in x and ": 00 00 07 E0 " in x]
    return code, rows_of(out), err, closing, sent, wire


def dll_keyoff_case(cli, writer, dll, d):
    """An ignition-off close on the fake DLL, whose 10 01 goes unanswered
    300 ms after the first: saved, the phase seen, the clear after the
    key-off, no 10 01 to 7E0 after its 14"""
    got = dll_keyoff_run(cli, writer, dll, d)
    if isinstance(got, str):
        return got
    code, rows, err, closing, sent, wire = got
    dumps = of_type(rows, "dump")
    last_clear = max((k for k, x in enumerate(sent)
                      if x.endswith("07 E0 14 FF FF FF")), default=-1)
    if last_clear < 0 or "00 00 07 E0 10 01" in sent[last_clear:]:
        return f"dll key off: a 7E0 10 01 after the 14: {sent[-4:]!r}"
    off = next((k for k, x in enumerate(closing)
                if x.startswith("7E8  10 01  unanswered")), -1)
    clear = next((k for k, x in enumerate(closing)
                  if x.startswith("7E8  14 FF FF FF")), -1)
    if (code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved"
            or "ignition_off" not in [p["phase"] for p in of_type(rows, "phase")]
            or err.count("turn the ignition off now") != 1
            or off < 0 or clear < off):
        return f"dll key off: exit {code} {dumps!r} {closing!r} {err!r}"
    says = closing_capture_says(wire, d)
    return None if says is None else f"dll key off: closing_capture: {says}"


def dll_keyoff_slow_case(cli, writer, dll, d):
    """The key-off clears on a VX whose module answers late: each clear
    answered 78 and then 600 ms on, or plainly 60 or 150 ms on, is heard and
    asked once, the 14 only after the 04's answer"""
    for name, knobs in (("pending", {"ECUIO_FAKE_CLEAR_PENDING": "1",
                                     "ECUIO_FAKE_CLEAR_DELAY_MS": "600"}),
                        ("late", {"ECUIO_FAKE_CLEAR_DELAY_MS": "60"}),
                        ("later", {"ECUIO_FAKE_CLEAR_DELAY_MS": "150"})):
        at = os.path.join(d, name)
        os.makedirs(at)
        got = dll_keyoff_run(cli, writer, dll, at,
                             dict(knobs, ECUIO_FAKE_VX="1"))
        if isinstance(got, str):
            return got
        code, rows, err, closing, sent, _ = got
        dumps = of_type(rows, "dump")
        want = ["7E8  04  answered", "7E8  14 FF FF FF  answered"]
        where = [closing.index(w) if w in closing else -1 for w in want]
        clears = [sum(x.endswith(" 07 E0 " + q) for x in sent)
                  for q in ("04", "14 FF FF FF")]
        if (code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved"
                or -1 in where or where != sorted(where) or clears != [1, 1]):
            return (f"dll key off, {name} clears: exit {code} {dumps!r} "
                    f"{closing!r} {clears!r} {err!r}")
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


class KeepAlives:
    """The 3E 80 frames on a vcan interface, counted from a raw socket"""

    def __init__(self, iface):
        self.count = 0
        self.sock = socket.socket(socket.AF_CAN, socket.SOCK_RAW,
                                  socket.CAN_RAW)
        self.sock.bind((iface,))
        self.sock.settimeout(0.2)
        self.stop = False
        self.thread = threading.Thread(target=self.read, daemon=True)
        self.thread.start()

    def read(self):
        while not self.stop:
            try:
                frame = self.sock.recv(16)
            except socket.timeout:
                continue
            if len(frame) == 16 and frame[4] >= 3 \
                    and frame[8:11] == b"\x02\x3e\x80":
                self.count += 1

    def end(self):
        self.stop = True
        self.thread.join()
        self.sock.close()
        return self.count


def held_run(cli, package, iface, d, out):
    sim = BusSim(cli, HELD_SIM, iface)
    keeps = KeepAlives(iface)
    try:
        uri = (f"socketcan://{iface}?profile=plugin.talker.base"
               "&identify=0&diagnose=0")
        code, text, err = run(cli, dump_args(uri, package, d, ["--parked"],
                                             out))
    finally:
        sim.end()
        sent = keeps.end()
    return code, of_type(rows_of(text), "dump"), err, sim.stats, sent


def held_case(cli, long_read, d):
    """A programming session over an upload whose blocks wait 6 s each
    now and then, past the module's S3: S3 stands still behind each 78,
    so the read saves whole, and the CLI still sends its 3E 80"""
    iface = os.environ.get("ECUIO_VCAN_IF", "vcan0")
    if not os.path.exists(f"/sys/class/net/{iface}"):
        if os.environ.get("ECUIO_VCAN_REQUIRED") == "1":
            return f"no {iface}"
        print(f"skipped: no {iface}")
        sys.exit(77)
    code, dumps, err, stats, keeps = held_run(cli, long_read, iface, d, "held")
    if code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved" \
            or dumps[0].get("bytes") != 16384 or stats.get("pending", 0) < 2 \
            or keeps < 1:
        return f"held: exit {code} {dumps!r} {stats!r} {keeps} {err!r}"
    return read_back(cli, dumps[0]["path"])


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
    give_consent(cli, package, store)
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
            or "blurb-read" not in lines or "the closing" in err \
            or image_of(dumps[0]) != sim_code(8192):
        return f"dump: exit {code} {dumps!r} {lines!r} {err!r}"
    return read_back(cli, dumps[0]["path"])


def fixtures(writer, d, held=False):
    plain = os.path.join(d, "plain.json")
    kernel = os.path.join(d, "kernel.json")
    claimed = os.path.join(d, "claimed.json")
    more = [os.path.join(d, "long.json")] if held else []
    done = subprocess.run([writer, plain, kernel, claimed] + more,
                          capture_output=True)
    if done.returncode != 0:
        raise SystemExit(f"FAIL  the fixture writer: {done.stderr!r}")
    return [plain, kernel, claimed] + more


def one_mode(case, cli, writer, dll):
    with tempfile.TemporaryDirectory(prefix="havne-cli-dump-") as d:
        if case == "chain":
            return chain_case(cli, writer, d)
        if case == "keyoff":
            return keyoff_case(cli, writer, d)
        if case == "dll-keyoff":
            return dll_keyoff_case(cli, writer, dll, d)
        if case == "dll-keyoff-slow":
            return dll_keyoff_slow_case(cli, writer, dll, d)
        packages = fixtures(writer, d, case == "held")
        plain, kernel, claimed = packages[0], packages[1], packages[2]
        for package in packages:
            give_consent(cli, package, os.path.join(d, "consent.json"))
        if case == "saved":
            return saved_case(cli, plain, d)
        if case == "refusals":
            store = os.path.join(d, "none.json")
            code, out, err = run(cli, ["dump", "elm327://127.0.0.1:1"
                                       "?profile=plugin.talker.base", "--plugin",
                                       plain, "--out", d, "--consent-store",
                                       store, "--parked"])
            why = None if code == 2 and not out and "--consent" in err else                 f"no consent: exit {code} {out!r} {err!r}"
            return why or refusals_case(cli, plain, kernel, d)
        if case == "kernel":
            return kernel_case(cli, kernel, claimed, dll, d)
        if case == "held":
            return held_case(cli, packages[3], d)
        if case in ("clear", "declined"):
            if os.environ.get("HAVNE_CLI_TEST_SEAMS") != "1":
                if os.environ.get("ECUIO_SEAMS_REQUIRED") == "1":
                    return "havne-cli was built without the test seams"
                print("skipped: havne-cli was built without "
                      "-DHAVNE_CLI_TEST_SEAMS=ON")
                return 77
            if case == "declined":
                return declined_case(cli, plain, d)
            return clear_case(cli, writer, d)
        cases = {"abort": abort_case, "before": before_case,
                 "late": late_case, "late-out": late_out_case}
        return cases[case](cli, plain, d)


def main(argv):
    if len(argv) < 4:
        print("usage: cli_dump.py <mode>[,<mode>...] <havne-cli> "
              "<cli_dump_fixture> [<fake_j2534.dll>]")
        return 2
    spec, cli, writer = argv[1], argv[2], argv[3]
    dll = argv[4] if len(argv) > 4 else None
    names = ("saved refusals abort before declined late late-out clear kernel "
             "held chain keyoff dll-keyoff dll-keyoff-slow").split()
    return run_modes({n: (lambda n=n: one_mode(n, cli, writer, dll))
                      for n in names}, spec)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
