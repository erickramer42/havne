import hashlib
import json
import os
import subprocess
import sys
import tempfile


def run(cli, args, env=None):
    p = subprocess.run([cli] + args, capture_output=True, text=True, env=env,
                       stdin=subprocess.DEVNULL, timeout=180)
    return p.returncode, p.stdout, p.stderr


def rows_of(text):
    return [json.loads(line) for line in text.splitlines() if line.strip()]


def of_type(rows, kind):
    return [r for r in rows if r.get("type") == kind]


def sha_of(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


class Case:
    def __init__(self, cli, writer, dll, d):
        self.cli, self.dll, self.d = cli, dll, d
        self.plugin = os.path.join(d, "flash.json")
        self.backups = os.path.join(d, "backups")
        self.raw = os.path.join(d, "image.bin")
        os.makedirs(self.backups)
        done = subprocess.run([writer, self.plugin, self.backups, self.raw],
                              capture_output=True, text=True)
        if done.returncode != 0:
            raise SystemExit(f"FAIL  the fixture writer: {done.stderr!r}")
        names = json.loads(done.stdout)
        self.copy, self.current = names["copy"], names["current"]
        self.consent()
        code, out, err = run(cli, ["plugins", "check", self.plugin])
        steps = [s for p in of_type(rows_of(out), "operation")
                 for s in p.get("steps", [])]
        if code != 0 or len(steps) != 1 or len(steps[0].get("sha256", "")) \
                != 64:
            raise SystemExit(f"FAIL  plugins check: {code} {steps!r} {err!r}")
        self.image = steps[0]["sha256"]

    def consent(self):
        code, out, err = run(self.cli, ["plugins", "terms", self.plugin,
                                        "--json"])
        fp = next(r["fingerprint"] for r in rows_of(out)
                  if r.get("type") == "terms")
        code, _, err = run(self.cli, ["plugins", "consent", self.plugin,
                                      "--consent-store", self.store(),
                                      "--give", fp])
        if code != 0:
            raise SystemExit(f"FAIL  --give: exit {code} {err!r}")

    def store(self):
        return os.path.join(self.d, "consent.json")

    def uri(self):
        return (f"j2534://{self.dll}?profile=plugin.talker.base"
                "&identify=0&diagnose=0")

    def write(self, command, extra, flash="1", env_extra=None, folder=True):
        args = [command, self.uri(), "--plugin", self.plugin,
                "--consent-store", self.store(),
                "--security-store", os.path.join(self.d, "security.json"),
                "--vehicle", "bench", "--parked", "--battery-support"]
        args += (["--folder", self.backups] if folder else []) + list(extra)
        env = {k: v for k, v in os.environ.items()
               if not k.startswith("ECUIO_FAKE_")
               and k != "HAVNE_CLI_DUMP_CANCEL_AT"}
        env.update({"ECUIO_FAKE_ENGINE_OFF": "1", "ECUIO_FAKE_FLASH": flash})
        env.update(env_extra or {})
        code, out, err = run(self.cli, args, env)
        return code, rows_of(out), err

    def journal(self):
        names = [n for n in os.listdir(self.backups)
                 if n.endswith(".havnejournal")]
        if len(names) != 1:
            return ""
        with open(os.path.join(self.backups, names[0])) as f:
            return f.read()


def ended(rows):
    writes = of_type(rows, "write")
    return writes[0] if len(writes) == 1 else {}


def written_case(c):
    settings = os.path.join(c.d, "settings")
    code, rows, err = c.write("flash", ["--image", c.image], folder=False,
                              env_extra={"HAVNE_SETTINGS_DIR": settings})
    w = ended(rows)
    if code != 0 or w.get("end") != "written" or w.get("kind") != "flash" \
            or w.get("recovery") != "none" or w.get("sectors") != 2 \
            or w.get("sectors_done") != 2 \
            or rows[-1] != {"type": "end", "reason": "written"}:
        return f"written: exit {code} {w!r} {err!r}"
    lines = [r.get("line") for r in of_type(rows, "warning")]
    if "lockout-count" not in lines or "road-use" not in lines:
        return f"written: the confirmation's lines {lines!r}"
    journals = os.listdir(os.path.join(settings, "backups"))
    if [n for n in journals if n.endswith(".havnejournal")] == []:
        return f"written: no journal in the settings' backups {journals!r}"
    return None


def differential_case(c):
    code, rows, err = c.write("flash", ["--image", c.image, "--current",
                                        c.current])
    w = ended(rows)
    if code != 0 or w.get("end") != "written" or w.get("sectors") != 1:
        return f"differential: exit {code} {w!r} {err!r}"
    return None


def restore_case(c):
    code, rows, err = c.write("restore", [c.copy, "--image",
                                          sha_of(os.path.join(c.backups,
                                                              c.copy))])
    w = ended(rows)
    checks = [r.get("check") for r in of_type(rows, "warning")]
    lines = [r.get("line") for r in of_type(rows, "warning")]
    if code != 0 or w.get("end") != "written" or w.get("kind") != "restore" \
            or "copy_other_version" not in checks or "road-use" in lines \
            or "made by another version of the plugin" not in err:
        return f"restore: exit {code} {w!r} {checks!r} {lines!r} {err!r}"
    return None


def raw_case(c):
    code, rows, err = c.write("restore", ["--raw", c.raw, "--image",
                                          sha_of(c.raw)])
    errors = of_type(rows, "error")
    lines = [r.get("line") for r in of_type(rows, "warning")]
    if code != 3 or len(errors) != 1 or "raw image" not in \
            errors[0].get("detail", "") or of_type(rows, "write") \
            or "road-use" not in lines:
        return f"raw: exit {code} {rows!r} {err!r}"
    return None


def held_case(c):
    code, rows, err = c.write("flash", ["--image", c.image], flash="silent")
    w = ended(rows)
    if code != 5 or w.get("recovery") != "needed" \
            or "Recover the module" not in err or "writing" not in c.journal():
        return f"held: exit {code} {w!r} {err!r}"
    code, rows, err = c.write("flash", ["--image", c.image])
    recoveries = of_type(rows, "recovery")
    if code != 3 or len(recoveries) != 1 \
            or recoveries[0].get("state") != "needed" \
            or recoveries[0].get("ecu") != "0x7E8" or of_type(rows, "write") \
            or "havne-cli recover" not in err:
        return f"held, flashed again: exit {code} {rows!r} {err!r}"
    code, rows, err = c.write("recover", [])
    w = ended(rows)
    if code != 0 or w.get("kind") != "recover" or w.get("end") != \
            "recovered" or w.get("recovery") == "needed" \
            or len(of_type(rows, "recovery")) != 1:
        return f"recover: exit {code} {w!r} {err!r}"
    code, rows, err = c.write("recover", [])
    if code != 3 or "nothing to recover" not in \
            of_type(rows, "error")[0].get("detail", ""):
        return f"recover again: exit {code} {rows!r} {err!r}"
    return None


def cancel_case(c):
    slow = {"ECUIO_FAKE_PENDING": "1", "ECUIO_FAKE_REPLY_DELAY_MS": "300"}
    code, rows, err = c.write("flash", ["--image", c.image],
                              env_extra=dict(slow, HAVNE_CLI_DUMP_CANCEL_AT=
                                             "run"))
    w = ended(rows)
    if code != 4 or w.get("end") != "canceled" or w.get("recovery") != "none":
        return f"cancel before the floor: exit {code} {w!r} {err!r}"
    code, rows, err = c.write("flash", ["--image", c.image],
                              env_extra=dict(slow, HAVNE_CLI_DUMP_CANCEL_AT=
                                             "writing"))
    w = ended(rows)
    if code != 5 or w.get("end") != "recovery_needed" \
            or w.get("recovery") != "needed":
        return f"cancel past the floor: exit {code} {w!r} {err!r}"
    return None


def image_case(c):
    wrong = "0" * 64
    for command, extra in (("flash", ["--image", wrong]),
                           ("restore", [c.copy, "--image", wrong]),
                           ("restore", ["--raw", c.raw, "--image", wrong])):
        code, rows, err = c.write(command, extra)
        if code != 2 or rows or "nothing was asked of the module" not in err:
            return f"a wrong --image ({command}): exit {code} {rows!r} {err!r}"
    if sorted(os.listdir(c.backups)) != sorted([c.copy, c.current]):
        return f"a wrong --image left {os.listdir(c.backups)!r}"
    return None


CASES = {"written": written_case, "differential": differential_case,
         "restore": restore_case, "raw": raw_case, "held": held_case,
         "cancel": cancel_case, "image": image_case}


def main(argv):
    if len(argv) != 5 or argv[1] not in CASES:
        print("usage: cli_write.py " + "|".join(CASES) +
              " <havne-cli> <cli_write_fixture> <fake_j2534.dll>")
        return 2
    case, cli, writer, dll = argv[1:]
    with tempfile.TemporaryDirectory(prefix="havne-cli-write-") as d:
        why = CASES[case](Case(cli, writer, dll, d))
    if why:
        print(f"FAIL  {why}")
        return 1
    print(f"ok    {case}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
