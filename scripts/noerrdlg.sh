#!/bin/bash
# Builds noerrdlg.exe with MSVC (vcvars found through vswhere, as scripts/tidy.sh does)
cd "$(dirname "$0")" || exit 1
vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
vcvars=$("$vswhere" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
    -find 'VC\Auxiliary\Build\vcvars64.bat' | tr -d '\r' | head -n 1)
bat=$(mktemp --suffix=.cmd)
printf '@set "PATH=%%PATH%%;C:\\Program Files (x86)\\Microsoft Visual Studio\\Installer"\r\n@call "%s" > nul\r\n@cl /nologo /O2 /W4 noerrdlg.c /Fe:noerrdlg.exe\r\n' "$vcvars" > "$bat"
cmd.exe //d //c "$(cygpath -w "$bat")"; rc=$?
rm -f "$bat" noerrdlg.obj
exit $rc
