# Plugins

This folder holds the three examples a plugin author starts from. [The plugin guide](../docs/guides/plugins.md) says what a
plugin is and isn't, builds one from `example-car/` step by step, and covers fixtures, `plugins check`, versions and
sharing one; [the field reference](../docs/reference/plugin-manifest.md) lists every manifest key.

`example-sim/` has made-up DIDs on two modules (the engine at `7E8`, a transmission at `7E9`) that the simulated ECU
answers from the plugin's own definitions, with no car. Its `base` variant extends `obd2` with five signals (one an
enumeration, one computed); `my2019` merges a second file on top, which replaces two of them and adds one.
`fixtures/values.json` lists the value each signal should read back.

`example-car/` is a whole car, made up: 18 modules (the engine ECU on its OBD pair, the rest on made-up addresses) in
one variant, `whole`, with one data file for each module. Each module answers a name and a reading or two that the
simulated ECU gives from the plugin's own definitions, and every number has a gauge. `plugins check --on <vcan>` reads
all 18 at once; `SimCarBusTest` (Linux, on `vcan`) and `CliElm327RunTest` (the ELM327 emulator, every desktop
platform) read them in CI.

`example-conversation/` adds the conversation tier: a WebAssembly module, built from `src/guest.c` by `build.sh`,
that enters the simulated engine's extended session and unlocks its level 01, so two DIDs behind those locks
read. [The plugin guide](../docs/guides/plugins.md#a-plugin-that-talks-to-a-module) builds it step by step.

A real make's plugin stays with its author, never here.
