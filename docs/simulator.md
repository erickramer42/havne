# The simulated ECU for your own tests

`havne-cli sim` is a car with no car: an engine ECU, and modules beside it if you ask, answering OBD-II and UDS
requests over ISO-TP. Anything that talks to a car can be tested against it, Havne or not: a script, another
scan tool, a CI job. It comes in the release's `havne-core` package ([packaging.md](packaging.md)) and needs no
hardware. The decisions behind it are [ADR-0046](adr/simulator.md).

## Two ways to reach it

| Command | Where it answers | Platforms |
|---|---|---|
| `havne-cli sim <uri> --on vcan0` | A virtual CAN interface, as 0x7E8 to requests on 0x7DF and 0x7E0 | Linux |
| `havne-cli sim <uri> --elm327 tcp:35000` | A TCP port, as an ELM327 adapter ([elm327.md](elm327.md)) | All |
| `havne-cli sim <uri> --elm327 pty` | A pseudo-terminal, as an ELM327 adapter on a serial port: the `elm327` line's `listen` is its path | Linux, macOS |

On a bus it answers only on a `vcan` interface, never on a car's bus; `--desk-bus` allows a real controller on a
desk with no car. Once another node sends on one of its reply IDs it goes silent for good and ends `yielded`,
exit 1. It runs until Ctrl+C or `--seconds S`, and writes JSON lines to standard output: `start`, `sim` (or
`elm327`), a `sim_stats` line every 10 s while its counts change, and `end` with the counts.

Bring a virtual bus up first ([linux.md](linux.md#socketcan) has more):

```sh
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan
sudo ip link set up vcan0
havne-cli sim mock://sim --on vcan0
```

## The URI: which car

The URI says what the car is; [addresses.md](addresses.md#the-simulated-ecu-havne-cli-sim) lists every key.

| URI | The car |
|---|---|
| `mock://sim` | The simulated car's drive cycle: Service 01 values that move, a VIN, trouble codes |
| `mock://sim?values=canned` | One fixed reading for every linear PID, for a test that compares numbers |
| `mock://sim?modules=2` | A second module on 0x7E1, answering as 0x7E9, with Service 22 DIDs D100 to D102 |
| `mock://sim?vin=<VIN>` | The 17-character VIN `09 02` gives |
| `replay://<absolute path>` | A recording's replies, played back as the engine ECU |

## Files it takes

- A recording, as `replay://<absolute path>` (`?loop=1`, `?from=` and `?to=` shape it): the car answers each
  request with the reply the recorded car gave at that time. A clear is refused.
- A signal file, `--signals <file>` ([signal-files.md](signal-files.md)): the car answers that file's Service 22
  DIDs, each module on its own IDs.
- A plugin, `--plugin <pkg>` ([plugins.md](guides/plugins.md)): the same for a plugin's profile.
- The request log, `--log <file>`, which it writes ([below](#the-request-log)).

## Faults

`faults=` breaks every n-th reply, so a tester's error paths run on demand:

| Fault | What the tester sees |
|---|---|
| `silent:<n>` | No reply |
| `late:<n>` | The reply 130 ms later than it would have come |
| `pending:<n>` | `7F <service> 78` at once, the reply 300 ms later |
| `bad_sequence:<n>` | A multi-frame reply whose last frame has the wrong sequence number |
| `stalled:<n>` | A multi-frame reply whose last frame comes after the tester's timeout |

Join several with `,` and aim one at a module with its reply ID: `faults=silent:5,late:3@7E9`. Pace keys
(`delay=`, `fc=`, `cf=`, `busy=`, `bus=`) set how fast it answers, and `seed=` makes every draw repeat run to
run; they are in [addresses.md](addresses.md#the-simulated-ecu-havne-cli-sim) too.

## The request log

`--log <file>` writes what the simulator saw and did, one JSON object a line, as it happens, from the first
request it answers. The file is emptied first. It is the test's oracle: a test compares what its tester claims to have sent and received with what the
ECU's side recorded.

```json
{"type":"request","t_us":1203417,"id":"0x7DF","data":"09 02"}
{"type":"flow","t_us":1203688,"id":"0x7E0","data":"30 00 00","status":0,"block_size":0,"stmin_us":0}
{"type":"reply","t_us":1203951,"id":"0x7E8","data":"49 02 01 5A 5A 5A 46 41 4B 45 31 31 4D 30 30 30 30 30 30 31"}
```

| Field | Meaning |
|---|---|
| `type` | `request`: a whole request, when its last frame came. `reply`: a whole reply, when its last frame went. `flow`: the tester's Flow Control frame for a reply under way (with `--on` only) |
| `t_us` | Microseconds since the simulator began, on a steady clock. With `--on` it never goes back; with `--elm327` a `reply` carries the time it is due (its request's time plus its delay), so a later `request` can carry an earlier one |
| `id` | The CAN ID the message was on |
| `data` | The message's bytes from the service byte on, ISO-TP's framing removed; a `flow` line has the frame's bytes |
| `pending`, `late`, `bad_sequence`, `stalled` | On a `reply`, `true` when it is a `7F <service> 78` or a fault broke it; absent otherwise |
| `gateway` | On a `reply`, `true` when the simulated gateway answered for a module behind it |
| `status`, `block_size`, `stmin_us` | On a `flow` line, the frame's flow status (0 go, 1 wait, 2 overflow), block size and STmin in microseconds |
| `check` | Present only when the tester broke a rule: see the next table |

A request to 0x7DF is one line however many modules hear it. A `silent` reply, and a reply the tester never sent
Flow Control for, have no line. With `--elm327` there is no bus, so there are no `flow` lines and a reply's time
is when it is due.

The checks on the tester:

| `check` | On | The rule broken |
|---|---|---|
| `stmin-reserved` | `flow` | STmin is a reserved value (0x80 to 0xF0, 0xFA to 0xFF); `stmin_us` is left out |
| `flow-status` | `flow` | The flow status is not 0, 1 or 2 |
| `flow-short` | `flow` | The frame has fewer than three bytes |
| `tester-present-form` | `request` | A `3E` that is not `3E 00` or `3E 80` |
| `s3-lapsed` | `request` | More than 5 s (S3) since the last request, in a session a `50` opened past the default one: the session ended and the tester sent no Tester Present to keep it |

The checks read only the log's own lines, so `s3-lapsed` follows one session for the whole car: with two modules
in sessions of their own it can miss a lapse, and it never reports one that did not happen.

A program linking core gets the same events from `ecuio_sim_set_log`, or from `ecuio_sim_create_logged` for a
simulator on a bus, which logs from its first answer as `--log` does (`ecuio/sim.h`). On a bus the callback runs on the simulator's
worker thread, one event at a time under the log's lock, so it may write a file without a lock of its own.

## In a GitHub Actions job

The hosted Ubuntu runners have no `vcan` module until `linux-modules-extra` is installed. `--seconds` ends the
simulator with the job, and the log is the job's evidence:

```yaml
jobs:
  against-the-simulator:
    runs-on: ubuntu-24.04
    steps:
      - uses: actions/checkout@v4
      - name: Bring up vcan0
        run: |
          sudo apt-get update
          sudo apt-get install -y "linux-modules-extra-$(uname -r)"
          sudo modprobe vcan
          sudo ip link add dev vcan0 type vcan
          sudo ip link set up vcan0
      - name: Install havne-cli
        run: |
          gh release download --repo <owner>/<repository> --pattern 'havne-core_*_amd64.deb'
          sudo apt-get install -y ./havne-core_*_amd64.deb
        env:
          GH_TOKEN: ${{ github.token }}
      - name: Test against the simulated ECU
        run: |
          havne-cli sim "mock://sim?values=canned&seed=1" --on vcan0 --seconds 120 --log sim.jsonl > sim.out &
          sleep 1
          pip install python-can
          python sim_vin.py vcan0
          ! grep -q '"check"' sim.jsonl
      - uses: actions/upload-artifact@v4
        if: always()
        with:
          name: simulator-log
          path: |
            sim.jsonl
            sim.out
```

The last line of the test step fails the job when the simulator saw the tester break a rule.

## From python-can

[python/examples/sim_vin.py](../python/examples/sim_vin.py) reads the VIN from the simulator with
[python-can](https://python-can.readthedocs.io/) alone: a Single Frame request, the reply's First Frame, its own
Flow Control frame, then the Consecutive Frames. It needs none of Havne's Python package:

```sh
pip install python-can
havne-cli sim mock://sim --on vcan0 --log sim.jsonl &
python python/examples/sim_vin.py vcan0
```

For the same car with no bus at all, the `havne` package's `havne.Sim.unbound()` asks it one request at a time
on any platform.
