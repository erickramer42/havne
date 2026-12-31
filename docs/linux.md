# Havne on Linux

Havne runs on Linux as an AppImage, and its core and command-line client
(`havne-cli`) come as a deb and a tarball for scripts and other programs
([ADR-0035](adr/releases.md)), for x86_64 and 64-bit ARM (aarch64). The
x86_64 files run where glibc is 2.35 or later: Ubuntu 22.04 and newer,
Debian 12 and newer, Fedora 36 and newer, Arch, Kali and their kin. The
aarch64 files need glibc 2.39 or later (Qt's 64-bit ARM libraries need
2.38): a Raspberry Pi 3 or later on the 64-bit Raspberry Pi OS 13
(trixie) or Ubuntu 24.04 and newer. Raspberry Pi OS 12 has glibc 2.36:
upgrade it, or build from source ([development.md](development.md)).
32-bit Raspberry Pi OS isn't built for.

## The app: the AppImage

Download `havne-X.Y.Z-x86_64.AppImage` from the
[latest release](https://github.com/erickramer42/havne/releases/latest)
(`havne-X.Y.Z-aarch64.AppImage` on 64-bit ARM; `uname -m` names
the machine's), then:

```sh
chmod +x havne-X.Y.Z-x86_64.AppImage
./havne-X.Y.Z-x86_64.AppImage
```

It carries Qt, its QML modules and the X11 libraries Qt needs, with
their licenses in `usr/share/doc/havne/` inside it
(`./havne-X.Y.Z-x86_64.AppImage --appimage-extract` unpacks it to
`squashfs-root/`). It takes the rest from the system:

- **OpenGL and fonts:** `libGL`, `libEGL` and `libGLX` belong to the
  machine's graphics driver, and fontconfig and freetype to the
  desktop, so every desktop install has them. A minimal one may not, and
  the app then stops at once with "error while loading shared libraries:
  libGLX.so.0" (or `libfreetype.so.6`, or another). Install Mesa and the
  font libraries: `sudo apt install libgl1 libglx0 libegl1 libopengl0
  libfontconfig1 libfreetype6 libgpg-error0` on Debian, Ubuntu and Kali,
  `sudo pacman -S --needed libglvnd mesa fontconfig freetype2` on Arch.
- **FUSE,** which an AppImage uses to mount itself. Without it, run
  `./havne-….AppImage --appimage-extract-and-run`, which unpacks it to a
  temporary folder each time instead.
- **The display:** the AppImage carries Qt's X11 (xcb) platform plugin,
  so on a Wayland desktop it runs through XWayland, which GNOME and KDE
  provide by default.

**The window's frame under the Light look.** The app draws its pages in
the look's colors, but under X11 (and the AppImage on Wayland, through
XWayland) the window manager draws the title bar from the desktop's
theme, so on a dark theme the frame stays dark over the Light app. For a
frame that matches, choose a desktop theme on the same side as the look.

To check that the download is the one the release built:

```sh
sha256sum -c --ignore-missing SHA256SUMS.txt
gh attestation verify havne-X.Y.Z-x86_64.AppImage -R erickramer42/havne
```

**Updating with AppImageUpdate.** A release's AppImage carries update
information, so AppImageUpdate (`appimageupdatetool havne-X.Y.Z-x86_64.AppImage`,
or the GUI) can fetch the newest release's file by its
`havne-X.Y.Z-<arch>.AppImage.zsync`; it never offers a release candidate.
AppImageUpdate checks the download against the block checksums in that
`.zsync`, not Havne's signature or provenance. Check the new file by hand
as above: the checksums from the newest release's `SHA256SUMS.txt`
(`sha256sum -c --ignore-missing`) and `gh attestation verify` on the
updated AppImage. A mismatch means delete it and download from the
releases page. Havne's own update check (Settings) is the verified route
and never replaces the running file.

## Core alone: the deb and the tarball

For `havne-cli` and for programs of your own that link the core
(`#include <ecuio/core.h>`):

```sh
sudo apt install ./havne-core_X.Y.Z_amd64.deb    # havne-core_X.Y.Z_arm64.deb on 64-bit ARM
havne-cli stream mock://demo --values --count 20
```

Signals of your own, a manufacturer's DID or one computed from others, go in a
signal file ([signal-files.md](signal-files.md)), which `havne-cli` and
the app read alike.

The deb installs `/usr/bin/havne-cli`, the static library
`/usr/lib/libecuio-core.a`, the public headers in `/usr/include/ecuio/`,
a CMake package and a pkg-config file:

```cmake
find_package(ecuio REQUIRED)
target_link_libraries(myprogram PRIVATE ecuio::core)
```

```sh
cc -o myprogram myprogram.c $(pkg-config --cflags --libs ecuio)
```

On a distribution without `apt`, the tarball
`havne-core-X.Y.Z-linux-x86_64.tar.gz` (`-linux-aarch64.tar.gz` on
64-bit ARM) holds the same tree under one folder: unpack it anywhere, and point CMake at it with
`-DCMAKE_PREFIX_PATH=<folder>` or pkg-config with
`PKG_CONFIG_PATH=<folder>/lib/pkgconfig`. Before 1.0 a minor version may
change the C ABI, so the CMake package answers a version request only
with the same minor: `find_package(ecuio 0.3)` takes any 0.3.x. A patch
can add a call (ADR-0048), so a
program that uses one asks for that patch, as in
`find_package(ecuio 0.7.1)`, which takes 0.7.1 or later within 0.7.

The core packages are reproducible: the same release tag builds the
same bytes.

## Adapters

| Adapter | On Linux |
|---|---|
| ELM327 over USB (an OBDLink, the OBDX Pro in its ELM mode) | `elm327:///dev/ttyUSB0` (or `ttyACM0`). Settings lists `ttyUSB*`, `ttyACM*` and `rfcomm*` |
| ELM327 over WiFi | `elm327://192.168.0.10:35000` once the computer has joined the adapter's network |
| ELM327 over Bluetooth Classic | pair it in the system's Bluetooth settings; the app lists it (Connection, Home) and connects over its own RFCOMM socket. `havne-cli`: bind it, `sudo rfcomm bind 0 <address>`, then `elm327:///dev/rfcomm0` |
| A CAN interface (candleLight, CANable, PEAK, Kvaser) | `socketcan://can0`, listen-only, or `socketcan://can0?profile=obd2&baud=500000` to ask the car (below) |
| J2534 | a vendor Pass-Thru library named by path (see [j2534.md](j2534.md)) |

**Serial ports need a group.** A serial device belongs to the `dialout`
group on Debian, Ubuntu and Fedora, and `uucp` on Arch. Without it a
connect fails with "permission denied: the user needs access to the
port". Add yourself once, then log out and back in:

```sh
sudo usermod -aG dialout "$USER"     # Arch: uucp
```

**ModemManager probes serial ports.** On a stock Ubuntu desktop it
probes an `rfcomm` port for several seconds after each open, which
breaks an adapter's session ("the port is in use by another program",
stalls of 5 s), and `systemctl stop` doesn't hold. A udev rule that tells
it to ignore the adapters fixes that, here for a USB adapter
(`0483:5740`) and every `rfcomm` port:

```
KERNEL=="rfcomm*", ENV{ID_MM_DEVICE_IGNORE}="1"
SUBSYSTEM=="tty", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="5740", ENV{ID_MM_DEVICE_IGNORE}="1"
```

The alternative is `sudo systemctl mask --now ModemManager`, which turns off
modem support for the whole machine.

**A bound `rfcomm` port connects when it opens**, and the open waits for that link (a cold connect takes about
4.5 s; 15 s at most, else "the Bluetooth link didn't connect") before `ATZ`'s 5 s starts. Leave about a second
between sessions on one: a connect within a few hundred milliseconds of a close can fail with "the port failed
(reading the reply to ATZ)"; 500 ms or more after a close is reliable.

The app's Bluetooth path needs BlueZ and no root, bind or ModemManager
rule; BLE adapters are Android's (a desktop refuses `ble:`). An `rfcomm` port, which `havne-cli` and a
typed `elm327:///dev/rfcomm0` use, needs the rules above.

### SocketCAN

`socketcan://` uses a CAN interface you have brought up; Havne never
configures one. Settings and `havne-cli devices` list them, each with
its bit rate, the controller's state, the modes it's in and, from Linux
6.0, the modes its driver offers, so a connect's refusal is explained
before you try it. A close waits out a request still answered `7F xx 78` (each 78 extends the wait by P2*, capped at P2* from the close's start) before it writes `10 01`.

**Listening** (`raw`, the default, or `mock`) sends nothing and needs a
controller that can't transmit, so bring it up in listen-only mode at
the bus's rate:

```sh
sudo ip link set can0 up type can bitrate 500000 listen-only on
havne-cli stream socketcan://can0
```

**Asking the car** (`obd2`, `uds-generic`) sends requests through ISO-TP
in core ([ADR-0040](adr/socketcan.md)), so the
controller transmits. A controller at the wrong rate disturbs the car's
bus, so Havne sends only through one brought up to stop at once: in
normal mode at the rate `?baud=` states, never restarting itself after
a bus-off, in one-shot mode (a failed frame goes out once) and with no
errors counted. Until its first request comes back from the bus, a CAN
error ends the session's sending, and after it a bus-off does: once the bus reads clean the failure ends, and the session still sends nothing; the start's probe frame is sent only after the one before it came back on the bus (its echo) with no error frame. Check the rate with a listening
session first, while the car's bus has traffic, then:

```sh
sudo ip link set can0 down
sudo ip link set can0 up type can bitrate 500000 restart-ms 0 one-shot on
havne-cli stream "socketcan://can0?profile=obd2&baud=500000" --values
```

Not every adapter's driver offers one-shot mode (`havne-cli devices`
and `ip -details link show can0` list what it supports); one without
it can listen but not ask, and Havne refuses it for asking: without
it, a frame nobody acknowledges is sent again until the interface goes
down. When an interface goes from listening to asking, say
`listen-only off`: `ip link set` keeps the mode it last had.

**Without hardware,** Linux's virtual CAN bus carries the simulated car:

```sh
sudo modprobe vcan can-isotp
sudo ip link add dev vcan0 type vcan
sudo ip link set vcan0 mtu 72        # CAN FD: the simulated car's frames are 20 bytes
sudo ip link set up vcan0
havne-cli play mock://demo --to vcan0 &
havne-cli stream "socketcan://vcan0?profile=mock" --values
```

The app connects to `socketcan://vcan0?profile=mock` while `play` runs.
`play` writes only to virtual interfaces, never to a real bus.

**A simulated ECU to ask** ([ADR-0046](adr/simulator.md)):
`havne-cli sim` answers OBD-II requests on the virtual bus as the
simulated car's engine ECU, so the requesting profiles run end to end:

```sh
havne-cli sim mock://sim --on vcan0 &
havne-cli stream "socketcan://vcan0?profile=obd2" --values
```

The app connects to `socketcan://vcan0?profile=obd2` the same way.
`mock://sim` answers from the simulated car's drive cycle (the engine
starts after 15 s with the key on); `?values=canned` answers every
linear J1979 PID with one reading, `?vin=` sets the VIN it gives, and
`?faults=` breaks every Nth reply. `?modules=2` adds a second module on 0x7E1/0x7E9 with three
made-up Service 22 DIDs (D100, D101, D102), so one session can ask two
ECUs:

```sh
havne-cli sim "mock://sim?modules=2" --on vcan0 &
havne-cli stream "socketcan://vcan0?profile=uds-generic&did=7E9:D100:u8,7E9:D102:text" --values
```

`replay:///path/to/recording` answers as the car in a recording did
(`?loop=1`, `?from=`, `?to=` and `?vin=` shape it; a clear is refused).
It answers only on a `vcan` interface, never on a car's bus, unless
`--desk-bus` says the bus is a desk's. It goes silent for good, and
`havne-cli sim` ends with `yielded`, once another node sends on 0x7E8 ([simulator.md](simulator.md)).

### SocketCAN: WSL and the tests

Under WSL a USB adapter reaches Linux through `usbipd-win`, run on
Windows: `usbipd bind --busid <id>` (once, as administrator) and
`usbipd attach --wsl --busid <id>`. After the host sleeps, a `usbipd
detach` and `attach` restores an adapter that reads "Attached" but
delivers no frames.

The tests: `test_socketcan` runs everywhere; `SocketCanBusTest` (in
`test_vcan`) needs `vcan0` up and skips without it, and its
interface-down case needs root:

```sh
sudo --preserve-env=ECUIO_VCAN_REQUIRED build-core/tests/test_vcan \
  --gtest_filter='SocketCanBusTest.TheInterfaceGoingDown*'
```

## Staying awake during a session

A session on an adapter or a CAN interface holds the machine from
sleeping on its idle timer (the app's "Keep the computer awake while
connected", `havne-cli stream` and `log` unless `--allow-sleep`;
[ADR-0033](adr/recordings.md)). Havne asks logind for an `idle` lock and the desktop's own
power manager through its session-bus inhibit (Xfce's and KDE's
`org.freedesktop.PowerManagement`, GNOME's session manager), through
`libsystemd.so.0` when it is installed. `systemd-inhibit --list` shows
logind's lock while a session reads. A closed lid still sleeps the
machine (logind's `LidSwitchIgnoreInhibited=yes`), and so does a
suspend you ask for. With neither logind nor a desktop that answers,
the app's activity log and `havne-cli`'s standard error say the hold
was refused, and the session reads on.

## Where Havne keeps things

| What | Where |
|---|---|
| Preferences | `~/.config/Havne/Havne.conf` (`HAVNE_SETTINGS_DIR=<dir>` keeps one run's elsewhere) |
| Recordings | `~/Documents/Havne/recordings/` (the desktop's documents folder) |
| ELM327 wire logs | `$TMPDIR`, or `/tmp`: `ecuio-elm327.<date-time>.log`, the newest 50 kept |

## Debugging and tracing

The release's `havne-core-dbgsym_X.Y.Z_amd64.deb` (or the
`-debug.tar.gz`, unpacked under `/`) holds `havne-cli`'s debug info,
found by its build ID, so `gdb` and `perf report` read a crash or a
profile against the source.

Core marks a session's start and close and every frame with USDT probes
(provider `ecuio`), which `bpftrace` and `perf` attach to without a
debug build ([ADR-0034](adr/releases.md)).

A tracer such as `sudo bpftrace -e 'usdt:/usr/bin/havne-cli:ecuio:frame
{ @[arg1] = count(); }' -c '/usr/bin/havne-cli stream mock://demo --count 200'`
counts the frames per CAN ID.

### Probes in a build tree

Core built where `<sys/sdt.h>` exists (`systemtap-sdt-dev`) carries
three probes, each one `nop` until a tracer attaches:

| Probe | Arguments |
|---|---|
| `session_start` | session, backend (`ECUIO_BACKEND_*`) |
| `session_close` | session |
| `frame` | session, arbitration ID, flags, data length, `timestamp_us` |

```sh
readelf --notes build-core/cli/havne-cli | grep -A1 'Provider: ecuio'
```

`ProbeNotesTest` checks the notes in `test_core` and `havne-cli`; CI's
`linux-build` runs `tests/probe_trace.sh` under `sudo`, which counts a
`mock://` stream's probes (locally: `sudo sh tests/probe_trace.sh
build-core/cli/havne-cli`).

What has been tried where is in [testing.md](testing.md).
