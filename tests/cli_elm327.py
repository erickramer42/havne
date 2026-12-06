# File/layer: tests/cli_elm327.py | test-only, Python 3.8+
# Testing: HARNESS: CliElm327RunTest (ctest)
#
#   python tests/cli_elm327.py <mode>[,<mode>...] <havne-cli> <plugins/example-sim>
#
# havne-cli sim's ELM327 emulator (ADR-0055) on a port the system picks
# on 127.0.0.1, every desktop platform.
# adapter: a host speaks ELM327 to it over a socket: the reset banner,
# echo, the automatic search, headers on and off, the count digit, the
# adapter's wait; a second host is refused while one is connected, and
# the next connection starts from the power-on settings.
# reconnect: a host that connects again at once after its close is never
# refused: RECONNECTS rounds, each closing as soon as it's answered or
# right after its command, unanswered, so its close follows its bytes.
# session: core's own elm327:// session against it reads the simulated
# car: the VIN, the mock's three stored codes, the engine speed's values.
# modules: modules=2's second module answers a uds-generic DID through it
# (D101, the gear, 03).
# gateway: a host holds the second module behind the simulated gateway:
# its read refused 33 until the host unlocks the gateway (10 03, 27 01,
# the key worked out from sim.h's transform), then answered.
# codes-silent: enhanced-codes reads both modules' own codes through UDS
# 0x19; the second module's silent (codes=silent@7E9) says so beside the
# engine's.
# interrupt: enhanced-codes interrupted once the first module's line is out,
# the module listed second silent (its read waits out core's timeout), ends on the interrupted end line, exit 1
# and no line of the second module (skip 77 where no console sends the event).
# clear-keeps: clear --uds, key on and engine off, takes the engine's own
# codes (54 at 0 rpm, the read after empty) while the second module answers
# 7F 14 22 (codes=keeps@7E9): exit 1, the confirmation naming both modules.
# aimed: the example plugin's DIDs on both its ECUs, with a fault aimed at the tcm alone (silent:1@7E9):
# the pcm's values come, the tcm's never do.
# car: the made-up whole car (plugins/example-car, beside example-sim)
# through the emulator: every one of its 18 modules answers its name.
# journal-note: a read of the live car names the settings folder's backups
# when they exist (no word on standard error), and says no flash journal was
# checked when they don't, making no folder, naming the cause: no settings
# folder known, or one without backups.
# python-obd: python-OBD reads it (skip 77 without the package).

import json
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True  # no __pycache__ beside the tests
from cli_kit import Emulator, run_modes  # noqa: E402

SKIP = 77
RECONNECTS = 200


class Host:
    """A host on the emulator's port, a command at a time"""

    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=5)

    def send(self, cmd):
        """The answer up to the prompt, and how long it took (s)"""
        t = time.monotonic()
        self.s.sendall(cmd.encode() + b"\r")
        buf = b""
        while not buf.endswith(b">"):
            got = self.s.recv(4096)
            if not got:
                raise AssertionError("closed after %r: %r" % (cmd, buf))
            buf += got
        return buf.decode(), time.monotonic() - t

    def close(self):
        self.s.close()


def expect(cond, what):
    if not cond:
        raise AssertionError(what)


def adapter(cli):
    emu = Emulator(cli, "mock://emu?values=canned", seconds=6)
    h = Host(emu.port)
    out, _ = h.send("ATZ")
    expect(out == "ATZ\r\r\rELM327 v1.4b\r\r>", "the reset's banner: %r" % out)
    out, _ = h.send("AT E0")
    expect(out == "AT E0\rOK\r\r>", "echo until it's off: %r" % out)
    for cmd in ("ATL0", "ATSP0"):
        expect(h.send(cmd)[0] == "OK\r\r>", cmd)
    out, took = h.send("0100")
    expect(out.startswith("SEARCHING...\r41 00 "), "the search, once: %r" % out)
    expect(took >= 0.18, "the adapter waits its timeout (0x32) for more: %.3f s"
           % took)
    expect(h.send("ATDPN")[0] == "A6\r\r>", "the search found protocol 6")
    out, _ = h.send("010C")
    expect(out == "41 0C 1F 40\r\r>", "the canned 2000 rpm: %r" % out)
    h.send("ATH1")
    out, took = h.send("09021")
    expect(out == "7E8 10 14 49 02 01 5A 5A 5A\r\r>",
           "the count digit ends at its first line: %r" % out)
    expect(took < 0.15, "and doesn't wait: %.3f s" % took)
    out, _ = h.send("0902")
    expect(out.count("\r7E8 2") == 2, "the VIN's Consecutive Frames: %r" % out)
    out, _ = h.send("ATST19")
    out, took = h.send("2201")
    expect(out == "NO DATA\r\r>", "a functional refusal is never sent: %r" % out)
    expect(0.09 <= took < 0.5, "NO DATA after AT ST's 100 ms: %.3f s" % took)
    expect(h.send("STI")[0] == "?\r\r>", "a plain ELM327")

    # a second host waits for no one: it's closed at once
    second = socket.create_connection(("127.0.0.1", emu.port), timeout=5)
    expect(second.recv(16) == b"", "a second host is closed")
    second.close()
    h.close()
    time.sleep(0.3)
    h = Host(emu.port)
    out, _ = h.send("ATI")
    expect(out == "ATI\rELM327 v1.4b\r\r>", "a new link is a power on: %r" % out)
    h.close()
    lines = emu.end(wait=True)
    events = [l["event"] for l in lines if l["type"] == "client"]
    expect(events[:4] == ["connected", "refused", "closed", "connected"],
           "client lines: %r" % events)
    end = [l for l in lines if l["type"] == "end"]
    expect(len(end) == 1 and end[0]["reason"] == "seconds" and
           end[0]["requests"] == 5 and end[0]["replies"] == 4,
           "the sim's counts: five requests, the functional 22 01 refused "
           "unsent: %r" % end)


def reconnect(cli):
    emu = Emulator(cli, "mock://emu?values=canned", seconds=120)
    try:
        for n in range(RECONNECTS):
            h = Host(emu.port)
            # the last is answered, so every connect is taken by the end
            if n % 2 == 0 or n == RECONNECTS - 1:
                out, _ = h.send("ATI")
                expect(out == "ATI\rELM327 v1.4b\r\r>",
                       "round %d, a power on's answer: %r" % (n, out))
            else:
                h.s.sendall(b"ATI\r")
            h.close()
    finally:
        lines = emu.end()
    events = [l["event"] for l in lines if l["type"] == "client"]
    expect("refused" not in events, "a host refused: %r" % events)
    expect(events.count("connected") == RECONNECTS,
           "%d connected: %r" % (RECONNECTS, events))


def stream(cli, uri, extra):
    run = subprocess.run([cli, "stream", uri] + extra, capture_output=True,
                         text=True, timeout=120)
    lines = [json.loads(l) for l in run.stdout.splitlines() if l.strip()]
    expect(run.returncode == 0, "stream exit %d: %s %r" %
           (run.returncode, run.stderr, lines[-3:]))
    return lines


def stream_until(cli, uri, extra, done):
    """stream's lines until done(lines) holds, then the child is ended;
    its own --seconds in extra stays the upper bound"""
    p = subprocess.Popen([cli, "stream", uri] + extra, stdout=subprocess.PIPE,
                         text=True)
    lines = []
    try:
        for l in p.stdout:
            if l.strip():
                lines.append(json.loads(l))
                if done(lines):
                    break
    finally:
        p.terminate()
        p.stdout.close()
        p.wait(timeout=60)
    return lines


def session(cli):
    emu = Emulator(cli, "mock://emu")
    uri = "elm327://127.0.0.1:%d" % emu.port
    lines = stream(cli, uri, ["--values", "--count", "60"])
    s = [l for l in lines if l["type"] == "session"]
    expect(s and s[0]["backend"] == "elm327" and s[0]["firmware"] == "ELM327 v1.4b",
           "session: %r" % s)
    ident = [l for l in lines if l["type"] == "identity"]
    expect(ident and ident[0]["vin"] is not None and
           ident[0]["vin"]["vin"] == "ZZZFAKE11M0000001", "identity: %r" % ident)
    diag = [l for l in lines if l["type"] == "diagnostics"]
    expect(diag and diag[0]["stored"]["codes"] == ["P0301", "P0420", "U0100"],
           "diagnostics: %r" % diag)
    names = {}
    for l in lines:
        if l["type"] == "signals":
            names = {d["id"]: d["name"] for d in l["signals"]}
    rpm = [v["value"] for l in lines if l["type"] == "values"
           for v in l["values"] if names.get(v["id"]) == "RPM"]
    expect(rpm, "engine speed values: %r" % lines[-5:])
    end = [l for l in lines if l["type"] == "end"]
    expect(end and end[0]["isotp"]["dropped"] == 0 and end[0]["isotp"]["malformed"] == 0,
           "end: %r" % end)
    emu.end()


def journal_note(cli):
    emu = Emulator(cli, "mock://emu")
    uri = "elm327://127.0.0.1:%d" % emu.port
    with tempfile.TemporaryDirectory(prefix="havne-cli-journal-") as d:
        settings = os.path.join(d, "settings")
        env = dict(os.environ, HAVNE_SETTINGS_DIR=settings)
        args = [cli, "stream", uri, "--count", "5"]

        def read(with_env=None):
            return subprocess.run(args, capture_output=True, text=True,
                                  env=with_env or env, timeout=120)

        unknown = dict(os.environ, HAVNE_SETTINGS_DIR="", APPDATA="",
                       HOME="", XDG_DATA_HOME="")
        run = read(unknown)
        expect(run.returncode == 0 and "no flash journal was checked: no "
               "settings folder is known" in run.stderr,
               "none known: exit %d %r" % (run.returncode, run.stderr))
        for step in ("no settings folder", "no backups folder"):
            run = read()
            expect(run.returncode == 0, "%s: exit %d %r" %
                   (step, run.returncode, run.stderr))
            expect("no flash journal was checked: the settings folder has "
                   "no backups folder" in run.stderr,
                   "%s: the note: %r" % (step, run.stderr))
            expect(not os.path.exists(os.path.join(settings, "backups")),
                   "%s: a read made the backups folder" % step)
            os.makedirs(settings, exist_ok=True)
        expect(os.listdir(settings) == [], "a read filled the settings folder")
        os.makedirs(os.path.join(settings, "backups"))
        run = read()
        expect(run.returncode == 0 and "journal" not in run.stderr,
               "with backups: exit %d %r" % (run.returncode, run.stderr))
    emu.end()


def modules(cli):
    emu = Emulator(cli, "mock://emu?modules=2")
    uri = "elm327://127.0.0.1:%d?profile=uds-generic&did=7E9:D101" % emu.port
    lines = stream(cli, uri, ["--values", "--seconds", "3"])
    texts = [v.get("text") for l in lines if l["type"] == "values"
             for v in l["values"] if l["id"] == "0x7E9"]
    expect("03" in texts, "the module's D101, 03: %r" % lines[-5:])
    emu.end()


def aimed(cli, package):
    profile = "plugin.example-sim.base"
    emu = Emulator(cli, "mock://emu?profile=%s&faults=silent:1@7E9" % profile,
                   extra=["--plugin", package])
    uri = "elm327://127.0.0.1:%d?profile=%s&identify=0&diagnose=0" % (
        emu.port, profile)
    lines = stream(cli, uri, ["--values", "--seconds", "4", "--plugin", package])
    ids = {l["id"] for l in lines if l["type"] == "values"}
    expect("0x7E8" in ids, "pcm answers: %r" % lines[-5:])
    expect("0x7E9" not in ids, "tcm silenced by its aim alone: %r" % sorted(ids))
    emu.end()


def car(cli, package):
    package = os.path.join(os.path.dirname(package.rstrip("/\\")), "example-car")
    profile = "plugin.example-car.whole"
    emu = Emulator(cli, "mock://emu?profile=" + profile, seconds=90,
                   extra=["--plugin", package])
    uri = "elm327://127.0.0.1:%d?profile=%s&identify=0&diagnose=0" % (
        emu.port, profile)
    want = {"0x7E8"} | {"0x%X" % (0x520 + n) for n in range(1, 17)}

    def named_in(lines):
        names = {}
        for l in lines:
            if l["type"] == "signals":
                names = {d["id"]: d["name"] for d in l["signals"]}
        return {l["id"] for l in lines if l["type"] == "values"
                for v in l["values"]
                if names.get(v["id"], "").endswith("Module Name")}

    lines = stream_until(cli, uri,
                         ["--values", "--seconds", "20", "--plugin", package],
                         lambda ls: named_in(ls) >= want)
    named = named_in(lines)
    expect(named == want, "every module's name: missing %r" % sorted(want - named))
    emu.end()


def made_up_key(seed):
    """The key for a seed: reversed, each byte XORed with a letter of HAVNE
    (sim.h's sa=key)"""
    return bytes(b ^ ord("HAVNE"[i % 5]) for i, b in enumerate(reversed(seed)))


def gateway(cli):
    emu = Emulator(cli, "mock://emu?modules=2&gateway=1&behind=7E9&sa=key"
                   "&route=reads:gated", seconds=6)
    h = Host(emu.port)
    for cmd in ("AT E0", "ATL0", "ATSP6", "AT SH 7E1"):
        h.send(cmd)
    out, _ = h.send("22D100")
    expect(out == "7F 22 33\r\r>", "the module's read held, 33: %r" % out)
    h.send("AT SH 6F0")
    out, _ = h.send("1003")
    expect(out.startswith("50 03"), "the gateway's extended session: %r" % out)
    out, _ = h.send("2701")
    seed = bytes.fromhex(out.split("\r")[0])
    expect(seed[:2] == b"\x67\x01" and len(seed) == 6, "a seed: %r" % out)
    wrong = bytearray(made_up_key(seed[2:]))
    wrong[-1] ^= 1
    out, _ = h.send("2702" + wrong.hex().upper())
    expect(out == "7F 27 35\r\r>", "a wrong key: %r" % out)
    h.send("AT SH 7E1")
    out, _ = h.send("22D100")
    expect(out == "7F 22 33\r\r>", "no read after a wrong key: %r" % out)
    h.send("AT SH 6F0")
    out, _ = h.send("2701")
    seed = bytes.fromhex(out.split("\r")[0])
    out, _ = h.send("2702" + made_up_key(seed[2:]).hex().upper())
    expect(out == "67 02\r\r>", "the key taken: %r" % out)
    h.send("AT SH 7E1")
    out, _ = h.send("22D100")
    expect(out.startswith("62 D1 00 "), "the module answers once unlocked: %r" % out)
    h.close()
    lines = emu.end(wait=True)
    end = [l for l in lines if l["type"] == "end"]
    expect(len(end) == 1 and end[0]["reason"] == "seconds", "end: %r" % end)
    return 0


def python_obd(cli):
    try:
        import obd  # noqa: F401  (python-OBD, a test-only package)
    except ImportError:
        print("python-OBD isn't installed: skipped")
        return SKIP
    emu = Emulator(cli, "mock://emu?values=canned")
    c = obd.OBD("socket://127.0.0.1:%d" % emu.port, fast=False, timeout=5)
    try:
        expect(c.status() == obd.OBDStatus.CAR_CONNECTED, "status %r" % c.status())
        expect(c.protocol_id() == "6", "protocol %r" % c.protocol_id())
        rpm = c.query(obd.commands.RPM)
        expect(not rpm.is_null() and abs(rpm.value.magnitude - 2000) < 1,
               "rpm %r" % rpm.value)
        codes = c.query(obd.commands.GET_DTC)
        expect([code for code, _ in codes.value] == ["P0301", "P0420", "U0100"],
               "codes %r" % codes.value)
    finally:
        c.close()
        emu.end()
    return 0


def enhanced(cli, key):
    emu = Emulator(cli, "mock://emu?modules=2" + key)
    uri = "elm327://127.0.0.1:%d?profile=uds-generic&did=7E9:D101" % emu.port
    run = subprocess.run([cli, "enhanced-codes", uri, "--timeout", "20"],
                         capture_output=True, text=True, timeout=120)
    emu.end()
    lines = [json.loads(l) for l in run.stdout.splitlines() if l.strip()]
    expect(run.returncode == 0, "enhanced-codes exit %d: %s %r" %
           (run.returncode, run.stderr, lines[-3:]))
    by_rx = {l["rx"]: l for l in lines if l["type"] == "enhanced_codes"}
    end = [l for l in lines if l["type"] == "enhanced_codes_end"]
    expect(sorted(by_rx) == ["0x7E8", "0x7E9"], "both modules: %r" % lines)
    expect(by_rx["0x7E8"]["list"]["codes"] ==
           ["P0128-00", "U1123-45", "B1A01-1C", "P0301-00"],
           "the engine's codes: %r" % by_rx["0x7E8"])
    expect(by_rx["0x7E8"]["list"]["emissions"][3] == ["stored"],
           "the shared code marked: %r" % by_rx["0x7E8"])
    return by_rx, end


def codes_silent(cli):
    by_rx, end = enhanced(cli, "&codes=silent@7E9")
    expect(by_rx["0x7E9"]["outcome"] == "no_response",
           "no response: %r" % by_rx["0x7E9"])
    expect(end[0]["read"] == 1 and end[0]["no_response"] == 1 and
           end[0]["not_reached"] == 0, "end: %r" % end)


def interrupt(cli):
    emu = Emulator(cli, "mock://emu?modules=2&codes=silent@7E8")
    uri = "elm327://127.0.0.1:%d?profile=uds-generic&did=7E9:D101" % emu.port
    kw = {"stdout": subprocess.PIPE, "stderr": subprocess.PIPE, "text": True}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
    p = subprocess.Popen([cli, "enhanced-codes", uri, "--timeout", "120"], **kw)
    lines = []
    try:
        for raw in p.stdout:
            if raw.strip():
                lines.append(json.loads(raw))
                if lines[-1]["type"] == "enhanced_codes":
                    break
        expect(lines and lines[-1]["type"] == "enhanced_codes" and
               lines[-1]["rx"] == "0x7E9", "the first module's line: %r" % lines)
        try:
            p.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGINT)
        except OSError as e:
            print("skip  no console to send the interrupt through: %s" % e)
            return SKIP
        rest, _ = p.communicate(timeout=20)
    finally:
        p.kill()
        p.wait()
        emu.end()
    lines += [json.loads(l) for l in rest.splitlines() if l.strip()]
    expect(p.returncode == 1, "exit %d: %r" % (p.returncode, lines))
    expect(lines[-1] == {"type": "end", "reason": "interrupted"},
           "the end line: %r" % lines[-1])
    expect([l["rx"] for l in lines if l["type"] == "enhanced_codes"] == ["0x7E9"],
           "no later module's line: %r" % lines)
    return 0


def clear_keeps(cli):
    emu = Emulator(cli, "mock://emu?modules=2&codes=keeps@7E9&values=parked")
    uri = "elm327://127.0.0.1:%d?profile=uds-generic&did=7E9:D101" % emu.port
    run = subprocess.run([cli, "clear", uri, "--uds", "--yes"],
                         capture_output=True, text=True, timeout=180)
    emu.end()
    lines = [json.loads(l) for l in run.stdout.splitlines() if l.strip()]
    expect(run.returncode == 1, "clear exit %d: %s %r" %
           (run.returncode, run.stderr, lines[-3:]))
    clears = {l["rx"]: l for l in lines if l["type"] == "clear"}
    expect(clears["0x7E8"]["outcome"] == "cleared" and clears["0x7E8"]["rpm"] == 0
           and clears["0x7E8"]["group"] == "FF FF FF", "7E8: %r" % clears)
    expect(clears["0x7E9"]["outcome"] == "refused" and
           clears["0x7E9"]["reply"] == "7F 14 22", "7E9: %r" % clears)
    after = [l for l in lines if l["type"] == "enhanced_codes" and
             l["rx"] == "0x7E8"]
    expect(len(after) == 2 and after[1]["list"]["codes"] == [],
           "the engine read again, its codes gone: %r" % after)
    expect("0x7E9" in run.stderr and "UDS 14" in run.stderr,
           "the confirmation names the modules: %r" % run.stderr)
    return 0


def main():
    spec, cli, package = sys.argv[1], sys.argv[2], sys.argv[3]
    modes = {"adapter": adapter, "reconnect": reconnect, "session": session,
             "modules": modules, "gateway": gateway, "journal-note": journal_note,
             "codes-silent": codes_silent, "interrupt": interrupt,
             "clear-keeps": clear_keeps,
             "python-obd": python_obd}
    modes = {k: (lambda f=f: f(cli)) for k, f in modes.items()}
    modes["aimed"] = lambda: aimed(cli, package)
    modes["car"] = lambda: car(cli, package)
    return run_modes(modes, spec)


if __name__ == "__main__":
    sys.exit(main())
