#!/usr/bin/env python3
import json
import re
import sys

CFG = "/" + ".claude" + "/"
GENERATED = ("dtc_titles_table.h", "vin_wmi_table.h", "_ecuio.py")
CMD = r"(?:^|[;&|(]\s*)"
STMT = r"[^;&|\n]*"


def shell_denies(cmd):
    out = []
    if re.search(CMD + r"(?:(?:bash|sh)\s+)?(?:\S*[/\\])?verify\.sh\b", cmd, re.M) or re.search(CMD + r"(?:\S*[/\\])?ctest(?:\.exe)?\b", cmd, re.M):
        out.append("builds and tests go through Testing/verify-turn.sh (it takes the build slot): bash Testing/verify-turn.sh [--tests-only -R '^Suite[.]']")
    if re.search(r"\bgit\b" + STMT + r"\bpush\b", cmd):
        if re.search(r"(?<![\w-])(?:--force(?:-with-lease)?(?:=\S*)?|-f)(?![\w-])|\s\+\S", cmd):
            out.append("no force push; rebase or merge instead")
        if re.search(r"(?:^|[\s:+]|refs/heads/)main(?:\s|$)|--tags|--follow-tags|refs/tags|--delete\s+(?:\S+\s+)?main\b", cmd):
            out.append("no push of main, tags or a deleted main: those are the owner's")
    if re.search(r"\bgit\b" + STMT + r"--no-verify\b", cmd):
        out.append("never --no-verify; fix what the hook refused")
    if re.search(r"(?:Stop-Process|taskkill|pkill|killall)\b" + STMT + r"\bhavne(?:\.exe)?(?![\w-])", cmd, re.I):
        out.append("stop Havne by PID (Get-CimInstance Win32_Process for the one you started), never by name: the owner's copy may be running")
    if re.search(r"\bsed\b" + STMT + r"\s-[a-zA-Z]*i\b|\bsed\s+--in-place", cmd):
        out.append("no sed -i on tracked files (it rewrites CRLF as LF); use the Edit tool")
    if re.search(r"\bwsl(?:\.exe)?\b", cmd) and "/mnt/" in cmd and "MSYS_NO_PATHCONV" not in cmd:
        out.append("prefix wsl.exe calls that carry /mnt/ paths with MSYS_NO_PATHCONV=1")
    if re.search(r"\bgh\s+run\s+watch\b", cmd):
        m = re.search(r"(?:--interval|-i)[\s=]+(\d+)", cmd)
        if not m or int(m.group(1)) < 60:
            out.append("gh run watch needs --interval 60 or more (the default 3 s exhausts the account's API limit)")
    return out


def path_denies(ti, cwd):
    path = (ti.get("file_path") or ti.get("notebook_path") or "").replace("\\", "/")
    out = []
    if path.endswith(GENERATED) or ("/app/icons/" in path and path.endswith((".ico", ".icns"))):
        out.append("generated file: change its generator under scripts/ and rerun it")
    here = (cwd or "").replace("\\", "/")
    if CFG + "rules/" in path and (CFG + "worktrees/" in here or CFG + "worktrees/" in path):
        out.append("lanes never edit the rules folder; hand the change to the coordinator as a draft")
    return out


def main():
    try:
        data = json.load(sys.stdin)
    except ValueError:
        return 0
    tool = data.get("tool_name", "")
    ti = data.get("tool_input") or {}
    if tool in ("Bash", "PowerShell"):
        why = shell_denies(ti.get("command") or "")
    elif tool in ("Edit", "Write", "NotebookEdit", "MultiEdit"):
        why = path_denies(ti, data.get("cwd"))
    else:
        return 0
    if why:
        print("denied: " + "; ".join(why), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
