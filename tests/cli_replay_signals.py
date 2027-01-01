import hashlib
import json
import shutil
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import Fails, of_type, run, the_folder  # noqa: E402


def main(cli, fixture, signals):
    fail = Fails()
    span = fixture + "?speed=max&from=100&to=102"

    def stream(uri, *args):
        code, rows, err = run(cli, ["stream", uri, "--values", *args], timeout=60)
        profiles = [s.get("profile") for s in of_type(rows, "session")] or [None]
        return code, profiles[0], [r["values"] for r in of_type(rows, "values")], err, rows

    def check(what, uri, want, *args, said=""):
        code, profile, values, err, rows = stream(uri, *args)
        got = (code, profile, values)
        if any(w is not any and w != g for w, g in zip(want, got)) or said not in err + json.dumps(rows):
            fail(f"{what}: exit {code}, profile {profile}, {len(values)} values lines, {err!r}")
        return err

    with tempfile.TemporaryDirectory(prefix="havne-cli-replay-signals-", ignore_cleanup_errors=True) as root:
        code, recorded, want, err, _ = stream(span, "--signals", signals, "--record", root)
        if code != 0 or not want:
            return fail(f"the recording run: exit {code}, {len(want)} values lines, {err}") or 1
        folder = the_folder(root)
        uri = f"replay://{folder.as_posix()}"
        copy = (folder / "signals.json").read_bytes()
        sha = hashlib.sha256(copy).hexdigest()

        check("no profile=", uri + "?speed=max", (0, recorded, want))
        check("its own name", f"{uri}?speed=max&profile=rec.{sha[:16]}", (0, "rec." + sha[:16], want))
        if check("profile=obd2", uri + "?speed=max&profile=obd2", (0, "obd2", any), "--count", "5"):
            fail("profile=obd2 says something on standard error")
        shutil.copy(folder / "frames.csv", folder / "other.csv")
        check("another .csv", uri + "/other.csv?speed=max", (0, "raw", any), "--count", "5")
        for query in ("?", "?speed=max&&loop=0"):
            check(query, uri + query, (3, any, any))

        big = Path(str(folder) + "-big")
        shutil.copytree(folder, big)
        body = copy.rstrip()
        padded = body[:-1] + b" " * (1024 * 1024 + 64 - len(body)) + b"}"
        events = (big / "events.log").read_bytes()
        if not body.endswith(b"}") or sha.encode() not in events:
            fail("the recording's copy or its hash line isn't as expected")
        (big / "signals.json").write_bytes(padded)
        (big / "events.log").write_bytes(events.replace(sha.encode(), hashlib.sha256(padded).hexdigest().encode()))
        check("a copy past a megabyte", f"replay://{big.as_posix()}?speed=max", (0, recorded, want))
        code, rows, err = run(cli, ["view", big, "--frames"], timeout=60)
        if code != 0 or [r.get("frames") for r in of_type(rows, "opened")] != ["signals.json"]:
            fail(f"view --frames over the large copy: exit {code}, {err!r}")
        check("a written file past a megabyte", span, (3, any, []), "--signals", big / "signals.json")

        many = Path(root, "many.json")
        many.write_text(json.dumps({
            "havne_signals": 1, "name": "Many", "source": {"name": "t"},
            "ecus": [{"id": "a", "rx": "7E8"}, {"id": "b", "rx": "7E9"}],
            "signals": [{"key": f"s{i}", "name": f"S{i}", "ecu": "ab"[i // 1024],
                         "read": {"service": "22", "number": f"{0x1000 + i % 1024:04X}"},
                         "field": {"byte": 0}} for i in range(1025)]}), "utf-8")
        check("1025 signals", span, (3, any, any), "--signals", many, said="lists 1025, more than 1024")

        (folder / "signals.json").write_bytes(copy + b" ")
        check("a changed copy", uri + "?speed=max", (0, "raw", []), said="doesn't match its hash")
    return 1 if fail.bad else 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:4]))
