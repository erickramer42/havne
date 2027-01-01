# Mobile builds

The app builds for Android and iOS from the desktop's sources. The desktop's
builds and tests are in [development.md](development.md).

Both mobile builds run in CI; Android runs on a phone, iOS only on
the Simulator. The QML, bridge and core are shared, and only the
kit differs. Use `qt-cmake` from
the mobile kit, which applies Qt's toolchain file and finds the host
desktop Qt. Mobile builds set `BUILD_TESTING=OFF`:
`gtest_discover_tests` runs each test binary at build time, and the
build host can't execute an Android or iOS binary. On a phone the
transports are `mock://`, `replay://` and `elm327://`, to a WiFi
adapter's address or, on Android, a Bluetooth adapter through the
phone ([ADR-0028](adr/app-streams.md); the README's Status says what
has run where). Qt Creator with an Android or iOS kit is the
interactive alternative.

*Android* (this mirrors the `android-build` CI job). On Windows, add
`-G Ninja`, because the Visual Studio generator can't target Android:

```sh
<qt-install>/android_arm64_v8a/bin/qt-cmake -B build-android \
    -DBUILD_TESTING=OFF \
    -DANDROID_SDK_ROOT=<sdk> -DANDROID_NDK_ROOT=<sdk>/ndk/<27.x>
cmake --build build-android
cmake --build build-android --target apk
```

Leave `CMAKE_BUILD_TYPE` unset, as CI does: the build is then Debug,
and Gradle signs the APK with the machine's debug key. A Release build
makes an unsigned APK that a phone won't install until
`packaging/android/sign-apk.sh` signs it, as the release job does
([Releases](packaging.md#releases)); it isn't debuggable, so `run-as` can't read
its wire logs, and phone runs use a Debug build. For an emulator on
an x86-64 PC, use the `android_x86_64` kit. Since
Qt 6.7, Qt publishes Android kits under the `all_os` host (the name
aqtinstall and install-qt-action use). They need the build host's
desktop Qt, and `--autodesktop` installs it; when the kit names a host
Qt that isn't installed, pass `-DQT_HOST_PATH=<qt-install>/<desktop kit>`.

`app/android/` is the package source (`QT_ANDROID_PACKAGE_SOURCE_DIR`):
the icons in `res/`, the Java in `src/`, and the app's own
`AndroidManifest.xml`. That manifest is Qt 6.12's template with its
`%%INSERT_…%%` placeholders kept, plus what
[ADR-0029](adr/releases.md) adds: the
`android.app.background_running` meta-data and the session's
foreground service. On a Qt upgrade, diff it against the new kit's
`src/android/templates/AndroidManifest.xml`. The permissions come from
`qt_add_android_permission` in `app/CMakeLists.txt`, not the manifest,
rather than from the ones Qt adds by default: `INTERNET` for core's
TCP socket, then the Bluetooth and the foreground service ones.
`android-build` fails if the generated manifest lacks any of them.

To install on a phone without an Android kit, take the
`havne-android-arm64-v8a` artifact from a CI run (kept 14 days): the
debug-signed APK. Each run signs with a new debug key, so uninstall
the previous build before installing the next (Android refuses an
update signed by another key). Local builds share one key, so each
updates the last in place and the app keeps its recordings. A
release's APK carries a third key, the release key, so moving a phone
between it and a development build is an uninstall too.

*iOS, device* (macOS host; this mirrors `ios-build`). `qt-cmake` also
applies Qt's minimum deployment target, iOS 18 for Qt 6.12:

```sh
<qt-install>/ios/bin/qt-cmake -B build-ios -G Xcode \
    -DBUILD_TESTING=OFF -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build-ios --config Release -- CODE_SIGNING_ALLOWED=NO
```

That build is unsigned and can't be installed. Running it on a phone
needs a development team for signing; the release's sideloadable `.ipa`
is in [Havne on iOS and macOS](#havne-on-ios-and-macos).

*iOS, Simulator* (this mirrors `ios-simulator-smoke`). Qt's iOS
simulator libraries are x86_64 only. On Apple silicon the simulator
therefore runs under Rosetta. With Xcode 26 and later, first delete
the default iOS platform component in Xcode's settings, then install
the universal one
(`xcodebuild -downloadPlatform iOS -architectureVariant universal`).
Boot a simulator before installing:

```sh
<qt-install>/ios/bin/qt-cmake -B build-iossim -G Xcode \
    -DBUILD_TESTING=OFF \
    -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=x86_64
cmake --build build-iossim --config Release -- CODE_SIGNING_ALLOWED=NO
xcrun simctl install booted build-iossim/app/Release-iphonesimulator/Havne.app
```

Then launch it from the simulator's home screen. The CI job's launch
step shows how to read the bundle ID from `Info.plist`, launch the
app, and send its Qt log output to a file.

## The phone in the background

([ADR-0029](adr/releases.md).) Qt's GUI loop
keeps running in the background, and while an adapter session is up a
`connectedDevice` foreground service holds a partial wake lock and shows
a notification. `main.cpp` drops drawing events while the app isn't
active: Qt 6.12's Android plugin otherwise waits forever for a surface
after the screen turns off.

## The app icon

`packaging/icons/make_icons.py` draws it from one
geometry (the Home page's tachometer on the accent color's tile) and
writes every copy: the SVG masters in `packaging/icons/`, Android's
adaptive launcher icon as vector drawables in `app/android/res/`
(named in the manifest through `QT_ANDROID_APP_ICON`, which
`android-build` checks), iOS's asset catalog in
`app/ios/Assets.xcassets/`, and Windows' `app/windows/app.ico`, which
`app_add_version_resource` puts in `havne.exe`'s resource (Qt's
Windows plugin takes it for the window too). The iOS 1024 px PNG and
the `.ico`'s images (16 to 64 px as 32-bit bitmaps, 256 px as PNG,
the corners transparent) are rendered by a desktop Qt kit's `qml`
runtime, offscreen:

```sh
python packaging/icons/make_icons.py --qt C:/Qt/6.12.0/msvc2022_64
```

Change the script, not its output, and commit both.

## Real-use phone check before a tag

`mock://demo` connecting on the release candidate's APK proves the build runs, not that the app holds up on the owner's phone with the owner's own dashboards. Before each tag, on the rc's APK (a person at the phone, with adb), install it over the previous release and check a real layout over a real recording on the upgraded app. It sits beside the tiers in [testing.md](testing.md). Nothing from this check is committed: the owner's layout, plugins, recording and screenshots stay in a private folder outside the repository, and a screenshot is read there, with its VIN, Bluetooth address and calibration IDs still in it.

**Inputs** (the owner's, kept private). The layout is the phone form's **Export layout** file, its plugins installed under **Settings, Signals**; the recording is one made on a real drive (its Recordings row, or an import of its candump or CSV on a release APK, which can't be read through `run-as`). `tests/fixtures/layouts/crowded-phone.json` over `mock://demo?real=1` ([simulator.md](simulator.md)) is the invented stand-in that `tst_demo_real.qml` checks on every build; this check is the same look at the real thing, so run it only where the owner's files are.

1. **Install the previous release.** Its published APK, which has the rc's key. Note **Record sessions** and whether the app was left in the drive view as found, to put them back in step 7: the drive view's own flag has no Settings row and a release APK can't be read through `run-as`, so it is only seen as the app opens, and **Exit drive** puts it back. When the phone holds the rc, a build with a higher version code (major*10000 + minor*100 + patch) or one under another key, Android refuses the install (`INSTALL_FAILED_VERSION_DOWNGRADE`, `INSTALL_FAILED_UPDATE_INCOMPATIBLE`) and wants an uninstall. That is the one uninstall of this check, only on the owner's word, and it wipes the app's files and settings. A release APK isn't debuggable, so `run-as` can't read its files and there is no file backup of it: before the uninstall save by hand what the owner keeps in the app, the layout by **Export layout**, each plugin's own file by **Export plugin...** (Settings, Signals) and each recording by its **Export...** in Recordings, and the dashboards, vehicles and plugins together by **Save setup...** (Settings, Advanced). Only when the previous release is v0.9.4 or later (an earlier one has neither **Save setup...** nor the offer; skip this then) does the fresh app of that uninstall offer **Restore a setup file...** on Dash at its first start, until answered: press it, pick that file in the system's picker, and check that the review shows under Settings, Advanced and that nothing comes back until **Restore** is pressed. That is the previous release's offer; the rc's own is not reached here, as step 3 installs it over a loaded layout, which is not a fresh install. Only a debuggable build's files can be copied out with `adb exec-out run-as <package>`. Then `adb install` the APK.
2. **Set it up.** Copy the layout file to the phone's Downloads (`adb push <file> /sdcard/Download/`), **Dashboard**, edit mode, **Load layout**. Its note names the plugins the phone lacks; import them, and load again until none are missing. Then make one dashboard edit (rename a page) and record one session (**Record sessions** on, a short `mock://demo` session): the upgrade must keep both.
3. **Install the rc over it.** `adb install -r <rc.apk>`, no uninstall. Every dashboard page, its edit, the plugins and their picks, the vehicle and the recording are still there; anything missing is a finding that blocks the tag. A refusal as `INSTALL_FAILED_UPDATE_INCOMPATIBLE` means the rc has another key than the release's: stop and say so, and don't uninstall to get past it. Steps 4 to 6 run on this upgraded rc.
4. **Replay the recording.** Recordings, the recording's **Replay**, not at `speed=max`, so a signal that goes quiet shows it. Let the session run about 10 s before each shot, and shoot again once it ends.
5. **Every page and the drive view.** For each Dashboard page, a screenshot upright (`adb exec-out screencap -p > <name>.png`, into the private folder; `adb shell uiautomator dump` shows where a button is), scrolled to the bottom when the page is taller than the screen, and one with the drive view on (bars hidden, gauges in a pull); then the same sideways. Also each other page once, named as the phone shows it: upright the bar has Live, Codes, Recs and Settings, and no Home or Activity tab, so shoot those two from the sideways drawer (Home, Live, Diagnostics, Activity, Recordings, Settings there).
6. **Read each screenshot,** by a person or a model given the image and this list, naming the page: a gauge under the Exit chip or scroll bar, one over another or over a note; a name, unit or digit cut off or running out of its cell; a gauge that is dead without a note saying why ("not sent by this ECU", "refused", "not in", "no new data", "needs", "not asked"; "no session" never passes, the replay is not running; "waiting for data" passes in a shot taken mid-replay, but the shot after the end must read "not in this recording" instead, and "waiting for data" there is a finding); a value of `-` or `0` that the recording has a number for; a page that is empty, or one with every gauge dead. Each finding is written down with its shot's name. An overlap, a cut word or a dead gauge with no note blocks the tag; anything else goes in the notes' known issues or waits for the next release.
7. **Put it back.** Compare **Record sessions** and the drive view (leave it with **Exit drive** unless step 1 found it on) with what step 1 noted; force-stop the app (`adb shell am force-stop <package>`) after any `uiautomator dump`. What the owner kept in the app before an uninstall comes back only from what step 1 saved by hand (the layout by **Load layout**, the plugins and recordings by their imports); a build that isn't debuggable has no file backup.

The release notes' "What's verified" says whether this ran on the rc's APK, on which Android version, and what it found; never that it ran when it did not.

## Havne on iOS and macOS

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

### Installing on a Mac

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

### Installing on an iPhone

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

### What to try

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

### Sending a session back

Turn on **Record sessions** in Settings before connecting. Each
session's files (the frames, the values and `events.log`, the activity
log) land in a folder per session: on a Mac in
`~/Documents/Havne/recordings/`; on an iPhone in the Files app under On
My iPhone > Havne > Havne > recordings, shared by AirDrop or mail.

A recording of a real car holds its VIN and its ECUs' identification.
Send it only to the developer. An iPhone's Documents folder is also in
its backups, as any app's is.

### Reporting a problem

File an issue at
[github.com/erickramer42/havne/issues](https://github.com/erickramer42/havne/issues)
with the device (a Mac's chip and macOS version from Apple menu > About
This Mac, or the iPhone's iOS version), the release, and what you did
and saw. A screenshot of an error from the system itself helps most. A
Mac app that quits at once leaves a report in Console > Crash Reports.

How the builds are made and checked: [packaging.md](packaging.md) and
the sections above.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| A mobile build fails during test discovery, or tries to run a test binary | `BUILD_TESTING` is on. Cross builds must pass `-DBUILD_TESTING=OFF` (see above). |
| Re-running a skipped `ios-simulator-smoke` skips it again | A re-run replays the original event and commit, so the job's condition comes out the same. Start a manual run instead that asks for it (Actions > CI > Run workflow and tick `ios_smoke`, or `gh workflow run ci.yml --ref <branch> -f ios_smoke=true`); `smoke_only` instead skips the other platform jobs. A commit whose message contains `[ios-smoke]` also works. |
| `ios-simulator-smoke` passes, but the app screenshots are blank | Launching straight after a cold boot can leave the frame blank at 15 s. A blank `home.png` means the runner's simulator display is at fault. No `QSG_INFO` lines in stderr means the window was never exposed. `QSG_INFO` present with blank shots means frames aren't reaching the screen, so try another `QSG_RHI_BACKEND`. A blank 15 s shot with a drawn 45 s shot means a slow first frame. |
| `ios-simulator-smoke` fails with "Havne exited within 45 s", and the printed stderr says `Failed to initialize graphics backend` | Qt Quick couldn't get a Metal device from the runner VM. Check the boot step's `system_profiler` output. Before suspecting the app, try `SIMCTL_CHILD_QSG_RHI_BACKEND=opengl` on the launch line. |
| `ios-simulator-smoke` fails with "No available iPhone simulator on iOS 18 or later" | The runner image dropped its iOS 18+ runtimes, or the job moved to a runner without them. The step prints the available devices. |
| An Android thread stalls and no tool shows why | Run a throwaway build whose watchdog thread signals the stale thread so its handler logs its own stack. Send logcat to a file during a run away from the computer, because it rotates in minutes. |
