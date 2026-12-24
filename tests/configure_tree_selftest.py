import os
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from tidy_ratchet_selftest import find_bash  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPT = os.path.join(ROOT, "scripts", "configure_tree.sh")


def posix(p):
    return p.replace("\\", "/")


def run(bash, sccache, arch, extra=(), more_env=None):
    with tempfile.TemporaryDirectory() as d:
        build = os.path.join(d, "vs", "VC", "Auxiliary", "Build")
        os.makedirs(build)
        with open(os.path.join(build, "vcvars64.bat"), "w", newline="") as f:
            f.write("@set HAVNE_MSVC_ENV_PROBE=ok\r\n")
        shutil_bin = os.path.join(d, "bin")
        os.makedirs(shutil_bin)
        with open(os.path.join(shutil_bin, "cmake"), "w", newline="\n") as f:
            f.write('#!/bin/sh\necho "probe=$HAVNE_MSVC_ENV_PROBE"\nfor a in "$@"; do echo "arg $a"; done\n')
        env = dict(os.environ, HAVNE_VS_DIR=posix(os.path.join(d, "vs")), SCCACHE=sccache,
                   PATH=posix(shutil_bin) + os.pathsep + os.environ["PATH"], **(more_env or {}))
        cmd = [bash, posix(SCRIPT)] + list(extra) + ["build", arch]
        p = subprocess.run(cmd, cwd=d, env=env, capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout.splitlines(), p.stderr


def run_build_without_cmd(bash):
    git_root = os.path.dirname(os.path.dirname(bash))
    with tempfile.TemporaryDirectory() as d:
        fake_bin = os.path.join(d, "bin")
        tree = os.path.join(d, "tree")
        os.makedirs(fake_bin)
        os.makedirs(tree)
        with open(os.path.join(fake_bin, "cmake"), "w", newline="\n") as f:
            f.write('#!/bin/sh\nfor a in "$@"; do echo "arg $a"; done\n')
        with open(os.path.join(tree, "CMakeCache.txt"), "w", newline="\n") as f:
            f.write("CMAKE_GENERATOR:INTERNAL=Ninja Multi-Config\n"
                    "CMAKE_CXX_COMPILER_LAUNCHER:UNINITIALIZED=C:/fake/sccache.exe\n")
        path = os.pathsep.join(posix(p) for p in (fake_bin, os.path.join(git_root, "usr", "bin"),
                                                   os.path.join(git_root, "bin")))
        env = dict(os.environ, PATH=path, SCCACHE="none", HAVNE_BUILD_JOBS="3")
        cmd = [bash, posix(SCRIPT), "--build", posix(tree), "x64", "core"]
        p = subprocess.run(cmd, cwd=d, env=env, capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout.splitlines(), p.stderr


def main():
    bash = find_bash() if os.name == "nt" else None
    if bash is None:
        print("skip  needs Windows with Git's bash")
        return 77
    want = ["probe=ok", "arg Ninja Multi-Config", "arg -DCMAKE_C_COMPILER_LAUNCHER=C:/fake/sccache.exe",
            "arg -DCMAKE_CXX_COMPILER_LAUNCHER=C:/fake/sccache.exe", "arg -DHAVNE_EMBEDDED_DEBUG_INFO=ON"]
    for more_env in ({}, {"MSYS_NO_PATHCONV": "1"}):
        rc, out, err = run(bash, "C:/fake/sccache.exe", "x64", more_env=more_env)
        if rc != 0 or any(w not in out for w in want):
            print("FAIL  with sccache %r: exit %d, stdout %r, stderr %r" % (more_env, rc, out, err))
            return 1
    rc, out, err = run(bash, "none", "x86")
    if rc != 0 or "arg -A" not in out or "arg Win32" not in out or any("sccache" in o or "Ninja" in o for o in out):
        print("FAIL  without sccache: exit %d, stdout %r, stderr %r" % (rc, out, err))
        return 1
    rc, out, err = run(bash, "none", "arm")
    if rc != 2:
        print("FAIL  an unknown arch: exit %d, stdout %r, stderr %r" % (rc, out, err))
        return 1
    rc, out, err = run_build_without_cmd(bash)
    if rc != 0 or out[:1] != ["arg --build"] or not out[1:2] or not out[1].endswith("/tree") or \
            out[2:] != ["arg --config", "arg Release", "arg --parallel", "arg 3", "arg --target", "arg core"]:
        print("FAIL  a Ninja build without cmd.exe: exit %d, stdout %r, stderr %r" % (rc, out, err))
        return 1
    print("ok    configure_tree.sh picks Ninja under sccache, the default generator without it")
    return 0


if __name__ == "__main__":
    sys.exit(main())
