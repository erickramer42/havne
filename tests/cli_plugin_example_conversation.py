import hashlib
import os
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cli_kit import Emulator, give_consent, of_type, rows_of, run_text  # noqa: E402

PROFILE = "plugin.example-conversation.base"
EXTENDED, UNLOCKED = "Extended-Session Reading", "Unlocked Reading"
WANT = {EXTENDED: 6700, UNLOCKED: 19245}


def names_of(rows):
    for r in of_type(rows, "signals"):
        return {d["id"]: d["name"] for d in r["signals"]}
    return {}


def read_values(rows):
    names = names_of(rows)
    got = {}
    for r in of_type(rows, "values"):
        for v in r["values"]:
            if names.get(v["id"]) in WANT:
                got.setdefault(names[v["id"]], v["value"])
    return got


def unlocked(rows):
    return any(r.get("unlock") == "unlocked" for r in of_type(rows, "conversation"))


def stream_until_unlocked(cli, args):
    p = subprocess.Popen([cli, "stream"] + args, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, stdin=subprocess.DEVNULL, text=True,
                         encoding="utf-8", errors="replace")
    rows = []
    try:
        for line in p.stdout:
            if line.strip():
                rows.extend(rows_of(line))
                if unlocked(rows) and len(read_values(rows)) == len(WANT):
                    break
    finally:
        p.terminate()
        p.stdout.close()
        err = p.stderr.read()
        p.stderr.close()
        p.wait(timeout=60)
    return rows, err


def main():
    if len(sys.argv) != 3:
        print("usage: cli_plugin_example_conversation.py <havne-cli> <plugin folder>")
        return 2
    cli, folder = sys.argv[1], sys.argv[2]
    failures = []

    def check(ok, what):
        if not ok:
            failures.append(what)

    with open(os.path.join(folder, "code", "guest.wasm"), "rb") as f:
        code = f.read()
    status, out, err = run_text(cli, ["plugins", "check", folder])
    rows = rows_of(out)
    conversation = of_type(rows, "conversation")
    check(status == 0 and len(conversation) == 1,
          f"plugins check: exit {status}, {len(conversation)} conversation lines, {err!r}")
    if conversation:
        line = conversation[0]
        check(line["code"] == {"bytes": len(code), "sha256": hashlib.sha256(code).hexdigest()},
              f"the module's size and hash: {line['code']}")
        check(line["ecus"] == [{"id": "pcm", "rx": "0x7E8", "tx": "0x7E0"}],
              f"the engine by its id and both IDs: {line['ecus']}")
    checked = of_type(rows, "checked")
    check(len(checked) == 1 and checked[0]["fixtures"] == 2 and checked[0]["files_refused"] == 0,
          f"the fixtures: {checked}")

    status, out, err = run_text(cli, ["stream", "mock://example?profile=" + PROFILE, "--plugin",
                                      folder, "--values", "--count", "40"])
    rows = rows_of(out)
    check(status == 0, f"mock:// exits {status}: {err!r}")
    check(not of_type(rows, "conversation"),
          f"mock:// binds no module: {of_type(rows, 'conversation')}")
    check(set(names_of(rows).values()) >= set(WANT), "mock:// decodes the plugin's two signals")

    with tempfile.TemporaryDirectory(prefix="havne-example-conversation-") as scratch:
        store = os.path.join(scratch, "consent.json")
        give_consent(cli, folder, store)
        emu = Emulator(cli, "mock://sim", seconds=120)
        try:
            rows, err = stream_until_unlocked(cli, [
                "elm327://127.0.0.1:%d?profile=%s" % (emu.port, PROFILE), "--plugin", folder,
                "--consent-store", store, "--unlock", "pcm:01",
                "--security-store", os.path.join(scratch, "security.json"),
                "--values", "--seconds", "60"])
        finally:
            emu.end()
    sessions = of_type(rows, "session")
    check(sessions and "consent" in sessions[0], f"the session line names the consent: {sessions[:1]}")
    check(any(s.get("asked") == "03" and s.get("from") == "conversation" and s.get("state") == "entered"
              for s in sessions), f"begin's extended session is entered: {sessions[1:]}")
    check([u.get("outcome") for u in of_type(rows, "unlock")] == ["asked"],
          f"the unlock is asked once: {of_type(rows, 'unlock')}")
    words = [c.get("words") for c in of_type(rows, "conversation") if c.get("unlock") == "unlocked"]
    check(words[:1] == ["Unlocked, level 0x01"], f"level 01 unlocks: {of_type(rows, 'conversation')} {err!r}")
    check(read_values(rows) == WANT, f"the readings past the locks: {read_values(rows)}")

    for f in failures:
        print("FAIL  " + f)
    if failures:
        return 1
    print("ok  checked; mock:// reads it as data; on the simulated engine it enters the session and unlocks 01")
    return 0


if __name__ == "__main__":
    sys.exit(main())
