import os
import signal
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FUZZ = os.path.join(ROOT, "python", "examples", "isotp_fuzz.py")
IFACE = os.environ.get("ECUIO_VCAN_IF", "vcan0")
WAIT_S = 240


def vcan_why():
    if not sys.platform.startswith("linux"):
        return "SocketCAN needs Linux"
    try:
        with open(f"/sys/class/net/{IFACE}/operstate", encoding="ascii") as f:
            state = f.read().strip()
    except OSError:
        return f"no {IFACE}"
    return None if state in ("up", "unknown") else f"{IFACE} is {state}"


def main(argv):
    if len(argv) != 2:
        print("usage: example_isotp_fuzz.py <havne-cli>", file=sys.stderr)
        return 2
    why = vcan_why()
    if why:
        if os.environ.get("ECUIO_VCAN_REQUIRED") == "1":
            print(f"FAIL: {why}, and ECUIO_VCAN_REQUIRED=1")
            return 1
        print(f"skipped: {why}")
        return 77
    p = subprocess.Popen([sys.executable, "-B", "-X", "faulthandler", FUZZ,
                          "--interface", IFACE, "--ecu-cli", argv[1]])
    try:
        return p.wait(timeout=WAIT_S)
    except subprocess.TimeoutExpired:
        p.send_signal(signal.SIGABRT)
        try:
            p.wait(timeout=5)
        except subprocess.TimeoutExpired:
            p.kill()
        print(f"FAIL: the fuzzer ran past {WAIT_S} s")
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
