#!/bin/bash
out=${1:?usage: noerrdlg.sh <output .exe>}
src=$(cd "$(dirname "$0")" && pwd)/noerrdlg.c
mkdir -p "$(dirname "$out")" || exit 1
vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
[ -x "$vswhere" ] || { echo "noerrdlg.sh: no vswhere.exe, no MSVC" >&2; exit 1; }
vcvars=$("$vswhere" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
    -find 'VC\Auxiliary\Build\vcvars64.bat' | tr -d '\r' | head -n 1)
[ -n "$vcvars" ] || { echo "noerrdlg.sh: no x64 MSVC tools" >&2; exit 1; }
work=$(mktemp -d)
bat=$work/build.cmd
printf '@set "PATH=%%PATH%%;C:\Program Files (x86)\Microsoft Visual Studio\Installer"\r\n@call "%s" > nul\r\n@cd /d "%s"\r\n@cl /nologo /O2 /W4 "%s" /Fe:noerrdlg.exe\r\n' \
    "$vcvars" "$(cygpath -w "$work")" "$(cygpath -w "$src")" > "$bat"
cmd.exe //d //c "$(cygpath -w "$bat")"
rc=$?
[ "$rc" = 0 ] && mv -f "$work/noerrdlg.exe" "$out"
rm -rf "$work"
exit "$rc"
