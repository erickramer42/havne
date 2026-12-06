
import os
import stat
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True  # no __pycache__ beside the tests
import golden  # noqa: E402
from cli_kit import gave_up, run  # noqa: E402

IGNORED = {"core"}
OPTIONS = ["--year", "2019", "--name", "Example car",
           "--url", "https://example.org/obdb/Example-Car", "--commit", "0000000"]

def convert(cli, fixture, golden_lines, golden_file, rewrite):
    with tempfile.TemporaryDirectory(prefix="havne-cli-obdb-") as root:
        out = Path(root) / "converted.json"
        code, rows, err = run(cli, ["signals", "import", "obdb", fixture,
                                    "--out", str(out)] + OPTIONS)
        if code != 0:
            return gave_up(f"exit {code}\n{err}")
        left = sorted(p.name for p in Path(root).iterdir())
        if left != ["converted.json"]:
            return gave_up(f"the folder holds {left}, not the file alone")
        written = out.read_bytes()
        if rewrite:
            Path(golden_lines).write_text(golden.golden_text(rows, IGNORED),
                                          encoding="utf-8", newline="\n")
            Path(golden_file).write_bytes(written)
            print(f"ok    rewrote {golden_lines} and {golden_file}")
            return 0
        expected = golden.parse(Path(golden_lines).read_text(encoding="utf-8"),
                                golden_lines)
        if golden.report(golden.compare(rows, expected, IGNORED), golden_lines):
            return 1
        if b"\r" in written:
            return gave_up("the file written holds a CR")
        if written != Path(golden_file).read_bytes().replace(b"\r\n", b"\n"):
            return gave_up(f"the file written differs from {golden_file}"
                  " (rewrite it from this run with --update)")
        print(f"ok    the lines and the file match {golden_file}")
        return 0

def refused_out(cli, fixture, root, out, words, left):
    code, rows, err = run(cli, ["signals", "import", "obdb", fixture,
                                "--out", str(out)] + OPTIONS)
    if code != 1:
        print(f"FAIL  exit {code}, not 1\n{err}")
        return False
    last = rows[-1] if rows else {}
    if last.get("type") != "error":
        print(f"FAIL  the last line is {last}, not an error")
        return False
    detail = last.get("detail", "")
    if detail != "the converted file can't be written: " + words:
        print(f"FAIL  the error says {detail!r}")
        return False
    if root in detail or root.replace("\\", "/") in detail or root in err:
        print("FAIL  the error names the path")
        return False
    written = sorted(p for p in Path(root).rglob("*") if p not in left)
    if written:
        print(f"FAIL  something was written: {[p.name for p in written]}")
        return False
    return True

def unwritable(cli, fixture):
    with tempfile.TemporaryDirectory(prefix="havne-cli-obdb-") as root:
        if not refused_out(cli, fixture, root,
                           Path(root) / "missing" / "converted.json",
                           "there's no such folder", []):
            return 1
        folder = Path(root) / "a-folder.json"
        folder.mkdir()
        if not refused_out(cli, fixture, root, folder, "it's a folder", [folder]):
            return 1
        if sys.platform == "win32":
            locked = Path(root) / "locked.json"
            locked.write_bytes(b"the user's")
            os.chmod(locked, stat.S_IREAD)
            try:
                if not refused_out(cli, fixture, root, locked,
                                   "permission denied", [folder, locked]):
                    return 1
                if locked.read_bytes() != b"the user's":
                    return gave_up("the read-only file changed")
            finally:
                os.chmod(locked, stat.S_IREAD | stat.S_IWRITE)
        print("ok    an --out that can't be written says why and writes nothing")
        return 0

def main(argv):
    if len(argv) >= 6 and argv[1] == "convert":
        return convert(argv[2], argv[3], argv[4], argv[5], "--update" in argv[6:])
    if len(argv) == 4 and argv[1] == "unwritable":
        return unwritable(argv[2], argv[3])
    print(__doc__ or "usage: see the file's header")
    return 2

if __name__ == "__main__":
    sys.exit(main(sys.argv))
