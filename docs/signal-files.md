# Signal files: writing your own signals

A signal file describes signals no built-in set has: a manufacturer's
DID, a PID decoded your own way, a value computed from others. It is
JSON with no code that the app and `havne-cli` read alike
(`ecuio_signal_file_load`, `signals.h`). The reasons are in
[ADR-0051](adr/signal-files.md).

## A first file

```json
{
  "havne_signals": 1,
  "name": "Daily driver extras",
  "source": { "name": "Written by hand for the daily driver" },
  "extends": "obd2",
  "ecus": [ { "id": "tcm", "rx": "7E9" } ],
  "signals": [
    {
      "key": "tft",
      "name": "Trans Fluid Temp",
      "ecu": "tcm",
      "read": { "service": "22", "number": "D100" },
      "field": { "byte": 0, "bits": 8 },
      "scale": 1, "offset": -40,
      "unit": "°C", "group": "engine"
    }
  ]
}
```

This reads DID 0xD100 (made up) from the module answering on 0x7E9
(asked on 0x7E1), takes its first data byte, subtracts 40 and shows
degrees Celsius beside every `obd2` signal. Find real DIDs with the DID
scan (`profile=uds-generic`, `scan=first`, [addresses.md](addresses.md))
and check each with **Read once**; nothing writes to the car.

## Using a file

- **`havne-cli signals check <file>`** reads the file as a session
  would: `signal_file`, `signal_def` per signal, `unit` per unit that
  never converts; a refusal is an `error` line and exit 3.
- **`havne-cli stream <uri> --signals <file> --values`** reads through
  the file's profile (`user.<slug>` of its `name`); a URI naming another
  profile is a usage error. `havne-cli sim ... --signals <file>` makes
  the simulated ECU answer its Service 22 DIDs.
- **The app, Settings, Signals:** **Import a signal file** adds a file to
  the picked vehicle (a refusal shows its reason); each file is a profile
  under Connection's **Profile**. **Remove**, **Duplicate** and **Save a
  copy** (byte for byte, no VIN) manage them. **Your own signals** writes
  the vehicle's file `<vehicle> own` one signal at a time; **Read once**,
  with no session connected, shows the request, reply bytes and decoded
  value, or the refusal by name. Imports live in `plugins/` of the app's
  data folder (or `HAVNE_SETTINGS_DIR`).
- **A recording** copies the file as `signals.json` (SHA-256 on
  `events.log`'s header); a replay decodes with it, or with the current
  profile, saying why, when the hash differs.

## The file

One JSON object. A key starting `x-` is ignored; any other unknown key
refuses the file.

| Key | Required | What it holds |
|---|---|---|
| `havne_signals` | yes, first | Format `1`; `2` (computed signals reading a computed signal); `3` (files read together); `4` (functions with a past). A version this Havne doesn't read is refused |
| `name` | yes | 1 to 63 bytes; the profile is `user.<slug>` made from it |
| `source` | yes | Attribution, below |
| `extends` | no | `obd2` only: load that set first, then this file's signals |
| `needs` | no | Format 3: keys read from another file (below) |
| `ecus` | no | The modules read from (below) |
| `signals` | yes | The signals |
| `notes` | no | Free text |
| `parts`, `base_modules` | merged sets only | Written by Havne (below) |

### `source`

Kept with every copy. Only `name` is required; `url`, `commit`,
`license` and `modified` are free text, all filled for a file converted
from another project's data, whose terms govern it (OBDb: CC-BY-SA-4.0).

### `extends`

`"extends": "obd2"` loads the `obd2` set first. In formats 1 and 2 a
signal named as one of `obd2`'s (`Boost`) replaces it, and `obd2`'s
computed signals reading a replaced one read yours (keep kPa). Refused,
naming the computed signal: a replacement that is text, is computed in
format 1, or that `obd2`'s Boost would read past its 30 s bound, and a
computed one making a circle or a chain over 8 deep.

### `ecus`

At most 32, the base set's counted; all IDs 11-bit or all 29-bit
(`obd2`'s are 11-bit).

| Key | What it holds |
|---|---|
| `id` | Required: 1 to 31 of `a`-`z`, `0`-`9`, `_`; what a signal's `ecu` names |
| `rx` | Required: the reply ID in hex, 11-bit (`7E9`) or 29-bit (`18DAF110`) |
| `tx` | The request ID, same width. Optional only where the standard gives it: rx - 8 for `7E8` to `7EF`, swapped `18DAxxF1` for `18DAF1xx` |
| `name` | What a screen calls the module, 1 to 63 bytes; default the `id` in upper case |
| `session` | `"default"` or `"extended"`: the session its signals are read in; `programming` is refused |
| `reads` | `false` marks a module the file declares but asks nothing of |
| `session_parts`, `part` | Merged sets only (below) |

A signal with no `ecu` reads the first module; with no `ecus`, a file
extending `obd2` reads its engine ECU (`7E8`, asked on `7E0`) and one
extending nothing can have no signal that reads a reply. `name`,
`session` and `reads` need Havne 0.9.1 or later.

## Signals

| Key | Required | What it holds |
|---|---|---|
| `key` | yes | 1 to 31 of `a`-`z`, `0`-`9`, `_`, unique in the file; computed signals and conditions refer to it |
| `name` | yes | Shown by Live and logs, 1 to 31 bytes, unique (a repeat is allowed in format 3) |
| `kind` | no | `number` (default), `text`, `hex`, `enum` or `computed` |
| `ecu` | no | An `id` from `ecus` |
| `read`, `field` | all but computed | Below |
| `scale`, `offset` | no | value = raw x scale + offset; 1 and 0 |
| `unit` | no | 0 to 15 bytes, shown as written (Units) |
| `decimals` | no | 0 to 3 |
| `group` | no | `engine`, `air`, `fuel`, `oxygen sensors`, `emissions`, `vehicle`, `electrical` or `diagnostics` (spaced as written); else Other |
| `plot` | no | 0 to 255: 0 not plotted at start, else its place among those plotted |
| `gauge` | no | Number and computed only (Gauges) |
| `description` | no | 1 to 240 bytes: a sentence about the signal, beside its name, refused when a spreadsheet would run it as a formula. `signals check`, `plugins check` and the Live view's tooltip on the name show it. Needs Havne 0.9.3 or later. Not in `ecuio_signal_def_t` (its size stays): the def carries `ECUIO_DEF_FLAG_DESCRIBED` and `ecuio_signal_file_description(file, def)` returns it, "" for none or a base set's def; `ecuio_recording_signal_description` gives it for a recording opened through its frames with the file; Python's `SignalFile.description(key)` |
| `expr`, `max_age` | computed | Below |
| `values` | enum | Below |
| `part`, `replaced` | merged sets only | Below |

**`read`:** `service` `"01"` with a PID (two hex digits, `"0C"`) or `"22"` with a DID (four, `"D110"`); signals on one reply share a request.

**`field`:** where the value sits in the reply's data after its echo.

| Key | Default | What it means |
|---|---|---|
| `byte` | required | First byte; 0 is the first data byte (J1979's A) |
| `bits` | 8 | Width, 1 to 32 (numbers and enums) |
| `bit` | 0 | First bit within `byte`, 0 to 7, little-endian only |
| `order` | `"be"` | `"be"` (whole bytes, `bits` a multiple of 8, `bit` 0) or `"le"` (needed for a field narrower than a byte) |
| `signed` | `false` | Two's complement, sign-extended from `bits` |
| `bytes` | 0 | Text and hex: byte count, 0 for the rest of the reply |

**Text and hex** (`"kind": "text"` shows ASCII, else `.`;
`"hex"` shows pairs) take `bytes`, not `bits`, and no scale, unit or
gauge. **Enumerations** (`"kind": "enum"`) take `"values": { "0":
"Park", "3": "Drive" }`, decimal raw value to label, at most 256
entries, labels at most 27 bytes; an unlabeled value shows as its
number.

### Computed signals

Worked out in core from other signals; no `read` or `field`:
```json
{
  "key": "boost", "name": "Boost", "kind": "computed",
  "expr": "obd2.map - obd2.baro",
  "max_age": { "obd2.baro": 30 },
  "unit": "kPa", "decimals": 0, "group": "air", "plot": 1
}
```

- **`expr`:** `+ - * /` with the usual precedence, parentheses, decimal
  constants, inputs by key (`tft`, or `obd2.<key>` of the base set).
  At most 4 inputs and 16 constants. Format 1: 16 operations, no calls.
  Formats 2 to 4: 33 steps, `min`, `max`, `abs`, `clamp`, `sqrt`, `round`,
  `floor`, `ceil`, comparisons, `if`, `all`, `any`, `not` (ADR-0062). Format
  4 adds `prev`, `rate`, `smooth` and `total` (Format 4, below). An
  input is a number, an enumeration, or in formats 2 to 4 a computed signal
  (8 deep, no circle). Division by zero or a non-finite result gives no value.
- **`obd2` keys:** `pid_0b` (a PID's first field), `pid_14_1` to
  `pid_14_7` (later ones), and `load` 04, `coolant` 05, `map` 0B, `rpm`
  0C, `speed` 0D, `iat` 0F, `maf` 10, `throttle` 11, `fuel_level` 2F,
  `baro` 33, `module_voltage` 42, `ambient` 46, `oil_temp` 5C.
- **`max_age`:** a value is computed when an input updates, only while
  every input is fresh: 3 s by default, 0.1 to 60 s per input. It must
  cover the gap between two inputs' reads, or on a large set the signal
  never has a value. A key starting with a digit can't be read by one.

`havne-cli signals expr --signals my.json "coolant - 40"` shows what an
expression reads or where it is refused. `--value coolant=95@1.5` (age
in seconds after `@`) works it out, `--key <key>` checks it as an edit
of that signal, `--plugin <pkg> --variant <id>` takes a plugin's
variant; with no expression it lists each signal's names. The app's Add
a signal has a computed type.

### Units

A unit shows as written and converts for the imperial display
([ADR-0022](adr/signals.md)) only when written exactly: `km/h` to `mph`,
`°C` to `°F`, `kPa` and `bar` to `psi`, `g/s` to `lb/min`, `km` to `mi`,
`Pa` to `inH2O`, `L/h` to `gal/h`, `N·m` to `lb·ft`. Any other unit
(`%`, `V`, `rpm`) loads and never converts; `signals check` lists
those, so `kph` doesn't pass for `km/h`.

### Gauges

`"gauge": { "min": 40, "max": 130, "warn_low": 60, "warn_high": 110 }`
on a number or computed signal: `min` below `max` required;
`warn_low` (at or below it warns) and `warn_high` (at or above it
warns, above `warn_low`) optional and within the range. All are in the
signal's `unit`, after `scale` and `offset`. A range sharing nothing
with what the field can read is refused; a computed signal's isn't
judged. `signals check`, `plugins check`, `stream` and Python's
`SignalFile.gauge(key)` report it; the app's dials don't read it.
`gauge` needs Havne 0.7.2 or later (name it in a plugin's
`requires.core`).

## Format 3

`"havne_signals": 3` is for files read together
([ADR-0065](adr/app.md)); Havne 0.9.1 or later reads it. It keeps format
2's expressions and:

- A name may repeat; a key still names one signal. No `obd2` signal is
  replaced: one with the same name sits beside it.
- One address, one signal: two signals reading the same module, request
  and field are refused (one at an `obd2` address is taken beside it).
- **`needs`:** `"needs": ["oil_t"]` lists keys a computed signal reads
  from another file. Each is given once, is not defined here, is never
  `obd2.<key>` and is read by an expression, else refused.

Loaded alone, a computed signal reading a needed key is checked whole,
then left out with a note along with what is computed from it; read with
a file defining the key, it computes. A plugin's data file takes `needs`
too. The app's form fills `needs` and raises the file to 3 on Save.

## Format 4

`"havne_signals": 4` adds the functions with a past
([ADR-0098](adr/signals.md)); Havne 0.9.4 or later reads it. It keeps
format 3's meaning, so raising a format 1 or 2 file to 4 also stops its
signals replacing `obd2`'s by name. An older Havne refuses the file by its
format; a file of format 1 to 3 that calls one is refused naming format 4.

```json
{ "havne_signals": 4, "name": "Mine", "source": { "name": "mine" },
  "extends": "obd2", "signals": [
  { "key": "accel", "name": "Acceleration", "kind": "computed",
    "unit": "km/h/s", "expr": "smooth(rate(obd2.speed), 0.5)" },
  { "key": "air_used", "name": "Air used", "kind": "computed",
    "unit": "g", "expr": "total(obd2.maf)" } ] }
```

- `prev(x)`: the sample before the newest.
- `rate(x)`: change per second between the two newest samples.
- `smooth(x, seconds)`: a first-order low-pass with that time constant;
  `seconds` is a written number from 0.1 to 600.
- `total(x)`: `x` summed over seconds since the session's start, by
  trapezoids (divide a per-hour quantity by 3600 in `x`).

`x` is a number that reads at least one signal; one call may sit inside
another, at most 4 an expression. A call takes a sample when the frame
fed a signal under `x` and `x` has a value. Two samples are joined when
the later comes no more than `x`'s age bound after the earlier (the
smallest `max_age` among the signals under it, else 3 s): past that,
`prev` and `rate` have no value until the next joined pair, `smooth`
restarts and `total` adds nothing and keeps its sum. A reconnect, a sleep
and a stall are all such gaps. Every function starts empty with the
session, and a recording begun mid-session is read with each empty at its
first frame (`signals.csv` keeps what the session showed). `signals expr
--value` and `ecuio_signal_file_evaluate` keep nothing, so they answer as
at a first sample: `smooth` the value, `total` 0, `prev` and `rate` no
value with why `past`.

### A set made of several files

`ecuio_signal_file_merge` layers loaded files, later over earlier, with
`obd2` beneath: the same key, or the same address (module, request,
field), takes that signal's place (an address match keeps the earlier
key beside its own); any other signal is added. Modules at the same
reply and request IDs are one, under the earliest `id`. Left out with a
note: a module whose reply ID another answers under another request ID,
a module past 32, a file of the other ID width, a computed signal
reading an absent key, a text or a left-out signal. The result is one
format 3 file (format 4 when a part is) (a recording's `signals.json`), profile `merged.` plus 16
hex digits of the parts in order, never imported or part of another.

| Key | Where | What it holds |
|---|---|---|
| `parts` | file | 1 to 16 entries in read order (0 with `base_modules`) |
| `base_modules` | file | `"obd2"`: its modules without its signals; not with `extends` |
| `profile`, `name`, `format` | a part | Required: its own profile, name and format |
| `source` | a part | Required, whole: each part keeps its license |
| `plugin` | a part | `id`, `version` (`1.2.3`), `variant`, all required |
| `fingerprint` | a part | 64 lower-case hex digits |
| `part` | signal, ECU | Index into `parts` |
| `replaced` | signal | Keys of the signals it took the place of |
| `session_parts` | ECU | Indexes of the parts asking it extended |

## What is refused at load

Everything is refused when loaded, by the app and `signals check`
alike, naming the line, column and key, never the path
(`line 7, column 5: ecu 'bcm': rx 7B8 needs a tx`). Bounds: a file is
1 MiB of UTF-8 (a variant's written file 4 MiB); 1024 signals a file
(16,384 for a variant's files or a merge); 32 modules; 1024 requests an
ECU, the base set's counted; 16 files read together.

- **Shape:** not JSON, a duplicate or unknown key, a wrong type, a
  missing required key, an unreadable `havne_signals`, any bound.
- **Signals:** a duplicate `key`; a `field` the decoder can't read;
  `bits` on text or hex; an unlisted `ecu`; a bad `expr` or `gauge`.
- **Formula injection:** a name, unit or label starting with `=`, `+`,
  `-`, `@`, a tab or a CR ([ADR-0049](adr/recordings.md)).
- **Modules:** a missing or wrong-width `tx`, more than 32, mixed 11-bit
  and 29-bit IDs.
- **Format 3:** two signals at one address, a bad need, `needs` in
  format 1 or 2, merged-set keys outside a merged set.
- **Format 4:** `prev`, `rate`, `smooth` or `total` in format 1 to 3, a
  fifth call, a call over constants alone or a comparison, `smooth`'s
  seconds not a written number from 0.1 to 600.

## Importing an OBDb signal set

`havne-cli signals import obdb` converts an [OBDb](https://github.com/OBDb)
set you have on disk (Havne ships and fetches none):

```sh
havne-cli signals import obdb default.json --out extras.json --year 2019   --url https://github.com/OBDb/<repository> --commit <the commit>
```

It writes the file whole or not at all, one `import_note` line per
conversion, difference and signal left out, then `imported` counts and
`signals check`'s lines; a non-OBDb set is an `error` line and exit 3.
`--alone` leaves `obd2` out of the module count. The app's **Import an
OBDb set** (Settings, Signals) takes an **OBDb model year**, reports,
and **Keep** adds the file as "<label> OBDb" (a repeat replaces it). The
`source` names OBDb's editors, the license, your URL and commit.

- **Converts:** Service 01 and 22 commands on 11-bit IDs (`hdr` is the
  request ID, `rax` the reply ID; none: 7E0 to 7E7 takes the reply 8
  above, else left out; a model-year `filter` needs `--year`). Bits
  count from the top of the first byte after the echo: whole bytes are
  big-endian (little under `blsb`), a field within one byte
  little-endian. `sign`, `mul` / `div`, `add`, units, a `map` as an
  enumeration, the first part of `path` as the group, and a `ratio` of
  two converted signals as a computed signal.
- **Differs, noted:** `min`/`max`, `nullmin`/`nullmax`, `freq`, `din`.
- **Left out:** Service 21, K-line, 29-bit IDs, extended addressing,
  functional requests, hidden signals, fields over 32 bits and any
  field across bytes that isn't whole bytes.
