# Havne on iOS and macOS

Both Apple apps are unvalidated (no person has run the macOS app on a Mac,
and no test runs on an iPhone), and neither is notarized or on a store.
An install is a test of its own, and what it shows is worth reporting,
whatever it is.

| | iOS | macOS |
|---|---|---|
| Device | iPhone, iOS 18 or later | Mac with Apple silicon (M1 or later), macOS 14.4 or later (Qt 6.12's minimum) |
| File | `havne-X.Y.Z-ios-arm64-unsigned.ipa` | `havne-X.Y.Z-macos-arm64.zip` |
| Signature | none: a sideloading tool signs it with the tester's Apple ID | ad hoc: no identity, no Developer ID, not notarized |
| Validated | Simulator; launched on one iPhone with no adapter | CI launches it on a runner and connects `mock://demo`; no person has run it on a Mac |

Intel Macs are not supported: the app and its Qt libraries are arm64
only. The iOS simulator smoke runs on Intel macOS runners, which GitHub ends
in Fall 2027 ([ci.md](ci.md)). The file is on the
[latest release](https://github.com/erickramer42/havne/releases/latest);
a CI run's `havne-ios-arm64-unsigned` or `havne-macos-arm64` artifact
(Actions, a CI run, Artifacts; a GitHub login is needed) is the same app
for a commit that isn't released yet, and the iOS zip holds
`havne-ios-unsigned.ipa`.

## Installing on a Mac

1. Open the zip (Safari unzips downloads by itself; otherwise
   double-click it in Finder). It holds `Havne.app`.
2. Move `Havne.app` to **Applications** and open it. macOS says it can't
   verify the app: press **Done**, not **Move to Trash**.
3. Open System Settings > **Privacy & Security**, scroll to Security,
   and press **Open Anyway** beside the message about Havne. Enter your
   password, then press **Open Anyway** once more. macOS 15 removed the
   older right-click Open route. It is asked once.

Or, in Terminal, remove the quarantine mark and open it as any other:

```
xattr -dr com.apple.quarantine /Applications/Havne.app
```

An update replaces `Havne.app`; settings and recordings are outside the
app and stay. To check the download, the release's `SHA256SUMS.txt` has
its SHA-256 (`shasum -a 256 <file>`), and `gh attestation verify <file>
-R erickramer42/havne` checks its build provenance.

## Installing on an iPhone

What you need: an **Apple ID** (a free one is enough; a spare one is a
good idea, since the tool signs in to Apple with it) and a Windows or
Mac computer with a USB cable for the first install. The file holds no
signature and no device's ID, so anyone can use the same one.

[AltStore](https://altstore.io) works too; these steps use
[Sideloadly](https://sideloadly.io), on Windows or macOS.

1. **On Windows only:** install iTunes and iCloud from
   [apple.com](https://www.apple.com/itunes/), **not the Microsoft
   Store** versions. Sideloadly needs the drivers the web installers
   bring.
2. Install Sideloadly. Connect the iPhone, unlock it and tap **Trust
   This Computer**.
3. Drag the `.ipa` into Sideloadly, pick the iPhone, enter the Apple ID
   and press **Start** (enter the two-factor code if asked).
4. **The first time:** on the iPhone, open Settings > General > VPN &
   Device Management, tap the Apple ID and **Trust** it.
5. **The first time:** turn on Settings > Privacy & Security >
   **Developer Mode** (it appears after the first sideloaded install).
   The iPhone restarts; confirm **Turn On** after it does.
6. Open Havne.

**Every seven days:** an app signed with a free Apple ID stops opening
after seven days, and a free ID holds three sideloaded apps at a time.
Nothing on the phone is lost: install the same `.ipa` again, or let
Sideloadly or AltStore refresh it over WiFi while it runs on the
computer.

**With a paid developer account:** the same steps apply, neither limit
does, and the app keeps opening until the membership's end date. A
developer can instead sign `Payload/Havne.app` (inside the `.ipa`) with
a development certificate and a provisioning profile that lists the
iPhone, then install it from Xcode's Devices and Simulators window. That
signature holds the iPhone's ID: keep that copy to yourself.

## What to try

| Connection | On iOS and macOS |
|---|---|
| `mock://demo`, a simulated car | Works with no hardware. Home's list ends with its Demo data row |
| An ELM327 adapter on a USB serial port | macOS only: pick its port in Settings; the adapter's driver must give the Mac a serial port (`/dev/cu.*`) |
| A WiFi ELM327 adapter | Join the adapter's WiFi, then pick its preset in Settings: "WiFi: OBDX (192.168.4.1:23)" or "WiFi: most others (192.168.0.10:35000)". The system asks once whether Havne may find devices on the local network: allow it |
| A Bluetooth adapter | macOS: pair it in System Settings > Bluetooth; Connection lists it and connects over its own RFCOMM link (the system asks once whether Havne may use Bluetooth: allow it); unvalidated, no Mac has run it. iOS: not here, it opens classic Bluetooth serial links only to Apple-certified (MFi) accessories. BLE adapters are Android's |
| J2534 and SocketCAN | Windows and Linux only |

Worth reporting: whether it opens and draws, the Dashboard and Live on
`mock://demo`, rotating the phone or resizing the window, and with an
adapter, whether it connects and the values match the car's. Screenshots
help (iPhone: the side button with volume up; Mac: Shift-Command-4, then
Space, then click the window).

## Sending a session back

Turn on **Record sessions** in Settings before connecting. Each
session's files (the frames, the values and `events.log`, the activity
log) land in a folder per session: on a Mac in
`~/Documents/Havne/recordings/`; on an iPhone in the Files app under On
My iPhone > Havne > Havne > recordings, shared by AirDrop or mail.

A recording of a real car holds its VIN and its ECUs' identification.
Send it only to the developer. An iPhone's Documents folder is also in
its backups, as any app's is.

## Reporting a problem

File an issue at
[github.com/erickramer42/havne/issues](https://github.com/erickramer42/havne/issues)
with the device (a Mac's chip and macOS version from Apple menu > About
This Mac, or the iPhone's iOS version), the release, and what you did
and saw. A screenshot of an error from the system itself helps most. A
Mac app that quits at once leaves a report in Console > Crash Reports.

How the builds are made and checked: [packaging.md](packaging.md) and
[mobile-build.md](mobile-build.md).
