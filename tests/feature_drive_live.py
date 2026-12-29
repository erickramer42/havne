"""Drives the real app, built with the grab hook on, through
scripts/feature_drive.py (ADR-0079).

usage: feature_drive_live.py <havne executable> [<fake_j2534 library>]
"""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DRIVE = ROOT / "scripts" / "feature_drive.py"


class Run:
    def __init__(self, exe, run):
        self.exe = exe
        self.run = run

    def __call__(self, *args, ok=True):
        proc = subprocess.run([sys.executable, "-I", str(DRIVE), "--run", str(self.run), *args],
                              capture_output=True, text=True, encoding="utf-8", timeout=180)
        lines = proc.stdout.strip().splitlines()
        assert len(lines) == 1, (args, proc.stdout, proc.stderr)
        out = json.loads(lines[0])
        assert out.get("ok") is ok and proc.returncode == (0 if ok else 1), (args, out)
        return out

    def start(self, *args, ok=True):
        return self("start", "--exe", str(self.exe), *args, ok=ok)


def load_drive():
    import importlib.util
    spec = importlib.util.spec_from_file_location("feature_drive", DRIVE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def refusals(d, fd):
    out = d.start("--uri", "elm327://COM5", ok=False)
    assert "only mock://" in out["error"], out
    assert not (d.run / "state.json").exists()
    started = d.start()
    d("go", "Connection settings: Address")
    d("type", "Connection settings: Address", "elm327://COM5", "--enter")
    log = Path(d("log")["file"]).read_text(encoding="utf-8").splitlines()
    assert any(line.startswith("Connect failed: elm327://COM5") and "(refused: only mock://" in line
               for line in log), log[-5:]
    assert not any(line.startswith("Connecting: elm327://") for line in log), log[-5:]
    state = fd.read_state(d.run)
    assert fd.talk(state, {"cmd": "connect", "uri": "mock://demo"}, 30)["ok"] is True
    out = fd.talk(state, {"cmd": "connect", "uri": "elm327://COM5"}, 10)
    assert out["ok"] is False and out["error"].startswith("refused: only mock://"), out
    out = fd.talk(dict(state, token="x" * 32), {"cmd": "ping"}, 10)
    assert out == {"ok": False, "error": "refused: wrong token"}, out
    return started["pid"]


def questions(d):
    out = d("go", "Clear codes question: Clear codes")
    assert "clearCodes" in out["way"], out
    out = d("press", "Clear codes question: Clear codes", ok=False)
    assert "--allow writes-module" in out["error"], out
    assert d("read", "Clear codes question: Clear codes", "visible")["visible"] is True
    out = d("press", "Diagnostics: Read", ok=False)
    assert out["error"].startswith("disabled"), out
    d("press", "Clear codes question: Cancel")
    d("wait", "Clear codes question: Clear codes", "!visible", "--timeout", "5")
    out = d("wait", "Diagnostics: Read", "text=never this", "--timeout", "0.5", ok=False)
    assert out["error"].startswith("gave up after 0.5 s"), out


def fields(d):
    out = d("type", "Diagnostics: Code lookup", "P0301", "--enter")
    assert out["text"] == "P0301", out
    assert d("read", "dtcLookupField", "text")["text"] == "P0301"
    assert d("type", "Diagnostics: Code lookup", "")["text"] == ""
    assert d("read", "dtcLookupField", "text")["text"] == ""
    out = d("go", "Display settings: Larger")
    assert "settingsRow_display" in out["way"], out
    shot = d("shot", "Display settings: Larger")
    assert Path(shot["file"]).stat().st_size > 0 and shot["size"] != "1280x800", shot
    window = d("shot")
    assert window["size"] == "1280x800", window
    d("go", "Advanced settings: Minimum sweep time")
    before = d("read", "minSweepChoice", "text")["text"]
    options = d("pick", "minSweepChoice", "no such option", ok=False)["error"]
    other = next(o for o in options.split("(has: ")[1].rstrip(")").split(" | ") if o != before)
    assert d("pick", "Advanced settings: Minimum sweep time", other)["text"] == other
    assert d("read", "minSweepChoice", "text")["text"] == other


def covered(d):
    d.start("--uri", "mock://demo", "--size", "900x420")
    out = d("go", "Display settings: Larger")
    assert "drawer_settings" in out["way"], out
    d("press", "Header: Open the menu")
    d("wait", "Menu drawer: A page", "visible", "--timeout", "5")
    out = d("press", "Display settings: Larger", ok=False)
    assert out["error"].startswith("covered: the press went to") and "navDrawer" in out["error"], out
    d("wait", "Menu drawer: A page", "!visible", "--timeout", "5")
    assert d("read", "Display settings: Larger", "enabled")["enabled"] is True


def main(argv):
    exe = Path(argv[1])
    fd = load_drive()
    with tempfile.TemporaryDirectory() as tmp:
        d = Run(exe, Path(tmp) / "run")
        try:
            pid = refusals(d, fd)
            questions(d)
            fields(d)
            log = d("log")
            assert log["activity"] >= 1 and Path(log["file"]).is_file(), log
            assert d("stop")["pid"] == pid and not fd.alive(pid)
            d("read", "dtcLookupField", ok=False)
            covered(d)
            d("stop")
            if len(argv) > 2:
                fake = Path(argv[2]).absolute().as_posix()
                d.start("--uri", f"j2534://{fake}?profile=raw&filter=0x7E8")
                d("stop")
        finally:
            subprocess.run([sys.executable, "-I", str(DRIVE), "--run", str(d.run), "stop"],
                           capture_output=True, timeout=60)
    print("feature drive live ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
