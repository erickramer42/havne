import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tidy_ratchet_selftest import find_bash  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPTS = os.path.join(ROOT, "scripts")


def run(bash, cwd, env, *args):
    full = dict(os.environ, **env)
    r = subprocess.run([bash, *args], cwd=cwd, env=full, capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout, r.stderr


def git_repo(path):
    subprocess.run(["git", "init", "-q", path], check=True)
    subprocess.run(["git", "-C", path, "-c", "user.name=t", "-c", "user.email=t@t",
                    "commit", "-q", "--allow-empty", "-m", "a"], check=True)


def read_result(cwd):
    git_dir = subprocess.run(["git", "rev-parse", "--absolute-git-dir"],
                             cwd=cwd, capture_output=True, text=True, check=True).stdout.strip()
    path = os.path.join(git_dir, "havne", "verify-result")
    if not os.path.exists(path):
        return {}
    with open(path, encoding="utf-8") as f:
        return dict(line.rstrip("\n").split("=", 1) for line in f if "=" in line)


def turn_checks(bash, tmp):
    repo = os.path.join(tmp, "repo")
    git_repo(repo)
    turn_dir = os.path.join(tmp, "turn")
    env = {"VERIFY_TURN_DIR": turn_dir, "VERIFY_TURN_CLASS": "none", "VERIFY_TURN_NOERRDLG": "off",
           "VERIFY_TURN_PRIORITY": "0"}
    turn = os.path.join(SCRIPTS, "verify-turn.sh")
    out = []
    rc, _, _ = run(bash, repo, env, turn, "--run", "bash", "-c", "exit 3")
    res = read_result(repo)
    out.append(("--run passes the exit code on", rc, 3))
    out.append(("--run's result", (res.get("mode"), res.get("status"), res.get("rc")), ("run", "fail", "3")))
    out.append(("the lock is dropped", os.path.exists(os.path.join(turn_dir, "verify.lock")), False))
    out.append(("the queue is empty", os.listdir(os.path.join(turn_dir, "verify.queue")), []))
    lock = os.path.join(turn_dir, "verify.lock")
    os.makedirs(lock, exist_ok=True)
    with open(os.path.join(lock, "pid"), "w") as f:
        f.write("999999\n")
    rc, _, _ = run(bash, repo, env, turn, "--run", "true")
    out.append(("a dead holder's lock is taken over", (rc, read_result(repo).get("status")), (0, "ok")))
    run(bash, repo, env, turn, "--build-only", "--dry-run")
    res = read_result(repo)
    out.append(("--dry-run is no verify", (res.get("mode"), res.get("scoped")), ("dry-run", "1")))
    run(bash, repo, env, turn, "--build-only", "--no-devices")
    out.append(("--no-devices is scoped", read_result(repo).get("scoped"), "1"))
    rc, _, err = run(bash, repo, env, turn, "--run")
    out.append(("--run without a command", (rc, "needs a command" in err), (2, True)))
    rc, text, _ = run(bash, repo, env, turn, "--help")
    out.append(("--help", (rc, "verify-turn.sh" in text), (0, True)))
    return out


def out_dirs_checks(bash, tmp):
    repo = os.path.join(tmp, "repo")
    root = os.path.join(tmp, "temp")
    env = {"TMPDIR": root, "HAVNE_LOGS": ""}
    helper = os.path.join(SCRIPTS, "out_dirs.sh")
    old = os.path.join(root, "havne-logs", "old-tree")
    os.makedirs(old)
    month_ago = time.time() - 30 * 86400
    os.utime(old, (month_ago, month_ago))
    rc, text, _ = run(bash, repo, env, helper, "log", "verify")
    path = text.strip()
    out = [("log prints a folder that exists", (rc, os.path.isdir(path)), (0, True)),
           ("the log folder is under the temp root", os.path.basename(path), "verify"),
           ("an old tree's logs are pruned", os.path.exists(old), False)]
    rc, text, _ = run(bash, repo, {"HAVNE_LOGS": os.path.join(tmp, "ci")}, helper, "log", "cov")
    out.append(("HAVNE_LOGS names the folder", os.path.normcase(os.path.normpath(text.strip())),
                os.path.normcase(os.path.join(tmp, "ci", "cov"))))
    rc, text, _ = run(bash, repo, {}, helper, "state", "x")
    out.append(("state lives in the git dir", text.strip().replace("\\", "/").endswith(".git/havne/x"), True))
    rc, _, _ = run(bash, repo, {}, helper, "nonsense")
    out.append(("a bad call is a usage error", rc, 2))
    return out


def linux_turn_checks(bash, tmp):
    repo = os.path.join(tmp, "repo")
    script = os.path.join(SCRIPTS, "linux-turn.sh")
    env = {"HAVNE_LINUX_HOST": "", "HAVNE_LINUX_SYNC": ""}
    rc, text, _ = run(bash, repo, env, script, "--print", "--core", "--target", "a,b", "-R", "^X\\.")
    out = [("--print runs nothing", rc, 0),
           ("--print builds the targets", "cmake --build build-core -j 6 --target a --target b" in text, True),
           ("--print passes the ctest args", "-R \\^X\\\\." in text, True)]
    rc, _, err = run(bash, repo, env, script, "-R", "x")
    out.append(("no host is refused", (rc != 0, "HAVNE_LINUX_HOST" in err), (True, True)))
    return out


def msvc_env_checks(bash, tmp):
    if os.name != "nt":
        return []
    build = os.path.join(tmp, "vs", "VC", "Auxiliary", "Build")
    os.makedirs(build)
    with open(os.path.join(build, "vcvars64.bat"), "w", newline="") as f:
        f.write("@exit /b 1" + chr(13) + chr(10))
    rc, text, err = run(bash, tmp, {"HAVNE_VS_DIR": os.path.join(tmp, "vs")},
                        os.path.join(SCRIPTS, "msvc_env.sh"), "x64")
    return [("a failing vcvars is a failure", (rc != 0, text, "failed" in err), (True, "", True))]


def main():
    bash = find_bash()
    if not bash:
        print("turn scripts selftest: no bash, skipped")
        return 77
    with tempfile.TemporaryDirectory() as tmp:
        checks = turn_checks(bash, tmp) + out_dirs_checks(bash, tmp) + linux_turn_checks(bash, tmp) + msvc_env_checks(bash, tmp)
    rc, text, _ = run(bash, ROOT, {}, os.path.join(SCRIPTS, "hooks", "pre-push-selftest.sh"))
    checks.append(("pre-push-selftest.sh", (rc, "FAIL" in text), (0, False)))
    bad = [f"{name}: got {got!r}, want {want!r}" for name, got, want in checks if got != want]
    for b in bad:
        print("turn scripts selftest: " + b, file=sys.stderr)
    if not bad:
        print(f"turn scripts selftest: ok ({len(checks)} checks)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
