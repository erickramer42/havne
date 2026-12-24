#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p code
clang --target=wasm32 -mcpu=mvp -O2 -nostdlib -fno-builtin \
    -Wl,--no-entry -Wl,--strip-all \
    -Wl,--initial-memory=65536 -Wl,--max-memory=65536 -Wl,-z,stack-size=8192 \
    -o code/guest.wasm src/guest.c
if command -v sha256sum >/dev/null 2>&1; then
    sha256sum code/guest.wasm
else
    shasum -a 256 code/guest.wasm
fi
