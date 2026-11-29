import json
import subprocess
import threading


def run(cli, args, env=None, timeout=None):
    done = subprocess.run([cli] + [str(a) for a in args], capture_output=True,
                          env=env, timeout=timeout)
    rows = [json.loads(l) for l in done.stdout.decode("utf-8").splitlines()
            if l.strip()]
    return done.returncode, rows, done.stderr.decode("utf-8", "replace")


def of_type(rows, kind):
    return [r for r in rows if r.get("type") == kind]


class Emulator:
    # Lines are read on a thread: a full pipe (4 KiB on Windows) holds the sim up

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
