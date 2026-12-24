#!/usr/bin/env bash
# Prints the MSVC environment for x64 or x86 as export lines, for a Ninja
# tree's configure and build from Git Bash: eval "$(scripts/msvc_env.sh x64)"
set -uo pipefail
case "${1:-}" in
    x64) bat=vcvars64.bat ;;
    x86) bat=vcvarsamd64_x86.bat ;;
    *) echo "usage: scripts/msvc_env.sh x64|x86" >&2; exit 2 ;;
esac
if [ -n "${HAVNE_VS_DIR:-}" ]; then
    vs=$HAVNE_VS_DIR
else
    vswhere="$(printenv 'ProgramFiles(x86)')/Microsoft Visual Studio/Installer/vswhere.exe"
    vs=$("$vswhere" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
        -property installationPath 2>/dev/null | tr -d '\r')
    if [ -z "$vs" ]; then
        found=$(ls -d "$(printenv 'ProgramFiles(x86)')"/Microsoft\ Visual\ Studio/*/*/VC/Auxiliary/Build/"$bat" \
            "$(printenv ProgramFiles)"/Microsoft\ Visual\ Studio/*/*/VC/Auxiliary/Build/"$bat" 2>/dev/null \
            | awk '{ print ($0 ~ /Visual Studio\/[0-9][0-9]\// ? "3" : "2") $0 }' | sort -r | head -n 1 | cut -c2-)
        [ -z "$found" ] || vs=${found%/VC/Auxiliary/Build/*}
    fi
fi
vcvars="$vs/VC/Auxiliary/Build/$bat"
[ -f "$vcvars" ] || { echo "msvc_env: no $bat under '$vs' (set HAVNE_VS_DIR)" >&2; exit 1; }

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf '@call "%s" >nul 2>&1\r\n@if errorlevel 1 exit /b 1\r\n@set\r\n@echo HAVNE_MSVC_ENV_DONE\r\n' "$(cygpath -w "$vcvars")" > "$tmp/env.bat"
MSYS_NO_PATHCONV=1 cmd /c set | tr -d '\r' | sort > "$tmp/before"
MSYS_NO_PATHCONV=1 cmd /c "$(cygpath -w "$tmp/env.bat")" | tr -d '\r' | sort > "$tmp/after" \
    || { echo "msvc_env: $bat failed" >&2; exit 1; }
grep -qx HAVNE_MSVC_ENV_DONE "$tmp/after" || { echo "msvc_env: $bat failed" >&2; exit 1; }

comm -13 "$tmp/before" "$tmp/after" | while IFS='=' read -r name value; do
    case "$name" in ''|HAVNE_MSVC_ENV_DONE|*[!A-Za-z0-9_]*) continue ;; esac
    [ "$name" = Path ] || [ "$name" = PATH ] && { name=PATH; value=$(cygpath -u -p "$value"); }
    printf "export %s='%s'\n" "$name" "${value//\'/\'\\\'\'}"
done
