import base64
import copy
import hashlib
import json
import os
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cli_flash_pick import key_module  # noqa: E402
from cli_kit import fingerprint_of, of_type, run  # noqa: E402
from schema_fixtures_format4 import PACKEDF4  # noqa: E402


def fail(words):
    print("FAIL  " + words)
    sys.exit(1)


def check_new(cli, root):
    folder = root / "made"
    code, rows, err = run(cli, ["plugins", "new", folder, "--id", "my-car"])
    written = of_type(rows, "written")
    if code != 0 or len(written) != 1 or written[0]["action"] != "created":
        fail(f"plugins new: exit {code} {rows} {err!r}")
    if written[0].get("variant", 0) is not None or \
            written[0].get("bytes") != (folder / "manifest.json").stat().st_size:
        fail(f"plugins new's written line: {written[0]}")
    for name in ("manifest.json", "data/base.json", "fixtures/values.json"):
        if not (folder / name).is_file():
            fail(f"plugins new wrote no {name}")
    code, rows, err = run(cli, ["plugins", "check", folder])
    checked = of_type(rows, "checked")
    if code != 0 or len(checked) != 1 or checked[0].get("failed"):
        fail(f"plugins check of the new folder: exit {code} {rows} {err!r}")
    code, rows, err = run(cli, ["plugins", "new", folder, "--id", "my-car"])
    if code == 0 or not of_type(rows, "error"):
        fail("plugins new went into a folder that exists")
    code, _, err = run(cli, ["plugins", "new", root / "other", "--id", "My_Car"])
    if code != 2 or (root / "other").exists():
        fail(f"plugins new took a bad id: exit {code}")
    code, _, err = run(cli, ["plugins", "new", root / "other"])
    if code != 2:
        fail(f"plugins new took no --id: exit {code}")
    return folder


def check_pack(cli, folder, root, name):
    out = root / (name + ".havne-plugin.json")
    code, rows, err = run(cli, ["plugins", "pack", folder, "--out", out])
    written = of_type(rows, "written")
    if code != 0 or len(written) != 1 or written[0]["action"] != "packed":
        fail(f"plugins pack {name}: exit {code} {rows} {err!r}")
    if written[0].get("variant", 0) is not None or \
            written[0].get("bytes") != out.stat().st_size:
        fail(f"plugins pack {name}'s written line: {written[0]}")
    packed = json.loads(out.read_text("utf-8"))
    if "fixtures" in packed or "files" not in packed:
        fail(f"{name}: the packed file keeps fixtures or has no files")
    if fingerprint_of(cli, folder) != fingerprint_of(cli, out):
        fail(f"{name}: the packed file has another fingerprint than its folder")
    return packed


def check_shared_helper(cli, root):
    """A kernel and a flash step name one helper file with no sha256: both get it."""
    manifest = copy.deepcopy(PACKEDF4)
    files = manifest.pop("files")
    kernel = manifest["operations"][2]["kernel"]
    del kernel["sha256"]
    manifest["operations"][1]["kernel"] = copy.deepcopy(kernel)
    del manifest["conversation"]["code"]["sha256"]
    folder = root / "shared"
    for name, entry in files.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        if "base64" in entry:
            path.write_bytes(base64.b64decode(entry["base64"]))
        else:
            path.write_text(json.dumps(entry), encoding="utf-8")
    (folder / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    packed = check_pack(cli, folder, root, "shared")
    wanted = hashlib.sha256((folder / "helper.bin").read_bytes()).hexdigest()
    got = [packed["operations"][i]["kernel"].get("sha256") for i in (1, 2)]
    if got != [wanted, wanted]:
        fail(f"the shared helper's sha256 in each place is {got}, not {wanted}")


def main():
    cli = sys.argv[1]
    with tempfile.TemporaryDirectory(prefix="havne-pack-") as tmp:
        root = Path(tmp)
        made = check_new(cli, root)
        packed = check_pack(cli, made, root, "made")
        if set(packed["files"]) != {"data/base.json"}:
            fail(f"the made plugin packed {sorted(packed['files'])}")

        wasm = key_module()
        talker = root / "talker"
        (talker / "code").mkdir(parents=True)
        (talker / "code" / "key.wasm").write_bytes(wasm)
        (talker / "a.json").write_text(json.dumps(
            {"havne_signals": 1, "signals": [
                {"key": "oil", "name": "Oil", "ecu": "pcm",
                 "read": {"service": "22", "number": "F40D"}, "field": {"byte": 0}}]}),
            encoding="utf-8")
        (talker / "manifest.json").write_text(json.dumps(
            {"havne_plugin": 4, "id": "fam", "name": "Family", "version": "1.0.0",
             "requires": {"core": "0.9.3"}, "source": {"name": "t"}, "protocol": "uds",
             "target": "pcm",
             "publisher": {"name": "Made-up Tools", "contact": "c", "license": "MIT",
                           "terms": "t"},
             "ecus": [{"id": "pcm", "rx": "7E8"}],
             "variants": [{"id": "base", "files": ["a.json"]}],
             "conversation": {"code": {"file": "code/key.wasm"},
                              "security": [{"level": "01", "seed_bytes": 4,
                                            "key_bytes": 4}]}}), encoding="utf-8")
        packed = check_pack(cli, talker, root, "talker")
        wanted = hashlib.sha256(wasm).hexdigest()
        got = packed["conversation"]["code"].get("sha256")
        if got != wanted:
            fail(f"the module's sha256 is {got}, not the file's {wanted}")
        entry = packed["files"].get("code/key.wasm", {})
        if entry.get("kind") != "wasm" or \
                base64.b64decode(entry.get("base64", "")) != wasm:
            fail(f"the module is not packed as its bytes: {entry.get('kind')}")

        check_shared_helper(cli, root)

        (talker / "a.json").write_text("{", encoding="utf-8")
        out = root / "refused.json"
        code, rows, err = run(cli, ["plugins", "pack", talker, "--out", out])
        if code != 3 or out.exists() or not of_type(rows, "error"):
            fail(f"a refused folder: exit {code}, {rows}")
        code, rows, err = run(cli, ["plugins", "pack", out, "--out", root / "x.json"])
        if code != 3:
            fail(f"pack of a file: exit {code}")
    print("PASS")


if __name__ == "__main__":
    main()
