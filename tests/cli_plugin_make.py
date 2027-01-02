import contextlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True
import golden  # noqa: E402
from cli_kit import gave_up, run  # noqa: E402

IGNORED = {"core"}
IFACE = os.environ.get("ECUIO_VCAN_IF", "vcan0")
OBDB = ["--name", "Example car", "--url", "https://example.org/obdb/Example-Car",
        "--commit", "0000000"]

@contextlib.contextmanager
def staged(signals, names):
    with tempfile.TemporaryDirectory(prefix="havne-cli-plugins-") as root:
        for name in names:
            data = (Path(signals) / name).read_bytes().replace(b"\r\n", b"\n")
            (Path(root) / name).write_bytes(data)
        yield Path(root)

def listing(r):
    return sorted(p.name for p in r.rglob("*"))

def check_step(name, rows, written, gold, rewrite):
    lines = Path(gold) / "cli" / (name + ".jsonl")
    package = Path(gold) / "plugins" / (name + ".json")
    if rewrite:
        lines.write_text(golden.golden_text(rows, IGNORED), encoding="utf-8",
                         newline="\n")
        if written is not None:
            package.parent.mkdir(exist_ok=True)
            package.write_bytes(written)
        return True
    expected = golden.parse(lines.read_text(encoding="utf-8"), str(lines))
    if golden.report(golden.compare(rows, expected, IGNORED), str(lines)):
        return False
    if written is not None:
        if b"\r" in written:
            print(f"FAIL  {name}: the package holds a CR")
            return False
        if written != package.read_bytes().replace(b"\r\n", b"\n"):
            print(f"FAIL  {name}: the package differs from {package} "
                  "(rewrite it from this run with --update)")
            return False
    return True

def golden_run(cli, signals, obdb, gold, rewrite):
    with staged(signals, ["extras.json", "gauges.json", "modules.json"]) as r:
        shutil.copyfile(obdb, r / "set.json")
        steps = [
            ("plugins-wrap", ["plugins", "wrap", r / "extras.json",
                              "--out", r / "a.json"], "a.json", True),
            ("plugins-wrap-named", ["plugins", "wrap", r / "extras.json",
                                    "--id", "my-desk", "--variant", "desk",
                                    "--out", r / "n.json"], "n.json", False),
            ("plugins-put", ["plugins", "put", r / "a.json", r / "gauges.json",
                             "--out", r / "b.json"], "b.json", False),
            ("plugins-put-renamed", ["plugins", "put", r / "b.json",
                                     r / "modules.json", "--variant",
                                     "modules", "--out", r / "c.json"],
             "c.json", True),
            ("plugins-put-replaced", ["plugins", "put", r / "c.json",
                                      r / "gauges.json", "--variant", "base",
                                      "--out", r / "e.json"], "e.json", False),
            ("plugins-drop", ["plugins", "drop", r / "c.json", "--variant",
                              "gauged-extras", "--out", r / "d.json"],
             "d.json", False),
            ("obdb-import-plugin", ["signals", "import", "obdb", r / "set.json",
                                    "--plugin", "--year", "2019", "--wmi",
                                    "zzz,ZZ9abc", "--years", "2015-2020",
                                    "--out", r / "o.json"] + OBDB,
             "o.json", True),
            ("obdb-import-plugin-years", ["signals", "import", "obdb",
                                          r / "set.json", "--plugin", "--wmi",
                                          "ZZZ", "--out", r / "p.json"] + OBDB,
             "p.json", True),
        ]
        failed = False
        for name, args, out, kept in steps:
            code, rows, err = run(cli, args)
            if code != 0:
                return gave_up(f"{name}: exit {code}\n{err}")
            written = (r / out).read_bytes()
            if not check_step(name, rows, written if kept else None, gold,
                              rewrite):
                failed = True
            said = [row["bytes"] for row in rows if row.get("type") == "written"]
            if said != [len(written)]:
                print(f"FAIL  {name}: the written line says {said} bytes, "
                      f"the file holds {len(written)}")
                failed = True
        if rewrite:
            print(f"ok    rewrote the goldens in {gold}")
            return 0

        code, rows, err = run(cli, ["signals", "import", "obdb", r / "set.json",
                                    "--plugin", "--out", r / "y.json"] + OBDB)
        written = [row for row in rows if row.get("type") == "written"]
        doc = json.loads((r / "y.json").read_text(encoding="utf-8"))
        runs = [(v["id"], v.get("years")) for v in doc["variants"]]
        imported = [row.get("variant") for row in rows
                    if row.get("type") == "imported"]
        want = [("my1980-2017", [1980, 2017]), ("my2018-2020", [2018, 2020]),
                ("my2021-2039", [2021, 2039])]
        if (code != 0 or len(written) != 1 or written[0]["variant"] is not None
                or runs != want or imported != [v for v, _ in want]
                or "match" in doc):
            print(f"FAIL  an import with no --year: exit {code}, {written}, "
                  f"variants {runs}, imported {imported}, "
                  f"match {doc.get('match')}")
            failed = True
        for f in doc["files"].values():
            if f.get("source", doc["source"])["license"] != "CC-BY-SA-4.0":
                print(f"FAIL  a variant's file lost OBDb's license: {f}")
                failed = True
        code, rows, err = run(cli, ["signals", "import", "obdb", r / "set.json",
                                    "--plugin", "--out", r / "none" / "z.json"]
                              + OBDB)
        kinds = [row.get("type") for row in rows]
        if (code != 1 or kinds[-1:] != ["error"]
                or rows[-1].get("detail") != "the plugin can't be written: "
                "there's no such folder"
                or "imported" in kinds or "import_note" not in kinds):
            print(f"FAIL  an unwritten import with no --year: exit {code}, "
                  f"{kinds}, {rows[-1:]}")
            failed = True
        for name, extra, taken, words in [
                ("nothing", {"filter": {}}, "skipped",
                 "its command is for some model years only: give the "
                 "vehicle's model year"),
                ("every", {"filter": {"from": 1970}}, "converted", None)]:
            (r / (name + ".json")).write_text(json.dumps({"commands": [
                {"hdr": "7E0", "rax": "7E8", "cmd": {"22": did}, **e,
                 "signals": [{"id": "S" + did, "fmt": {"len": 8}}]}
                for did, e in [("1000", {}), ("1001", extra)]]}),
                encoding="utf-8")
            code, rows, err = run(cli, ["signals", "import", "obdb",
                                        r / (name + ".json"), "--plugin",
                                        "--out", r / (name + "-p.json")])
            said = [(row["what"], row["text"]) for row in rows
                    if row.get("signal") == "S1001"]
            lines = [(row["type"], row.get("variant")) for row in rows
                     if row.get("type") in ("imported", "written")]
            whats = [w for w, _ in said]
            if (code != 0 or (said != [(taken, words)] if words else
                              taken not in whats or "skipped" in whats)
                    or lines != [("imported", None), ("written", "base")]):
                print(f"FAIL  a set no year breaks, {name}: exit {code}, "
                      f"{said}, {lines}\n{err}")
                failed = True
        left = listing(r)
        expected = sorted(["extras.json", "gauges.json", "modules.json",
                           "set.json", "a.json", "n.json", "b.json", "c.json",
                           "e.json", "d.json", "o.json", "p.json", "y.json",
                           "nothing.json", "nothing-p.json", "every.json",
                           "every-p.json"])
        if left != expected:
            print(f"FAIL  the folder holds {left}: a partial left behind?")
            failed = True
        if failed:
            return 1
        print("ok    every command's lines and package match the goldens")
        return 0

def refused_step(cli, root, args, code_wanted, words, before):
    code, rows, err = run(cli, args)
    last = rows[-1] if rows else {}
    detail = last.get("detail", "")
    ok = True
    if code != code_wanted or last.get("type") != "error":
        print(f"FAIL  {args[:2]}: exit {code}, last line {last}\n{err}")
        ok = False
    elif words not in detail:
        print(f"FAIL  {args[:2]}: the error says {detail!r}, not {words!r}")
        ok = False
    elif str(root) in detail or str(root).replace("\\", "/") in detail \
            or str(root) in err:
        print(f"FAIL  {args[:2]}: the error names the path")
        ok = False
    now = listing(root)
    if now != before:
        print(f"FAIL  {args[:2]}: the folder holds {now}, not {before}")
        ok = False
    return ok

def refused(cli, signals):
    with staged(signals, ["extras.json", "gauges.json", "refused.json"]) as r:
        code, _, err = run(cli, ["plugins", "wrap", r / "extras.json",
                                 "--out", r / "a.json"])
        if code != 0:
            return gave_up(f"the wrap: exit {code}\n{err}")
        (r / "folder").mkdir()
        (r / "many.json").write_text(json.dumps({"commands": [
            {"hdr": "7E0", "rax": "7E8", "cmd": {"22": did}, **extra,
             "signals": [{"id": "S" + did, "fmt": {"len": 8}}]}
            for did, extra in [("1000", {}), ("1001", {"filter": {
                "years": list(range(1981, 2015, 2))}})]]}), encoding="utf-8")
        before = listing(r)
        x = r / "x.json"
        rows = [
            (["wrap", r / "refused.json", "--out", x], 3, "line "),
            (["drop", r / "a.json", "--variant", "base", "--out", x], 3,
             "base"),
            (["put", r / "folder", r / "gauges.json", "--out", x], 3,
             "the plugin is a folder"),
            (["put", r / "a.json", r / "missing.json", "--out", x], 3,
             "the signal file can't be read"),
            (["wrap", r / "extras.json", "--out", r / "none" / "x.json"], 1,
             "the plugin can't be written: there's no such folder"),
            (["wrap", r / "extras.json", "--out", r / "folder"], 1,
             "the plugin can't be written: it's a folder"),
        ]
        ok = all([refused_step(cli, r, ["plugins"] + a, c, w, before)
                  for a, c, w in rows])
        ok = refused_step(cli, r, ["signals", "import", "obdb", r / "many.json",
                                   "--plugin", "--out", x], 3,
                          "the set's model years make 35 variants, past the "
                          "32 a plugin holds", before) and ok
        code, rows, err = run(cli, ["plugins", "put", r / "a.json",
                                    r / "gauges.json", "--out", r / "a.json"])
        doc = json.loads((r / "a.json").read_text(encoding="utf-8"))
        if code != 0 or len(doc["variants"]) != 2 or doc["version"] != "1.1.0":
            print(f"FAIL  a put over its input: exit {code}, {doc['variants']}"
                  f"\n{err}")
            ok = False
        now = listing(r)
        if now != before:
            print(f"FAIL  a put over its input left {now}")
            ok = False
        if not ok:
            return 1
        print("ok    each refusal ends with its words and leaves nothing")
        return 0

def vcan_why():
    if not sys.platform.startswith("linux"):
        return "the bus is Linux's"
    if not Path("/sys/class/net", IFACE).exists():
        return f"no {IFACE}"
    return None

def values_by_name(rows, names):
    ids = {}
    for row in rows:
        if row.get("type") == "signals":
            ids = {s["id"]: s["name"] for s in row["signals"]
                   if s["name"] in names}
    got = {}
    for row in rows:
        if row.get("type") == "values":
            for v in row["values"]:
                name = ids.get(v["id"])
                if name is not None and name not in got:
                    got[name] = v.get("value")
    return got

def vcan(cli, signals):
    why = vcan_why()
    if why is not None:
        if os.environ.get("ECUIO_VCAN_REQUIRED") == "1":
            return gave_up(f"{why}, and ECUIO_VCAN_REQUIRED=1")
        print(f"skipped: {why}")
        return 77
    with staged(signals, ["modules.json"]) as r:
        code, _, err = run(cli, ["plugins", "wrap", r / "modules.json",
                                 "--out", r / "m.json"])
        if code != 0:
            return gave_up(f"the wrap: exit {code}\n{err}")
        names = {"Gear Held", "Oil Pressure Desk"}
        results = {}
        for label, profile, flag, path in [
                ("the plugin", "plugin.desk-modules.base", "--plugin",
                 r / "m.json"),
                ("the file", "user.desk-modules", "--signals",
                 r / "modules.json")]:
            sim = subprocess.Popen([cli, "sim", f"mock://sim?profile={profile}",
                                    "--on", IFACE, "--seconds", "8", flag,
                                    str(path)],
                                   stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE)
            try:
                time.sleep(0.5)
                code, rows, err = run(
                    cli, ["stream", f"socketcan://{IFACE}?profile={profile}"
                          "&identify=0&diagnose=0", "--values", "--seconds",
                          "4", flag, path])
            finally:
                sim.terminate()
                sim.communicate(timeout=10)
            if code != 0:
                return gave_up(f"the stream: exit {code}\n{err}")
            results[label] = values_by_name(rows, names)
        if set(results["the plugin"]) != names:
            return gave_up(f"the plugin's variant decoded {results['the plugin']}"
                           f", not each of {sorted(names)}")
        if results["the plugin"] != results["the file"]:
            return gave_up(f"the plugin decoded {results['the plugin']}, the file "
                           f"alone {results['the file']}")
        print(f"ok    the wrapped plugin decodes as the file: "
              f"{results['the plugin']}")
        return 0

def main(argv):
    if len(argv) >= 3 and argv[0] == "golden" and len(argv) in (5, 6):
        return golden_run(argv[1], argv[2], argv[3], argv[4],
                          argv[5:] == ["--update"])
    if len(argv) == 3 and argv[0] == "refused":
        return refused(argv[1], argv[2])
    if len(argv) == 3 and argv[0] == "vcan":
        return vcan(argv[1], argv[2])
    print("usage: golden|refused|vcan")
    return 2

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
