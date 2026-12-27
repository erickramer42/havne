# Address options

The options an address takes beyond its scheme: the profile, the `did` list and the request options, and why the grammar is
strict. The forms and the sources are in [addresses.md](addresses.md).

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
      |  tx=<id>[:rx=<id>]:<DID>[-<DID>][:<type>]
```

- A DID is 1 to 4 hexadecimal digits, with no prefix.
- `tx=<id>` keys the entry by the request ID and takes no `<ecu>`: `7E0` is answered on `7E8`, `18DA10F1` on
  `18DAF110`; `rx=<id>` overrides that (`tx=7E0:rx=7E1:F190`), in the request ID's width (11-bit or 29-bit).
  No probe confirms the pair yet.
- `<ecu>` is the ECU's response ID in bare hex (`7E9`). An 11-bit ID from `9` to `7FF` is asked on the ID 8
  below it (`7E9` on `7E1`); a 29-bit `18DA<a><b>` on `18DA<b><a>`. With no ECU, `7E8` is used, asked on `7E0`.
- A single DID is polled over and over. A range (`1E00-1EFF`) is scanned once, and each DID that answers joins
  the polled set.
- `<type>` is `hex` (the default: the reply's bytes as pairs), `text`, `u8`, `u16`, `u24`, `u32`, `i8`, `i16`,
  `i24` or `i32` (big-endian, no scaling).
- Several `did=` keys add up. A DID listed twice is kept once. At most 1024 DIDs to poll, 1024 to scan and 32
  ECUs.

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

## Why

The decisions behind the grammar are in the ADRs: [profiles, the request engine, uds-generic and the extended
session](adr/requests.md),
[replay and replay faults](adr/transports.md), [SocketCAN](adr/socketcan.md), [the simulated ECU](adr/simulator.md),
[J2534](adr/j2534.md) and its [backend](adr/j2534-backend.md), [ELM327](adr/elm327.md), [app streams](adr/app-streams.md) and
[Service 01 coverage](adr/signals.md).
