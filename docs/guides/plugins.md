# Writing a plugin

A plugin is how you give Havne the signals of a car it doesn't know: one package holding the cars it is for, the
modules to ask, and the signals to read from them. This guide is for the person writing one. It builds a small
plugin step by step from `plugins/example-car/`, then shows how to test, version and share it. Every key's
rules are in [the field reference](../reference/plugin-manifest.md), and `havne-cli`'s commands are in
[its reference](../reference/cli.md).

## What a plugin is, and isn't

- **A package of data.** One `manifest.json` names the plugin, the cars it matches, the modules its files read and
  its variants; each variant is an ordered list of signal files
  ([signal-files.md](../signal-files.md)) merged by signal key. Nothing in a data plugin runs.
- **Read-only.** A data plugin makes Havne read a module and decode what it answers. It sends no write, and it
  can't reach the network.
- **Chosen, never guessed.** Each variant registers the profile `plugin.<id>.<variant>`, which a URI's
  `?profile=` names. A VIN only proposes variants; you pick one.
- **Not signed, not a store.** Havne checks no signature and keeps no list of plugins: the app keeps the copies
  you import, and `havne-cli` reads the paths you give it.
- **More only with consent.** A plugin may also carry a module that talks to a car's module, or plans Havne runs
  against one. Those tiers name a publisher and need the person's consent first (see the end of this guide). The
  rest of it is the data tier, which every plugin has. A signals-only plugin that declares a module
  `"session": "extended"` needs the consent too on a car, since Havne then enters that session on the module.

A plugin comes as a folder (`manifest.json`, `data/`, `fixtures/`) or packed into one file named
`<id>.havne-plugin.json`, with each data file inlined under `files` and no fixtures. `plugins new <folder> --id <id>`
starts a format 4 folder (a failed run removes what it made) and `plugins pack <folder> --out <file>` packs one, with the folder's fingerprint.
Each prints a `written` line with `"variant":null`; its `bytes` is the `--out` file's (`new`: `manifest.json`'s).

## Build one from example-car

`plugins/example-car/` is a whole made-up car of 18 modules in one variant. First, see that it loads:

```sh
havne-cli plugins check plugins/example-car
```

```output
{"type":"start"...}
{"type":"plugin"..."id":"example-car"...}
```

### 1. The manifest's header

```json
{
  "havne_plugin": 3,
  "id": "example-car",
  "name": "Example: a whole simulated car",
  "version": "1.0.0",
  "requires": {"core": "0.9.2"},
  "source": {"name": "Written for Havne's simulated ECU", "license": "MIT"},
  "tiers": ["data"],
  "match": [{"wmi": ["ZZZ"], "years": [2020, 2030]}]
}
```

`havne_plugin` is the manifest format and must be the first key; a plugin names the oldest core that reads it in
`requires.core`. `id` is 1 to 31 of `a-z`, `0-9` and `-`. `source` says where the signals come from and under
what license; it is copied into every recording made with the plugin. `tiers` lists `data`. `match` is a list of
manufacturer codes (the first three characters of a VIN) and model years that make the plugin propose itself.
Unknown keys are refused, except `notes` and keys starting `x-`, which are yours.

### 2. The modules

```json
"ecus": [
  {"id": "pcm", "name": "Engine", "rx": "7E8"},
  {"id": "tcm", "name": "Transmission", "rx": "520", "tx": "500", "session": "extended"}
]
```

The manifest declares each module once, by an id your data files use. `rx` is the address it answers on and `tx`
the one it is asked on; the engine's pair is the standard OBD-II one, so `tx` is left out. `"expected"` lists the
modules a vehicle should have, and `havne-cli triage --plugin` names each silent one ([ADR-0080](../adr/exports.md)).

### 3. A data file

`data/pcm.json` holds the engine's signals. A data file starts with `havne_signals` and a name and has no
`source` or modules of its own; each signal names its module by id:

```json
{
  "havne_signals": 1,
  "name": "Example: the whole simulated car, its pcm",
  "extends": "obd2",
  "signals": [
    {
      "key": "pcm_oil_pressure",
      "name": "Engine Oil Pressure",
      "ecu": "pcm",
      "read": {"service": "22", "number": "4A10"},
      "field": {"byte": 0, "bits": 16, "order": "be"},
      "scale": 0.1,
      "unit": "kPa",
      "decimals": 0,
      "group": "engine",
      "gauge": {"min": 0, "max": 700, "warn_low": 100, "warn_high": 600}
    }
  ]
}
```

`read` is the request (service 22, data identifier `4A10`), `field` where the value sits in the answer, `scale`
and `offset` turn it into the unit. A `gauge` gives the Dashboard its range. `extends: "obd2"` keeps the standard
OBD-II signals beside yours. [signal-files.md](../signal-files.md) covers every key: text and enumerated signals,
computed ones, units and gauges.

A computed signal has no `read`; core works it out from other signals. `signals expr` tries an expression against
a plugin's signals with values you give it, so you needn't run a car:

```sh
havne-cli signals expr --plugin plugins/example-car "pcm_oil_temp - obd2.coolant" --value pcm_oil_temp=100 --value obd2.coolant=90
```

```output
{"type":"expr"..."ok":true...}
{"type":"value","value":10...}
```

`havne_signals` is the file's format, 1 to 4: 2 lets a computed signal read another computed one, 3 is for files
a variant reads together (`needs`; [signal-files.md](../signal-files.md#format-3)), 4 adds `prev`, `rate`, `smooth`, `total`.

### 4. The variants

```json
"variants": [
  {"id": "whole", "files": ["data/pcm.json", "data/tcm.json", "data/abs.json"]}
]
```

A variant is an ordered list of data files; a later file's signal replaces an earlier one with the same key, and
any other is added. Give a variant `years` to say which model years it is for, as `example-sim` does:

```json
"variants": [
  {"id": "base", "files": ["data/base.json"]},
  {"id": "my2019", "years": [2019, 2030], "files": ["data/base.json", "data/my2019.json"]}
]
```

`my2019` is `base` with a second file on top. Variant ids are 1 to 24 of `a-z`, `0-9` and `-`, and each becomes a
profile: `plugin.example-sim.my2019`.

### 5. Fixtures

```json
{
  "havne_fixtures": 1,
  "values": [
    {"variant": "whole", "signal": "pcm_oil_pressure", "value": 345.6}
  ]
}
```

A fixture is a value the simulated ECU answers for a signal and that must read back, within half the field's
step. List the files in the manifest's `fixtures`. They prove your scale, offset and bit positions agree with
what you meant, and they travel only in a folder, never in a packed plugin.

### 6. Check it

`plugins check` reads the package as a session would: the manifest, each variant's merged signals, the license,
and every fixture. It names each signal without a gauge, so you know what the Dashboard will guess.

```sh
havne-cli plugins check plugins/example-car
```

```output
{"type":"plugin"..."id":"example-car"...}
{"type":"variant","id":"whole"..."signals":...}
{"type":"signal_def"..."name":"Engine Oil Pressure"..."unit":"kPa"...}
```

The variant line's `signals` counts what the variant merges from its files, so it changes with the files you list.

On Linux, `--on <vcan>` goes further: the simulated ECU answers each fixture on that CAN interface and `check`
decodes it back through the same path a car's replies take (`havne-cli sim` runs that ECU for the app too).
`plugins list` says what a package holds, or why it is refused, and `plugins match <pkg> --vin <VIN>` lists the
variants a VIN's manufacturer code and model year fall in.

```sh
havne-cli plugins match plugins/example-car --vin ZZZFAKE11L0000001
```

```output
{"type":"match","wmi":"ZZZ","model_year":2020..."id":"whole"...}
```

A refusal names the file, line and column. The loader refuses a whole package for one bad file, so a plugin is
never half loaded.

### 7. Read with it

A session takes a plugin with `--plugin <package>` and picks a variant with the URI's `?profile=`:

```sh
havne-cli stream "mock://x?profile=plugin.example-car.whole" --plugin plugins/example-car --values --count 6
```

```output
{"type":"session"..."profile":"plugin.example-car.whole"...}
```

On a car, replace `mock://x` with the adapter's address ([the command reference](../reference/cli.md)), with the
ignition on and the car parked.

## Make one from a signal file

If you already have a signal file with a `source`, you needn't write a manifest. `plugins wrap` makes it a packed
plugin of one variant, `plugins put` adds a signal file as a variant (or replaces the one of that id), and
`plugins drop` removes one. Each writes a new file to `--out`, and none touches its input.

```sh
havne-cli plugins wrap docs/examples/boost-ratio.json --out boost.havne-plugin.json --id boost-ratio
havne-cli plugins put boost.havne-plugin.json docs/examples/boost-ratio.json --variant my2022 --out boost2.havne-plugin.json
havne-cli plugins drop boost2.havne-plugin.json --variant my2022 --out boost3.havne-plugin.json
```

```output
{"type":"written","action":"wrapped"...}
{"type":"written","action":"added","variant":"my2022","version":"1.1.0"...}
{"type":"written","action":"dropped","variant":"my2022","version":"1.2.0"...}
```

`signals import obdb --plugin` writes an OBDb conversion as a plugin, its variant named for the model year you
give, with `--wmi` and `--years` for the VINs it matches ([signal-files.md](../signal-files.md)). With no
`--year` it writes a variant for each run of model years that takes other commands, `my2018-2020` with
`"years": [2018, 2020]`, so `plugins match` offers the one for a VIN's year; a set whose commands no year
changes stays one `base` variant, and more than 32 runs is refused with their count.

## Versions

- **`version`** is the plugin's own `X.Y.Z` (each part 0 to 65535, no leading zero). Raise it when the signals
  change; `put` and `drop` raise the minor for you. A recording keeps the plugin's id, version and variant
  beside the exact signal file it was read with, so a later edit never changes what an old recording means.
- **`requires.core`** is the oldest Havne core that reads the plugin. Raise it only when the plugin starts using
  something a newer core added (a newer manifest format, a signal file feature). An older core refuses the
  plugin and says which version it needs.
- **`havne_plugin`** is the manifest's format, 1 to 4. A format a reader doesn't know is refused, so a plugin
  needing the conversation tier is format 2 or later and the publisher is format 3. Format 4 is
  built in part ([ADR-0077](../adr/writes.md), [ADR-0078](../adr/clients.md)). Its flash plan must declare a check after the write; reading the flash back is planned and has no key yet ([ADR-0085](../adr/flash.md)). Format 4 names one `protocol` and one `target` ECU, states the memory maps once and lists plans over their regions ([keys](../reference/plugin-manifest-4.md)); it loads only on a core that knows it (an older core refuses it as an unknown format, so `requires.core` can stay lower), derives its tiers and refuses `kwp2000`. Its key module (a WebAssembly module exporting `ecuio_abi` 2, `ecuio_buffer` and `key(level, seed_len)`, importing nothing) runs once the person consents; a trap, a spent budget or another length refuses that unlock. `flash --file <image> --image <sha256>` takes the one map the file size and marks fit (a map that states no marks is picked by size alone, and the run says so), else refuses naming them, and runs once dump plans read the flash back, so for now it prints the plan only.
- **`id`** is the plugin's identity: importing a plugin whose id is already there replaces it, once no session
  decodes with it.
- **`lineage`** is 32 hex digits Havne writes when it wraps a signal file, and keeps through every change; two
  packages of one id and one lineage are versions of the same plugin. Leave it out of a plugin you write by hand,
  and keep it when you edit one Havne made.

## Share one

- **Pack it.** A plugin shared as one file is a packed one: the manifest with each data file inlined under
  `files`, no fixtures, named `<id>.havne-plugin.json`. `plugins wrap`, `put` and `drop` write one, and `plugins pack <folder> --out <file>`
  packs a folder you wrote. `put` and `drop` refuse a folder.
- **Say where it comes from.** `source` carries the name, license and an optional URL into every recording made
  with the plugin. `plugins check` names each variant's license and says when it is share-alike, which a user
  deciding what to publish from a recording needs to know.
- **Send it as a file.** On Settings' Signals page, **Import...** reads it (a phone's `content://` file too) and
  keeps a copy named by its SHA-256 in the app's own folder, which is loaded at each start. Every variant of
  every plugin is a row there and a profile; the variants a plugin's `match` covers for the car's VIN are listed
  first under "For this car:", and a press picks one. **Remove** deletes the copy; neither it nor an update goes
  ahead while a session decodes with the plugin.
- **Don't sign it, but you may.** Havne doesn't check signatures, and a manifest with a `signature` key is
  refused. Publish a detached signature over the file, or over its fingerprint, made with a tool of your own;
  whoever installs it checks it. A signature shows the plugin is unchanged since someone signed it, never that
  it is safe or correct.
- **Keep your car's data yours.** The examples here are made up. A plugin for a real make stays with its author;
  nothing under `plugins/` in this repository is one.

## A plugin that talks to a module

A plugin's conversation tier carries a small WebAssembly module that talks to a car's modules through Havne: it
picks the session each one needs, computes the key when the person asks to unlock a security level, and may send
reads of its own; the data tier decodes what that opens. This part builds `plugins/example-conversation/` and runs
it on the simulated ECU; [the user guide](user-guide.md#a-plugin-that-talks-to-a-module-consent-and-unlock) shows
what the person sees. The operation tier (plans that copy, flash or restore a module, each write confirmed, behind
core's write link gate: on a car, J2534 only) will get a guide of its own; [ADR-0066](../adr/writes.md) has the design.

### What the tier allows, and never will

- **A module in a sandbox.** Havne runs the module in its WebAssembly interpreter, one instance for each ECU it
  talks to. It imports nothing (no clock, file, network or call into Havne), its memory is one fixed size, and each
  call into it has an instruction budget. Bytes cross only through a 4096-byte buffer in its memory.
- **Core keeps every gate.** Nothing of the module runs against a car until the person consents to that exact
  version. It talks only to the ECUs its manifest lists, on channels the session already has, and each request
  must be a service the manifest declares, one the tier allows, and short enough for the adapter. Core sends the
  module's requests, and the session changes, keep-alives, seed requests and keys are its own; an unlock happens
  only on the person's word.
- **Doors and reads, never writes.** For this tier core sends only `10 03`, `3E 00`, `27` with a sub-function from
  `01` to `7E` (not `5F` or `60`, never with bit 7 set), `22`, `19`, `2A`, `2C 01` and `2C 03`, and the module's
  own requests may carry `22`, `19`, `2C 01` and `2C 03`. The ceiling is compiled into core, and no manifest, key
  or consent widens it: nothing of this tier sends `23`, `2E`, `2F`, `31`, `34` to `37`, `3D`, `14`, `04`, `11`,
  `28`, `85`, `10 02` or `2C 02`, so no write, transfer, routine, reset, clear, memory read by address or
  programming session.

### The module

The module exports one memory and six functions at these types (ABI 1, `core/src/guest_abi.h`):

| Export | Type | Core calls it | It answers |
|---|---|---|---|
| `ecuio_abi` | `() -> i32` | once, as the session starts | `1` |
| `ecuio_buffer` | `() -> i32` | once, as the session starts | the offset of its 4096-byte buffer |
| `begin` | `(rx, tx) -> i32` | once, before anything else on that ECU | `0` the default session, `3` the extended one, negative to decline the ECU |
| `next_request` | `() -> i32` | when nothing of its own is out | a request's length, the request at the buffer; `0` for none |
| `accept` | `(kind, len) -> i32` | with `len` bytes at the buffer | for a seed, the key's length; ignored for the rest |
| `end` | `() -> ()` | at the close | nothing |

- **`accept` kind 1, a reply** to the module's own request: the whole reply, a negative one (`7F <sid> <code>`) too.
- **Kind 2, a timeout**: no reply came, or its write failed. `len` is 0.
- **Kind 3, a seed**: the level at `buffer[0]`, then the seed. Write the key at the buffer from offset 0 and answer
  its length, which must be the level's `key_bytes`.
- **Kind 4, an unlock's end**: three bytes, the level, the result (0 unlocked, 1 refused, 2 ended before any key
  was sent) and the ECU's negative response code (0 for none). A seed of zeroes means the level is open already:
  the unlock ends as unlocked and no seed reaches the module.

After a `0` from `next_request` core asks again 50 ms later. One request of the module's is out at a time, and
none while an unlock runs. Each ECU has its own instance, so a static variable holds one ECU's state. The limits:

- **No imports, no start.** The module has no import, no start function and no export of `__wasm_call_ctors`,
  `_initialize` or `__post_instantiate`, which a runtime would call by itself.
- **One memory of one fixed size,** 1 to 16 pages of 64 KiB, its maximum equal to its minimum, never shared or
  64-bit. The C stack, the data and the buffer all live in it.
- **WebAssembly 1.0.** The interpreter is built without bulk memory, reference types, SIMD and tail calls, and a
  module with a data count or tag section is refused.
- **Size.** The file is at most 1 MiB, each function's code at most 64 KiB, at most 1024 function types.
- **Budget.** Each call may run 1,000,000 instructions, or fewer if the conversation's `budget` says so. A call
  that spends its budget or traps ends that ECU's conversation for the session: core never calls its instance
  again, not even `end`.

### The conversation keys

A conversation plugin is format 3: it lists `"tiers": ["data", "conversation"]` and adds a `publisher` and a
`conversation` (format 2 reads a conversation, but with no publisher its module never runs). The example's
manifest, in part:

```json
"publisher": {"name": "Example Publisher", "contact": "https://example.com/contact", "license": "MIT", "terms": "..."},
"conversation": {
  "code": {"file": "code/guest.wasm", "sha256": "<the module's SHA-256>"},
  "ecus": ["pcm"], "services": [{"sid": "22"}, {"sid": "27", "sub": ["01", "02"]}],
  "security": [{"ecu": "pcm", "level": "01", "seed_bytes": 4, "key_bytes": 4}]
}
```

- **`publisher`**: `name` (up to 127 bytes), `contact` (255), `license` (63) and `terms` (64 KiB), plain text; the
  terms may hold line feeds and tabs. The person reads them whole, after Havne's own lines, before consenting.
- **`code`**: the module's `file` in the package and its `sha256`, 64 lower-case hex digits.
- **`ecus`**: 1 to 32 ids from the manifest's `ecus`, each once. The module talks to these and no other.
- **`services`**: 1 to 16, each `sid` two upper-case hex digits. `10`, `27`, `2C` and `3E` are declared by
  sub-function (`sub`, 1 to 14 of them); the rest take no `sub`. Declare what the module's own requests carry and
  `27` with each level's two sub-functions; the session `begin` asks and the keep-alive need no entry.
- **`security`**: up to 32 entries, one per ecu and level, with at most 7 distinct levels (service `27` holds 14
  sub-functions, two per level). Each has `ecu`, `level` (odd, `01` to `7D`, never `5F`), `seed_bytes` (1 to 255),
  `key_bytes` (1 to 58), and optionally `delay_ms` (the wait after a refused key, 1000 to 3600000, 10000 when left
  out) and `key_window_ms` (the time the module has to give the key, 50 to 4000, 1000 when left out).
- **`budget`** (1 to 1000000) lowers each call's instruction budget, and `notes` is yours.

The loader's refusals for these keys, with their fixes:

| The refusal says | The fix |
|---|---|
| `"publisher" is format 3's...` | start the manifest with `"havne_plugin": 3` |
| `"conversation" is the conversation tier's, which "tiers" doesn't list` | add `"conversation"` to `tiers` |
| `a plugin with the conversation tier names its publisher...` | add `publisher` with its four keys |
| `file 'code/guest.wasm' has SHA-256 <have>, and the manifest says <want>` | put `<have>` in `code.sha256` after each build |
| `service 27 is declared by sub-function: it needs "sub"` | list the sub-functions |
| `service 2E isn't one the conversation tier may send` | none: the tier never sends it |
| `security level 01 needs service 27 declared with sub-functions 01 and 02` | add both to the `27` entry |
| `service 27's sub lists 1 to 14 sub-functions` | at most 7 distinct levels; the same level on another ECU adds none |
| `the conversation's ecu 'tcm' isn't one "ecus" lists` | add the ECU to the manifest's `ecus` first |
| `file '...' isn't a module this Havne runs: <why>` | the module breaks a limit above; `<why>` names it |

### Consent and the fingerprint

`plugins terms <package>` prints the terms and fingerprint, and `plugins consent <package> --give <fingerprint>`
records the person's yes. A run may instead give `--consent` with 8 or more of the fingerprint's first digits,
and a terminal with no consent shows the terms and asks; the app asks in a dialog. No consent is needed on
`vcan`, where nothing reaches a car; `elm327://` asks for it even when the adapter is the simulated one.

The fingerprint is the SHA-256 of the manifest without `files` and `fixtures`, then each data file, page and the
module by path and hash, so a folder and its packed file (the module inlined under `files` as `wasm` in base64)
have one. Reformatting a JSON file changes nothing; any other change does (a value, the version, a note, the terms,
a data file, one byte of the module), and consent is asked again. The fixtures are no part of it.

### Seed and key

An unlock starts only with the person's word: the app's Unlock on Diagnostics, or `stream --unlock <ecu>:<level>`,
once in a run. Core marks the attempt in the security store, asks the seed (`27`), hands it to the module (kind 3),
and sends the key it answers (`27` and the level plus one) once, inside the level's key window. A refused key counts
as a failed attempt, and no seed is asked for that level until its `delay_ms` has run. A key longer than one request
carries is refused before any seed (an ELM327 sends one 7-byte frame, so 5 key bytes at most: `level 03's key of 16
bytes doesn't fit one request on this adapter (7 bytes)`). A lost session locks every level again. A key module (no
import; `ecuio_abi` answering 2, `ecuio_buffer`, `key(level, seed_len)`) writes the key at the buffer and answers its
length; declaring no `10 03` drops the URI's session step on its channel. A trap, a spent budget or another length ends its conversation: no key is sent, later unlocks are refused.

### Build example-conversation

The example's module enters the simulated engine's extended session, where DID `D200` answers, and computes the
key for level `01`, which opens DID `D210`; once unlocked it reads `D210` itself. You need `havne-cli` (a release,
or [built from source](../development.md#the-command-line-client)) and LLVM's `clang` with its WebAssembly linker,
`wasm-ld`.

`src/guest.c` keeps the buffer in a static array that `ecuio_buffer` names. `begin` asks the engine's extended
session and declines any other ECU. `accept` answers a seed with its key and, after an unlock or a timeout of its
own read, sets `read_due`, so the next `next_request` writes `22 D2 10` at the buffer and answers 3. The key is the
simulated engine's made-up rule (`core/src/sim/sim_security.h`): the seed's bytes in reverse order, each XORed in
turn with a letter of `HAVNE`. A real module's key is its publisher's to write.

`sh plugins/example-conversation/build.sh` builds the module with
`clang --target=wasm32 -mcpu=mvp -O2 -nostdlib -fno-builtin -Wl,--no-entry -Wl,--strip-all` and
`-Wl,--initial-memory=65536 -Wl,--max-memory=65536 -Wl,-z,stack-size=8192`, and prints its SHA-256 for
`conversation.code.sha256`:

- `-nostdlib` leaves out the C library, so the module imports nothing. `-fno-builtin` keeps clang from turning a
  loop into a call to `memcpy` or `memset`, which would be undefined; write such loops yourself.
- `-mcpu=mvp` keeps to WebAssembly 1.0. clang's default adds bulk memory, which `plugins check` lets through but
  the session refuses at connect: `the runtime refused the module: WASM module load failed: unsupported opcode`.
- `--no-entry` builds a module with no `_start`; it needs none, and an exported `_initialize` or
  `__wasm_call_ctors` is refused.
- Equal `--initial-memory` and `--max-memory` give one fixed size, here one page. wasm-ld's own stack is 64 KiB,
  more than that page holds (`initial memory too small`), so `-z stack-size` names a smaller one.

A module built in another language loads the same way when it meets the limits above; only this C build is tested
here. Check the plugin and read its data tier on `mock://`, as in steps 6 and 7:

```sh
havne-cli plugins check plugins/example-conversation
havne-cli stream "mock://x?profile=plugin.example-conversation.base" --plugin plugins/example-conversation --values --count 20
```

```output
{"type":"plugin"..."tiers":["data","conversation"]...}
{"type":"conversation"..."ecus":[{"id":"pcm","rx":"0x7E8","tx":"0x7E0"}]...}
{"type":"checked","fixtures":2...}
{"type":"session"..."profile":"plugin.example-conversation.base"...}
```

`check` reads the module against the shape limits above but doesn't run it, and `mock://` and `replay://` bind no
module: no `conversation` line. To run the conversation, `havne-cli sim mock://sim --elm327 tcp:0` serves the
simulated car as a WiFi adapter on every platform and prints its port (on Linux, `sim --on <vcan>` serves it on a
CAN interface, `socketcan://<vcan>`). In a second terminal, allow the plugin, then stream with an unlock:

<!-- doc-run: skip (needs the sim's port from another terminal, and the fingerprint plugins terms prints) -->
```sh
havne-cli plugins terms plugins/example-conversation
havne-cli plugins consent plugins/example-conversation --give <fingerprint> --consent-store consent.json
havne-cli stream "elm327://127.0.0.1:<port>?profile=plugin.example-conversation.base" --plugin plugins/example-conversation --consent-store consent.json --unlock pcm:01 --security-store security.json --values --seconds 10
```

It prints the session line with the consent, `conversation` lines reaching `"state":"talking"`, a `session` line
asking `03` `"from":"conversation"`, `{"type":"unlock",...,"outcome":"asked"}`, the conversation going through
`seed` and `key` to `"unlock":"unlocked"` (`Unlocked, level 0x01`), and values for `Extended-Session Reading`
(6700) and `Unlocked Reading` (19245); `CliPluginConversationTest.TheExampleUnlocksTheSimulatedEngine` runs it.

### Debug a module

At connect, a module that can't be bound stops the session (exit 3): `answers no guest ABI this core speaks`
(`ecuio_abi` must answer 1), a buffer outside its memory, or `can't be run: ...` (built without `-mcpu=mvp`).
Past that a mistake ends the module's conversation on that ECU, its `conversation` line saying `"state":"faulted"`
and why:

| `fault` | What the module did | The fix |
|---|---|---|
| `trap` | trapped: `unreachable`, a read or write outside its memory, a stack overflow, a division by zero | find it on the sim, with the same input |
| `budget` | ran a call past its instruction budget, often a loop that never ends | bound every loop |
| `begin` | `begin` answered something but 0, 3 or a negative number | answer one of them |
| `length` | `next_request` answered a negative length or more than 4096 | answer the request's length |
| `bound` | a request longer than the adapter sends at once (7 bytes on an ELM327) | split it into several requests |
| `service` | a request of a service the module may not send (`10`, `27`, `3E`, a write) | leave sessions and keys to core |
| `undeclared` | a service or sub-function the manifest doesn't declare | declare it, inside the ceiling |
| `key` | answered a seed with a negative length or one other than `key_bytes` | write exactly `key_bytes` bytes |
| `door`, `window`, `channel` | core's own last check refused a request, or a key inside its window, or the channel was gone | report it with the recording |

The session keeps the diagnostic session it entered and its keep-alive, and reads on; only that ECU's conversation
ends, for the rest of the session, and in the app its Unlock is gone. The `conversation` line's `words` say how an
unlock went, as `Stopped before the key was sent; level 0x01 was not unlocked` (nothing counted) or
`The module refused the key for level 0x01: invalid key (0x35). Try again in 10 s` (one failed attempt counted).
The store counts attempts by the ECU's serial, else the car's VIN, else `--vehicle`: the app's store, or the one
`--security-store` names.

**Read the recording.** `stream --record <folder>` keeps the exchange. Its `events.log` header names the plugin,
the `conversation` (the plugin's id and version, the module's SHA-256, the ECU) and the `consent` fingerprint; its
events show the session `entering` and `entered` and a `cut` line for each seed (`0x7E8 67 01: 4 bytes cut`). In
`frames.csv` a security access's bytes after the sub-function are zeroes, flagged `0x400`: a recording holds no
seed or key, and names the SHA-256 of a cut of 16 bytes or more.

**Before a car,** run the module on the simulated ECU with faults
([the simulated ECU](../simulator.md#the-simulated-ecu-havne-cli-sim)): `mock://sim?faults=late:3` answers every third
reply late (a late seed ends the unlock, nothing counted), `sessionlost:5` drops the session before every fifth
request (an open level locks again), and `sessionrefused:1` refuses each `10 03` (the seed is then refused in the
default session). Replay a recording with `replay://` to check the data tier's decoding offline: it binds no
module, and a seed it replays is zeroes. Then, on the car, keep the first runs to the default session and reads,
with the car parked and the ignition on, before an unlock.

## Where to go next

- [The field reference](../reference/plugin-manifest.md): every key of the manifest and of a fixtures file,
  generated from the schemas in `schema/`, which an editor can map to your files for completion.
- [signal-files.md](../signal-files.md): the signal files a plugin's data tier holds.
- [The command reference](../reference/cli.md): every `havne-cli` command and option.
- `plugins/example-sim/` (two modules, an enumeration, a computed signal, two variants),
  `plugins/example-car/` (eighteen modules, one variant, a gauge on every number) and
  `plugins/example-conversation/` (a module that unlocks the simulated engine): copy one and change it.
