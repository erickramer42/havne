# File/layer: tests/msvc_env_selftest.py | test-only, Python 3.8+, no packages
# Testing: HARNESS (ctest MsvcEnvTest.SelfTest): scripts/msvc_env.sh
#
# HAVNE_VS_DIR names a made-up Visual Studio folder: one whose vcvars .bat
# exits 1 makes the script exit non-zero with no export line, and one that
# sets a variable gets that variable back as an export line, exit 0. Skips
# (77) off Windows (the script needs cmd) and where no bash is found.
import os
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from tidy_ratchet_selftest import find_bash  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPT = os.path.join(ROOT, "scripts", "msvc_env.sh")


def run(bash, bat_text):
    with tempfile.TemporaryDirectory() as d:
        build = os.path.join(d, "VC", "Auxiliary", "Build")
        os.makedirs(build)
        with open(os.path.join(build, "vcvars64.bat"), "w", newline="") as f:
            f.write(bat_text)
        env = dict(os.environ, HAVNE_VS_DIR=d.replace("\\", "/"))
        p = subprocess.run([bash, SCRIPT.replace("\\", "/"), "x64"], env=env,
                           capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout, p.stderr


def main():
    bash = find_bash() if os.name == "nt" else None
    if bash is None:
        print("skip  needs Windows with Git's bash")
        return 77
    rc, out, err = run(bash, "@exit /b 1\r\n")
    if rc == 0 or out != "":
        print("FAIL  a vcvars that fails: exit %d, stdout %r, stderr %r" % (rc, out, err))
        return 1
    rc, out, err = run(bash, "@set HAVNE_MSVC_ENV_PROBE=ok\r\n")
    if rc != 0 or "export HAVNE_MSVC_ENV_PROBE='ok'" not in out:
        print("FAIL  a vcvars that sets a variable: exit %d, stdout %r, stderr %r" % (rc, out, err))
        return 1
    print("ok    msvc_env.sh refuses a failing vcvars and exports a working one")
    return 0


if __name__ == "__main__":
    sys.exit(main())
