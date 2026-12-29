import os
import subprocess
import sys
import tempfile

USAGE = 2

def cases(replay):
    ecu = ["--ecu", "7FF"]
    absent = ("havne-cli: --ecu 0x7FF can't be addressed on this URI: "
              "?did= belongs to the uds-generic profile")
    play = ("unexpected 'extra'" if sys.platform.startswith("linux")
            else "play needs Linux")
    return [
        (["dids"], "dids needs a URI"),
        (["dids", "mock://"], "dids reads 1 to 6 DIDs in one request, not 0"),
        (["dids", "mock://", "ZZZZ"], "a DID is two bytes in hex, not 'ZZZZ'"),
        (["dids", "mock://", "--bogus"], "unexpected '--bogus'"),
        (["dids", "mock://", "--ecu", "zz", "F190"], "--ecu takes a CAN ID in hex, not 'zz'"),
        (["dids", "mock://", "--timeout", "0", "F190"],
         "--timeout takes seconds (1 to 3600), not '0'"),
        (["dids", replay, "F190"] + ecu, absent),
        (["monitors", replay] + ecu, absent),
        (["enhanced-codes", replay] + ecu, absent),
        (["play", "vcan0", "extra"], play),
        (["dump", "mock://", "--bogus"], "unexpected '--bogus'"),
        (["dump", "mock://", "extra"], "unexpected 'extra'"),
        (["dumps", "x", "--bogus"], "unexpected '--bogus'"),
    ]

def main():
    cli = sys.argv[1]
    why = []
    with tempfile.TemporaryDirectory(prefix="havne-cli-args-") as folder:
        with open(os.path.join(folder, "frames.csv"), "w", newline="\n") as f:
            f.write("host_us,timestamp_us,id,flags,data\n0,0,0x7E8,0x0,41 55 80\n")
        replay = "replay://" + folder.replace("\\", "/") + "?profile=obd2&speed=max"
        for args, words in cases(replay):
            r = subprocess.run([cli] + args, capture_output=True, text=True, timeout=30)
            if r.returncode != USAGE:
                why.append("%s: exit %d, not %d" % (args[:2], r.returncode, USAGE))
            if words not in r.stderr:
                why.append("%s: no %r in %r" % (args[:2], words, r.stderr[:200]))
    print("\n".join(why))
    return 1 if why else 0

if __name__ == "__main__":
    sys.exit(main())
