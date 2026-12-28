
import base64
import hashlib
import json
import os
import subprocess
import sys
import tempfile

def run(cli, *args):
    r = subprocess.run([cli] + list(args), capture_output=True, timeout=60)
    lines = []
    for line in r.stdout.decode("utf-8", errors="replace").splitlines():
        if line.strip():
            lines.append(json.loads(line))
    return r.returncode, lines

def unpack(packed, folder):
    manifest = {k: v for k, v in packed.items() if k != "files"}
    module = None
    for path, entry in packed["files"].items():
        full = os.path.join(folder, *path.split("/"))
        os.makedirs(os.path.dirname(full), exist_ok=True)
        if isinstance(entry, dict) and "kind" in entry:
            with open(full, "wb") as f:
                f.write(base64.b64decode(entry["base64"]))
            module = full
        else:
            with open(full, "w", encoding="utf-8", newline="\n") as f:
                json.dump(entry, f, indent=1)
    with open(os.path.join(folder, "manifest.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(manifest, f, indent=1)
    return module

def link_dir(link, target):
    try:
        if os.name == "nt":
            made = subprocess.run(["cmd", "/c", "mklink", "/J", link, target],
                                  capture_output=True, timeout=60)
            return made.returncode == 0
        os.symlink(target, link, target_is_directory=True)
        return True
    except (OSError, NotImplementedError, subprocess.SubprocessError):
        return False

def main():
    if len(sys.argv) != 3:
        print("usage: cli_plugin_conversation.py <havne-cli> <packed plugin>")
        return 2
    cli, fixture = sys.argv[1], sys.argv[2]
    with open(fixture, encoding="utf-8") as f:
        packed = json.load(f)
    failures = []

    def check(ok, what):
        if not ok:
            failures.append(what)

    with tempfile.TemporaryDirectory(prefix="havne-conversation-") as scratch:
        folder = os.path.join(scratch, "talker")
        os.makedirs(folder)
        module = unpack(packed, folder)
        with open(module, "rb") as f:
            code = f.read()

        code_p, lines_p = run(cli, "plugins", "check", fixture)
        code_f, lines_f = run(cli, "plugins", "check", folder)
        check(code_p == 0 and code_f == 0, f"plugins check exits {code_p} packed, {code_f} folder")
        conv_p = [l for l in lines_p if l.get("type") == "conversation"]
        conv_f = [l for l in lines_f if l.get("type") == "conversation"]
        check(len(conv_p) == 1 and conv_p == conv_f,
              f"the conversation lines differ: packed {conv_p}, folder {conv_f}")
        if conv_p:
            line = conv_p[0]
            check(line["ecus"][0] == {"id": "pcm", "rx": "0x7E8", "tx": "0x7E0"},
                  f"an ECU by its id and both IDs: {line['ecus']}")
            check([s["ecu"] for s in line["security"]]
                  == [s["ecu"] for s in packed["conversation"]["security"]],
                  f"each level's ecu is the manifest's id: {line['security']}")
            check({s["ecu"] for s in line["security"]} <= {e["id"] for e in line["ecus"]},
                  f"each level's ecu is one of the line's ecus: {line['security']}")
            check(line["code"] == {"bytes": len(code), "sha256": hashlib.sha256(code).hexdigest()},
                  f"the code's size and hash: {line['code']}")
            types = [l.get("type") for l in lines_p]
            check(types.index("conversation") == types.index("plugin") + 1,
                  f"the conversation line follows the plugin line: {types}")
        plugin = [l for l in lines_p if l.get("type") == "plugin"]
        check(len(plugin) == 1 and plugin[0].get("tiers") == ["data", "conversation"],
              f"the plugin line's tiers: {plugin}")

        code_l, lines_l = run(cli, "plugins", "list", folder, fixture)
        listed = [l for l in lines_l if l.get("type") == "conversation"]
        check(code_l == 0 and [l.get("package") for l in listed] == [0, 1],
              f"plugins list: exit {code_l}, conversation lines {listed}")

        with open(module, "wb") as f:
            f.write(code[:-1])
        code_b, lines_b = run(cli, "plugins", "check", folder)
        errors = [l for l in lines_b if l.get("type") == "error"]
        check(code_b == 3 and len(errors) == 1 and "has SHA-256" in errors[0].get("detail", "")
              and errors[0]["detail"].startswith("manifest.json, line "),
              f"a changed module: exit {code_b}, {errors}")

        data_file = os.path.join(folder, "data", "base.json")
        outside = os.path.join(scratch, "outside.json")
        os.replace(data_file, outside)
        try:
            os.symlink(outside, data_file)
        except (OSError, NotImplementedError):
            os.replace(outside, data_file)
        else:
            code_k, lines_k = run(cli, "plugins", "check", folder)
            errors = [l for l in lines_k if l.get("type") == "error"]
            check(code_k == 3 and len(errors) == 1
                  and "couldn't be read" in errors[0].get("detail", ""),
                  f"a linked data file: exit {code_k}, {errors}")
            os.remove(data_file)
            os.replace(outside, data_file)

        with open(module, "wb") as f:
            f.write(code)
        manifest_path = os.path.join(folder, "manifest.json")
        with open(manifest_path, encoding="utf-8") as f:
            manifest = json.load(f)
        manifest["fixtures"] = ["fixtures/values.json"]
        with open(manifest_path, "w", encoding="utf-8", newline="\n") as f:
            json.dump(manifest, f, indent=1)
        values = os.path.join(folder, "fixtures", "values.json")
        os.makedirs(os.path.dirname(values))
        with open(values, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"havne_fixtures": 1,
                       "values": [{"variant": "base", "signal": "oil_temp", "value": 90}]}, f)
        code_c, lines_c = run(cli, "plugins", "check", folder)
        counted = [l for l in lines_c if l.get("type") == "checked"]
        check(code_c == 0 and len(counted) == 1 and counted[0]["fixtures"] == 1
              and counted[0]["files_refused"] == 0,
              f"a plain fixture file: exit {code_c}, {counted}")
        outside_values = os.path.join(scratch, "outside-values.json")
        os.replace(values, outside_values)
        try:
            os.symlink(outside_values, values)
        except (OSError, NotImplementedError):
            os.replace(outside_values, values)
        else:
            code_v, lines_v = run(cli, "plugins", "check", folder)
            refused = [l for l in lines_v if l.get("type") == "fixture_refused"]
            counted = [l for l in lines_v if l.get("type") == "checked"]
            check(code_v == 1 and len(refused) == 1 and len(counted) == 1
                  and counted[0]["files_refused"] == 1 and counted[0]["fixtures"] == 0
                  and "can't be read" in refused[0].get("detail", ""),
                  f"a linked fixture file: exit {code_v}, {refused}, {counted}")
            os.remove(values)
            os.replace(outside_values, values)

        fixtures_dir = os.path.dirname(values)
        moved = os.path.join(scratch, "moved-fixtures")
        os.replace(fixtures_dir, moved)
        if link_dir(fixtures_dir, moved):
            code_j, lines_j = run(cli, "plugins", "check", folder)
            refused = [l for l in lines_j if l.get("type") == "fixture_refused"]
            counted = [l for l in lines_j if l.get("type") == "checked"]
            check(code_j == 1 and len(refused) == 1 and len(counted) == 1
                  and counted[0]["files_refused"] == 1 and counted[0]["fixtures"] == 0
                  and "can't be read" in refused[0].get("detail", ""),
                  f"a linked fixtures folder: exit {code_j}, {refused}, {counted}")
            if os.name == "nt":
                os.rmdir(fixtures_dir)
            else:
                os.unlink(fixtures_dir)
            os.replace(moved, fixtures_dir)
        else:
            os.replace(moved, fixtures_dir)

        signals = os.path.join(scratch, "extra.json")
        with open(signals, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"havne_signals": 1, "name": "Extra", "source": {"name": "t"},
                       "ecus": [{"id": "pcm", "rx": "7E8"}],
                       "signals": [{"key": "oil2", "name": "Oil 2", "ecu": "pcm",
                                    "read": {"service": "22", "number": "F40E"},
                                    "field": {"byte": 0}}]}, f)
        out = os.path.join(scratch, "out.json")
        for args in (["plugins", "put", fixture, signals, "--out", out],
                     ["plugins", "drop", fixture, "--variant", "base", "--out", out]):
            code_w, lines_w = run(cli, *args)
            errors = [l for l in lines_w if l.get("type") == "error"]
            check(code_w == 3 and len(errors) == 1
                  and "the conversation tier" in errors[0].get("detail", ""),
                  f"{' '.join(args[:2])}: exit {code_w}, {errors}")
            check(not os.path.exists(out), f"{' '.join(args[:2])} wrote a file")

        wide = json.loads(json.dumps(packed))
        wide["ecus"] = [{"id": ("e%d" % n).ljust(31, "x"), "rx": "%X" % (0x700 + n),
                         "tx": "%X" % (0x600 + n)}
                        for n in range(32)]
        wide["files"]["data/base.json"]["signals"][0]["ecu"] = wide["ecus"][0]["id"]
        subs = ["%02X" % n for n in range(1, 15)]
        wide["conversation"]["ecus"] = [e["id"] for e in wide["ecus"]]
        wide["conversation"]["services"] = [
            {"sid": "10", "sub": ["03"]}, {"sid": "19"}, {"sid": "22"}, {"sid": "2A"},
            {"sid": "27", "sub": subs}, {"sid": "2C", "sub": ["01", "03"]},
            {"sid": "3E", "sub": ["00"]}]
        wide["conversation"]["security"] = [
            {"ecu": wide["ecus"][n]["id"], "level": subs[2 * (n % 7)], "seed_bytes": 255,
             "key_bytes": 58,
             "delay_ms": 3600000, "key_window_ms": 4000} for n in range(32)]
        widest = os.path.join(scratch, "widest.json")
        with open(widest, "w", encoding="utf-8", newline="\n") as f:
            json.dump(wide, f)
        code_x, lines_x = run(cli, "plugins", "check", widest)
        line = [l for l in lines_x if l.get("type") == "conversation"]
        check(code_x == 0 and len(line) == 1 and len(line[0]["ecus"]) == 32
              and len(line[0]["security"]) == 32 and len(line[0]["services"]) == 7
              and line[0]["security"][31]["delay_ms"] == 3600000
              and [s["ecu"] for s in line[0]["security"]] == [e["id"] for e in wide["ecus"]],
              f"the widest plugin: exit {code_x}, {[l for l in lines_x if l.get('type') == 'error']}"
              f", {len(line)} conversation lines")

    for f in failures:
        print("FAIL  " + f)
    if failures:
        return 1
    print("ok  packed and folder read alike; the hash, put and drop refuse; the widest fits")
    return 0

if __name__ == "__main__":
    sys.exit(main())
