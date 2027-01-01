import json
import os
import select
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.dont_write_bytecode = True
from cli_kit import Emulator, rows_of, run_modes, run_text  # noqa: E402

SKIP = 77
RECONNECTS = 200
UDS = "?profile=uds-generic&did=7E9:D101"
QUIET = "&identify=0&diagnose=0"


class Host:
    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=5)

    def send(self, cmd):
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


def uri_of(emu, query=""):
    return "elm327://127.0.0.1:%d%s" % (emu.port, query)


def uri_of_port(sock, query=""):
    return "elm327://127.0.0.1:%d%s" % (sock.getsockname()[1], query)


def names_of(lines):
    names = {}
    for l in lines:
        if l["type"] == "signals":
            names = {d["id"]: d["name"] for d in l["signals"]}
    return names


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
    h.send("ATST19")
    out, took = h.send("2201")
    expect(out == "NO DATA\r\r>", "a functional refusal is never sent: %r" % out)
    expect(0.09 <= took < 0.5, "NO DATA after AT ST's 100 ms: %.3f s" % took)
    expect(h.send("STI")[0] == "?\r\r>", "a plain ELM327")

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


def cli_rows(cli, args, want, timeout=120):
    code, out, err = run_text(cli, args, timeout=timeout)
    lines = rows_of(out)
    expect(code == want, "%s exit %d: %s %r" % (args[0], code, err, lines[-3:]))
    return lines, err


def stream(cli, uri, extra):
    return cli_rows(cli, ["stream", uri] + extra, 0)[0]


def stream_until(cli, uri, extra, done):
    p = subprocess.Popen([cli, "stream", uri] + extra, stdout=subprocess.PIPE,
                         text=True)
    lines = []
    try:
        for l in p.stdout:
            if l.strip():
                lines.append(rows_of(l)[0])
                if done(lines):
                    break
    finally:
        p.terminate()
        p.stdout.close()
        p.wait(timeout=60)
    return lines


def session(cli):
    emu = Emulator(cli, "mock://emu")
    lines = stream(cli, uri_of(emu), ["--values", "--count", "60"])
    s = [l for l in lines if l["type"] == "session"]
    expect(s and s[0]["backend"] == "elm327" and s[0]["firmware"] == "ELM327 v1.4b",
           "session: %r" % s)
    ident = [l for l in lines if l["type"] == "identity"]
    expect(ident and ident[0]["vin"] is not None and
           ident[0]["vin"]["vin"] == "ZZZFAKE11M0000001", "identity: %r" % ident)
    diag = [l for l in lines if l["type"] == "diagnostics"]
    expect(diag and diag[0]["stored"]["codes"] == ["P0301", "P0420", "U0100"],
           "diagnostics: %r" % diag)
    names = names_of(lines)
    rpm = [v["value"] for l in lines if l["type"] == "values"
           for v in l["values"] if names.get(v["id"]) == "RPM"]
    expect(rpm, "engine speed values: %r" % lines[-5:])
    end = [l for l in lines if l["type"] == "end"]
    expect(end and end[0]["isotp"]["dropped"] == 0 and end[0]["isotp"]["malformed"] == 0,
           "end: %r" % end)
    emu.end()


def journal_note(cli):
    emu = Emulator(cli, "mock://emu")
    with tempfile.TemporaryDirectory(prefix="havne-cli-journal-") as d:
        settings = os.path.join(d, "settings")
        backups = os.path.join(settings, "backups")

        def read(env):
            return run_text(cli, ["stream", uri_of(emu), "--count", "5"], env=env,
                            timeout=120)

        code, _, err = read(dict(os.environ, HAVNE_SETTINGS_DIR="", APPDATA="",
                                 HOME="", XDG_DATA_HOME=""))
        expect(code == 0 and "no flash journal was checked: no "
               "settings folder is known" in err,
               "none known: exit %d %r" % (code, err))
        env = dict(os.environ, HAVNE_SETTINGS_DIR=settings)
        for step in ("no settings folder", "no backups folder"):
            code, _, err = read(env)
            expect(code == 0, "%s: exit %d %r" % (step, code, err))
            expect("no flash journal was checked: the settings folder has "
                   "no backups folder" in err, "%s: the note: %r" % (step, err))
            expect(not os.path.exists(backups),
                   "%s: a read made the backups folder" % step)
            os.makedirs(settings, exist_ok=True)
        expect(os.listdir(settings) == [], "a read filled the settings folder")
        os.makedirs(backups)
        code, _, err = read(env)
        expect(code == 0 and "journal" not in err,
               "with backups: exit %d %r" % (code, err))
    emu.end()


def modules(cli):
    emu = Emulator(cli, "mock://emu?modules=2")
    lines = stream(cli, uri_of(emu, UDS), ["--values", "--seconds", "3"])
    texts = [v.get("text") for l in lines if l["type"] == "values"
             for v in l["values"] if l["id"] == "0x7E9"]
    expect("03" in texts, "the module's D101, 03: %r" % lines[-5:])
    emu.end()


def aimed(cli, package):
    profile = "plugin.example-sim.base"
    emu = Emulator(cli, "mock://emu?profile=%s&faults=silent:1@7E9" % profile,
                   extra=["--plugin", package])
    lines = stream(cli, uri_of(emu, "?profile=" + profile + QUIET),
                   ["--values", "--seconds", "4", "--plugin", package])
    ids = {l["id"] for l in lines if l["type"] == "values"}
    expect("0x7E8" in ids, "pcm answers: %r" % lines[-5:])
    expect("0x7E9" not in ids, "tcm silenced by its aim alone: %r" % sorted(ids))
    emu.end()


def car(cli, package):
    package = os.path.join(os.path.dirname(package.rstrip("/\\")), "example-car")
    profile = "plugin.example-car.whole"
    emu = Emulator(cli, "mock://emu?profile=" + profile, seconds=90,
                   extra=["--plugin", package])
    want = {"0x7E8"} | {"0x%X" % (0x520 + n) for n in range(1, 17)}

    def named_in(lines):
        names = names_of(lines)
        return {l["id"] for l in lines if l["type"] == "values"
                for v in l["values"]
                if names.get(v["id"], "").endswith("Module Name")}

    lines = stream_until(cli, uri_of(emu, "?profile=" + profile + QUIET),
                         ["--values", "--seconds", "20", "--plugin", package],
                         lambda ls: named_in(ls) >= want)
    named = named_in(lines)
    expect(named == want, "every module's name: missing %r" % sorted(want - named))
    emu.end()


def made_up_key(seed):
    return bytes(b ^ ord("HAVNE"[i % 5]) for i, b in enumerate(reversed(seed)))


def gateway(cli):
    emu = Emulator(cli, "mock://emu?modules=2&gateway=1&behind=7E9&sa=key"
                   "&route=reads:gated", seconds=6)
    h = Host(emu.port)

    def read_module():
        h.send("AT SH 7E1")
        return h.send("22D100")[0]

    def seed():
        h.send("AT SH 6F0")
        out, _ = h.send("2701")
        got = bytes.fromhex(out.split("\r")[0])
        expect(got[:2] == b"\x67\x01" and len(got) == 6, "a seed: %r" % out)
        return got[2:]

    for cmd in ("AT E0", "ATL0", "ATSP6"):
        h.send(cmd)
    out = read_module()
    expect(out == "7F 22 33\r\r>", "the module's read held, 33: %r" % out)
    h.send("AT SH 6F0")
    out, _ = h.send("1003")
    expect(out.startswith("50 03"), "the gateway's extended session: %r" % out)
    wrong = bytearray(made_up_key(seed()))
    wrong[-1] ^= 1
    out, _ = h.send("2702" + wrong.hex().upper())
    expect(out == "7F 27 35\r\r>", "a wrong key: %r" % out)
    out = read_module()
    expect(out == "7F 22 33\r\r>", "no read after a wrong key: %r" % out)
    out, _ = h.send("2702" + made_up_key(seed()).hex().upper())
    expect(out == "67 02\r\r>", "the key taken: %r" % out)
    out = read_module()
    expect(out.startswith("62 D1 00 "), "the module answers once unlocked: %r" % out)
    h.close()
    end = [l for l in emu.end(wait=True) if l["type"] == "end"]
    expect(len(end) == 1 and end[0]["reason"] == "seconds", "end: %r" % end)


def pty_port(cli):
    if os.name == "nt":
        print("a pty needs Linux or macOS: skipped")
        return SKIP
    p = subprocess.Popen(
        [cli, "sim", "mock://emu?values=canned", "--elm327", "pty",
         "--seconds", "20"], stdout=subprocess.PIPE, text=True)
    try:
        path = None
        for line in p.stdout:
            j = json.loads(line)
            if j["type"] == "elm327":
                path = j["listen"]
                break
        expect(path is not None and path.startswith("/dev/"), "listen %r" % path)
        fd = os.open(path, os.O_RDWR | os.O_NOCTTY)

        def send(cmd):
            os.write(fd, cmd.encode() + b"\r")
            buf = b""
            end = time.monotonic() + 5
            while not buf.endswith(b">") and time.monotonic() < end:
                if select.select([fd], [], [], 0.2)[0]:
                    buf += os.read(fd, 4096)
            return buf.decode()

        try:
            out = send("ATZ")
            expect(out == "ATZ\r\r\rELM327 v1.4b\r\r>", "the banner: %r" % out)
            expect(send("AT E0") == "AT E0\rOK\r\r>", "echo off")
            expect(send("ATL0") == "OK\r\r>", "linefeeds off")
            expect(send("ATSP6") == "OK\r\r>", "protocol")
            out = send("010C")
            expect(out == "41 0C 1F 40\r\r>", "the canned 2000 rpm: %r" % out)
        finally:
            os.close(fd)
    finally:
        p.terminate()
        p.wait(timeout=30)


def python_obd(cli):
    try:
        import obd  # noqa: F401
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


def enhanced(cli, key):
    emu = Emulator(cli, "mock://emu?modules=2" + key)
    try:
        lines, _ = cli_rows(cli, ["enhanced-codes", uri_of(emu, UDS),
                                  "--timeout", "20"], 0)
    finally:
        emu.end()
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
    expect(end[0]["read_ids"] == ["0x7E8"] and
           end[0]["no_response_ids"] == ["0x7E9"] and
           end[0]["not_reached_ids"] == [], "end ids: %r" % end)


def codes_many(cli):
    ids = ["0x7E%X" % n for n in range(8, 14)]
    emu = Emulator(cli, "mock://emu?modules=2")
    try:
        lines, _ = cli_rows(cli, ["enhanced-codes",
                                  uri_of(emu, "?profile=uds-generic&did=" +
                                         ",".join(i[2:] + ":D101"
                                                  for i in ids)),
                                  "--timeout", "2"], 0, timeout=240)
    finally:
        emu.end()
    end = [l for l in lines if l["type"] == "enhanced_codes_end"][0]
    named = end["read_ids"] + end["no_response_ids"] + end["not_reached_ids"]
    expect(end["modules"] == 6 and sorted(named) == sorted(ids),
           "every module past the fourth named by address: %r" % end)


def slow_adapter(cli):
    emu = Emulator(cli, "mock://emu?modules=2")
    lag = socket.socket()
    lag.bind(("127.0.0.1", 0))
    lag.listen(1)

    def pump(src, dst, delay):
        try:
            while True:
                data = src.recv(4096)
                if not data:
                    break
                time.sleep(delay)
                dst.sendall(data)
        except OSError:
            pass
        for s in (src, dst):
            s.close()

    def serve():
        host, _ = lag.accept()
        car = socket.create_connection(("127.0.0.1", emu.port))
        threading.Thread(target=pump, args=(host, car, 0), daemon=True).start()
        threading.Thread(target=pump, args=(car, host, 0.15), daemon=True).start()

    threading.Thread(target=serve, daemon=True).start()
    try:
        lines, _ = cli_rows(cli, ["enhanced-codes", uri_of_port(lag, UDS),
                                  "--timeout", "5"], 0, timeout=120)
    finally:
        emu.end()
        lag.close()
    end = [l for l in lines if l["type"] == "enhanced_codes_end"]
    expect(sorted(l["rx"] for l in lines if l["type"] == "enhanced_codes") ==
           ["0x7E8", "0x7E9"], "each module's own wait: %r" % lines)
    expect(end[0]["read"] == 2 and end[0]["not_reached"] == 0, "end: %r" % end)


def interrupt(cli):
    emu = Emulator(cli, "mock://emu?modules=2&codes=silent@7E8")
    kw = {"stdout": subprocess.PIPE, "stderr": subprocess.PIPE, "text": True}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
    p = subprocess.Popen([cli, "enhanced-codes", uri_of(emu, UDS), "--timeout",
                          "120"], **kw)
    lines = []
    try:
        for raw in p.stdout:
            if raw.strip():
                lines += rows_of(raw)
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
    lines += rows_of(rest)
    expect(p.returncode == 1, "exit %d: %r" % (p.returncode, lines))
    expect(lines[-1] == {"type": "end", "reason": "interrupted"},
           "the end line: %r" % lines[-1])
    expect([l["rx"] for l in lines if l["type"] == "enhanced_codes"] == ["0x7E9"],
           "no later module's line: %r" % lines)


def clear_keeps(cli):
    emu = Emulator(cli, "mock://emu?modules=2&codes=keeps@7E9&values=parked")
    try:
        lines, err = cli_rows(cli, ["clear", uri_of(emu, UDS), "--uds", "--yes"],
                              1, timeout=180)
    finally:
        emu.end()
    clears = {l["rx"]: l for l in lines if l["type"] == "clear"}
    expect(clears["0x7E8"]["outcome"] == "cleared" and clears["0x7E8"]["rpm"] == 0
           and clears["0x7E8"]["group"] == "FF FF FF", "7E8: %r" % clears)
    expect(clears["0x7E9"]["outcome"] == "refused" and
           clears["0x7E9"]["reply"] == "7F 14 22", "7E9: %r" % clears)
    after = [l for l in lines if l["type"] == "enhanced_codes" and
             l["rx"] == "0x7E8"]
    expect(len(after) == 2 and after[1]["list"]["codes"] == [],
           "the engine read again, its codes gone: %r" % after)
    expect("0x7E9" in err and "UDS 14" in err,
           "the confirmation names the modules: %r" % err)


def log(cli):
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "sim.jsonl")
        emu = Emulator(cli, "mock://emu?values=canned", seconds=20,
                       extra=("--log", path))
        h = Host(emu.port)
        h.send("ATZ")
        out, _ = h.send("010C")
        expect("41 0C 1F 40" in out, "the canned 2000 rpm: %r" % out)
        h.close()
        emu.end()
        with open(path, encoding="utf-8") as f:
            rows = [json.loads(l) for l in f]
        asked = [r for r in rows if r["type"] == "request" and r["data"] == "01 0C"]
        told = [r for r in rows if r["type"] == "reply" and r["data"] == "41 0C 1F 40"]
        expect(len(asked) == 1 and len(told) == 1, "the request and its reply: %r" % rows)
        expect(told[0]["id"] == "0x7E8" and asked[0]["id"] in ("0x7DF", "0x7E0"),
               "each on its ID: %r" % rows)
        expect(0 <= asked[0]["t_us"] <= told[0]["t_us"], "in time's order: %r" % rows)
        expect(not any("check" in r or r["type"] == "flow" for r in rows),
               "no bus, no Flow Control frame: %r" % rows)
        p = subprocess.run([cli, "sim", "mock://emu", "--elm327", "tcp:0", "--seconds", "1",
                            "--log", folder], capture_output=True, text=True, timeout=60)
        expect(p.returncode == 3 and "--log's file can't be written" in p.stdout,
               "a folder is no log file: %d %r" % (p.returncode, p.stdout))


def main():
    spec, cli, package = sys.argv[1], sys.argv[2], sys.argv[3]
    modes = {"adapter": adapter, "reconnect": reconnect, "session": session,
             "modules": modules, "gateway": gateway, "journal-note": journal_note,
             "codes-silent": codes_silent, "codes-many": codes_many, "slow-adapter": slow_adapter,
             "interrupt": interrupt,
             "clear-keeps": clear_keeps, "python-obd": python_obd, "log": log,
             "pty": pty_port}
    modes = {k: (lambda f=f: f(cli)) for k, f in modes.items()}
    modes["aimed"] = lambda: aimed(cli, package)
    modes["car"] = lambda: car(cli, package)
    return run_modes(modes, spec, 4)


if __name__ == "__main__":
    sys.exit(main())
