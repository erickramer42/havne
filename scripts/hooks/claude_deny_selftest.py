import json
import subprocess
import sys
from pathlib import Path

HOOK = Path(__file__).with_name("claude_deny.py")
ROOT = "/work/repo"
CFG = "/" + ".claude" + "/"
WT = ROOT + CFG + "worktrees/x"

DENY = [
    ("Bash", {"command": "bash scripts/verify.sh --build-only"}),
    ("Bash", {"command": "./scripts/verify.sh"}),
    ("Bash", {"command": "cd build && ctest -R Foo"}),
    ("Bash", {"command": "ctest --test-dir build"}),
    ("Bash", {"command": "git push --force origin feat/x"}),
    ("Bash", {"command": "git push -f origin feat/x"}),
    ("Bash", {"command": "git push origin +feat/x"}),
    ("Bash", {"command": "git push origin main"}),
    ("Bash", {"command": "git push --tags"}),
    ("Bash", {"command": "git push origin --delete main"}),
    ("Bash", {"command": "git push origin :main"}),
    ("Bash", {"command": "git push origin HEAD:main"}),
    ("Bash", {"command": "git push origin HEAD:refs/heads/main"}),
    ("Bash", {"command": "git commit --no-verify -m x"}),
    ("PowerShell", {"command": "Stop-Process -Name havne -Force"}),
    ("PowerShell", {"command": "taskkill /IM havne.exe /F"}),
    ("Bash", {"command": "sed -i 's/a/b/' core/x.cpp"}),
    ("Bash", {"command": "wsl.exe -d Ubuntu -- ls /mnt/e/x"}),
    ("Bash", {"command": "gh run watch 123 --exit-status"}),
    ("Bash", {"command": "gh run watch 123 --interval 5"}),
    ("Edit", {"file_path": ROOT + "/core/src/dtc_titles_table.h"}),
    ("Write", {"file_path": ROOT + "/python/havne/_ecuio.py"}),
]
ALLOW = [
    ("Bash", {"command": r"bash Testing/verify-turn.sh --tests-only -R '^BridgeTest\.'"}),
    ("Bash", {"command": "git push origin feat/x"}),
    ("Bash", {"command": "git push origin fix/main"}),
    ("Bash", {"command": "git push origin HEAD:fix/main"}),
    ("Bash", {"command": "cat scripts/verify.sh"}),
    ("Bash", {"command": "grep -n tests scripts/verify.sh"}),
    ("Bash", {"command": "git push -u origin chore/v091-e-hooks"}),
    ("Bash", {"command": "git log --oneline"}),
    ("PowerShell", {"command": "Stop-Process -Id 1234"}),
    ("PowerShell", {"command": "Get-Process havne-cli"}),
    ("Bash", {"command": "sed -n '1,5p' x"}),
    ("Bash", {"command": "MSYS_NO_PATHCONV=1 wsl.exe -- ls /mnt/e"}),
    ("Bash", {"command": "gh run watch 123 --interval 60 --exit-status"}),
    ("Edit", {"file_path": ROOT + "/core/src/dtc_titles.cpp"}),
]


def run(tool, ti, cwd=WT):
    payload = json.dumps({"tool_name": tool, "tool_input": ti, "cwd": cwd})
    p = subprocess.run([sys.executable, str(HOOK)], input=payload, text=True, capture_output=True)
    return p.returncode, p.stderr


def main():
    bad = 0
    for tool, ti in DENY:
        rc, err = run(tool, ti)
        if rc != 2 or not err.startswith("denied: "):
            print("FAIL should deny:", tool, ti, err)
            bad = 1
    for tool, ti in ALLOW:
        rc, err = run(tool, ti)
        if rc != 0:
            print("FAIL should allow:", tool, ti, err)
            bad = 1
    rules = {"file_path": ROOT + CFG + "rules/core.md"}
    if run("Edit", rules, WT)[0] != 2:
        print("FAIL lane edit of rules")
        bad = 1
    if run("Edit", rules, ROOT)[0] != 0:
        print("FAIL main checkout edit of rules")
        bad = 1
    print("claude_deny selftest:", "FAILED" if bad else "ok")
    return bad


if __name__ == "__main__":
    sys.exit(main())
