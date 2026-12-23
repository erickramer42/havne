# Writing a plugin

A plugin is how you give Havne the signals of a car it doesn't know: one package holding the cars it is for, the
modules to ask, and the signals to read from them. This guide is for the person writing one. It builds a small
plugin step by step from `plugins/example-car/`, then shows how to test, version and share it. Every key's
rules are in [the field reference](reference/plugin-manifest.md), and `havne-cli`'s commands are in
[its reference](reference/cli.md).

## What a plugin is, and isn't

- **A package of data.** One `manifest.json` names the plugin, the cars it matches, the modules its files read and
  its variants; each variant is an ordered list of signal files
  ([signal-files.md](signal-files.md)) merged by signal key. Nothing in a data plugin runs.
- **Read-only.** A data plugin makes Havne read a module and decode what it answers. It sends no write, and it
  can't reach the network.
- **Chosen, never guessed.** Each variant registers the profile `plugin.<id>.<variant>`, which a URI's
  `?profile=` names. A VIN only proposes variants; you pick one.
- **Not signed, not a store.** Havne checks no signature and keeps no list of plugins: the app keeps the copies
  you import, and `havne-cli` reads the paths you give it.
- **More only with consent.** A plugin may also carry a module that talks to a car's module, or plans Havne runs
  against one. Those tiers name a publisher and need the person's consent first (see the end of this guide). The
  rest of it is the data tier, which every plugin has.

A plugin comes as a folder (`manifest.json`, `data/`, `fixtures/`) or packed into one file named
`<id>.havne-plugin.json`, with each data file inlined under `files` and no fixtures. You write the folder; Havne
packs it.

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
the one it is asked on; the engine's pair is the standard OBD-II one, so `tx` is left out.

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
OBD-II signals beside yours. [signal-files.md](signal-files.md) covers every key: text and enumerated signals,
computed ones, units and gauges.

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
havne-cli plugins check plugins/example-sim
```

```output
{"type":"plugin"..."id":"example-sim"..."fixtures":1...}
{"type":"variant","id":"base"...}
{"type":"variant","id":"my2019"...}
```

On Linux, `--on <vcan>` goes further: the simulated ECU answers each fixture on that CAN interface and `check`
decodes it back through the same path a car's replies take (`havne-cli sim` runs that ECU for the app too).
`plugins list` says what a package holds, or why it is refused, and `plugins match <pkg> --vin <VIN>` lists the
variants a VIN's manufacturer code and model year fall in.

```sh
havne-cli plugins match plugins/example-sim --vin ZZZFAKE11K0000001
```

```output
{"type":"match","wmi":"ZZZ","model_year":2019...}
```

A refusal names the file, line and column. The loader refuses a whole package for one bad file, so a plugin is
never half loaded.

### 7. Read with it

A session takes a plugin with `--plugin <package>` and picks a variant with the URI's `?profile=`:

```sh
havne-cli stream "mock://x?profile=plugin.example-sim.base" --plugin plugins/example-sim --values --count 6
```

```output
{...}
```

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
give, with `--wmi` and `--years` for the VINs it matches ([signal-files.md](signal-files.md)).

## Versions

- **`version`** is the plugin's own `X.Y.Z` (each part 0 to 65535, no leading zero). Raise it when the signals
  change; `put` and `drop` raise the minor for you. A recording keeps the plugin's id, version and variant
  beside the exact signal file it was read with, so a later edit never changes what an old recording means.
- **`requires.core`** is the oldest Havne core that reads the plugin. Raise it only when the plugin starts using
  something a newer core added (a newer manifest format, a signal file feature). An older core refuses the
  plugin and says which version it needs.
- **`havne_plugin`** is the manifest's format, 1 to 4. A format a reader doesn't know is refused, so a plugin
  needing the conversation tier is format 2 or later and the publisher is format 3. Format 4 is one module
  family and one protocol ([ADR-0077](adr/writes.md)); [Format 4](#format-4) says what a core reads of it.
- **`id`** is the plugin's identity: importing a plugin whose id is already there replaces it, once no session
  decodes with it.
- **`lineage`** is 32 hex digits Havne writes when it wraps a signal file, and keeps through every change; two
  packages of one id and one lineage are versions of the same plugin. Leave it out of a plugin you write by hand,
  and keep it when you edit one Havne made.

## Format 4

A format 4 manifest (`"havne_plugin": 4`, `requires.core` 0.9.3 or later: the first release after 0.9.2, which a build of this tree reports until its version bump) names one `protocol` and one `target`
ECU, states the family's memory maps once, and lists plans that name regions of the maps, never a service, an
address or a map. Its keys are in [the format 4 reference](reference/plugin-manifest-4.md); formats 1 to 3 keep
their own and load as they always did.

- **Tiers are derived.** A format 4 manifest has no `tiers`: it holds the conversation tier when it holds
  `conversation`, and the operation tier when it holds `operations`, which need `conversation` and `memory`.
- **Protocol.** `uds` loads. `kwp2000` is refused at load ("this Havne runs no kwp2000 plan"), as is a manifest
  a core doesn't read. `ecuio_plugin_protocol` reports the format and the protocol of a loaded plugin.
- **Key module.** `conversation.code` is a guest ABI 2 module: the exports `ecuio_abi` (answering 2),
  `ecuio_buffer` and `key`, with no `begin`. The module's `ecuio_abi` is called once when its conversation is
  bound to a session (not at load) and must answer 2, the key kit's ABI (`ECUIO_GUEST_KEY_ABI`); any other
  answer refuses the part. At load core checks the exports only. A folder's manifest may leave out the `sha256`
  of the module and of a helper file; core takes the file's own.
- **Memory maps.** Each map is one hardware layout, picked by the identifier `did` and its `values`; two maps
  never share a value. Ranges are named, and each plan's `regions` must name a range of every map. A map's
  `file` window and `marks` say where a file the person picks lies and what it holds; a map holds at most 8
  marks of at most 16 values of at most 32 bytes, each inside one flash range.
- **Plans.** A `dump`, `kernel_read` or `flash` plan is lowered for every map to the plan a format 3 manifest
  spells out, and every check a format 3 plan meets applies to each. Left-out keys take the defaults of the
  reference (a dump in session `10 03`, a kernel read and a flash in `10 02`, erase `FF00`, check `FF01`, data
  format `00`, a flash left by `11 01`).
- **Not run yet.** A core loads and checks a format 4 plugin, but lists no operation of it: choosing the map a
  module answers for, `flash --file`, a folder scan and the key module's runtime come later.

## Share one

- **Pack it.** A plugin shared as one file is a packed one: the manifest with each data file inlined under
  `files`, no fixtures, named `<id>.havne-plugin.json`. `plugins wrap`, `put` and `drop` write one. `put` and
  `drop` refuse a folder, and no command packs a folder you wrote: inline each data file under `files` by
  hand, or send the folder as it is to someone running `havne-cli`.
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

A plugin whose code talks to a car's module (the conversation tier), or that carries plans Havne runs against
one (the operation tier), names its publisher in the manifest, format 3: `publisher` with `name` (up to 127
bytes), `contact` (255), `license` (63) and `terms` (up to 64 KiB), all UTF-8 plain text with no control
character but line feeds and tabs in the terms. The terms are shown whole, as you wrote them, before anyone
consents; Havne's own lines come first and your terms change none of them. A plugin that reads signals only may
name a publisher or not, and needs no consent.

Nothing of the plugin's module runs against a car until the person has given consent to that version, in the
app's dialog or with `havne-cli plugins consent <package> --give <fingerprint>` after
`havne-cli plugins terms <package>` has printed the terms and the fingerprint. The fingerprint is the SHA-256 of
the plugin's contents (the manifest less `files` and `fixtures`, then each file's path and hash), so a folder
and its packed file have one, and a changed byte anywhere asks again.
[The user guide](user-guide.md#a-plugin-that-talks-to-a-module-consent-and-unlock) shows what the person sees.

A plugin that only computes a security-access key can ship a key module: a WebAssembly module that exports
`ecuio_abi` (answering 2), `ecuio_buffer` (the offset of a 4,096-byte buffer in its memory) and
`key(level, seed_len)`, and imports nothing. Havne writes the seed at the buffer and calls `key` with the seed
request's sub-function; the module writes the key at the buffer and answers its length, which must be the
level's `key_bytes`. Havne sends every request itself, so the module never sees a reply or causes a request. A
trap, a spent budget or a key of another length refuses that unlock, sends no key and stops the module for the
session.

## Where to go next

- [The field reference](reference/plugin-manifest.md): every key of the manifest and of a fixtures file,
  generated from the schemas in `schema/`, which an editor can map to your files for completion.
- [signal-files.md](signal-files.md): the signal files a plugin's data tier holds.
- [The command reference](reference/cli.md): every `havne-cli` command and option.
- `plugins/example-sim/` (two modules, an enumeration, a computed signal, two variants) and
  `plugins/example-car/` (eighteen modules, one variant, a gauge on every number): copy one and change it.
