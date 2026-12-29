import base64
import hashlib
import json
import os
import subprocess
import sys
import tempfile

WINDOW = 16384
HARDWARE_A = "4841564E4553494D2D48572D30303031"
HARDWARE_B = "4841564E4553494D2D48572D30303032"


def leb(n):
    return bytes([n]) if n < 128 else bytes([n & 127 | 128, n >> 7])


def section(i, body):
    return bytes([i]) + leb(len(body)) + body


def name(text):
    return leb(len(text)) + text.encode()


def key_module():
    types = bytes([2, 0x60, 0, 1, 0x7F, 0x60, 2, 0x7F, 0x7F, 1, 0x7F])
    funcs = bytes([3, 0, 0, 1])
    memory = bytes([1, 1, 1, 1])
    exports = (bytes([4]) + name("ecuio_abi") + b"\x00\x00" + name("ecuio_buffer") + b"\x00\x01" +
               name("key") + b"\x00\x02" + name("memory") + b"\x02\x00")
    bodies = [bytes([0, 0x41, 2, 0x0B]), bytes([0, 0x41, 0x80, 0x08, 0x0B]), bytes([0, 0x41, 4, 0x0B])]
    code = bytes([3]) + b"".join(leb(len(b)) + b for b in bodies)
    return (b"\x00asm\x01\x00\x00\x00" + section(1, types) + section(3, funcs) + section(5, memory) +
            section(7, exports) + section(10, code))


def memory_map(map_id, hardware, mark, at):
    def span(label, kind, address, size, unit=None):
        out = {"name": label, "kind": kind, "address": address, "bytes": size}
        if unit:
            out["erase_unit"] = unit
        return out
    return {"id": map_id, "did": "D220", "values": [hardware], "erase": ["FF00"], "address_bytes": 4,
            "size_bytes": 4, "file": {"address": "00080000", "bytes": WINDOW},
            "marks": [{"address": at, "values": [mark]}],
            "ranges": [span("boot", "boot", "0007F000", 4096), span("cal", "flash", "00080000", 4096, 4096),
                       span("app", "flash", "00081000", 4096, 4096), span("ram", "ram", "00F00000", 16384)]}


def plugin_text():
    wasm = key_module()
    plugin = {
        "havne_plugin": 4, "id": "fam", "name": "Family", "version": "1.0.0", "requires": {"core": "0.1.0"},
        "source": {"name": "t"}, "protocol": "uds", "target": "pcm",
        "publisher": {"name": "Made-up Tools", "contact": "c", "license": "MIT", "terms": "t"},
        "ecus": [{"id": "pcm", "rx": "7E8"}], "variants": [{"id": "base", "files": ["a.json"]}],
        "files": {"a.json": {"havne_signals": 1, "signals": [
                      {"key": "oil", "name": "Oil", "ecu": "pcm",
                       "read": {"service": "22", "number": "F40D"}, "field": {"byte": 0}}]},
                  "key.wasm": {"kind": "wasm", "base64": base64.b64encode(wasm).decode()}},
        "conversation": {"code": {"file": "key.wasm", "sha256": hashlib.sha256(wasm).hexdigest()},
                         "security": [{"level": "01", "seed_bytes": 4, "key_bytes": 4}]},
        "memory": [memory_map("map-a", HARDWARE_A, "4142", "00080010"),
                   memory_map("map-b", HARDWARE_B, "4344", "00080020")],
        "operations": [{"id": "flash-all", "kind": "flash", "title": "Flash", "level": "01",
                        "ident": [{"did": "D220", "role": "hardware"}], "flash": {"check": "FF01", "pass": "00"},
                        "regions": ["cal", "app"]}]}
    return json.dumps(plugin)


def image(mark_a, mark_b=None):
    data = bytearray((i * 29 + 11) & 255 for i in range(WINDOW))
    data[0x10:0x12] = mark_a
    if mark_b:
        data[0x20:0x22] = mark_b
    return bytes(data)


def run(cli, folder, plugin, data, consent):
    path = os.path.join(folder, "image.bin")
    with open(path, "wb") as f:
        f.write(data)
    sha = hashlib.sha256(data).hexdigest()
    return subprocess.run([cli, "flash", "mock://x", "--plugin", plugin, "--file", path, "--image", sha,
                           "--parked", "--yes", "--consent-store", consent],
                          capture_output=True, text=True, timeout=60)


def main():
    cli = sys.argv[1]
    why = []
    with tempfile.TemporaryDirectory() as folder:
        plugin = os.path.join(folder, "fam.havne-plugin.json")
        with open(plugin, "w") as f:
            f.write(plugin_text())
        consent = os.path.join(folder, "consent")
        picked = run(cli, folder, plugin, image(b"AB"), consent)
        if picked.returncode != 0:
            why.append("a picked file exited %d: %s" % (picked.returncode, picked.stderr.strip()))
        for words in ("memory map 'map-a'", "sector 00080000, 4096 bytes", "dry run: no read-back plan yet"):
            if words not in picked.stderr:
                why.append("stderr lacks %r: %s" % (words, picked.stderr.strip()))
        if '"type":"session"' in picked.stdout or '"type":"operation"' in picked.stdout:
            why.append("the dry run connected: %s" % picked.stdout.strip())
        if os.path.exists(consent):
            why.append("the dry run asked for a consent")
        for label, data, words in (("none", image(b"ZZ"), "matches no memory map"),
                                   ("both", image(b"AB", b"CD"), "matches several memory maps")):
            refused = run(cli, folder, plugin, data, consent)
            if refused.returncode == 0 or words not in refused.stderr:
                why.append("%s: exit %d, stderr %s" % (label, refused.returncode, refused.stderr.strip()))
            if "dry run" in refused.stderr or '"type":"session"' in refused.stdout:
                why.append("%s went on past the pick" % label)
            if refused.stderr.count("nothing was") != 1:
                why.append("%s: stderr says nothing was sent other than once: %s" %
                           (label, refused.stderr.strip()))
    for line in why:
        print(line)
    return 1 if why else 0


if __name__ == "__main__":
    sys.exit(main())
