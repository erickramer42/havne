import json
import os
import subprocess
import sys

sys.dont_write_bytecode = True
from cli_kit import Emulator, run_text  # noqa: E402

SKIP = 77
QUIET = "identify=0&diagnose=0"
DIDS = ["F187", "F188", "F189", "F18A", "F18C", "F190"]


def rows(text):
    return [json.loads(l) for l in text.splitlines() if l.strip()]


def fail(what):
    print("FAIL  " + what)
    return 1


def many(cli, dll):
    for n in range(2, 7):
        uri = "j2534://%s?%s&hold=0&packframes=2&gap=0" % (dll, QUIET)
        code, out, err = run_text(cli, ["dids", uri] + DIDS[:n])
        line = [r for r in rows(out) if r.get("type") == "dids"]
        if code != 0 or len(line) != 1:
            return fail("%d DIDs: exit %d %r" % (n, code, err))
        l = line[0]
        echoed = [r["did"] for r in l.get("records", [])]
        want = ["0x" + d for d in DIDS[:n]]
        if l["outcome"] != "answered" or echoed != want or l["not_echoed"]:
            return fail("%d DIDs: %r" % (n, l))
    print("ok    dids reads 2 to 6 DIDs in one request, hold=0 packframes=2 gap=0")
    return 0


def interval_p50(cli, dll, gap, seconds):
    uri = ("j2534://%s?profile=uds-generic&did=7E8:F190&%s&gap=%d"
           % (dll, QUIET, gap))
    env = dict(os.environ, ECUIO_FAKE_VX="1")
    p = subprocess.run([cli, "stream", uri, "--seconds", str(seconds)],
                       capture_output=True, text=True, timeout=60, env=env)
    t = [r for r in rows(p.stdout) if r.get("type") == "timing"]
    if p.returncode != 0 or len(t) != 1 or t[0]["intervals"] < 2:
        raise AssertionError("gap=%d: exit %d, timing %r" % (gap, p.returncode, t))
    return t[0]["interval_p50_us"]


def slow(cli, dll):
    try:
        paced = interval_p50(cli, dll, 1500, 7)
        free = interval_p50(cli, dll, 0, 2)
    except AssertionError as e:
        return fail(str(e))
    if not 1400000 <= paced <= 6000000 or free >= 375000:
        return fail("a read every 1.5 s has a median interval of %d us, "
                    "gap=0 %d us" % (paced, free))
    print("ok    a read period over 1 s paces a 22 F190 read; gap=0 does not")
    return 0


def elm(cli):
    emu = Emulator(cli, "mock://sim?values=canned", seconds=20)
    try:
        uri = "elm327://127.0.0.1:%d?%s&gap=0&packframes=2" % (emu.port, QUIET)
        code, out, err = run_text(cli, ["dids", uri, "F195", "F186"])
        line = [r for r in rows(out) if r.get("type") == "dids"]
        hold = run_text(cli, ["dids", uri + "&hold=0", "F195"])
    finally:
        emu.end()
    if code != 0 or len(line) != 1 or line[0]["outcome"] != "refused":
        return fail("the ELM327 sim: exit %d %r %r" % (code, out, err))
    if hold[0] == 0 or "no query key 'hold'" not in hold[2]:
        return fail("elm327:// took hold=: exit %d %r" % (hold[0], hold[2]))
    print("ok    elm327:// takes gap=0 and packframes=2 and refuses hold=")
    return 0


def named(cli, dll):
    plain = "j2534://%s?%s&hold=0" % (dll, QUIET)
    profiled = plain + "&profile=uds-generic&did=7E8:F190"
    env = dict(os.environ, ECUIO_FAKE_SINGLE_OPEN="1",
               ECUIO_FAKE_SINGLE_OPEN_TAIL="pace%d" % os.getpid())
    for uri in (plain, profiled):
        for args in (["dids", uri, "F190", "--ecu", "78C"],
                     ["enhanced-codes", uri, "--ecu", "78C"]):
            code, out, err = run_text(cli, args, env=env)
            session = [r for r in rows(out) if r.get("type") == "session"]
            rx = [c["rx"] for r in session for c in r["channels"]]
            if "no module answers" in err or "0x78C" not in rx:
                return fail("%s --ecu 78C on %s: exit %d %r %r"
                            % (args[0], uri, code, rx, err))
    code, out, err = run_text(cli, ["dids", plain, "F190", "--ecu", "5"],
                              env=env)
    if code != 2 or "--ecu 0x5 can't be addressed on this URI: " not in err or \
            "no module answers" in err:
        return fail("an unaddressable --ecu: exit %d %r" % (code, err))
    print("ok    --ecu names a module the URI does not, one open at a time")
    return 0


def fifth(cli):
    ids = ["7E8", "7E9", "7EA", "7EB", "7EC", "7ED"]
    uri = "mock://x?profile=uds-generic&" + "&".join(
        "did=%s:F190" % i for i in ids)
    for args in (["dids", uri, "F190", "--ecu", "7ED", "--timeout", "1"],
                 ["monitors", uri, "--ecu", "7ED", "--timeout", "1"]):
        code, out, err = run_text(cli, args)
        got = rows(out)
        session = [r for r in got if r.get("type") == "session"]
        rx = [c["rx"] for r in session for c in r["channels"]]
        said = [r.get("rx") for r in got if r.get("type") in ("dids", "monitors")]
        if len(rx) < 6 or "no module answers" in err or not said or \
                any(s != "0x7ED" for s in said):
            return fail("%s --ecu 7ED of six modules: exit %d %r %r %r"
                        % (args[0], code, rx, said, err))
    print("ok    --ecu finds and labels a module past the info's first four")
    return 0


def main():
    case, cli = sys.argv[1], sys.argv[2]
    if case == "elm":
        return elm(cli)
    if case == "fifth":
        return fifth(cli)
    return {"many": many, "slow": slow, "named": named}[case](cli, sys.argv[3])


if __name__ == "__main__":
    sys.exit(main())
