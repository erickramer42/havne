import json
import os
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import Emulator, of_type, rows_of, run_modes, run_text  # noqa: E402

PROFILE = "?profile=plugin.gaps.base"
SILENT = "expected at 0x7EA, silent"
NO_JOURNAL = "havne-cli: no flash journal was checked: the settings folder has no backups folder"


def package(cli, folder, **more):
    core = run_text(cli, ["--version"])[1].split()[1].split("-")[0]
    signal = {"key": "ghost_did", "name": "Ghost", "ecu": "ghost", "read": {"service": "22", "number": "F40D"},
              "field": {"byte": 0}}
    plugin = {"havne_plugin": 1, "id": "gaps", "name": "Gaps", "version": "1.0.0", "requires": {"core": core},
              "source": {"name": "t"}, "tiers": ["data"], "expected": ["pcm", "ghost"],
              "ecus": [{"id": "pcm", "rx": "7E8"}, {"id": "ghost", "rx": "7EA"}],
              "variants": [{"id": "base", "files": ["a.json"]}],
              "files": {"a.json": {"havne_signals": 1, "extends": "obd2", "signals": [signal]}}}
    path = Path(folder, "gaps.havne-plugin.json")
    path.write_text(json.dumps(dict(plugin, **more)), "utf-8")
    return str(path)


def triage(cli, *args, sim="mock://sim", query="", env=None):
    emulator = Emulator(cli, sim, 180)
    try:
        return run_text(cli, ["triage", f"elm327://127.0.0.1:{emulator.port}{query}", "--timeout", "5", *args],
                        env=env)
    finally:
        emulator.end()


def engine_of(out):
    return {r["rx"]: r for r in of_type(rows_of(out), "triage")}.get("0x7E8", {})


def boot(cli):
    code, out, err = triage(cli, sim="mock://sim?flash=boot")
    engine = engine_of(out)
    if code != 0 or engine.get("state") != "bootloader" or \
            "answers tester present (7E 00)" not in engine.get("reasons", []):
        return f"exit {code}, {out}, {err}"


def whole(cli):
    code, out, err = triage(cli)
    return 0 if code == 0 and engine_of(out).get("state") == "answering" else f"exit {code}, {out}, {err}"


def text(cli):
    code, out, err = triage(cli, "--text")
    if code != 0 or "Module 0x7E8: answers its reads" not in out or "VIN" in out or '{"type"' in out:
        return f"exit {code}, {out!r}, {err}"


def gap(cli):
    with tempfile.TemporaryDirectory() as tmp:
        code, out, err = triage(cli, "--plugin", package(cli, tmp))
    rows = rows_of(out)
    if code != 0 or [g["words"] for g in of_type(rows, "triage_gap")] != [SILENT] or \
            [s["profile"] for s in of_type(rows, "session")] != ["plugin.gaps.base"]:
        return f"one variant, no profile=: exit {code}, {out}, {err}"


def gap_text(cli):
    with tempfile.TemporaryDirectory() as tmp:
        code, out, err = triage(cli, "--plugin", package(cli, tmp), "--text", query=PROFILE)
    return 0 if code == 0 and f"Module ghost: {SILENT}" in out else f"exit {code}, {out!r}, {err}"


def declared(cli):
    with tempfile.TemporaryDirectory() as tmp:
        made = package(cli, tmp, havne_plugin=3,
                       ecus=[{"id": "pcm", "rx": "7E8", "session": "extended"}, {"id": "ghost", "rx": "7EA"}],
                       publisher={"name": "n", "contact": "c", "license": "MIT", "terms": "t"})
        settings = Path(tmp, "settings")
        settings.mkdir()
        code, out, err = triage(cli, "--plugin", made, query=PROFILE,
                                env=dict(os.environ, HAVNE_SETTINGS_DIR=str(settings)))
        format4 = json.loads(Path(made).read_text("utf-8"))
        format4["havne_plugin"] = 4
        del format4["tiers"]
        format4["protocol"] = "uds"
        format4["target"] = "pcm"
        Path(made).write_text(json.dumps(format4), "utf-8")
        code4, out4, err4 = triage(cli, "--plugin", made, "--text", query=PROFILE)
    engine = engine_of(out)
    if code != 0 or err.splitlines() != [NO_JOURNAL, f"havne-cli: module ghost: {SILENT}"] or \
            engine.get("state") != "answering" or engine.get("reasons"):
        return f"a consent applied or a session asked: exit {code}, {out}, {err}"
    if code4 != 0 or f"Module ghost: {SILENT}" not in out4:
        return f"format 4 gap: exit {code4}, {out4!r}, {err4}"


def mock(cli):
    with tempfile.TemporaryDirectory() as tmp:
        began = time.monotonic()
        made = package(cli, tmp)
        # trap: a process start costs seconds under the coverage tool, so one (package's --version) comes off the time
        a_start = time.monotonic() - began
        code, _, err = run_text(cli, ["triage", "mock://x" + PROFILE, "--plugin", made, "--timeout", "5"])
        took = time.monotonic() - began - 2 * a_start
    if code != 0 or took >= 10 or "module ghost: expected at 0x7EA, not asked" not in err:
        return f"exit {code}, {took:.1f} s, {err!r}"


def no_adapter(cli):
    code, _, err = run_text(cli, ["triage", "elm327://127.0.0.1:1", "--timeout", "2"])
    return 0 if code == 3 else f"exit {code}, {err!r}"


if __name__ == "__main__":
    modes = {f.__name__: (lambda f=f: f(sys.argv[1]))
             for f in (boot, whole, text, gap, gap_text, declared, mock, no_adapter)}
    sys.exit(run_modes(modes, ",".join(modes), len(modes)))
