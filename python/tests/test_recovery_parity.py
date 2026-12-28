import hashlib
import inspect
import json
import os
import subprocess
import time
from pathlib import Path

import pytest

import havne

from conftest import havne_cli, skip_or_fail, until

FLASH = "flash-code"
WORDS = {"parked": True, "battery_support": True, "may_unlock": True}
FAKE = os.environ.get("HAVNE_FAKE_J2534_DLL", "")
WRITER = os.environ.get("HAVNE_WRITE_FIXTURE", "")
TABLE = json.loads((Path(__file__).resolve().parents[2] / "tests" / "fixtures" /
                    "recovery-parity.json").read_text("utf-8"))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.exists() else ""


def journal_name(folder):
    names = [p.name for p in folder.iterdir() if p.name.endswith(".havnejournal")]
    assert len(names) == 1, names
    return names[0]


class Cli:
    def __init__(self, kit):
        self.k, self.exe = kit, havne_cli()

    @staticmethod
    def lacks(confirm):
        return None

    def run(self, command, vin, flash, confirm):
        k = self.k
        extra = ["--own-restore"] if command == "flash" else []
        if "same_car" in confirm:
            extra.append("--same-car")
        if "candidate" in confirm:
            extra += ["--journal", journal_name(k["folder"])]
        uri = f"j2534://{FAKE}?profile=plugin.talker.base&identify=1&diagnose=0"
        env = {n: v for n, v in os.environ.items() if not n.startswith("ECUIO_FAKE_")}
        env.update(k["knobs"](vin, flash))
        done = subprocess.run(
            [self.exe, command, uri, "--plugin", k["plugin"], "--consent-store", k["store"],
             "--security-store", k["security"], "--vehicle", "bench", "--parked",
             "--battery-support", "--yes", "--folder", k["folder"], *extra],
            capture_output=True, text=True, encoding="utf-8", errors="replace", env=env,
            stdin=subprocess.DEVNULL, timeout=120)
        rows = [json.loads(l) for l in done.stdout.splitlines() if l.strip()]
        writes = [r for r in rows if r.get("type") == "write"]
        if not writes:
            assert done.returncode != 0, (rows, done.stderr)
            return "refused", done.stderr
        return writes[-1].get("end"), done.stderr


class Python:
    def __init__(self, kit):
        self.k = kit

    @staticmethod
    def lacks(confirm):
        if "candidate" in confirm and "journal" not in inspect.signature(
                havne.Session.recover).parameters:
            return "Python: recover() can't pick a candidate journal"
        return None

    def run(self, command, vin, flash, confirm):
        k = self.k
        for name, value in k["knobs"](vin, flash).items():
            k["env"].setenv(name, value)
        if vin:
            k["env"].delenv("ECUIO_FAKE_NO_VIN", raising=False)
        uri = f"j2534://{FAKE.replace(os.sep, '/')}?identify=1&diagnose=0"
        with havne.Session(uri, plugin=havne.Plugin(str(k["plugin"]))) as s:
            with havne.ConsentStore(k["store"]) as store:
                s.apply_consent(store)
            s.journal_folder(k["folder"])
            s.start()
            until("the module's conversation talks",
                  lambda: s.conversation("pcm").state == "talking")
            words = dict(WORDS)
            if "same_car" in confirm:
                words["same_car"] = True
            if "candidate" in confirm:
                words["journal"] = journal_name(k["folder"])
            again = time.time() + 10
            while True:
                try:
                    if command == "flash":
                        op = s.flash(FLASH, k["folder"], own_restore=True, **words)
                    else:
                        op = s.recover(FLASH, k["folder"], **words)
                    break
                except havne.Error as e:
                    if e.name != "TOO_SOON" or time.time() > again:
                        return "refused", e.detail
                    time.sleep(0.05)
            run = op.wait(60)
            return run.end, run.words


FRONTS = {"cli": Cli, "python": Python}


def cases():
    for front in FRONTS:
        for sc in TABLE["scenarios"]:
            gap = sc.get("gaps", {}).get(front)
            marks = [pytest.mark.xfail(strict=True, reason=gap)] if gap else []
            yield pytest.param(front, sc, marks=marks, id=f"{front}-{sc['name']}")


@pytest.mark.parametrize("front, scenario", list(cases()))
def test_each_front_end_reaches_every_recovery_case(tmp_path, monkeypatch, front, scenario):
    if not FAKE:
        pytest.skip("no fake J2534 DLL: Windows' alone")
    if not WRITER:
        skip_or_fail("no cli_write_fixture (HAVNE_WRITE_FIXTURE)")
    for step in scenario["steps"]:
        why = FRONTS[front].lacks(step["confirm"])
        if why:
            pytest.fail(f"{step['row']}: {why}")
    folder = tmp_path / "backups"
    folder.mkdir()
    files = {n: tmp_path / f"{n}.json" for n in
             ("flash", "plans", "chain", "kernel", "close", "pinned")}
    done = subprocess.run([WRITER, files["flash"], folder, tmp_path / "image.bin",
                           files["plans"], files["chain"], files["kernel"], files["close"],
                           files["pinned"]], capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    plugin = files[scenario["plugin"]]
    p = havne.Plugin(str(plugin))
    with havne.ConsentStore(tmp_path / "consent.json") as store:
        store.give(p, p.terms)
    memory = tmp_path / "module.bin"

    def knobs(vin, flash):
        out = {"ECUIO_FAKE_ENGINE_OFF": "1", "ECUIO_FAKE_FLASH": flash,
               "ECUIO_FAKE_FLASH_MEMORY": str(memory)}
        if not vin:
            out["ECUIO_FAKE_NO_VIN"] = "1"
        return out

    kit = {"plugin": plugin, "folder": folder, "store": tmp_path / "consent.json",
           "security": tmp_path / "security.json", "knobs": knobs,
           "env": monkeypatch}
    fe = FRONTS[front](kit)
    end, words = fe.run("flash", scenario["held_vin"], TABLE["held_flash"], [])
    assert end == "recovery_needed", words
    held = digest(memory)
    assert held == TABLE["held_sha256"], ("the held flash's bytes", held)
    for step in scenario["steps"]:
        before = digest(memory)
        end, words = fe.run(step["action"], step["vin"], step["flash"], step["confirm"])
        if end != step["end"]:
            pytest.fail(f"{step['row']}: {end}, not {step['end']}\n{words}")
        want = before if step["bytes"] == "held" else TABLE["image_sha256"]
        assert digest(memory) == want, (step["row"], "bytes", digest(memory))
