# Packaging and releases

How the Linux downloads are packed, the SBOM, and how a version tag becomes a release. The desktop
builds and tests are in [development.md](development.md); the mobile builds in
[mobile-build.md](mobile-build.md). The jobs themselves are `.github/workflows/release.yml` and the
workflows it calls.

## Linux: the AppImage

`packaging/linux/make-appimage.sh <version> [build dir] [out dir]` packs a Release tree into
`dist/havne-<version>-<arch>.AppImage` (`x86_64` or `aarch64`, from `uname -m`). Pinned linuxdeploy
and Qt-plugin releases, checked against their SHA-256 and cached in `~/.cache/havne-linuxdeploy`,
gather the app, the Qt libraries, plugins and QML modules it loads (the plugin scans `app/qml`), the
xcb and offscreen platform plugins, and `packaging/linux/havne.desktop` with the icon. The runtime
is a pinned type2-runtime release checked against its SHA-256 and handed to linuxdeploy as
`LDAI_RUNTIME_FILE` (with none named, appimagetool downloads the newest build at every pack).

Before the second linuxdeploy run packs the AppDir, the script puts the notices in
`usr/share/doc/havne/`: `LICENSE`, `packaging/notices/`'s third-party notices, the LGPL-3.0, GPL-3.0
and ICU texts, Qt's own third-party credits (from Qt's SBOM for the modules shipped), the runtime's
MIT text and those of what it links statically, and under `common-licenses/` the texts the bundled
Ubuntu packages' copyright files name. It then fails a package that holds `qmltooling`, one missing
a notice or a bundled package's copyright file, one whose notice names another Qt, ICU or runtime
than it packed, or whose runtime reports another commit (`--appimage-version`), or one that isn't
still running 10 s after it starts on the offscreen platform. Only `release.yml`'s build sets
`HAVNE_UPDATE_INFO=1` (`HAVNE_UPDATE_REPO`: the running repository): `LDAI_UPDATE_INFORMATION` embeds
`gh-releases-zsync|<owner>|<repo>|latest|havne-*-<arch>.AppImage.zsync`, the plugin's `zsyncmake`
writes the `.zsync`, and the pack checks both.

- **The runtime's sources:** the runtime links libfuse statically, so LGPL-2.1 section 6 wants
  libfuse's source and the runtime's offered beside the AppImage. `packaging/linux/runtime-sources.sh
  [out dir]` fetches both tarballs, each checked against its SHA-256; `publish` attaches them.
- **A new runtime pin** changes together: `make-appimage.sh`'s release, commit and both SHA-256s;
  `runtime-sources.sh`'s release, commit and tarball SHA-256, and libfuse's version and SHA-256 when
  the runtime's `scripts/common/install-dependencies.sh` names another; the notice's runtime section
  and the component list's versions in `make-appimage.sh` (libfuse and squashfuse from that script;
  musl, mimalloc, zstd and zlib from the Alpine release its `scripts/chroot/chroot_build.sh` names);
  and the license texts under `packaging/notices/licenses/`.
- **The build machine** needs Qt's xcb plugin libraries for linuxdeploy to bundle: `libxcb-cursor0
  libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0
  libxcb-sync1 libxcb-xfixes0 libxcb-xinerama0 libxcb-xkb1 libxkbcommon-x11-0` on Ubuntu.
- **The same bytes from one commit:** set `QT_RCC_SOURCE_DATE_OVERRIDE` to the commit's time before
  `cmake --build` (`rcc` otherwise records each embedded file's checkout time). The script sets
  `SOURCE_DATE_EPOCH` for the squashfs's times (default `git log -1 --format=%ct`) and warns when
  the first variable is missing. CI and the release set both: `export SOURCE_DATE_EPOCH=$(git log -1
  --format=%ct) QT_RCC_SOURCE_DATE_OVERRIDE=$SOURCE_DATE_EPOCH`.
- **glibc:** an AppImage runs only where glibc is at least its build machine's, so the one to hand
  out is CI's (`linux-appimage`): x86_64 on Ubuntu 22.04 (glibc 2.35), aarch64 on 24.04 (2.39) on
  the ARM runner, since Qt's `linux_gcc_arm64` kit needs glibc 2.38. With `GLIBC_MAX` set (CI and
  the release), the pack fails when any file in the AppDir needs a later `GLIBC_` version (`objdump
  -T`), naming the file.
- **Some libraries come from the system:** linuxdeploy leaves out OpenGL, fontconfig, freetype and
  libgpg-error. A minimal install lacks some, and the app stops with "error while loading shared
  libraries"; the fix is in [linux.md](linux.md#the-app-the-appimage).

## Linux: the core packages

`packaging/linux/make-core-packages.sh <version> [build dir] [out dir]` builds core and `havne-cli`
in a core-only tree of its own and packs them ([ADR-0035](adr/releases.md)) for the build machine's
architecture (`dpkg --print-architecture`: `amd64` or `arm64`):

| File | Holds |
|---|---|
| `havne-core_<version>_amd64.deb` | `/usr/bin/havne-cli` and `/usr/bin/ecuio-j2534-surrogate`, `/usr/lib/libecuio-core.a`, the public headers in `/usr/include/ecuio/`, a CMake package (`find_package(ecuio)`, target `ecuio::core`) and `ecuio.pc` |
| `havne-core-<version>-linux-x86_64.tar.gz` | the same tree under one folder, relocatable |
| `havne-core-dbgsym_<version>_amd64.deb`, `...-debug.tar.gz` | `havne-cli`'s debug info under `/usr/lib/debug/.build-id/` |

`cmake --install <tree> --prefix <dir>` lays out the same tree from any core build; the internal
headers stay out.

- **The build machine** needs `cmake ninja-build dpkg-dev systemtap-sdt-dev` (Ubuntu); the script
  refuses a build without the USDT probes.
- **Reproducible:** the same commit and toolchain give the same bytes. `-ffile-prefix-map` maps the
  build folders away, `SOURCE_DATE_EPOCH` dates every file, and modes, owners and order are fixed.
  CI's `linux-packages` builds twice under `reprotest` and fails on any difference; `reprotest 'bash
  packaging/linux/make-core-packages.sh 0.3.4-x build-packages dist' 'dist/*'` does the same by hand
  (`sudo apt install reprotest diffoscope`).
- **The checks:** the stripped `havne-cli` keeps its build ID and the three probes and has a debug
  link; no internal header ships; no file names the build's folders; with `GLIBC_MAX` set, no
  shipped binary needs a later `GLIBC_` version. `tests/package_check.sh <out dir> <version>` (needs
  `sudo`, `gdb` and `pkg-config`) installs both debs, runs `havne-cli`, builds
  `tests/package/consumer.c` through `find_package`, `pkg-config` and the unpacked tarball, and
  checks `gdb` finds the debug info.

## The SBOM

`packaging/sbom.py` writes the release's SPDX 2.3 document (ADR-0035) from the component lists the
build jobs write beside each download (`<download>.components.json`): `stage.ps1` (every DLL in the
Windows folder, by its version resource; an unknown one fails the stage), `make-appimage.sh` (Qt and
ICU from the kit, every other library by its Ubuntu package), `make-core-packages.sh` (the deb's
`Depends`) and `sbom.py apk` (the APK's native libraries and `gradlew dependencies`). `python3
packaging/sbom.py selftest` pins its rules (ctest `SbomTest.SelfTest`). Validate a document with
`pyspdxtools -i <file>` from `.github/spdx-requirements.txt` (hash-pinned; bump by hand, as its
comment says).

## Releases

A version tag publishes these downloads through `.github/workflows/release.yml`:

- **Windows x64,** a zip that runs with neither Qt nor Visual Studio: the app, the x86 and x64 J2534
  surrogates, the Qt runtime and the app-local Visual C++ runtime.
- **Android arm64-v8a,** an APK for Android 12 or later, signed with the release key
  ([ADR-0030](adr/releases.md)), so each release installs over the one before.
- **Linux x86_64 and aarch64,** for each the AppImage ([Linux: the AppImage](#linux-the-appimage))
  and core as a deb and a tarball ([Linux: the core packages](#linux-the-core-packages)), built on
  the oldest Ubuntu each can build on.
- **The Python wheel,** for Windows x64, Linux x86_64 and aarch64 (`manylinux_2_35`) and macOS arm64
  (13.0 or later): the `havne` package with core's shared library, and on Windows both J2534
  surrogates, on Linux the one surrogate beside the library ([ADR-0053](adr/clients.md)). An `-rcN` tag's wheel is `<version>rcN` (PEP 440).
- **iOS arm64,** an unsigned `.ipa` for sideloading, and **macOS arm64,** a zip of `Havne.app`, ad
  hoc signed and not notarized ([mobile-build.md](mobile-build.md#havne-on-ios-and-macos)). The `.ipa` holds no signature and no device's
  ID, so it is never replaced by a signed copy.

Beside them: the Windows PDBs and `havne-cli`'s Linux debug info, an SPDX SBOM of every download,
`SHA256SUMS.txt`, and one build provenance over every file.

**To release:**

1. In one commit, set `project(Havne VERSION X.Y.Z)` in the root `CMakeLists.txt` and `__version__`
   in `python/havne/_version.py` (`PythonTest.test_version` holds them together), run
   `python3 scripts/changelog.py fold` (it merges the `changelog.d/` fragments into CHANGELOG.md's
   "Unreleased" and deletes them), move CHANGELOG.md's "Unreleased" entries under `## [X.Y.Z] - <date>` (and add its compare link), and
   add `docs/releases/vX.Y.Z.md`, the release notes. Open with a Downloads table linking the file
   each platform wants. Say what's new and what's verified at which tier ([testing.md](testing.md)),
   including what hasn't run on hardware, and give the release key's certificate fingerprint. The
   notes name what the release candidate still has to prove (its APK on a phone, the AppImage on the
   distributions) as steps the final tag waits on; the dry run's result goes in the release page's
   text.
2. Make that commit on a topic branch, push it and open its PR to `main`; once its CI passes, squash-merge
   it. For a dry run, tag the squash commit `vX.Y.Z-rc1` and push the tag at once: the release builds beside
   the squash's CI run on `main` and signs and publishes a pre-release only once that run is green ([The
   release job's CI gate](#the-release-jobs-ci-gate)). Run its zip on a PC without Visual Studio, its APK on
   a phone, its AppImage on the distributions, and check the provenances with `gh attestation verify <file>
   -R erickramer42/havne` (the SBOM's with `--predicate-type https://spdx.dev/Document/v2.3`). Then delete
   the pre-release and its tag. A notes fix after the merge is a docs-only commit through a topic PR; the
   page's text is `gh release edit <tag> --notes-file docs/releases/<tag>.md`.
3. Once the rc's checks pass, tag `vX.Y.Z` on the same commit and push it.

**What the jobs do,** in order:

- **`gate`: the version.** The tag must be `vX.Y.Z` or `vX.Y.Z-rcN`, its `X.Y.Z` must equal the
  CMake project version, and `docs/releases/vX.Y.Z.md` must exist, or the run fails before anything
  builds. An `-rcN` tag publishes as a pre-release with the same notes.
- **`ci-passed`: CI.** ci.yml never runs on tags: the job waits for the tagged commit's `push` run while the builds run beside it, and `android-sign` and `publish` need it ([The release job's CI gate](#the-release-jobs-ci-gate)).
- **`heavy`: the four checks a push to `main` leaves out.** `heavy.yml` runs `tla`, `win-cross`, `linux-appimage` and `linux-packages` on the gate's pinned commit beside the builds, and `android-sign` and `publish` need it too: a tag whose run is red, canceled or skipped signs and publishes nothing. The nightly dry run skips it, since `nightly.yml` runs the four that night; a manual dry run or a rebuild of a tag runs them ([ci.md](ci.md)).
- **`windows`: build.** Qt 6.12.0 as `win-build` installs it, then `build-win32` (the surrogate
  only) and `build` (the app only), both with `BUILD_TESTING=OFF`, in the usual order so the app's
  build copies the x86 surrogate beside `havne.exe`. Dated by the commit (`SOURCE_DATE_EPOCH`); `repro`
  (`repro-windows.yml`, beside it) builds the commit twice more on two runners, in other folders and file
  times, and `publish` fails unless its zip is the rebuilt one, byte for byte.
- **`windows`: stage, check and zip:** `packaging/windows/stage.ps1`, which also runs locally
  against a built tree (`pwsh packaging/windows/stage.ps1 -Version X.Y.Z-local -OutDir dist`). It
  copies the deployed app without its `.pdb`, `.lib`, `.exp` and `.ilk` files, adds the x64 CRT from
  Visual Studio's redistributable folder (found with `vswhere`; windeployqt runs with
  `--no-compiler-runtime`), `LICENSE`, `DISCLAIMER.md` and `packaging/windows/`'s README, notices
  and license texts. It fails the release if either surrogate imports a CRT DLL (each links the CRT
  statically, because an x86 `vcruntime140.dll` can't sit beside the app's x64 one), if `havne.exe`
  imports a DLL that is neither in the folder nor part of Windows, if `havne.exe` or a surrogate
  carries a version resource other than "Havne X.Y.Z", if it carries QML debugging (an import of
  `QQmlDebuggingEnabler`, or `qmltooling` plugins: a `QT_QML_DEBUG` build opens an unauthenticated
  debug server, so `app/CMakeLists.txt` defines it and windeployqt deploys the plugins in Debug
  only), or if the staged `havne.exe` isn't still running 10 s after it starts. The zip is written
  by `New-ReproducibleZip` (entries in name order, each dated `SOURCE_DATE_EPOCH`,
  [ADR-0035](adr/releases.md)), and `packaging/windows/repro-compare.ps1 <rootA> <rootB>` compares
  two trees that each hold `build`, `build-win32` and `dist`. Beside it goes
  `havne-X.Y.Z-windows-x64-symbols.zip`, the four executables' PDBs ([ADR-0034](adr/releases.md)).
  The release fails if one is missing, if an exe records anything but its PDB's file name (the job
  builds with `LINK=/PDBALTPATH:%_PDB%` in the environment; a local stage needs the same), or if
  `dumpbin /pdbpath:verbose` doesn't find a PDB whose signature and age match beside its exe. A
  local dry run of trees built without `LINK` passes `-AllowBuildPath`.
- **`android`: build; `android-sign`: sign.** A Release build as `android-build`, unsigned, no secret;
  it uploads the APK and its component list (`sbom.py apk`). Only `android-sign` names the `release`
  environment (its keystore exists on the runner for the signing step only), with no Qt, Gradle or
  cache: it downloads only the unsigned APK. `packaging/android/sign-apk.sh` checks it (package, version name and code, not
  debuggable, arm64-v8a only, no `qmltooling`, no `QT_QML_DEBUG`), aligns it, signs it with APK
  Signature Scheme v3, and fails unless the signer's certificate SHA-256 is the one pinned in
  `packaging/android/release-cert.sha256`. Locally, `HAVNE_CERT_SHA256` overrides the pin (a
  throwaway key).
- **`linux`: the AppImage** (Ubuntu 22.04 on x86_64, 24.04 on the ARM runner) and **`linux-core`:
  the packages** (22.04 on both, no Qt): the same scripts and checks CI ran on the commit, dated by
  it, with `GLIBC_MAX` set.
- **The wheels.** `packaging/python/make_wheel.py` packs each platform's wheel under its tag and
  refuses a library that doesn't fit it; `check_wheel.py` installs it into a fresh venv and runs
  `read_pids.py mock://` through it under `ECUIO_PYTEST_REQUIRED=1`, so it can't skip. Each wheel's
  `.components.json` is a job artifact for the SBOM, never a release file.
- **`macos`: the shared core** (arm64): a core-only tree with `CMAKE_OSX_DEPLOYMENT_TARGET=13.0` (Qt
  6.12 needs 14.4, core no more than 13.0); the only build at 13.0.
- **`ios`: the unsigned `.ipa`.** `ios-ipa.yml`, the workflow `ci.yml`'s `ios-build` calls too: Qt's
  iOS kit, the Xcode generator, no code signing. It fails unless the bundle's versions are the tag's
  (without `-rcN`), `Info.plist` has the keys of `app/ios/Info.plist.in`, and the bundle holds
  neither a `_CodeSignature` nor an `embedded.mobileprovision` (a profile lists device IDs).
- **`macos-app`: the macOS app.** `macos-app.yml`, also called by `ci.yml`: a Release build at Qt's
  minimum macOS, `macdeployqt` with the app's QML folder and no `qmltooling`, every Mach-O file
  thinned to arm64 and stripped of absolute rpaths, then one ad hoc signature (`codesign --force
  --deep --sign -`: Apple silicon won't run an unsigned arm64 binary). It fails unless the bundle's
  versions are the tag's, `Info.plist` has `NSLocalNetworkUsageDescription`,
  `NSBluetoothAlwaysUsageDescription` and `LSMinimumSystemVersion`, `codesign -dv` says `Signature=adhoc` with no Team ID, the signature
  verifies (also on a copy unzipped from the finished file), and no library links outside the bundle
  and the system. The zip is `ditto -c -k --keepParent`, which keeps links and signature.
- **`publish`: the SBOM.** `sbom.py build` over every download except the symbols and debug files,
  dated by the commit, validated by `pyspdxtools` before anything is published.
- **`publish`: checksums and provenance.** `SHA256SUMS.txt` lists every download, the debug files,
  the AppImages' `.zsync` files and the SBOM, with LF line ends. `actions/attest-build-provenance` signs one SLSA build provenance
  over every download and `actions/attest` attests the SBOM over them. The job copies the Sigstore
  bundle into `dist/` as `havne-X.Y.Z.intoto.jsonl` (OpenSSF Scorecard's Signed-Releases check reads
  only release files), so a download can be checked with `gh attestation verify <file> --bundle
  havne-X.Y.Z.intoto.jsonl`.
- **`publish`: the release.** `gh release create` with the downloads, the provenance bundle, the
  SBOM, `SHA256SUMS.txt` and the notes. A manual run for an existing tag (`gh workflow run
  release.yml -f tag=vX.Y.Z`) rebuilds it and uploads only to a release with none of its files,
  else refuses (delete the assets first). `gate` resolves `refs/tags/<tag>` to one SHA for all jobs.

The exe isn't code-signed, so SmartScreen warns on first run; the zip's `README.txt` and the release
notes say how to get past it.

### The merge freeze

A release holds every merge from its start to its final tag. While the repository variable
`MERGE_FREEZE` is set (its value names the release, such as `v0.9.2`), a pull request's `ci-result`
fails with `merge freeze: <value>`. Every merge path waits on that required check (the dispatcher,
armed auto-merge, a hand merge), so none merges. Unset, the step passes. A push to `main` is
untouched: only `pull_request` and `merge_group` runs read the variable, and a pull request with the
`release` label skips the step, so a fix to the release itself can merge during the freeze: label it
before its push (a label added later takes effect at the next push). The release skill sets it at the
release start (`gh variable set MERGE_FREEZE --body v<version>`) and prints the unset for after the final
tag (`gh variable delete MERGE_FREEZE`).

A pull request that was red only on the freeze turns green once the variable is unset and its
`ci-result` job reruns (the job's "Re-run" button on the run's page, or `gh run rerun <run id> --job
<ci-result job id>`); no push is needed. A run that finished green before the freeze was set stays
green: arm nothing during a freeze, and unarm what was armed.

### The release job's CI gate

`ci-passed` (`scripts/ci_result.py release-wait`) fails when the run ends red or canceled (a failure `apple-rerun.yml`
reruns is waited on), when no run has started in 5 minutes, or at 100 minutes, and then skips `android-sign` and
`publish`. Once CI is green, `gh run rerun <run id> --failed` reruns the three, keeping the builds (a day) and the
tag's ref, so the provenance's signer (`publish` in `release.yml` at the tag); the same rerun retries a failed `heavy` job. `heavy` is a second gate of the same kind: `android-sign` and `publish` wait for it too. `ci-passed` passes a commit in one of two ways:

1. Its own `push` run of ci.yml completed with `success` and ran the tests (its `core-and-tests` job
   passed). A run that completed with `failure` counts only when its `ci-result` job succeeded and
   every other job that didn't pass or skip is a `macos-` or `ios-` job canceled before any runner
   took it (no runner, no steps); each is named in a `::warning::` and its build did not run
   (`scripts/ci_result.py release-gate`). Any other failure, an Apple job that ran, or a canceled
   job of another platform refuses the tag. That run skips the four `heavy.yml` checks; the release's own `heavy` job is their gate.
2. Its tree differs by docs alone from the newest first-parent ancestor whose `push` run did both.
   The gate looks at the last 50 first-parent commits and the last 100 green push runs on `main`,
   takes the newest commit of the first that has a tested run, and asks that commit's own
   `scripts/docs_only.py` whether the diff to the tagged commit is docs alone ([ci.md](ci.md) has
   the list). The commit's own run, when it has one, must still be `success`.

The gate fails on any doubt: no tested ancestor within the bound, no `scripts/docs_only.py` there,
an empty diff, a path outside the list, a mode that isn't a plain file, a git or API error. Renaming
`core-and-tests` fails every commit until the gate's name is changed with it. The tag's input
reaches no `run:` line except through `env`.

### The Android release key

Android installs an update only when it carries the same certificate as the app it replaces, so the
release key is the app's identity for good ([ADR-0030](adr/releases.md)). It is made once:

1. **The key:** a PKCS12 keystore with one RSA 4096 key, alias `havne`, one password for store and
   key, validity 10,000 days, and the certificate name `CN=Havne` only (anyone with the APK can read
   it). Pass the password through an environment variable, never on the command line:

   ```sh
   read -rs -p 'release key password: ' HAVNE_KEYSTORE_PASS; echo; export HAVNE_KEYSTORE_PASS
   keytool -genkeypair -keystore havne-release.p12 -storetype PKCS12 -alias havne \
       -keyalg RSA -keysize 4096 -validity 10000 -dname "CN=Havne" \
       -storepass:env HAVNE_KEYSTORE_PASS -keypass:env HAVNE_KEYSTORE_PASS
   ```

2. **The pin:** the certificate's SHA-256, lowercase hex without colons, in
   `packaging/android/release-cert.sha256`, committed:

   ```sh
   keytool -list -v -keystore havne-release.p12 -alias havne -storepass:env HAVNE_KEYSTORE_PASS \
       | tr -d '\r' | sed -n 's/^[[:space:]]*SHA256: //p' | tr -d ':' | tr 'A-F' 'a-f' \
       > packaging/android/release-cert.sha256
   ```

3. **The environment:** a GitHub environment named `release` that only `v*` tags and `main` may
   deploy to (Settings to Environments, or `gh api -X PUT repos/<repo>/environments/release` with a
   custom deployment policy, then one tag rule and one branch rule).
4. **Its secrets,** from stdin, so neither lands in the shell's history:

   ```sh
   base64 -w0 havne-release.p12 | gh secret set ANDROID_KEYSTORE_B64 --env release
   printf '%s' "$HAVNE_KEYSTORE_PASS" | gh secret set ANDROID_KEYSTORE_PASS --env release
   ```

5. **A local signing** with the real key, before any tag: a Release tree built with the Android kit
   ([mobile-build.md](mobile-build.md), with `-DCMAKE_BUILD_TYPE=Release`), then
   `HAVNE_KEYSTORE=havne-release.p12 ANDROID_SDK_ROOT=<sdk> packaging/android/sign-apk.sh
   <tree>/app/android-build/build/outputs/apk/release/android-build-release-unsigned.apk X.Y.Z-local
   dist`.

Keep the keystore and its password in two places off the development machine, a password manager and
an offline copy. A lost key can't be replaced: every phone would have to uninstall the app, and its
data with it, to take a build signed by another.
