
import signal
import subprocess
import sys
import threading
from cli_kit import gave_up

SKIP = 77
FRAMES_BEFORE_BREAK = 5
START_BOUND_S = 30

class Pipe:

    def __init__(self, stream):
        self.lines = []
        self.frames = 0
        self.ended = threading.Event()
        self.enough = threading.Event()
        self._thread = threading.Thread(target=self._read, args=(stream,),
                                        daemon=True)
        self._thread.start()

    def _read(self, stream):
        for raw in stream:
            line = raw.decode("utf-8").rstrip()
            self.lines.append(line)
            if '"type":"frame"' in line:
                self.frames += 1
                if self.frames >= FRAMES_BEFORE_BREAK:
                    self.enough.set()
        self.ended.set()
        self.enough.set()

    def join(self):
        self._thread.join(10)

def main():
    cli, replay = sys.argv[1], sys.argv[2]
    for uri in ("mock://ctrlbreak", replay):
        p = subprocess.Popen([cli, "stream", uri], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE,
                             creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)
        out_pipe, err_pipe = Pipe(p.stdout), Pipe(p.stderr)
        name = uri.split(":")[0]
        out_pipe.enough.wait(START_BOUND_S)
        if out_pipe.frames < FRAMES_BEFORE_BREAK:
            p.kill()
            p.wait()
            return gave_up(f"{name}: no frames before the break "
                  f"({out_pipe.frames} in {START_BOUND_S} s)")
        try:
            p.send_signal(signal.CTRL_BREAK_EVENT)
        except OSError as e:
            p.kill()
            p.wait()
            print(f"skip  no console to send Ctrl+Break through: {e}")
            return SKIP
        try:
            p.wait(timeout=10)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            return gave_up(f"{uri}: still running 10 s after Ctrl+Break")
        out_pipe.join()
        err_pipe.join()
        lines = out_pipe.lines
        last = lines[-1] if lines else ""
        frames = out_pipe.frames
        if p.returncode != 0:
            return gave_up(f"{name}: exit {p.returncode}, not 0")
        if not last.startswith('{"type":"end","reason":"interrupted"'):
            return gave_up(f"{name}: the last line isn't an interrupted end: {last}")
        if frames < 5:
            return gave_up(f"{name}: only {frames} frames")
        print(f"ok    {name}: exit 0 after {frames} frames, {last}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
