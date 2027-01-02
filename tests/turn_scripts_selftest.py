import json
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tidy_ratchet_selftest import find_bash  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPTS = os.path.join(ROOT, "scripts")

FAKE = """import json, os, sys
with open(os.environ["FAKE_LOG"] + ".env", "a") as f:
    f.write(json.dumps([os.environ.get(k) for k in ("_CL_", "MSBUILDDISABLENODEREUSE", "HAVNE_VERIFY_JOBS")]) + chr(10))
with open(os.environ["FAKE_LOG"], "a") as f:
    f.write(json.dumps(sys.argv[1:]) + chr(10))
if "--result" in sys.argv:
    with open(sys.argv[sys.argv.index("--result") + 1], "w") as f:
        f.write("sha=x" + chr(10) + "mode=split" + chr(10) + "status=ok" + chr(10))
sys.exit(int(os.environ.get("FAKE_RC", "0")))
"""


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


def fake_tools(tmp):
    root = os.path.join(tmp, "llmorc")
    os.makedirs(os.path.join(root, "agent_tools"))
    with open(os.path.join(root, "agent_tools", "__main__.py"), "w") as f:
        f.write(FAKE)
    return root


def calls(log):
    if not os.path.exists(log):
        return []
    with open(log, encoding="utf-8") as f:
        return [json.loads(line) for line in f if line.strip()]


def turn_checks(bash, tmp):
    repo = os.path.join(tmp, "repo")
    git_repo(repo)
    log = os.path.join(tmp, "calls.log")
    env = {"AGENT_TOOLS_DIR": fake_tools(tmp), "FAKE_LOG": log}
    turn = os.path.join(SCRIPTS, "verify-turn.sh")
    out = []
    rc, _, _ = run(bash, repo, dict(env, FAKE_RC="3"), turn, "--run", "bash", "-c", "exit 3")
    got = calls(log)[-1]
    out.append(("--run passes the exit code on", rc, 3))
    out.append(("--run hands the command over", got[got.index("--run"):], ["--run", "--", "bash", "-c", "exit 3"]))
    out.append(("the result path is passed", "--result" in got, True))
    run(bash, repo, env, turn)
    out.append(("a full run is unscoped", (read_result(repo).get("mode"), read_result(repo).get("scoped")),
                ("split", "0")))
    out.append(("no flag is the split turn", calls(log)[-1][-1], "--"))
    run(bash, repo, env, turn, "--build-only", "--dry-run")
    out.append(("--dry-run is scoped", read_result(repo).get("scoped"), "1"))
    run(bash, repo, env, turn, "--changed")
    got = calls(log)[-1]
    out.append(("--changed is scoped", (read_result(repo).get("scoped"), got[-2:]), ("1", ["--", "--changed"])))
    run(bash, repo, env, turn, "--whole", "-R", "x")
    got = calls(log)[-1]
    out.append(("--whole is a turn mode", ("--whole" in got, got[-3:], read_result(repo).get("scoped")),
                (True, ["--", "-R", "x"], "1")))
    before = len(calls(log))
    run(bash, repo, env, turn, "--target", "alpha", "-R", "x")
    got = calls(log)[before:]
    out.append(("--target builds the target, then tests without it",
                (len(got), got[0][got[0].index("--build-lock"):], got[1][-3:], read_result(repo).get("scoped")),
                (2, ["--build-lock", "--", "bash", "scripts/verify.sh", "--target", "alpha", "--build-only"],
                 ["-R", "x", "--no-cross"], "1")))
    before = len(calls(log))
    run(bash, repo, env, turn, "--target", "alpha")
    got = calls(log)[before:]
    out.append(("--target without -R tests with --no-cross", (len(got), got[1][-2:]), (2, ["--", "--no-cross"])))
    before = len(calls(log))
    for refused in ("--changed", "--cross-only", "--tests-only"):
        rc, _, _ = run(bash, repo, env, turn, "--target", "alpha", refused)
        out.append((f"--target with {refused} runs nothing", (rc, len(calls(log)) - before), (2, 0)))
    rc, _, _ = run(bash, repo, dict(env, VERIFY_TURN_STALE_OK="1"), turn, "--tests-only", "--suite", "a")
    got = calls(log)[-1]
    out.append(("--tests-only is a turn mode", (rc, "--tests-only" in got, got[-3:]), (0, True, ["--", "--suite", "a"])))
    quiet = dict(env, VERIFY_TURN_NOERRDLG="off", VERIFY_TURN_CLASS="none")
    with open(log + ".env", "w"):
        pass
    run(bash, repo, dict(quiet, _CL_="", HAVNE_VERIFY_JOBS=""), turn)
    run(bash, repo, dict(quiet, _CL_="", VERIFY_TURN_CL_JOBS="2", HAVNE_VERIFY_JOBS="3"), turn)
    with open(log + ".env", encoding="utf-8") as f:
        envs = [json.loads(line) for line in f if line.strip()]
    out.append(("the run setup is exported", envs, [["-MP4", "1", "6"], ["-MP2", "1", "3"]]))
    rc, text, _ = run(bash, repo, env, turn, "--help")
    out.append(("--help", (rc, "verify-turn.sh" in text), (0, True)))
    return out


def verify_target_checks(bash, tmp):
    verify = os.path.join(SCRIPTS, "verify.sh")

    def dry(*args):
        rc, text, err = run(bash, tmp, {}, verify, *args, "--dry-run")
        return rc, text.replace("\r", ""), err

    out = []
    rc, text, _ = dry("--target", "alpha")
    out.append(("--target plans one target", (rc, "scope       --target alpha (win32 and cross-arch skipped)" in text,
                                              "build       run: --target alpha" in text),
                (0, True, True)))
    out.append(("--target warns about unbuilt tests", "test whose binary isn't among them runs as last built" in text, True))
    out.append(("--target is not a full verify", "every target but alpha" in text, True))
    rc, text, _ = dry("--target", "alpha", "--target", "b.2", "-R", "^X\\.")
    out.append(("--target repeats", (rc, "--target alpha b.2 (win32" in text, "build       run: --target alpha b.2" in text),
                (0, True, True)))
    rc, text, _ = dry("--build-only")
    out.append(("no --target leaves the plan alone", (rc, "--target" in text, "every target" in text), (0, False, False)))
    for refused in (["--changed"], ["--cross-only"], ["--tests-only"], [""], ["bad name"], ["-R"]):
        args = ["--target", "alpha"] + refused if refused[0].startswith("--") else ["--target"] + refused
        rc, text, err = dry(*args)
        out.append((f"--target refuses {args[1:]}", (rc, text, "--target" in err), (2, "", True)))
    rc, _, err = dry("--target", "")
    out.append(("--target needs a name", (rc, "needs a target name" in err), (2, True)))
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
    log = os.path.join(tmp, "linux.log")
    env = {"AGENT_TOOLS_DIR": os.path.join(tmp, "llmorc"), "FAKE_LOG": log}
    rc, _, _ = run(bash, repo, env, script, "-R", "^X\\.")
    got = calls(log)[-1]
    out = [("linux-turn uses the linux queue", (rc, got[got.index("--queue") + 1]), (0, "linux")),
           ("linux-turn passes the ctest args", got[-3:], ["--", "-R", "^X\\."])]
    run(bash, repo, env, script, "--build-only")
    got = calls(log)[-1]
    out.append(("linux-turn --build-only is a turn mode", ("--build-only" in got, got[-1]), (True, "--")))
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
    saved = {k: os.environ.pop(k) for k in [k for k in os.environ if k.startswith("GIT_")]}
    try:
        return main_run()
    finally:
        os.environ.update(saved)


def main_run():
    bash = find_bash()
    if not bash:
        print("turn scripts selftest: no bash, skipped")
        return 77
    with tempfile.TemporaryDirectory() as tmp:
        checks = turn_checks(bash, tmp) + verify_target_checks(bash, tmp) + out_dirs_checks(bash, tmp) + linux_turn_checks(bash, tmp) + msvc_env_checks(bash, tmp)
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
