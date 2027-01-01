import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOTS = ("core/", "cli/", "app/", "surrogate/", "tests/")
NATIVE = (".cpp", ".h", ".hpp", ".c", ".cmake")
BIN_DIR = "build/tests/Release"


def is_source(rel):
    if not rel.startswith(ROOTS):
        return False
    name = rel.rsplit("/", 1)[-1]
    return rel.endswith(NATIVE) or name == "CMakeLists.txt" or (rel.startswith("app/") and rel.endswith(".qml"))


def sources(tree):
    out = subprocess.run(["git", "-C", str(tree), "ls-files", "-z", "-co", "--exclude-standard"],
                         capture_output=True, text=True, check=True, stdin=subprocess.DEVNULL).stdout
    return [r for r in out.split("\0") if r and is_source(r) and (tree / r).is_file()]


def stale(tree, files=None):
    tree = Path(tree)
    bins = {p.stem: p for p in (tree / BIN_DIR).glob("*.exe")}
    if not bins:
        return [f"{BIN_DIR} has no test binaries: build first"]
    files = sources(tree) if files is None else files
    newest_bin = max(p.stat().st_mtime for p in bins.values())
    found, newest = [], None
    for rel in sorted(files):
        mt = (tree / rel).stat().st_mtime
        stem = rel.rsplit("/", 1)[-1].rsplit(".", 1)[0]
        if rel.startswith("tests/") and stem in bins and bins[stem].stat().st_mtime < mt:
            found.append(f"{stem}.exe is older than {rel}")
        elif mt > newest_bin and (newest is None or mt > newest[0]):
            newest = (mt, rel)
    if newest:
        found.append(f"every target is older than {newest[1]}")
    return found


def selftest():
    saved = {k: os.environ.pop(k) for k in [k for k in os.environ if k.startswith("GIT_")]}
    try:
        return selftest_run()
    finally:
        os.environ.update(saved)


def selftest_run():
    with tempfile.TemporaryDirectory() as d:
        t = Path(d)
        subprocess.run(["git", "-C", d, "init", "-q"], check=True, stdin=subprocess.DEVNULL)
        (t / BIN_DIR).mkdir(parents=True)
        (t / "tests").mkdir()
        (t / "core").mkdir()
        for rel in ("tests/a_test.cpp", "tests/b_test.cpp", "core/x.cpp", "docs.md"):
            (t / rel).write_text("x")
            os.utime(t / rel, (1000, 1000))
        assert stale(t)[0].endswith("build first")
        for n in ("a_test", "b_test"):
            (t / BIN_DIR / (n + ".exe")).write_text("x")
            os.utime(t / BIN_DIR / (n + ".exe"), (2000, 2000))
        assert stale(t) == [], stale(t)
        os.utime(t / "tests/a_test.cpp", (3000, 3000))
        assert stale(t) == ["a_test.exe is older than tests/a_test.cpp"], stale(t)
        os.utime(t / "tests/a_test.cpp", (1000, 1000))
        os.utime(t / "core/x.cpp", (3000, 3000))
        assert stale(t) == ["every target is older than core/x.cpp"], stale(t)
        os.utime(t / "core/x.cpp", (1000, 1000))
        os.utime(t / "docs.md", (3000, 3000))
        assert stale(t) == [], "a doc is not a source"
    print("stale_check selftest: ok")
    return 0


def main(argv):
    if argv[1:] == ["selftest"]:
        return selftest()
    tree = Path(argv[1] if len(argv) > 1 else ".").resolve()
    found = stale(tree)
    for line in found[:5]:
        print("verify-turn: stale build: " + line, file=sys.stderr)
    if len(found) > 5:
        print(f"verify-turn: stale build: and {len(found) - 5} more", file=sys.stderr)
    if found:
        print("verify-turn: build first (verify-turn.sh --build-only), or VERIFY_TURN_STALE_OK=1 to run anyway",
              file=sys.stderr)
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
