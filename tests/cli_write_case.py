import json
import os
import re
import subprocess
import sys

sys.dont_write_bytecode = True
from cli_kit import give_consent, of_type, rows_of, run_text as run  # noqa: E402


class Case:
    def __init__(self, cli, writer, dll, d):
        self.cli, self.dll, self.d = cli, dll, d
        self.identify = "0"
        self.plugin = os.path.join(d, "flash.json")
        self.backups = os.path.join(d, "backups")
        self.raw = os.path.join(d, "image.bin")
        self.plans = os.path.join(d, "plans.json")
        self.chain = os.path.join(d, "chain.json")
        self.kernel = os.path.join(d, "kernel.json")
        self.kernel_close = os.path.join(d, "kernel-close.json")
        self.pinned = os.path.join(d, "pinned.json")
        os.makedirs(self.backups)
        done = subprocess.run([writer, self.plugin, self.backups, self.raw,
                               self.plans, self.chain, self.kernel,
                               self.kernel_close, self.pinned],
                              capture_output=True,
                              text=True)
        if done.returncode != 0:
            raise SystemExit(f"FAIL  the fixture writer: {done.stderr!r}")
        names = json.loads(done.stdout)
        self.copy, self.current = names["copy"], names["current"]
        give_consent(cli, self.plugin, self.store())
        give_consent(cli, self.plans, self.store())
        code, out, err = run(cli, ["plugins", "check", self.plugin])
        steps = [s for p in of_type(rows_of(out), "operation")
                 for s in p.get("steps", [])]
        if code != 0 or len(steps) != 1 or len(steps[0].get("sha256", "")) \
                != 64:
            raise SystemExit(f"FAIL  plugins check: {code} {steps!r} {err!r}")
        self.image = steps[0]["sha256"]

    def store(self):
        return os.path.join(self.d, "consent.json")

    def uri(self):
        return (f"j2534://{self.dll}?profile=plugin.talker.base"
                f"&identify={self.identify}&diagnose=0")

    def args(self, command, extra, folder=True, plugin=None):
        args = [command, self.uri(), "--plugin", plugin or self.plugin,
                "--consent-store", self.store(),
                "--security-store", os.path.join(self.d, "security.json"),
                "--vehicle", "bench", "--parked", "--battery-support",
                "--yes"]
        return args + (["--folder", self.backups] if folder else []) + \
            list(extra)

    def env(self, flash="1", env_extra=None):
        env = {k: v for k, v in os.environ.items()
               if not k.startswith("ECUIO_FAKE_")
               and k != "HAVNE_CLI_DUMP_CANCEL_AT"}
        env.update({"ECUIO_FAKE_ENGINE_OFF": "1", "ECUIO_FAKE_FLASH": flash})
        env.update(env_extra or {})
        return env

    def write(self, command, extra, flash="1", env_extra=None, folder=True,
              plugin=None):
        code, out, err = run(self.cli, self.args(command, extra, folder,
                                                 plugin),
                             self.env(flash, env_extra))
        return code, rows_of(out), err

    def journal(self):
        names = [n for n in os.listdir(self.backups)
                 if n.endswith(".havnejournal")]
        if len(names) != 1:
            return ""
        with open(os.path.join(self.backups, names[0])) as f:
            return f.read()


def word(w, windows=os.name == "nt"):
    if windows:
        if w and re.fullmatch(r"[A-Za-z0-9_./:\\+=-]+", w):
            return w
        if re.search(r"[%$`]", w):
            return None
        quoted = re.sub(r'(\\*)("|$)', lambda m: m.group(1) * 2 +
                        ('\\"' if m.group(2) else ""), w)
        return f'"{quoted}"'
    if w and re.fullmatch(r"[A-Za-z0-9_./:@%+,=-]+", w):
        return w
    return "'" + w.replace("'", "'\\''") + "'"


def head(c, plugin=None):
    """The run's own arguments, as a held line names them"""
    return (f"{word(c.uri())} --plugin {word(plugin or c.plugin)} "
            f"--folder {word(c.backups)} --consent-store {word(c.store())} "
            f"--security-store {word(os.path.join(c.d, 'security.json'))} "
            "--vehicle bench --parked --battery-support --yes")
