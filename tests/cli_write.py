import hashlib
import json
import os
import re
import signal
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from cli_kit import give_consent, of_type, rows_of, run_modes, run_text as run  # noqa: E402

FAKE_VIN = "ZZZFAKE11M0000001"


def sha_of(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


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


def word(w):
    if w and re.fullmatch(r"[A-Za-z0-9_./:@%+,=-]+", w):
        return w
    return f"'{w}'" if '"' in w else f'"{w}"'


def head(c, plugin=None):
    """The run's own arguments, as a held line names them"""
    return (f"{word(c.uri())} --plugin {word(plugin or c.plugin)} "
            f"--folder {word(c.backups)} --consent-store {word(c.store())} "
            f"--security-store {word(os.path.join(c.d, 'security.json'))} "
            "--vehicle bench --parked --yes")


def ended(rows):
    writes = of_type(rows, "write")
    return writes[0] if len(writes) == 1 else {}


def written_case(c):
    settings = os.path.join(c.d, "settings")
    code, rows, err = c.write("flash", ["--own-restore"],
                              folder=False,
                              env_extra={"HAVNE_SETTINGS_DIR": settings})
    w = ended(rows)
    if c.image not in err:
        return f"written: the implied image is not named {err!r}"
    if code != 0 or w.get("end") != "written" or w.get("kind") != "flash" \
            or w.get("recovery") != "none" or w.get("sectors") != 2 \
            or w.get("sectors_done") != 2 or w.get("verified") is not False \
            or rows[-1] != {"type": "end", "reason": "written"}:
        return f"written: exit {code} {w!r} {err!r}"
    lines = [r.get("line") for r in of_type(rows, "confirm")]
    checks = [r.get("check") for r in of_type(rows, "warning")]
    if "lockout-count" not in lines or "blurb-write" not in lines \
            or "own-restore" not in lines \
            or "own_restore" not in checks or "own_restore_file" in checks:
        return f"written: the warnings {lines!r} {checks!r}"
    if "Writing a module is at your own risk." not in err or "What this risks" in err:
        return f"written: the lines aren't all shown in full {err!r}"
    journals = os.listdir(os.path.join(settings, "backups"))
    if [n for n in journals if n.endswith(".havnejournal")] == []:
        return f"written: no journal in the settings' backups {journals!r}"
    return None


def surrogate_log(logs):
    text = ""
    for name in sorted(os.listdir(logs)):
        if name.startswith("ecuio-surrogate"):
            with open(os.path.join(logs, name), encoding="utf-8",
                      errors="replace") as f:
                text += f.read()
    return text


def image_of(path):
    with open(path, "rb") as f:
        return f.read()[128:128 + 8192]


def kept_memory(c, seed):
    path = os.path.join(c.d, "module.bin")
    with open(path, "wb") as f:
        f.write(bytes((i * seed + 3) & 0xFF for i in range(0x10000)))
    return {"ECUIO_FAKE_FLASH_MEMORY": path}


def chain_dump(c, folder, kept):
    dump = c.args("dump", ["--out", folder], folder=False, plugin=c.chain)
    dump.remove("--battery-support")
    code, out, err = run(c.cli, dump, c.env(env_extra=kept))
    dumps = of_type(rows_of(out), "dump")
    if (code != 0 or len(dumps) != 1 or dumps[0].get("end") != "saved"
            or dumps[0].get("verified") is not True):
        return None, f"exit {code} {dumps!r} {err!r}"
    return dumps[0], None


def chain_restore(c, folder, dump, env_extra):
    return c.write(
        "restore", [dump["name"], "--image", sha_of(dump["path"]),
                    "--operation", "flash-code", "--folder", folder],
        env_extra=env_extra, folder=False, plugin=c.chain)


def chain_start(c):
    give_consent(c.cli, c.chain, c.store())
    folder = os.path.join(c.d, "chain")
    os.makedirs(folder)
    kept = kept_memory(c, 5)
    first, why = chain_dump(c, folder, kept)
    return folder, kept, first, why


def chain_case(c):
    folder, kept, first, why = chain_start(c)
    if why:
        return f"chain, dump: {why}"
    if image_of(first["path"]) == image_of(os.path.join(c.backups,
                                                        c.current)):
        return "chain, dump: the copy isn't the kept module's code"
    kept_memory(c, 11)
    logs = os.path.join(c.d, "logs")
    os.makedirs(logs)
    code, rows, err = chain_restore(c, folder, first,
                                    dict(kept, TMP=logs, TEMP=logs))
    w = ended(rows)
    checks = [r.get("check") for r in of_type(rows, "warning")]
    lines = [r.get("line") for r in of_type(rows, "confirm")]
    closing = [x for x in surrogate_log(logs).splitlines()
               if "run closing" in x]
    if (code != 0 or w.get("end") != "written" or w.get("kind") != "restore"
            or w.get("sectors") != 2 or w.get("sectors_done") != 2
            or w.get("recovery") != "none" or "copy_other_version" in checks
            or "ident_matched" not in checks or "read_back" not in checks
            or w.get("verified") is not True or "written: every sector written and the module's check passed"
            not in err
            or "blurb-write" not in lines
            or len(closing) != 1
            or "7E8  14 FF FF FF  answered" not in closing[0]):
        return (f"chain, restore: exit {code} {w!r} {checks!r} {lines!r} "
                f"{closing!r} {err!r}")
    again, why = chain_dump(c, os.path.join(c.d, "again"), kept)
    if why:
        return f"chain, the dump after: {why}"
    if image_of(again["path"]) != image_of(first["path"]):
        return "chain: the module's code after the restore isn't the copy"
    return None


def corrupt_case(c):
    folder, kept, first, why = chain_start(c)
    if why:
        return f"corrupt, dump: {why}"
    code, rows, err = chain_restore(
        c, folder, first, dict(kept, ECUIO_FAKE_FLASH_CORRUPT="2"))
    w = ended(rows)
    if code != 5 or w.get("end") != "check_failed" \
            or w.get("recovery") != "needed":
        return f"corrupt, restore: exit {code} {w!r} {err!r}"
    again, why = chain_dump(c, os.path.join(c.d, "again"), kept)
    if why:
        return f"corrupt, the dump after: {why}"
    was, now = image_of(first["path"]), image_of(again["path"])
    differ = [i for i in range(len(was)) if was[i] != now[i]]
    if len(was) != len(now) or len(differ) != 1:
        return f"corrupt: the dump after differs at {differ[:8]!r}"
    return None


def journal_in(folder):
    names = [n for n in os.listdir(folder) if n.endswith(".havnejournal")]
    if len(names) != 1:
        return ""
    with open(os.path.join(folder, names[0])) as f:
        return f.read()


def unverified(c, why, env_extra, words):
    folder, kept, first, err = chain_start(c)
    if err:
        return f"{why}, dump: {err}"
    code, rows, err = chain_restore(c, folder, first,
                                    dict(kept, **env_extra))
    w = ended(rows)
    checks = [r.get("check") for r in of_type(rows, "warning")]
    if code != 5 or w.get("end") != "recovery_needed"             or w.get("recovery") != "needed" or "read_back" in checks             or w.get("verified") is not False             or words not in (w.get("words") or "")             or "writing" not in journal_in(folder):
        return f"{why}: exit {code} {w!r} {checks!r} {err!r}"
    code, rows, err = chain_restore(c, folder, first, kept)
    if code != 0 or ended(rows).get("end") != "recovered":
        return f"{why}, recover: exit {code} {ended(rows)!r} {err!r}"
    again, err = chain_dump(c, os.path.join(c.d, "again"), kept)
    if err or image_of(again["path"]) != image_of(first["path"]):
        return f"{why}: the module after the recovery isn't the copy {err!r}"
    return None


def read_back_case(c):
    return unverified(c, "read back, a corrupt block the check passes",
                      {"ECUIO_FAKE_FLASH_CORRUPT": "2,pass"},
                      "differs from the image at 00080400")


def read_silent_case(c):
    return unverified(c, "read back, a block unanswered",
                      {"ECUIO_FAKE_FLASH_READBACK": "silent"},
                      "couldn't be read back at 00080000")


def restore_case(c):
    why = chain_case(c)
    if why:
        return why
    code, rows, err = c.write("restore", [c.copy])
    w = ended(rows)
    checks = [r.get("check") for r in of_type(rows, "warning")]
    lines = [r.get("line") for r in of_type(rows, "confirm")]
    if code != 0 or w.get("end") != "written" or w.get("kind") != "restore" \
            or "copy_other_version" not in checks or "blurb-write" not in lines \
            or "made by another version of the plugin" not in err:
        return f"restore: exit {code} {w!r} {checks!r} {lines!r} {err!r}"
    return None


PACED = {"ECUIO_FAKE_PENDING": "1", "ECUIO_FAKE_REPLY_DELAY_MS": "300"}
SLOW = dict(PACED, ECUIO_FAKE_SLOW_UNTIL="3602")


def changed_file(c, command, extra):
    with tempfile.TemporaryFile() as err:
        p = subprocess.Popen([c.cli] + c.args(command, extra),
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=err, text=True, env=c.env(env_extra=PACED))
        rows = []
        for line in p.stdout:
            rows.append(json.loads(line))
            if rows[-1].get("type") == "session":
                with open(c.raw, "r+b") as f:
                    first = f.read(1)[0]
                    f.seek(0)
                    f.write(bytes([first ^ 0xFF]))
        code = p.wait(timeout=180)
        err.seek(0)
        return code, rows, err.read().decode("utf-8", "replace")


def raw_case(c):
    for command, extra, kind in (
            ("restore", ["--raw", c.raw], "restore_raw"),
            ("flash", ["--file", c.raw, "--own-restore", c.raw], "flash_file")):
        code, rows, err = c.write(command, extra + ["--image", sha_of(c.raw)])
        w = ended(rows)
        lines = [r.get("line") for r in of_type(rows, "confirm")]
        if code != 0 or w.get("end") != "written" or w.get("kind") != kind \
                or "own-file" not in lines or "blurb-write" not in lines:
            return f"{kind}: exit {code} {w!r} {lines!r} {err!r}"
    named = ["--file", c.raw, "--image", sha_of(c.raw)]
    code, rows, err = c.write("flash", named, flash="silent")
    if code != 5 or ended(rows).get("recovery") != "needed":
        return f"flash_file, held: exit {code} {ended(rows)!r} {err!r}"
    code, rows, err = c.write("flash", named)
    if code != 0 or ended(rows).get("end") != "recovered" \
            or "goes on as that unfinished flash's recovery" not in err:
        return f"flash_file, again: exit {code} {ended(rows)!r} {err!r}"
    for command, extra, words in (
            ("restore", ["--raw", c.raw], "changed after its --image"),
            ("flash", ["--file", c.raw], "the file --file names changed"),
            ("flash", ["--image", c.image, "--own-restore", c.raw],
             "your restore file changed")):
        named = [] if "--own-restore" in extra else ["--image", sha_of(c.raw)]
        code, rows, err = changed_file(c, command, extra + named)
        errors = of_type(rows, "error")
        if code != 3 or len(errors) != 1 or words not in \
                errors[0].get("detail", "") or of_type(rows, "write") \
                or of_type(rows, "confirm"):
            return f"{command}, changed: exit {code} {rows!r} {err!r}"
    return None


def recover_altered(c, path, kept, text, command="recover", extra=()):
    with open(path, "w") as f:
        f.write(text)
    code, rows, err = c.write(command, list(extra))
    with open(path, "w") as f:
        f.write(kept)
    return code, err


def recover_by_flash(c):
    """Where a recover can't go, the command named is a flash over it"""
    path = next(os.path.join(c.backups, n) for n in os.listdir(c.backups)
                if n.endswith(".havnejournal"))
    with open(path) as f:
        kept = f.read()
    other = re.sub(r'("plugin":\s*")([0-9a-f])',
                   lambda m: m.group(1) + ("1" if m.group(2) == "0" else "0"),
                   kept, count=1)
    code, err = recover_altered(c, path, kept, other)
    if other == kept or code == 0 \
            or "the flash was begun by another plugin" not in err \
            or f"driven: havne-cli flash {head(c)}\n" not in err \
            or "<uri>" in err \
            or err.count(f"havne-cli flash {head(c)}") != 1:
        return f"held, another plugin's recover: exit {code} {err!r}"
    bare = json.loads(kept)
    bare["sectors"] = []
    bare.pop("erased", None)
    code, err = recover_altered(c, path, kept, json.dumps(bare))
    if code == 0 or "names no sector" not in err \
            or f": havne-cli flash {head(c)}\n" not in err \
            or err.count(f"havne-cli flash {head(c)}") != 1:
        return f"held, a journal naming no sector: exit {code} {err!r}"
    return None


def held_case(c):
    own = ["--image", c.image, "--own-restore", c.raw]
    code, rows, err = c.write("flash", own, flash="silent")
    w = ended(rows)
    words = [r.get("words", "") for r in of_type(rows, "warning")
             if r.get("check") == "own_restore_file"]
    if code != 5 or w.get("recovery") != "needed" \
            or "don't start the engine: recover now" not in err or "writing" not in c.journal() \
            or words or err.count(head(c)) != 1:
        return f"held: exit {code} {w!r} {words!r} {err!r}"
    why = recover_by_flash(c)
    if why:
        return why
    code, rows, err = c.write("flash", own)
    recoveries = of_type(rows, "recovery")
    w = ended(rows)
    if code != 0 or len(recoveries) != 1 \
            or recoveries[0].get("state") != "needed" \
            or recoveries[0].get("ecu") != "0x7E8" \
            or "own_restore" not in recoveries[0].get("flags", []) \
            or recoveries[0].get("image") != sha_of(c.raw) \
            or w.get("kind") != "flash" or w.get("end") != "recovered" \
            or w.get("recovery") == "needed" or of_type(rows, "error") \
            or err.count("goes on as that unfinished flash's recovery") != 1 \
            or "to recover it" in err or "<uri>" in err \
            or "writing" in c.journal():
        return f"held, flashed again: exit {code} {rows!r} {err!r}"
    code, rows, err = c.write("recover", [])
    if code != 3 or "nothing to recover" not in \
            of_type(rows, "error")[0].get("detail", ""):
        return f"recover again: exit {code} {rows!r} {err!r}"
    return None


def wired_write(c, command, extra, flash="1", plugin=None, env_extra=None):
    logs = tempfile.mkdtemp(prefix="wire-", dir=c.d)
    code, rows, err = c.write(
        command, extra, flash=flash, plugin=plugin,
        env_extra={"ECUIO_SUR_LOG_FRAMES": "1", "TMP": logs, "TEMP": logs,
                   **(env_extra or {})})
    sent = [x.split(": ", 2)[2].split()[2:] for x in
            surrogate_log(logs).splitlines() if "OP_WRITE frame:" in x]
    return code, rows, err, [" ".join(f) for f in sent]


def kernel_write(c, command, extra, flash, plugin=None, env_extra=None):
    return wired_write(c, command, extra, flash, plugin or c.kernel,
                       {"ECUIO_FAKE_KERNEL": "1", **(env_extra or {})})


def first_at(sent, head):
    return next((i for i, f in enumerate(sent) if f.startswith(head)),
                len(sent))


def kernel_case(c):
    give_consent(c.cli, c.kernel, c.store())
    own = ["--image", plan_images(c, c.kernel, "flash-code")[-1],
           "--own-restore"]
    code, rows, err, sent = kernel_write(c, "flash", own, "helper,bare")
    w = ended(rows)
    if (code != 0 or w.get("end") != "written" or w.get("recovery") != "none"
            or w.get("sectors_done") != 2 or "07 DF 11 81" not in sent
            or "every sector written; the image wasn't read back" not in err):
        return f"kernel, written: exit {code} {w!r} {err!r}"
    code, rows, err, sent = kernel_write(c, "flash", own, "helper,bare,silent")
    w = ended(rows)
    past = sent[first_at(sent, "07 E0 31 01 FF 00"):]
    if (code != 5 or w.get("recovery") != "needed" or not past
            or "writing" not in c.journal()
            or any(f.split()[2] not in ("31", "34", "36", "37") for f in past)):
        return f"kernel, held: exit {code} {w!r} {past[-4:]!r} {err!r}"
    code, rows, err, sent = kernel_write(c, "recover", [], "helper,bare")
    if (code != 0 or ended(rows).get("end") != "recovered"
            or first_at(sent, "07 DF 10 82") > first_at(sent, "07 E0 10 02")):
        return f"kernel, recover: exit {code} {sent[:30]!r} {err!r}"
    return None


def keyoff_case(c):
    """A written kernel flash's ignition-off close: the question after the
    11 81, the 14 only after three unanswered 10 01 in a row, and no
    session change after it, the session's own end included"""
    give_consent(c.cli, c.kernel_close, c.store())
    own = ["--image", plan_images(c, c.kernel_close, "flash-code")[-1],
           "--own-restore"]
    keyoff = {"ECUIO_FAKE_KEY_OFF_MS": "300",
              "ECUIO_FAKE_RESET_SILENT_MS": "150"}
    why = keyed_off(*kernel_write(c, "flash", own, "helper,bare",
                                  plugin=c.kernel_close, env_extra=keyoff),
                    "written")
    if why:
        return why
    code, rows, err, _ = kernel_write(c, "flash", own, "helper,bare,silent",
                                      plugin=c.kernel_close)
    if code != 5 or ended(rows).get("recovery") != "needed":
        return f"key off, held: exit {code} {ended(rows)!r} {err!r}"
    return keyed_off(*kernel_write(c, "recover", [], "helper,bare",
                                   plugin=c.kernel_close, env_extra=keyoff),
                     "recovered")


def keyoff_flash(c, at):
    give_consent(c.cli, c.kernel_close, c.store())
    own = ["--image", plan_images(c, c.kernel_close, "flash-code")[-1],
           "--own-restore"]
    return kernel_write(
        c, "flash", own, "helper,bare", plugin=c.kernel_close,
        env_extra={"ECUIO_FAKE_KEY_OFF_MS": "3000",
                   "ECUIO_FAKE_RESET_SILENT_MS": "150",
                   "HAVNE_CLI_DUMP_CANCEL_AT": at,
                   **(dict(PACED, ECUIO_FAKE_SLOW_UNTIL="3602:2")
                      if at == "writing" else {})})


def keyoff_words_case(c):
    """Ctrl+C at the ignition-off question says the write is whole and
    journaled and ends the run written, with no clear sent (the frame log is
    the Windows surrogate's)"""
    code, rows, err, sent = keyoff_flash(c, "ignition_off")
    w = ended(rows)
    if (code != 0 or w.get("end") != "written"
            or w.get("recovery") != "none"
            or "stopping at the ignition-off question: the write is whole "
               "and journaled" not in err
            or "past the point of no return" in err
            or (os.name == "nt"
                and first_at(sent, "07 E0 14 FF FF FF") != len(sent))):
        return f"key off words: exit {code} {w!r} {err!r}"
    return None


def keyoff_unwritten_case(c):
    """A Ctrl+C before the erase and a second at the ignition-off question
    it leads to end with no clear sent, never saying the write is whole"""
    give_consent(c.cli, c.kernel_close, c.store())
    own = ["--image", plan_images(c, c.kernel_close, "flash-code")[-1],
           "--own-restore"]
    keyoff = {"ECUIO_FAKE_KEY_OFF_MS": "3000",
              "ECUIO_FAKE_RESET_SILENT_MS": "150"}
    code, rows, err, sent = kernel_write(
        c, "flash", own, "helper,bare", plugin=c.kernel_close,
        env_extra=dict(keyoff, **PACED,
                       HAVNE_CLI_DUMP_CANCEL_AT="unlocking,ignition_off"))
    w = ended(rows)
    if (code != 4 or w.get("end") != "canceled"
            or w.get("recovery") != "none" or "the write is whole" in err
            or (os.name == "nt"
                and first_at(sent, "07 E0 14 FF FF FF") != len(sent))):
        return f"key off, canceled twice: exit {code} {w!r} {err!r}"
    return None


def keyoff_past_case(c):
    """A Ctrl+C past the floor doesn't carry over to the question, said once
    with what Ctrl+C does there, then quiet, with no percent words, until the
    clear goes out"""
    code, rows, err, sent = keyoff_flash(c, "writing")
    after = err[err.find("turn the ignition off now"):]
    if (code != 0 or ended(rows).get("end") != "written"
            or "past the point of no return" not in err
            or "the write is whole and journaled" in err
            or "%," in after
            or after.count("turn the ignition off now") != 1
            or "Ctrl+C here asks to stop without that clear" not in after
            or first_at(sent, "07 E0 14 FF FF FF") == len(sent)):
        return f"key off, Ctrl+C while writing: exit {code} {err!r}"
    return None


def unread_case(c):
    """A held flash's journal is keyed by the VIN; a recovery in a new
    process that reads no VIN lists it as a candidate, and --journal picks
    it"""
    give_consent(c.cli, c.pinned, c.store())
    c.identify = "1"
    flash = ["--image", plan_images(c, c.pinned, "flash-code")[-1],
             "--own-restore"]
    code, rows, err = c.write("flash", flash, flash="silent", plugin=c.pinned)
    names = [n for n in os.listdir(c.backups) if n.endswith(".havnejournal")]
    if code != 5 or len(names) != 1 or names[0].count(".") != 2:
        return f"unread, held: exit {code} {names!r} {err!r}"
    boot = "1,boot,bootid"
    unread = {"ECUIO_FAKE_NO_VIN": "1"}
    code, rows, err = c.write("recover", [], flash=boot, plugin=c.pinned,
                              env_extra=unread)
    listed = [(k.get("journal"), k.get("state"))
              for k in of_type(rows, "candidate")]
    if code != 3 or listed != [(names[0], "needed")] \
            or "nothing to recover" in err \
            or f"recover {head(c, c.pinned)} --journal {names[0]}" not in err:
        return f"unread, recover: exit {code} {rows!r} {err!r}"
    code, rows, err = c.write("recover", ["--journal", "x" + names[0]],
                              flash=boot, plugin=c.pinned, env_extra=unread)
    if code != 3 or of_type(rows, "confirm") \
            or len(of_type(rows, "candidate")) != 1:
        return f"unread, a wrong name: exit {code} {rows!r} {err!r}"
    path = os.path.join(c.backups, names[0])
    with open(path) as f:
        kept = f.read()
    other = re.sub(r'("hex": ")([0-9A-Fa-f])',
                   lambda m: m.group(1) + ("1" if m.group(2) == "0" else "0"),
                   kept)
    with open(path, "w") as f:
        f.write(other)
    code, rows, err = c.write("recover", ["--journal", names[0]], flash=boot,
                              plugin=c.pinned, env_extra=unread)
    after = c.journal()
    with open(path, "w") as f:
        f.write(kept)
    if other == kept or code != 4 \
            or ended(rows).get("end") != "identity_unmatched" \
            or f"{head(c, c.pinned)} --journal {names[0]}" in err \
            or "writing" not in after:
        return f"unread, unmatched: exit {code} {ended(rows)!r} {err!r}"
    code, rows, err = c.write("recover", ["--journal", names[0]],
                              flash=boot + ",silent", plugin=c.pinned,
                              env_extra=unread)
    w = ended(rows)
    if code != 5 or w.get("end") != "recovery_needed" \
            or w.get("recovery") != "needed" \
            or f"--journal {names[0]}" not in err \
            or "writing" not in c.journal():
        return f"unread, held again: exit {code} {w!r} {err!r}"
    code, rows, err = c.write("recover", ["--journal", names[0], "--same-car"],
                              flash="1,boot", plugin=c.pinned, env_extra=unread)
    if code != 0 or ended(rows).get("end") != "recovered" \
            or "compare them with the module's label" not in err \
            or "writing" in c.journal():
        return f"unread, picked on the word: exit {code} {ended(rows)!r} {err!r}"
    return None


def unpinned_case(c):
    """A candidate whose journal pins no id is refused with nothing sent and
    the command with --same-car named; --same-car shows the journal's label
    numbers and recovers every sector"""
    c.identify = "1"
    own = ["--image", c.image, "--own-restore", c.raw]
    code, rows, err = c.write("flash", own, flash="silent")
    names = [n for n in os.listdir(c.backups) if n.endswith(".havnejournal")]
    if code != 5 or len(names) != 1:
        return f"unpinned, held: exit {code} {names!r} {err!r}"
    unread = {"ECUIO_FAKE_NO_VIN": "1"}
    code, rows, err = c.write("recover", ["--journal", names[0]], flash="1",
                              env_extra=unread)
    if code == 0 or ended(rows) \
            or "nothing was sent" not in err \
            or f"recover {head(c)} --journal {names[0]} --same-car" \
            not in err \
            or "writing" not in c.journal():
        return f"unpinned, no word: exit {code} {rows!r} {err!r}"
    code, rows, err = c.write("recover", ["--journal", names[0], "--same-car"],
                              flash="1", env_extra=unread)
    if code != 0 or ended(rows).get("end") != "recovered" \
            or "compare them with the module's label" not in err \
            or "you confirm this is the car the flash began on" not in err \
            or "writing" in c.journal():
        return f"unpinned, on the word: exit {code} {ended(rows)!r} {err!r}"
    return None


def same_car_case(c):
    """Once the VIN is read, --same-car (shown among the confirm lines) takes
    the ids of a journal begun with it unread, for flash and recover, on a
    bootloader that answers none; a copy's restore refuses it"""
    c.identify = "1"
    own = ["--image", c.image, "--own-restore", c.raw]
    unread = {"ECUIO_FAKE_NO_VIN": "1"}
    asserted = "you confirm this is the car the flash began on"
    for command, extra in (("flash", own), ("recover", [])):
        for n in os.listdir(c.backups):
            if n.endswith(".havnejournal"):
                os.remove(os.path.join(c.backups, n))
        code, rows, err = c.write("flash", own, flash="silent", env_extra=unread)
        if code != 5 or "writing" not in c.journal():
            return f"same car, held for {command}: exit {code} {err!r}"
        code, rows, err = c.write(command, extra + ["--same-car"], flash="1,boot")
        if code != 0 or ended(rows).get("end") != "recovered" \
                or asserted not in err or "writing" in c.journal():
            return f"same car, {command}: exit {code} {ended(rows)!r} {err!r}"
    code, rows, err = c.write("restore", [c.copy, "--same-car"])
    if code == 0 or "the car is confirmed only for a flash or a recovery" not in err:
        return f"same car, a copy's restore: exit {code} {err!r}"
    return None


def keyed_off(code, rows, err, sent, end):
    w = ended(rows)
    reset = first_at(sent, "07 DF 11 81")
    clear = first_at(sent, "07 E0 14 FF FF FF")
    polls = [f for f in sent[reset:clear] if f == "07 E0 10 01"]
    after = [f for f in sent[clear + 1:] if f.startswith("07 E0 10 ")]
    if (code != 0 or w.get("end") != end or clear == len(sent)
            or reset > clear or len(polls) < 3
            or after
            or "ignition_off" not in [p["phase"] for p in of_type(rows, "phase")]
            or err.count("turn the ignition off now") != 1):
        return f"key off, {end}: exit {code} {w!r} {sent[-6:]!r} {err!r}"
    return None


def restored_case(c):
    copy = ["--image", sha_of(os.path.join(c.backups, c.copy))]
    code, rows, err = c.write("restore", [c.copy] + copy, flash="silent")
    if code != 5 or ended(rows).get("recovery") != "needed" \
            or f"havne-cli restore {head(c)} {c.copy} --image" not in err \
            or err.count(head(c)) != 1:
        return f"restored: exit {code} {rows!r} {err!r}"
    path = next(os.path.join(c.backups, n) for n in os.listdir(c.backups)
                if n.endswith(".havnejournal"))
    with open(path) as f:
        kept = f.read()
    other = re.sub(r'("plugin":\s*")([0-9a-f])',
                   lambda m: m.group(1) + ("1" if m.group(2) == "0" else "0"),
                   kept, count=1)
    code, err = recover_altered(c, path, kept, other, "restore", [c.copy] + copy)
    if other == kept or code == 0 \
            or "the flash was begun by another plugin" not in err \
            or f"driven: havne-cli flash {head(c)} --file <your file> " \
               "--image <its SHA-256>\n" not in err:
        return f"restored, another plugin's journal: exit {code} {err!r}"
    code, rows, err = c.write("restore", [c.current, "--image",
                                          sha_of(os.path.join(c.backups,
                                                              c.current))])
    w = ended(rows)
    if code != 0 or w.get("kind") != "restore" or w.get("end") != \
            "recovered" or w.get("recovery") == "needed" \
            or "recovered: every sector written" not in err:
        return f"restored, another copy: exit {code} {w!r} {err!r}"
    return None


def cancel_case(c):
    flash = ["--image", c.image, "--own-restore"]
    for at, words in (("start", "before the run began"), ("run", "")):
        code, rows, err = c.write("flash", flash, env_extra=dict(
            SLOW, HAVNE_CLI_DUMP_CANCEL_AT=at))
        w = ended(rows)
        if code != 4 or w.get("end") != "canceled" \
                or w.get("recovery") != "none" \
                or words not in (w.get("words") or ""):
            return f"cancel at {at}: exit {code} {w!r} {err!r}"
        if (at == "run") == ("Ctrl+C stops the run until the module's erase "
                             "begins" not in err) or "don't interrupt" in err:
            return f"cancel at {at}: the run's start words {err!r}"
    code, rows, err = c.write("flash", flash, env_extra=dict(
        SLOW, HAVNE_CLI_DUMP_CANCEL_AT="erasing"))
    w = ended(rows)
    if (code, w.get("end")) not in ((4, "canceled"), (0, "written")) \
            or w.get("recovery") != "none":
        return f"cancel at erasing: exit {code} {w!r} {err!r}"
    code, rows, err = c.write("flash", flash, env_extra=dict(
        SLOW, HAVNE_CLI_DUMP_CANCEL_AT="writing"))
    w = ended(rows)
    start = err.find("Ctrl+C stops the run until the module's erase begins")
    if code != 0 or w.get("end") != "written" or w.get("recovery") != "none" \
            or "past the point of no return: the write runs to its end" \
            not in err or start < 0 \
            or err.count("the erase begins: don't interrupt") != 1 \
            or err.find("the erase begins: don't interrupt") < start:
        return f"cancel past the floor: exit {code} {w!r} {err!r}"
    return None


def hangup_case(c):
    flash = ["--image", c.image, "--own-restore"]
    for sent in (signal.SIGHUP, signal.SIGQUIT):
        for at, end, exit_code in (("unlocking", "canceled", 4),
                                   ("writing", "written", 0)):
            p = subprocess.Popen([c.cli] + c.args("flash", flash),
                                 stdout=subprocess.PIPE,
                                 stderr=subprocess.PIPE,
                                 stdin=subprocess.DEVNULL,
                                 env=c.env(env_extra=SLOW))
            seen = []
            for raw in p.stdout:
                seen.append(raw)
                if f'"type":"phase","phase":"{at}"'.encode() in raw:
                    p.send_signal(sent)
                    break
            rest, err = p.communicate(timeout=600)
            w = ended(rows_of((b"".join(seen) + rest).decode()))
            held = b"past the point of no return" in err
            if p.returncode != exit_code or w.get("end") != end \
                    or w.get("recovery") != "none" or held != (end == "written"):
                return (f"{sent.name} at {at}: exit {p.returncode} {w!r} "
                        f"{err!r}")
    return None


def check_case(c):
    code, rows, err = c.write("flash", ["--image", c.image, "--own-restore"],
                              flash="check")
    w = ended(rows)
    if code != 5 or w.get("end") != "check_failed" \
            or w.get("recovery") != "needed":
        return f"check: exit {code} {w!r} {err!r}"
    code, rows, err = c.write("recover", [])
    if code != 0 or ended(rows).get("end") != "recovered":
        return f"check, recover: exit {code} {ended(rows)!r} {err!r}"
    return None


def points_case(c):
    """An erase refused and a 37 left at 78 hold the module; the next
    flash recovers it whole, or the recovery does"""
    flash = ["--image", c.image, "--own-restore"]
    kept = kept_memory(c, 7)
    for at, spec, knob in (("erase", "erase", {}),
                           ("37", "1", {"ECUIO_FAKE_HELD_SERVICE": "37"})):
        code, rows, err = c.write("flash", flash, flash=spec,
                                  env_extra=dict(kept, **knob))
        w = ended(rows)
        if code != 5 or w.get("recovery") != "needed" \
                or "writing" not in c.journal():
            return f"{at}: exit {code} {w!r} {err!r}"
        again = "flash" if at == "erase" else "recover"
        code, rows, err = c.write(again, flash if at == "erase" else [],
                                  env_extra=kept)
        lines = [r.get("line") for r in of_type(rows, "confirm")]
        if code != 0 or ended(rows).get("end") != "recovered" \
                or "writing" in c.journal() \
                or ("recovery" in lines) != (again == "recover"):
            return f"{at}, {again}: exit {code} {ended(rows)!r} {lines!r} " \
                f"{err!r}"
    return None


def vin_case(c):
    """With identification on, a held flash's journal is keyed by the fake's
    VIN and the next flash recovers it by that VIN"""
    c.identify = "1"
    flash = ["--image", c.image, "--own-restore"]
    key = "000007E8." + hashlib.sha256(FAKE_VIN.encode()).hexdigest()[:16] \
        + ".havnejournal"
    code, rows, err = c.write("flash", flash, flash="silent")
    names = [n for n in os.listdir(c.backups) if n.endswith(".havnejournal")]
    if code != 5 or ended(rows).get("recovery") != "needed" or names != [key]:
        return f"vin: exit {code} {names!r} {err!r}"
    code, rows, err = c.write("flash", flash)
    if code != 0 or len(of_type(rows, "recovery")) != 1 \
            or ended(rows).get("end") != "recovered" \
            or "writing" in c.journal():
        return f"vin, flashed again: exit {code} {rows!r} {err!r}"
    return None


def plans_case(c):
    code, rows, err = c.write("recover", [], plugin=c.plans)
    errors = of_type(rows, "error")
    if code != 3 or len(errors) != 1 or "nothing to recover" not in \
            errors[0].get("detail", "") or "invalid argument" in err:
        return f"plans: exit {code} {rows!r} {err!r}"
    return None


def refusals_case(c):
    """Refused before connecting: a dump names a flash plan or the plugin
    has no dump plan; --keep-codes on a plan whose own close clears"""
    for plugin, extra, words in (
            (c.chain, ["--operation", "flash-code"],
             "plan 'flash-code' is a flash"),
            (c.plugin, [], "declares no dump plan")):
        dump = c.args("dump", extra + ["--out", c.d], folder=False,
                      plugin=plugin)
        dump.remove("--battery-support")
        code, out, err = run(c.cli, dump, c.env())
        if code != 2 or out.strip() or words not in err:
            return f"refusals, dump {extra!r}: exit {code} {out!r} {err!r}"
    give_consent(c.cli, c.kernel_close, c.store())
    code, rows, err = c.write("flash", ["--image", plan_images(
        c, c.kernel_close, "flash-code")[-1], "--keep-codes"],
        plugin=c.kernel_close)
    if code != 2 or rows or "--keep-codes can't keep them" not in err:
        return f"refusals, a plan that clears: exit {code} {rows!r} {err!r}"
    sha = ["--image", sha_of(c.raw)]
    for command, extra, words in (
            ("flash", ["--file", c.raw], "flash --file needs the file's SHA-256"),
            ("flash", ["--raw", c.raw] + sha, "flash names your file with --file"),
            ("restore", ["--file", c.raw] + sha, "--file is flash's")):
        code, rows, err = c.write(command, extra)
        if code != 2 or rows or words not in err:
            return f"refusals, {command} {extra!r}: exit {code} {rows!r} {err!r}"
    return None


def codes_case(c):
    """A write clears a module where it set a code, once, with no confirm
    line of its own; one with no caused code, or --keep-codes, sends none"""
    for extra, mode, clears in (([], "caused", 1), ([], "normal", 0),
                                (["--keep-codes"], "caused", 0)):
        code, rows, err, sent = wired_write(
            c, "flash", ["--image", c.image, "--own-restore"] + extra,
            env_extra={"ECUIO_FAKE_MODULE_CODES": mode})
        lines = [r.get("line") for r in of_type(rows, "confirm")]
        cleared = sum(f.startswith("07 E0 14 FF FF FF") for f in sent)
        if code != 0 or ended(rows).get("end") != "written" \
                or "clear-caused" in lines or cleared != clears:
            return f"codes {extra!r}: exit {code} {lines!r} {sent[-6:]!r} " \
                f"{err!r}"
    return None


def plan_images(c, plugin, plan):
    _, out, _ = run(c.cli, ["plugins", "check", plugin])
    return [s.get("sha256") for p in of_type(rows_of(out), "operation")
            if p.get("id") == plan for s in p.get("steps", [])]


def image_case(c):
    wrong = "0" * 64
    asked = "nothing was asked of the module"
    missing = os.path.join(c.d, "missing.bin")
    two = plan_images(c, c.plans, "flash-code")
    for command, extra, words, plugin in (
            ("flash", ["--image", wrong, "--own-restore"], asked, None),
            ("restore", [c.copy, "--image", wrong], asked, None),
            ("restore", ["--raw", c.raw, "--image", wrong], asked, None),
            ("restore", ["--raw", missing, "--image", wrong], "havne-cli: ",
             None),
            ("flash", ["--image", c.image, "--own-restore", missing],
             "your restore file", None),
            ("flash", ["--image", c.image, "--own-restore", c.d],
             "your restore file", None),
            ("flash", ["--operation", "flash-code", "--own-restore"],
             "the plan writes several images", c.plans),
            ("flash", ["--operation", "flash-code", "--image", two[0],
                       "--own-restore"], "the plan writes 2 images", c.plans)):
        code, rows, err = c.write(command, extra, plugin=plugin)
        if code != 2 or rows or words not in err or len(two) != 2:
            return f"a wrong image ({command} {extra!r}): exit {code} " \
                f"{rows!r} {err!r}"
    if sorted(os.listdir(c.backups)) != sorted([c.copy, c.current]):
        return f"a wrong --image left {os.listdir(c.backups)!r}"
    return None


def clear_case(c):
    settings = os.path.join(c.d, "settings")
    home = {"HAVNE_SETTINGS_DIR": settings}
    code, rows, err = c.write("flash", ["--image", c.image, "--own-restore"],
                              flash="silent", folder=False, env_extra=home)
    journals = [n for n in os.listdir(os.path.join(settings, "backups"))
                if n.endswith(".havnejournal")]
    if code != 5 or len(journals) != 1 or "havne-cli recover" not in err:
        return f"clear: the held flash: exit {code} {journals!r} {err!r}"
    uri = f"j2534://{c.dll}?identify=0"
    clean = {"HAVNE_SETTINGS_DIR": os.path.join(c.d, "settings-clean")}
    code, out, err = run(c.cli, ["clear", uri, "--yes"], c.env(env_extra=clean))
    cleared = [r.get("outcome") for r in of_type(rows_of(out), "clear")]
    if code != 0 or cleared != ["cleared"]:
        return f"clear, no journal: exit {code} {out!r} {err!r}"
    code, out, err = run(c.cli, ["clear", uri, "--yes"], c.env(env_extra=home))
    outcomes = [r.get("outcome") for r in of_type(rows_of(out), "clear")]
    if code != 0 or outcomes != ["cleared"] \
            or "0x7E8: a flash of this module didn't finish" not in err \
            or "havne-cli recover" not in err:
        return f"clear, an unfinished flash's notice: exit {code} {out!r} " \
            f"{err!r}"
    return None


def reads_case(c):
    env = c.env()
    for name in ("HAVNE_SETTINGS_DIR", "APPDATA", "HOME", "XDG_DATA_HOME"):
        env.pop(name, None)
    plain = f"j2534://{c.dll}?identify=0"
    code, out, err = run(c.cli, ["stream", plain, "--seconds", "1"], env)
    if code != 0 or of_type(rows_of(out), "error") or \
            "no flash journal was checked" not in err:
        return f"reads: a read with no settings folder: {code} {err!r}"
    code, out, err = run(c.cli, ["clear", plain, "--yes"], env)
    cleared = [r.get("outcome") for r in of_type(rows_of(out), "clear")]
    if code != 0 or cleared != ["cleared"] \
            or "no flash journal was checked" not in err:
        return f"reads: a clear with no settings folder: {code} {err!r}"
    bare = os.path.join(c.d, "settings-bare")
    os.makedirs(bare)
    code, out, err = run(c.cli, ["clear", plain, "--yes"],
                         c.env(env_extra={"HAVNE_SETTINGS_DIR": bare}))
    if code != 0 or os.path.exists(os.path.join(bare, "backups")):
        return f"reads: a clear made the backups folder: {code} {err!r}"
    code, rows, err = c.write("flash", ["--image", c.image])
    if ended(rows).get("end") != "written" or any(
            r.get("check") == "own_restore" for r in of_type(rows, "warning")):
        return f"reads: a flash without the word: {code} {err!r}"
    return None


CASES = {"written": written_case,
         "restore": restore_case, "corrupt": corrupt_case,
         "read_back": read_back_case, "read_silent": read_silent_case, "raw": raw_case, "held": held_case,
         "same_car": same_car_case,
         "restored": restored_case, "cancel": cancel_case,
         "hangup": hangup_case,
         "check": check_case, "plans": plans_case, "image": image_case,
         "clear": clear_case, "reads": reads_case, "kernel": kernel_case,
         "keyoff": keyoff_case, "points": points_case,
         "vin": vin_case, "keyoff_words": keyoff_words_case,
         "keyoff_past": keyoff_past_case,
         "keyoff_unwritten": keyoff_unwritten_case, "unread": unread_case,
         "unpinned": unpinned_case,
         "codes": codes_case, "refusals": refusals_case}


def one_mode(case, cli, writer, dll):
    with tempfile.TemporaryDirectory(prefix="havne-cli-write-") as d:
        return CASES[case](Case(cli, writer, dll, d))


def check_groups(groups):
    seen = {}
    for i, group in enumerate(groups, 1):
        for name in group.split(","):
            seen.setdefault(name, []).append(i)
    bad = [f"{n}: in no case" for n in CASES if n not in seen]
    bad += [f"{n}: in cases {v}" for n, v in seen.items() if len(v) > 1]
    bad += [f"{n}: not a mode" for n in seen if n not in CASES]
    for line in bad:
        print("FAIL  " + line)
    return 1 if bad else 0


def main(argv):
    if len(argv) > 2 and argv[1] == "--groups":
        return check_groups(argv[2:])
    if len(argv) != 5:
        print("usage: cli_write.py <mode>[,<mode>...] <havne-cli> "
              "<cli_write_fixture> <fake_j2534.dll>; modes: " + ",".join(CASES))
        return 2
    spec, cli, writer, dll = argv[1:]
    return run_modes({n: (lambda n=n: one_mode(n, cli, writer, dll))
                      for n in CASES}, spec)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
