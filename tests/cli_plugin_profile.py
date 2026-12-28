"""havne-cli --plugin with one variant and a URI with no profile=: the
session reads the plugin's set, not the backend's own (usage: a plugin
with one variant needs none), in stream and log."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import Fails, of_type, run  # noqa: E402

PLUGIN = {
    "havne_plugin": 1, "id": "one", "name": "One", "version": "1.0.0",
    "requires": {"core": "0.10.0"}, "source": {"name": "t"},
    "tiers": ["data"],
    "ecus": [{"id": "pcm", "rx": "7E8"}],
    "variants": [{"id": "base", "files": ["a.json"]}],
    "files": {"a.json": {
        "havne_signals": 1, "extends": "obd2",
        "signals": [{"key": "pcm_did", "name": "PCM DID", "ecu": "pcm",
                     "read": {"service": "22", "number": "F40D"},
                     "field": {"byte": 0}}]}}}
PROFILE = "plugin.one.base"


def this_core(cli):
    p = subprocess.run([cli, "--version"], capture_output=True, timeout=60)
    return p.stdout.decode("utf-8").split()[1].split("-")[0]


def main():
    cli = sys.argv[1]
    fail = Fails()
    core = this_core(cli)
    if tuple(map(int, core.split("."))) < (0, 10, 0):
        PLUGIN["requires"]["core"] = core
    with tempfile.TemporaryDirectory(prefix="havne-cli-plugin-") as tmp:
        pkg = Path(tmp) / "one.havne-plugin.json"
        pkg.write_text(json.dumps(PLUGIN), "utf-8")
        root = Path(tmp) / "logs"
        root.mkdir()
        runs = {
            "stream": ["stream", "mock://demo", "--plugin", pkg,
                       "--seconds", "1"],
            "log": ["log", "mock://demo", root, "--plugin", pkg,
                    "--seconds", "1", "--signal", "RPM"],
        }
        for name, args in runs.items():
            code, rows, err = run(cli, args, timeout=60)
            profiles = [s.get("profile") for s in of_type(rows, "session")]
            if code != 0 or profiles != [PROFILE]:
                fail(f"{name}: exit {code}, profiles {profiles}, {err!r}")
            else:
                print(f"ok    {name}: the one variant's set opens")
    return 1 if fail.bad else 0


if __name__ == "__main__":
    sys.exit(main())
