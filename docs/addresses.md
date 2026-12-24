# Addresses

An address tells Havne where a session's frames come from and how to read them. It is the text in Settings'
Connection field, the argument `havne-cli` takes (`stream`, `log`, `clear` and the rest) and what the Python
bindings take to open a session. The [user guide](guides/user-guide.md) says where each task starts; this page is
every form and option.

```
<scheme>://<where>[?<key>=<value>[&<key>=<value>...]]
```

The scheme is `mock://`, `replay://`, `elm327://`, `dvi://`, `socketcan://` or `j2534://`; `<where>` is a
label, recording, port, interface or adapter; options are separated by `&`. A malformed address is refused
before any port, driver or interface is opened, naming the key and what it should hold. A well-formed one can
still fail at the hardware.

## Rules every address follows

- The scheme takes any case; keys, `bt:` and `ble:` are lower case.
- A key the scheme doesn't take is refused, listing the keys it does.
- A key given twice takes its last value, except `did`, whose values add up. Every value given is checked, a
  bad first one included.
- An option with no `=` or nothing after it, an empty option (`&&`, a leading or trailing `&`) and a bare
  trailing `?` are refused.
- At most 16 `key=value` pairs.
- Numbers are decimal, or hexadecimal with a `0x` prefix (`0x7E8`). A DID in `did=` is bare hexadecimal with
  no prefix.
- Nothing is percent-decoded; a path or value can't hold `?` or `&`.
- Paths must be absolute: on Windows a drive (`C:\` or `C:/`) or a network share (`\\server\...`), elsewhere a
  leading `/`.

## Which scheme takes which option

| Option | `mock://` | `replay://` | `elm327://` | `dvi://` | `socketcan://` | `j2534://` |
|---|---|---|---|---|---|---|
| `profile` | yes | yes | yes | yes | yes | yes |
| `did` | yes | yes | yes | yes | yes | yes |
| `diagnose` | yes | no | yes | yes | requesting only | yes |
| `speed`, `loop`, `from`, `to`, `faults`, `seed` | no | yes | no | no | no | no |
| `baud` | no | no | yes | yes | yes | yes |
| `serial` | no | no | yes | yes | no | no |
| `flags` | no | no | no | no | no | yes |
| `filter` | no | no | yes | yes | yes | yes |
| `txid`, `poll`, `probe`, `identify`, `pack`, `packframes`, `scan`, `gap`, `session`, `keepalive_ms` | no | no | yes | yes | requesting only | yes |
| `hold` | no | no | no | no | no | yes |
| `protocol` | no | no | yes | no | no | no |

"Requesting only" on `socketcan://` means a profile that asks an ECU (`obd2`, `uds-generic`, or a signal
file's or plugin's that declares ECUs); a listening session refuses those keys. `did` with any profile but
`uds-generic` is refused.

## The sources

### mock://

```
mock://<label>[?profile=<name>][&did=<entries>][&diagnose=0|1]
```

A simulated vehicle that needs no hardware; the label is free text. The default profile `mock` is a drive
cycle with a diagnostic report; its signals include `Ambient Air Temp` (`id:15001`, the cold start's outside
air) and `Knock Retard` (`id:16001`, degrees of spark pulled now and then on full boost). `diagnose=0`
turns off the simulated trouble codes, readiness and freeze frame (default on). Under `profile=obd2`,
or a file or plugin that extends it, the car answers the OBD-II PIDs its drive cycle gives; the rest of
`obd2`'s signals read as not sent. A profile that reads other ECUs (`ecus` of a signal file or plugin,
`uds-generic`'s `<ecu>:`) gets a channel each after the engine ECU's, four in all; those ECUs answer no
OBD-II PID. The engine ECU also answers Service 06 (`havne-cli monitors`): four monitors, one failing.

### replay://

```
replay://<absolute path>[?speed=<factor>][&loop=0|1][&from=<s>][&to=<s>][&faults=<list>][&seed=<n>][&profile=<name>][&did=<entries>]
```

Plays a recording back. The path is a recording's folder or its `frames.csv` (a path ending `.csv`, any case,
is the file); a relative path is refused. The default profile is `raw` (frames, no decoding); a recording made
under a profile reads with it through `profile=`.

| Option | Holds | Default | Meaning |
|---|---|---|---|
| `speed` | 0.1 to 100, up to three decimals, or `max` | 1 | Playback speed as a factor of the recording's own timing. `max` plays with no waiting. |
| `loop` | `0` or `1` | 0 | `1` starts over at the end. A recording with no span of time can't loop and is refused. |
| `from` | seconds, up to three decimals | the start | Where to start, in the recording's own seconds (the viewer's, `view`'s and `info`'s). |
| `to` | seconds, up to three decimals | the end | Where to stop. Must be after `from`. A stretch with no frames in it is refused with the range the recording does hold. |
| `faults` | `<kind>:<percent>`, joined by `,` | none | Damages the frames on the way out, to test how a consumer copes. Kinds: `drop`, `overflow`, `corrupt`, `truncate`, and `stall:<percent>:<ms>` (1 to 10000 ms). Each kind once; a percent above 0 and at most 100, up to three decimals. |
| `seed` | 1 to 4294967295 | 1 | Seeds the choice of damaged frames, so the same address gives the same damage on every run and every platform. |

```
replay:///data/recordings/run1?faults=drop:2,stall:0.5:200&seed=7
```

### elm327:// over a serial port

```
elm327://<port>[?baud=<rate>][&serial=<rate>][&profile=...][&<request options>]
```

An ELM327 or STN adapter on a USB or paired Bluetooth port: `COM1` to `COM255` on Windows (`COM05` is
refused), a `/dev/` path elsewhere. The default profile is `obd2`.

| Option | Holds | Default | Meaning |
|---|---|---|---|
| `baud` | `500000` or `250000` | 500000 | The vehicle's CAN rate, which picks the adapter's protocol. |
| `serial` | 300 to 4000000 | 38400 | The serial port's own bit rate. A Bluetooth port ignores it. |

```
elm327:///dev/ttyUSB0?baud=250000&profile=raw
```

### elm327:// over TCP (a WiFi adapter)

```
elm327://<a.b.c.d>:<port>[?baud=<rate>][&profile=...][&<request options>]
```

A WiFi adapter, or `havne-cli sim --elm327`, as a socket: four decimal numbers 0 to 255, a colon and a port 1
to 65535 (no host names, IPv6 or leading zeros). `serial` is refused; the other options are the serial form's.

### elm327:// over an app's stream

`elm327://bt:<address>` (paired adapter) or `elm327://ble:<address>` (Bluetooth LE): a link the app opens and
hands to the session, written when an adapter is picked; only a stream the app opened connects. `serial` is
refused; the other options are the serial form's.

### dvi:// (an OBDX Pro)

```
dvi://<port>[?baud=<rate>][&serial=<rate>][&profile=...][&<request options>]
```

An OBDX Pro read through its own binary DVI frames rather than ELM327 text, on any port `elm327://` takes
(serial, TCP or the app's stream) and with its options, `protocol` aside; `baud` is 500000 or 250000, the
profile `obd2`. The session enters DVI from ELM327 mode with `DXDP1` after `ATZ`'s banner, which
`elm327://` never sends; an adapter that answers it `?` is refused, pointing at `elm327://`
([ADR-0074](adr/transports.md)). Its channels are the profile's plus every module that answers the start's
functional `01 00`, as on `elm327://`.

### socketcan:// (Linux)

```
socketcan://<interface>[?profile=...][&baud=<rate>][&filter=<ids>][&<request options>]
```

A CAN interface already up (`can0`, `vcan0`; Havne never configures it), 1 to 15 letters, digits, `_`, `-` or
`.`. Not on Windows, macOS or Android. The default profile `raw` listens and sends nothing (a listen-only
controller or `vcan` will do); a profile that asks an ECU needs a controller that can send, at the right rate.

| Option | Holds | Default | Meaning |
|---|---|---|---|
| `baud` | `500000` or `250000` | none | The rate the controller must already run at; refused if it differs. A requesting session on a real controller needs it. A virtual interface ignores it. |
| `filter` | listening: 1 to 8 CAN IDs joined by `,`, each with an optional `/mask`; requesting: one receive ID | the whole bus (listening) | Listening: frames to hear (`0x7E8,0x18DA00F1/0x1FFF00FF`); an ID above 0x7FF is 29-bit, no mask matches the whole ID. Requesting: the ID replies arrive on. |

```
socketcan://can0?baud=500000&filter=0x7E8,0x7E9
```

### j2534:// (Windows)

```
j2534://[<selector>][?baud=<rate>][&flags=<bits>][&profile=...][&<request options>]
```

A J2534 pass-thru adapter through its vendor's driver; Windows only. The default profile is `obd2`.

| Selector | Meaning |
|---|---|
| (empty) | The first adapter found. |
| a name | An installed adapter whose name matches, any case. |
| a path | A driver DLL loaded directly: anything holding `\` or `/`, or ending `.dll`; must be absolute. |

| Option | Holds | Default | Meaning |
|---|---|---|---|
| `baud` | a nonzero number | 500000 | The CAN rate passed to the adapter. |
| `flags` | a number | 0 | Connect flags, passed to the adapter as given. The 29-bit flag is added when the channels use 29-bit IDs. |

```
j2534://<the adapter's name>?profile=raw&poll=0x0C
```

## Options every scheme with a profile takes

### profile

`profile=<name>` chooses how frames are read; the default is `mock` for `mock://`, `raw` for `replay://` and
`socketcan://`, `obd2` for `elm327://`, `dvi://` and `j2534://`. The name is 1 to 63 characters, matched
exactly; an unknown name is refused.

| Profile | What it does |
|---|---|
| `mock` | The simulated vehicle's signals. |
| `raw` | Frames only: no decoding, no requests. On `elm327://`, `dvi://` and `j2534://` it listens to the engine ECU, and with `poll=` it asks. |
| `obd2` | The standard OBD-II readings: requests, supported-PID probe, vehicle identification, trouble codes. |
| `uds-generic` | Service 0x22 reads of the DIDs `did=` lists. |
| `user.<name>` | A signal file loaded by the app or `havne-cli --signals` ([signal-files.md](signal-files.md)). |
| `plugin.<id>.<variant>` | A variant of a loaded plugin. |

### did

`did=<entry>[,<entry>...]` lists the DIDs `uds-generic` reads. It is required with that profile and refused
with any other.

```
entry := [<ecu>:]<DID>[-<DID>][:<type>]
```

- A DID is 1 to 4 hexadecimal digits, with no prefix.
- `<ecu>` is the ECU's response ID in bare hex (`7E9`). An 11-bit ID
  from `9` to `7FF` is asked on the ID 8 below it (`7E9` on `7E1`); a
  29-bit `18DA<a><b>` on `18DA<b><a>`. With no ECU, `7E8` is used, asked
  on `7E0`.
- A single DID is polled over and over. A range (`1E00-1EFF`) is scanned
  once, and each DID that answers joins the polled set.
- `<type>` is `hex` (the default: the reply's bytes as pairs), `text`,
  `u8`, `u16`, `u24`, `u32`, `i8`, `i16`, `i24` or `i32` (big-endian, no
  scaling).
- Several `did=` keys add up. A DID listed twice is kept once. At most
  256 DIDs to poll, 1024 to scan and 32 ECUs.

```
j2534://?profile=uds-generic&did=7E9:1E00-1E1F,7E9:1E1C:u16
```

## Request options

These apply to `elm327://`, `dvi://`, `j2534://` and a requesting `socketcan://`.

| Option | Holds | Default | Meaning |
|---|---|---|---|
| `filter` | a CAN ID, 1 to 0x1FFFFFFF | the profile's | The receive ID. Replaces the profile's ECUs with this one. |
| `txid` | a CAN ID, 1 to 0x1FFFFFFF | the profile's, else 0x7E0 | The transmit ID. With no `filter`, every ECU of the profile asks on it. |
| `poll` | a PID, 0x00 to 0xFF | none | Asks this one Service 01 PID, over and over, instead of the profile's rotation. `0x00` asks the supported-PID bitmap. Needs a channel, from `filter` or the profile. On `raw` over `elm327://`, `dvi://` or `j2534://` it makes the session ask; `socketcan://` refuses it with `raw`. |
| `probe` | `0` or `1` | 1 | Walk the supported-PID bitmaps first and drop what the car can't answer; `0` sends the profile's requests as written. Off with `poll`. A car that answers exactly one of PID 13 and PID 1D also has its O2 sensor signals labeled by bank and sensor (`O2 B1S1 Voltage`); otherwise the static names stay. |
| `identify` | `0` or `1` | 1 | Read the VIN, calibration IDs and other identification at the start. Off with `poll`; only in a session that asks. |
| `diagnose` | `0` or `1` | 1 | Read trouble codes, readiness and freeze frame at the start. Off with `poll`; only in a session that asks. |
| `pack` | `0` or `1` | 1 | Ask several Service 01 PIDs in one request. Only with the probe on; `0` asks one per request. |
| `packframes` | 1 to 15 | 2 on `j2534://`, no limit elsewhere | The most CAN frames a packed reply may take (`1` packs only what fits one frame, `15` sets no limit). Refused with `pack=0`, `probe=0` or `poll=`. |
| `scan` | `turns` or `first` | `turns` | With `uds-generic` ranges: `turns` alternates the scan with the polled DIDs, `first` scans fully before polling. `first` is refused with any other profile. |
| `gap` | `0` to `60000`, decimal ms | the transport's floor (5 ms on `j2534://`, 20 ms on `elm327://`, `dvi://` and `socketcan://`) | The least time between the starts of two requests on a channel. |
| `hold` | `0` or `1` | 1 | `j2534://` only, two or more modules: no other module is asked while one's reply comes in segments. A reading a module has never answered stops holding the others after two unanswered waits, but for every eighth ask. `0` turns it off. |
| `session` | `01` or `03` | `01` | With `uds-generic`: `03` enters the extended session before the reads, keeps it alive and returns to the default at the end; a module that refuses it is read in the default session, the refusal named. `01` sends no session request. `03` is refused with any other profile. `3` and `0x03` are `03`. |
| `keepalive_ms` | 500 to 4500 | 2000 | Time with nothing sent before a tester-present goes out; a module with readings due sends none. Needs `session=03`. |

Channels, from the profile or from `filter` and `txid`, must all be 11-bit or all 29-bit. A session with nothing to ask and no channel is refused.
A channel whose `txid` is functional (`0x7DF`, any `18DBxxF1`) or not its reply ID's pair (both one width; OBD range: the reply 8 above; `18DA`: swapped) only reads: never unlocked, written, reset, cleared or taken as the engine module.

```
elm327://COM5?profile=obd2&probe=0&identify=0
j2534://?profile=uds-generic&did=7E9:D200-D203&session=03&keepalive_ms=1500
```

## The simulated ECU (havne-cli sim)

`havne-cli sim` takes addresses of its own, describing the car it plays.

| Address | Meaning |
|---|---|
| `mock://sim[?values=drive\|canned][&modules=1\|2][&profile=<name>][&vin=<VIN>][&faults=<list>]` | The simulated car: moving `drive` values (default) or fixed `canned` ones; `modules=2` adds a second module; `profile=` serves a profile's DIDs and isn't taken with `modules=2`; `sessions=1` (only with `profile=`) gives the profile's modules the extended session. |
| `replay://<absolute path>[?loop=0\|1][&from=<s>][&to=<s>][&vin=<VIN>][&faults=<list>]` | A recording's replies, played as an engine ECU. |

- `vin=` is 17 characters of the VIN alphabet, upper case, no I, O or Q;
  left out, a made-up VIN is used.
- The simulated car answers Service 06 for the bitmaps and the same four monitors as `mock://`.
- `faults=` takes `<kind>:<n>` (every n-th reply, n 1 to 10000) joined
  by `,`: `silent`, `late`, `pending` (a "response pending" first),
  `bad_sequence` and `stalled` (the last two only on multi-frame
  replies). Aim one at a module by reply ID, `late:3@7EA` (at most 32
  aims); each module counts its own. These are not the replay session's
  `faults`. `mock://` also takes:
  - `relock`, with `gateway=` only: the gateway locks again before every
    n-th request it lets through.
  - `sessionlost` (the session left before every n-th request heard in
    it) and `sessionrefused` (every n-th `10 03` answered `7F 10 22`):
    only a module with an extended session.
  - Counts, the first n and then never, on the engine ECU alone:
    `entryunanswered` (a `10 02` unanswered), `seeddelay` (a seed
    answered `7F 27 37`) and `busyrepeat` (a request in the programming
    session answered `7F <service> 21`).

  A fault no module takes, or aimed at a module it never strikes, is
  refused.
- `delay=<p50 us>:<p99 us>` (99th at most 10 s), `fc=<us>` (Flow Control
  to first Consecutive Frame) and `cf=<us>` (least gap between
  Consecutive Frames), each at most 1 s, make the car answer at a car's
  pace; `delay=` draws a log-normal. `seed=<n>` repeats a run. Each
  takes `@<reply ID>` to aim at one module.
- `busy=ignore` or `busy=21` sets what a module does with a request that
  arrives mid-answer: ignore it, or answer `7F <service> 21` at once; it
  takes `@<reply ID>` too. `bus=<kbit/s>` (1-1000) makes the modules'
  frames share the bus, each 111 bits; `havne-cli sim --elm327` refuses
  it. With none of these keys a reply starts at once and a busy module
  ignores another request.
- The simulator also holds a K-line module with a KWP2000 bootloader ([ADR-0078](adr/requests.md)); no address reaches it yet.

## Why

The decisions behind the grammar are in the ADRs: [profiles, the request engine, uds-generic and the extended
session](adr/requests.md),
[replay, replay faults and SocketCAN](adr/transports.md), [the simulated ECU](adr/simulator.md),
[J2534](adr/j2534.md), [ELM327 and app streams](adr/elm327.md) and
[Service 01 coverage](adr/signals.md).
