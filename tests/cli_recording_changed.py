
import os
import subprocess
import sys
import tempfile
import threading
from cli_kit import gave_up

ROWS = 30000
KEPT = 100
HEADER = "host_us,timestamp_us,id,flags,data\n"

def row(i):
    t = 5000000 + 1000 * i
    return f"{t},{t},0x7E8,0x0,41 0C 1F 40\n"

def main():
    cli = sys.argv[1]
    command = sys.argv[2] if len(sys.argv) > 2 else "stream"
    folder = tempfile.mkdtemp(prefix="havne-cli-cut-")
    root = tempfile.TemporaryDirectory(prefix="havne-cli-cut-log-")
    csv = os.path.join(folder, "frames.csv")
    try:
        with open(csv, "w", newline="\n") as f:
            f.write(HEADER + "".join(row(i) for i in range(ROWS)))
        kept = len(HEADER) + sum(len(row(i)) for i in range(KEPT))
        uri = "replay://" + folder.replace("\\", "/")
        args = [cli, "stream", uri] if command == "stream" else \
            [cli, "log", uri + "?profile=obd2", root.name, "--signal", "RPM"]
        started = b'{"type":"frame"' if command == "stream" else \
            b'{"type":"focus"'
        p = subprocess.Popen(args, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE)
        out_lines, err_chunks = [], []
        first_frame = threading.Event()

        def read_out():
            for line in p.stdout:
                out_lines.append(line)
                if line.startswith(started):
                    first_frame.set()
            first_frame.set()

        readers = [threading.Thread(target=read_out),
                   threading.Thread(target=lambda: err_chunks.extend(p.stderr))]
        for r in readers:
            r.start()

        def ended():
            for r in readers:
                r.join()
            return b"".join(out_lines), b"".join(err_chunks)

        if not first_frame.wait(15):
            p.kill()
            p.wait()
            ended()
            return gave_up("no frame in 15 s")
        with open(csv, "r+b") as f:
            f.truncate(kept)
        try:
            p.wait(timeout=10)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            ended()
            return gave_up("still running 10 s after the recording was cut")
        out, err = ended()
    finally:
        try:
            os.remove(csv)
            os.rmdir(folder)
        except OSError:
            pass
        root.cleanup()

    lines = out.decode("utf-8").splitlines()
    last = lines[-1] if lines else ""
    frames = sum('"type":"frame"' in line for line in lines)
    health = [i for i, line in enumerate(lines)
              if line.startswith('{"type":"health","code":16,')]
    if p.returncode != 0:
        return gave_up(f"exit {p.returncode}, not 0: {err.decode('utf-8')}")
    if not last.startswith('{"type":"end","reason":"recording-changed"'):
        return gave_up(f"the last line isn't a recording-changed end: {last}")
    if not health:
        return gave_up("no health line of code 16 before the end line")
    if command == "stream" and frames >= ROWS:
        return gave_up(f"all {frames} frames played: the cut came too late")
    print(f"ok    exit 0 after {frames} of {ROWS} frames, {last}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
