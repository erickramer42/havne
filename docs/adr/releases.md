# Platforms and releases decisions

How the Android app runs a session in the background, and what a release ships and how it is signed, symbolized,
inventoried, reproduced and found by an update check.

## ADR-0029: Android background sessions, the GUI thread keeps running, a foreground service keeps the process, one Bluetooth connect at a time

**Status:** Accepted.

**Context:** A logger in a car runs with the screen off. When the app leaves the foreground, Qt's Android loader
(`QT_BLOCK_EVENT_LOOPS_WHEN_SUSPENDED=1` unless the manifest's `android.app.background_running` is `true`)
stops the GUI thread's event dispatcher. The bridge's 100 ms windows stop (frames queue until the in-flight cap
drops them), the Bluetooth link's writes wait (the session faults on core's 5 s silence), and the activity log
freezes. Core's own threads and a WiFi adapter's socket keep running. A process with no visible activity and no
foreground service may also be frozen by Android. QtBluetooth's classic `BluetoothSocket.connect()` blocks on a
worker thread and an `abort()` runs only after it returns, so a close then open would start a second connect
beside the first.

**Decision:**
- **Section 1.** The app ships its own `app/android/AndroidManifest.xml` (Qt's template with its placeholders
  kept) with `android.app.background_running` `true`, so the bridge, recorder, activity log, link state and
  Bluetooth link run on in the background. Nothing in the app draws by hand while no window is exposed.
- **No drawing while the app is not active.** On Android the window drops `Expose` and `UpdateRequest` events
  unless the app is Active (`NoDrawWhileInactive` in `main.cpp`) and Qt Quick runs its basic render loop
  (`QSG_RENDER_LOOP=basic` unless set). Qt's plugin destroys the surface as the screen goes off and delivers
  exposes while Inactive; a draw then waits forever for a surface and stops the GUI thread. Qt sends an expose
  when the app is active again.
- **Section 2.** A foreground service (`SessionService.java`, type `connectedDevice`) runs while an `elm327://`
  adapter session is up: a low-priority notification naming the URI's label ("recording" when it is), started
  at the connect (a foreground service cannot start from the background) and stopped at the disconnect. It
  holds a partial wake lock (`WAKE_LOCK`, no prompt) so the CPU runs for as long as the session does and the
  screen still goes off. `mock://` and `replay://` run without it and may pause in the background (desk
  tools). The manifest declares `FOREGROUND_SERVICE`, `FOREGROUND_SERVICE_CONNECTED_DEVICE`,
  `CHANGE_NETWORK_STATE`, `POST_NOTIFICATIONS` and `WAKE_LOCK`; the notification permission is asked once at
  the first adapter connect and a refusal leaves the service running. CI checks the manifest.
- **Section 3.** One Bluetooth connect at a time: a classic socket is never aborted while it connects. A
  `close` during a connect marks it abandoned; an `open` while one is running waits and adopts it if it
  succeeds (it reaches the same adapter), starting a new connect only after failure; an abandoned connect that
  succeeds with no open waiting is closed. The rules are a Qt-free class driven by `BtLink`; BLE keeps its own
  cancelable path. `BtLink::write` checks the socket is still there after a failed write.
- **Section 4.** The recorder, windows and in-flight cap are unchanged.
- **Section 5.** Verification is the phone run sheet (screen off with `mock://`, and on a car with an adapter);
  CI only builds the APK and checks its manifest.

**Why:** Refused: only the Bluetooth link on its own `QThread` (the chart, recorder and log would still stop;
kept as the fallback if background drawing proves unsafe), a foreground service alone (it keeps the process but
does not restart Qt's stopped loop), `QtService` (a second process and IPC), and a JNI Bluetooth socket
(more code than adopting the connect). The manifest is the app's own, so a Qt upgrade means diffing it against
the new template. iOS is unchanged.

## ADR-0030: Signed Android releases, one release key, offline and in a protected environment, its certificate pinned in the repository

**Status:** Accepted. Its provenance wording is amended by ADR-0035 section 1 (one attestation for every
download).

**Context:** A debug APK changes key every CI run (an update needs an uninstall, deleting settings, vehicles and
recordings), is debuggable (`run-as` reads private files that can hold a VIN), and gives a user nothing to
check a download against. Android binds an app to its signing key for good, so the key is the app's identity
and the decision is mostly about keeping it.

**Decision:**
- **Section 1, one key, kept offline.** A PKCS12 keystore with one RSA 4096 key, alias `havne`, one password
  for store and key, 10,000 days of validity, certificate `CN=Havne` only (no name, address or e-mail). It
  lives off the development machine in two places (the password in a password manager; the keystore with it and
  an offline copy); losing it means every phone must uninstall and lose its data. The setup is printed for the
  maintainer to run, never run by a tool; the password reaches keytool and the secret through environment
  variables and stdin, never a command line.
- **Section 2, CI signs in a protected environment.** The keystore and password are secrets of the GitHub
  environment `release` (`ANDROID_KEYSTORE_B64`, `ANDROID_KEYSTORE_PASS`), not the repository. The environment
  admits only `v*` tags and `main`, so no pull request, fork or `ci.yml` job can read them. Only
  `release.yml`'s `android` job names it: it builds the Release APK (optimized, not debuggable, unsigned),
  decodes the keystore into a temporary directory for the signing step only, and runs
  `packaging/android/sign-apk.sh`. `sign-apk.sh` checks the unsigned APK (package, version name and code, not
  debuggable, arm64-v8a only), aligns it on 16 KB pages, signs with APK Signature Scheme v3 alone (minimum SDK
  31), and fails unless the signer's certificate SHA-256 equals the pinned one. The same script signs a local
  Release build with the release key or a throwaway one.
- **Section 3, pinned and published.** `packaging/android/release-cert.sha256` holds the certificate's SHA-256;
  a wrong keystore fails in CI, not on a phone. Each release's notes give the fingerprint, checkable with
  `apksigner verify --print-certs`, and `gh attestation verify` ties the APK to this repository's workflow.
- **Section 4.** CI's `android-build` still uploads a debug APK and local builds sign with the debug key. Phone
  runs needing wire logs use those, since a release build is not debuggable. Each key is a different app to
  Android, so moving between release and development builds means an uninstall.

**Why:** Refused: Google Play with Play App Signing (needs an account, listing and review per release; the key
can become Play's upload key later), Qt's `QT_ANDROID_SIGN_APK` (checks nothing about the result), repository
secrets without an environment (every workflow on every branch could read them), and a new key per release
(every update a new app). The key is a liability that cannot be rotated cheaply: v3 can rotate with a lineage
signed by the old key, a lost key cannot; two offline copies are the mitigation.

## ADR-0034: Debug symbols with each release, and USDT probes in core

**Status:** Accepted.

**Context:** No PDBs were built and `stage.ps1` deleted any that landed, so a user's crash dump showed
addresses only. Nothing in core could be traced without a debugger on a running Linux process.

**Decision:**
- **Section 1, Windows.** Every MSVC `Release` build compiles with `/Zi` and links with `/DEBUG /OPT:REF
  /OPT:ICF` (root `CMakeLists.txt`) so the code is what Release makes. Binaries record only the PDB's file
  name via `/PDBALTPATH:%_PDB%`, passed through the `LINK` environment variable because the Visual Studio
  generator escapes the `%`. The release adds `havne-X.Y.Z-windows-x64-symbols.zip` (`havne.pdb`,
  `havne-cli.pdb`, both surrogates' PDBs), in `SHA256SUMS.txt` and attested; the application zip is unchanged.
  `stage.ps1` fails a release whose PDB does not match its binary (`dumpbin /headers` names only the file;
  `dumpbin /pdbpath:verbose` finds the PDB by signature and age).
- **Section 2, Linux.** Packages build with `-g` and optimizations, `objcopy --only-keep-debug` writes the debug
  file, `strip --strip-debug` and `objcopy --add-gnu-debuglink` link it, and every binary carries a GNU build
  ID. Debug files ship beside the packages (a `-dbgsym` deb and a `-debug` tarball) and `gdb`, `perf report`
  and `debuginfod` clients find them by build ID.
- **Section 3, Android:** native symbols are not shipped until something reports an Android crash.
- **Section 4, USDT probes.** `core/src/probes.h` defines `ECUIO_PROBE(name, ...)`: on Linux (not Android) with
  `<sys/sdt.h>` it expands to `STAP_PROBEn` (header-only, no runtime library, no C ABI change; `ECUIO_HAVE_SDT`),
  elsewhere to nothing. Provider `ecuio`: `session_start` (session, backend, once the worker runs),
  `session_close` (session, after the worker joins) and `frame` (session, arbitration ID, flags, data length,
  `timestamp_us`, in `ecuio_session_dispatch_callbacks` before the callbacks). Probe names and arguments are
  an interface for tracing scripts; a change goes through this record. CI installs `systemtap-sdt-dev` in its
  Linux jobs.
- **Section 5, tests.** A ctest case reads `readelf --notes` for the three probes; `tests/probe_trace.sh`
  attaches `bpftrace` to `havne-cli stream mock://probes --count 100` in CI's `linux-build` and expects at
  least 100 `frame` hits and one start and close; `stage.ps1`'s PDB checks run on every release and the `rc`
  dry run.

**Why:** Refused: PDBs in the application zip (doubles a download nobody opens), a symbol server (hosting and
upload per release), LTTng-UST (runtime library and daemon), ETW and DTrace probes (nothing asks yet), and
uprobes on function symbols (break on inlining and refactors; a probe is a stable named point).

## ADR-0035: Linux downloads, an SBOM with each release, and reproducible Linux builds

**Status:** Accepted. Its provenance wording is amended: one attestation covers every download and the release
attaches its bundle once as `havne-X.Y.Z.intoto.jsonl`.

**Context:** Linux had no release download, and a user could not tell what a download contains (Qt bundled in
the zip and AppImage, some system libraries in the AppImage) or rebuild it byte for byte.

**Decision:**
- **Section 1, downloads.** The release workflow's `linux` job builds, for x86_64 and aarch64 (GitHub's
  `ubuntu-24.04-arm` runner), an AppImage (`havne-X.Y.Z-<arch>.AppImage`, from `make-appimage.sh`), a core deb
  and a relocatable core tarball (`havne-cli`, the static library, public headers, a pkg-config file and a CMake
  package), and a `-dbgsym` deb and `-debug` tarball (ADR-0034 section 2). Each is in `SHA256SUMS.txt` and
  covered by the one provenance attestation; notes open with a table of what each platform wants. x86_64 builds
  on Ubuntu 22.04 (glibc 2.35, so the AppImage runs on the oldest supported LTS; the wheel is
  `manylinux_2_35_x86_64`); aarch64 stays on 24.04 (Qt's arm64 kit needs `GLIBC_2.38`, wheel
  `manylinux_2_39_aarch64`). `make-appimage.sh` with `GLIBC_MAX` (2.35 and 2.39) fails when any AppDir file
  needs a later `GLIBC_` version. 64-bit only; 32-bit ARM builds from source. The AppImage's runtime
  (type2-runtime release 20251108) is pinned and checked by SHA-256, handed to linuxdeploy as
  `LDAI_RUNTIME_FILE`, and the release carries `fuse-3.15.0.tar.xz` and `type2-runtime-20251108.tar.gz`
  because libfuse is LGPL-2.1. Test suites run on x86_64; aarch64 jobs build, pack and check the files.
- **Section 2, what core installs.** CMake `install()` rules lay out `bin/havne-cli`, `include/ecuio/` (headers
  whose `File/layer` line says public C ABI, now including `signal_sets.h`, plus generated `version.h`; the
  internal `internal.h`, `j2534_ptypes.h`, `j2534_surrogate.h`, `surrogate_protocol.h` stay out and
  `scripts/source_rules.py` fails a header in neither list), `lib/libecuio-core.a` with its debug info,
  `lib/pkgconfig/ecuio.pc` (prefix relative via `${pcfiledir}/../..`, `Libs` naming `-lstdc++ -lm -pthread`),
  `lib/cmake/ecuio/` (`ecuio::core`, `SameMinorVersion` since a pre-1.0 minor may break the ABI) and
  `share/doc/havne-core/copyright`. `lib/`, not multiarch, serves deb and tarball; every path in the CMake and
  pkg-config files is file-relative so the tarball is relocatable. Static only: a shared library needs a
  soname policy that belongs with the bindings. `make-core-packages.sh` builds both with `dpkg-deb
  --root-owner-group -Zxz` and GNU tar; no `debian/` directory.
- **Section 3, debug info.** The `-dbgsym` deb (`Section: debug`, `Depends: havne-core (= X.Y.Z)`) and `-debug`
  tarball hold `usr/lib/debug/.build-id/<xx>/<rest>.debug` per ADR-0034 section 2; binaries keep the USDT
  probes.
- **Section 4, reproducible core packages.** The same commit and toolchain give the same bytes:
  `-ffile-prefix-map` for source and build folders, `SOURCE_DATE_EPOCH` the commit time (`dpkg-deb` clamps;
  tar uses `--sort=name --mtime --owner=0 --group=0 --numeric-owner --format=gnu`, `gzip -9n`), fixed modes and
  `umask`, `ar` deterministic mode. CI's `linux-packages` runs `reprotest` (all variations except
  `user_group`) and requires every package to match; `diffoscope` prints a mismatch. The AppImage is built
  with `QT_RCC_SOURCE_DATE_OVERRIDE` and `SOURCE_DATE_EPOCH` and matches between builds but is measured, not
  gated (its libraries follow Ubuntu's updates). Windows executables and DLLs are reproducible for Release
  builds (`HAVNE_REPRODUCIBLE`): `/Brepro`, `/d1trimfile:<source folder>`, the epoch variables, and a release
  zip written by `stage.ps1`'s own writer (name order, entries dated `SOURCE_DATE_EPOCH`, one compression
  level); `LINK=/PDBALTPATH:%_PDB%` stays. The PDBs differ (absolute paths), so the symbols zip is reported, not
  promised. `repro-windows.yml` builds twice in different folders and file times and
  `packaging/windows/repro-compare.ps1` requires every `.exe` and `.dll` to match; it is not part of every CI
  run. Android, macOS and the installer are out.
- **Section 5, SBOM.** The release publishes `havne-X.Y.Z.spdx.json`: one SPDX 2.3 document naming each download
  as a package (file name, SHA-256) and what it contains (Windows zip: Qt modules, the VC runtime and Mesa;
  AppImage: Qt, ICU, the runtime and each bundled library by Ubuntu package and version; APK: Qt for Android, the
  NDK's libc++ and Gradle's Java libraries; core packages: the `Depends` libraries). Each build job writes the
  component list of what it actually packed, `packaging/sbom.py` (standard library only) merges them in
  `publish`, licenses are Havne MIT, Qt as declared or `NOASSERTION` (never guessed), symbols and debug files
  have no component, and `pyspdxtools` (hash-pinned in `.github/spdx-requirements.txt`) validates before
  publishing. An SBOM attestation (`actions/attest`) covers the downloads, verified with `gh attestation
  verify --predicate-type https://spdx.dev/Document/v2.3`.
- **Section 6, tests.** `linux-packages` builds the packages (the script fails a package missing USDT probes,
  with a mismatched build ID or debug link, an internal header, or a file naming the build's folders), runs
  reprotest, and `tests/package_check.sh` installs the deb and dbgsym with `apt-get`, runs `havne-cli stream
  mock://` from `PATH`, builds `tests/package/consumer.c` through `find_package` and `pkg-config`, proves the
  tarball relocatable, checks `gdb` finds debug info by build ID, and validates an SBOM built from these
  packages. `SbomTest.SelfTest` covers `sbom.py`. The `rc` dry run checks attestations and the AppImage on
  other distributions.

**Why:** Refused: CPack's DEB and TGZ generators (no `-debug` tarball, reproducibility needs the same tar flags
passed anyway), a `debian/` directory with debhelper (a second build description, debs only), a shared library
now (soname policy), one SPDX document per download (more files for the same content) and `syft` (identifies
software by package metadata that a windeployqt folder and an AppImage do not carry). A second glibc base for
aarch64 would split toolchains for one architecture; users on older systems upgrade or build from source.

## ADR-0073: A changed-line mutation gate on safety pull requests

**Status:** Accepted.

**Context:** A safety PR's tests can pass while pinning nothing the change does. `mutants.yml` judges a plan
by hand, hours long, and runs on no PR.

**Decision:** CI's `mutation-gate` job runs on a PR with the `safety` label, or a manual run given a base commit;
never on `main`. `scripts/mut_gate.py` plans the PR's changed lines in `core/src`, each with the cases its file's `Testing:`
header and the PR's changed test files name (else the suites of the tests that include its header);
`scripts/mut_lines.py` makes one mutant per line and runs those cases. A mutant no case kills fails the job,
named `file:line` with its text. A case that times out counts as a kill. Bounded: 40 lines, the
time caps per runner in the 2026-12-16 note; a line past a cap is a warning, not a pass.

**Why:** Mutating only the changed lines and only their cases keeps the gate inside one PR's CI cycle.
A whole-tree run would take hours, and `agent_tools affected` lives outside the repository. Diff coverage,
property tests and a TSan PR job are separate gates.

**Note (2026-12-15):** The other gates. `diff-coverage` fails a PR or a manual run when fewer than 90% of its changed product lines that a coverage report measures ran (`scripts/diff_cover.py`). `win-coverage` stays off pull requests, so the PR's counts come from `core-sanitizers` built with `--coverage`: a `safety` or `abi` PR is judged on core and `havne-cli` lines, and `main` warns on every merge with the app's too. `core-tsan` moves ThreadSanitizer from the nightly run into CI for the same PRs and `main` (blocking, the next note). Property tests need no new library: every fuzz harness aborts on a broken invariant (an ISO-TP round trip, a recording that reads twice alike) and runs on these PRs, the hand-written property cases scale by `ECUIO_PROPERTY_SCALE` nightly, and the Python package is ctypes over the same core, so RapidCheck and Hypothesis would repeat them.

**Note (2026-12-15):** `core-tsan` is blocking: the test captures are published through an atomic count written after the data, `scripts/tsan-waivers.txt` holds no race, and a race or a failed case fails the job.

**Note (2026-12-15):** The suites a line's mutant runs come first from `scripts/mut_suite_map.json`, a map from each core file to the suites that execute it, written by `scripts/mut_suite_map.py gen` from a `--coverage` core build (each suite run alone, ranked by lines of the file it hit), then from the file's `Testing:` header and the PR's changed tests. A suite that reaches a file only through the public API (`SessionIdentityTest` for `operation_identity.cpp`) is picked without a header. At most 12 suites per file, so a line's runtime stays bounded; a file absent from the map keeps the header and include rules. Regenerate the map when suites move.

**Note (2026-12-16):** The caps per runner. `mutation-gate` runs four shards over the plan's files (ADR-0076), each stopping new lines after 20 minutes in a 45-minute job; `mutation-judge` merges their verdicts and fails on a surviving mutant. The 40-line plan cap is unchanged.

**Note (2026-12-24):** Equivalent mutants no input can kill are listed in `scripts/mut_equivalents.json` (file, exact line, mutated line, reason); `mutation-judge` prints a match as `equivalent (listed)` and passes it only while the line text is unchanged, and fails an entry whose line is gone, so a suppression cannot outlive its code.

## ADR-0075: A change updates its docs or CI refuses it

**Status:** Accepted.

**Context:** Docs were brought up to date by a manual pass before a release, so a how-to could go stale for weeks:
`dvi://` merged with no address section, and the memory map's refusals and the dump, flash and recovery steps had
no user doc at all.

**Decision:**
- **A docs map.** `scripts/docs_map.json` maps user-visible paths (address schemes' transports, `havne-cli`
  commands, the public headers, the app's pages, `schema/`) to the doc, and where it fits the heading, that
  describes them. `pr-text.yml` fails a PR that changes a mapped path and none of its docs, unless the body holds
  `Docs: none (<why>)`. A doc counts as changed by its file, not its section. `docs_map.py lint` holds the map to
  the tree: every entry points at what exists, and every scheme, command, header, page and schema is mapped.
- **Executable how-tos.** `scripts/doc_blocks.py` runs each shell block of README.md and the user guide against
  the built `havne-cli` (`DocBlocksTest.TheHowTosRun`), checks an `output` block's lines in order, and takes a
  block that can't run only with `<!-- doc-run: skip (<why>) -->`. In every user doc, a `havne-cli` command must
  name a real command and only options its usage lists.
- **Gaps.** `docs_map.py gaps` lists ADRs no user doc cites, schemes with no heading in addresses.md, commands
  and ABI functions no doc names, and feat or fix fragments none of whose code spans a user doc holds. CI fails a
  new gap and a baseline line that is no longer one (`scripts/docs-gaps-baseline.txt`, which only shrinks).

**Why:** The change that alters a surface is the one that knows its doc; a waiver in words keeps a refactor cheap and leaves the reason in the PR. A file-level touch is a weak proof but never refuses a right change; the spans' check and the run blocks catch a doc that names what no longer exists. The generated references of the 2026-12-15 note clear the command gaps.

**Note (2026-12-15):** The generated references landed. `scripts/docs_ref.py` writes `docs/reference/cli.md` (the usage text, split by command) and `docs/reference/plugin-manifest.md` (every key of the plugin manifest and the fixtures file, from `schema/`); `DocsRefTest.ThePagesMatchTheCode` fails when a committed page differs from what the code gives, and `docs_map.json` maps `cli/usage.cpp` and the plugin schemas to them. They are generated files, so `docs_size.py` exempts that folder from its caps. The plugin guide, `docs/guides/plugins.md`, runs its shell blocks as README.md's and the user guide's do; a repository path in a block is read from where it is.

**Note (2026-12-24):** The reader guides, `docs/guides/user-guide.md` and `docs/guides/plugins.md`, moved into their own folder, and `docs_size.py` caps that folder at 500 lines while every other Markdown file stays at 300. A guide is read top to bottom, so splitting it by size hurts the reader; ADRs and reference-style pages are looked things up in and still split at 300.

## ADR-0076: A fast required lane and sharded long jobs

**Status:** Accepted.

**Context:** A plain PR's CI took 13 to 27 minutes and a `safety` PR's 43 to 44, one job setting the pace each
time: `mutation-gate` (35 minutes of lines after a cold six-minute build, on one runner), then `win-build`,
`win-cross` and `tla` near 20. One verdict, `ci-result`, waited for all of it, so a broken build or test was
known no sooner than a slow model check. The Actions cache sat past its 10 GB with the iOS Qt kit (3.5 GiB) in it,
and the evictions left the compiler caches 0 to 60% warm on PRs.

**Decision:**
- **Two verdicts.** `ci-fast` judges a fast lane: the repository and docs checks, Linux's core build with every
  core case, the app's Linux build and Qt tests, `clang-tidy` and the C ABI (`abi`, now a job of its own).
  `ci-result`, the required check, still judges every job, so a PR merges only on a green full run. The other
  jobs run beside the fast lane, not after it, so the whole run is never longer for the split.
- **Shards.** `mutation-gate` runs four shards over the plan's files and `mutation-judge` merges their verdicts;
  `tla` checks every third model or mutant on each of three runners.
- **PR jobs `main` covers.** `linux-appimage` and `linux-packages` leave the `safety` and `abi` labels: a PR runs
  them only when it touches packaging. The iOS kit is installed on each run instead of cached.

**Why:** A red build or case now reads in about ten minutes, and the long jobs end near 20. The fast lane is a
signal, not the gate: the merge waits for the full run, which the shards bring near 20 minutes, and the name the
ruleset requires keeps its meaning. Refused: running the full matrix after the fast
lane (it would add the fast lane's ten minutes to every run) and a merge queue (one PR at a time lands anyway).

*Note, 2026-12-21:* the train and the board are LLMOrc's `agent_tools`. *Note, 2026-12-24:* local builds are sized by memory (low memory stopped lanes); see `docs/development.md` and `docs/ci.md`.

## ADR-0093: Updates, a check the person turns on, provenance verified before any offer, and no installer while the builds are unsigned

**Status:** Accepted as a design; nothing of it is built. Built, it changes DISCLAIMER.md's sentence that Havne sends nothing over the network except to the adapter.

**Context:** A person learns of a release only by opening the releases page, so a fix to a write path reaches nobody who does not look. Each release carries `SHA256SUMS.txt` and one signed build provenance over every download (ADR-0035), and nothing in the app reads them. The Windows zip is not code-signed (SmartScreen warns on first run), the macOS app is ad hoc signed and not notarized, and the app opens no connection but the adapter's: the QML engine's `RefusingNetworkManager` refuses every remote request.

**Decision:**
- **The check is the person's.** A **Check for updates** button in Settings (one press, one check) and a setting, off by default, that checks at start and at most once a day. No check runs while a session is open. A build that is not a release download (a local build, CI's debug APK) has none, and `havne-cli`, core and the Python package never check.
- **What it sends.** One HTTPS `GET` of GitHub's latest-release record for this repository (a pre-release is never in it), then that release's `SHA256SUMS.txt` and `havne-X.Y.Z.intoto.jsonl`: no cookie, no token, no identifier, and a fixed `User-Agent` of `Havne` with no version or platform. GitHub sees the address and the time, as it does for a browser, and the setting's text says so. The requests go through a manager of their own in the app layer, https only, to GitHub's API and the hosts its redirects name; `RefusingNetworkManager` is unchanged.
- **Verify, then offer.** Nothing is shown until all of this holds: the tag's version is greater than the running one (ADR-0048, never a downgrade); the bundle's certificate chains to the Sigstore root pinned in the app and names this repository's `release.yml` at `refs/tags/vX.Y.Z` with GitHub Actions as the issuer; its transparency-log entry verifies against the pinned log key; the signature covers the statement; and the statement and `SHA256SUMS.txt` give one SHA-256 for this platform's download. Then the app names the version and links its notes. A failure says a release was found and did not verify, with no link and no download; a pinned root that has gone stale fails the same way, so each release refreshes the pin. The verifier is a Qt-free library beside the app (bytes in, a verdict out, no socket), with X.509, ECDSA and SHA-2 from one pinned library under `third_party/`.
- **Download on the person's word; the person installs.** **Download** fetches that one file, deletes it unless its SHA-256 is the attested one, and shows it in its folder. Windows and macOS: the zip in Downloads, unpacked by the person beside the old folder, which stays as the way back (settings and recordings live outside both). Linux: the new AppImage beside the running one (`$APPIMAGE`), marked executable. Havne never replaces its own files, never starts an installer and never asks for elevation.
- **Android, iOS and the core packages.** On a phone the app only tells: the offer opens the APK's link in the browser, and Android installs it over the last release only when it carries the pinned release key (ADR-0030) and after its own prompt, so the manifest gains no `REQUEST_INSTALL_PACKAGES`. A phone on an adapter's WiFi has no route: a pressed check says so and a check at start says nothing. The sideloaded `.ipa` gets the notice alone. The core deb and tarball have no check and no apt repository (a second signing key and a host).
- **Windows packaging: the zip stays.** MSIX installs only with a signature the machine trusts, so it costs a certificate or a Store account before its first user; packaged, the app's reads of the vendors' J2534 registry entries and its surrogate processes run under the package's rules, validated on no adapter, and App Installer's own updater applies updates without this check. An installer (per user, no elevation) is one more download to build, check, attest and list in the SBOM, shows the same SmartScreen warning while unsigned, and buys a Start menu entry and replacement in place. It waits for signing.
- **Code signing** is a later step of `release.yml`'s `windows` job, on the executables before `stage.ps1` zips them, so the checksums and the provenance cover the signed bytes and `repro-compare.ps1` compares with the signatures stripped. It costs a yearly fee, a key held in hardware or by a signing service, and a proven legal identity printed as the publisher, against ADR-0030's nameless certificate; a new certificate may still be warned about until it earns reputation. An open-source signing foundation that signs CI builds under its own name removes the fee and the name, and is the first choice when the owner takes signing up. macOS notarization needs Apple's paid developer program and the same identity. Until then the provenance check carries the trust and the first-run warnings stay documented.

**Why:** Refused: a check that is on by default (it ends "sends nothing" without a choice), an updater that replaces the program (code that rewrites the program is what an attacker wants, and the zip's folder may be anywhere), trusting TLS and the release page alone (a stolen token replaces a release's files; the provenance ties the bytes to the workflow at the tag), a project key over `SHA256SUMS.txt` (little code, but a second key to keep offline, ADR-0030's liability again), a feed of our own, Sparkle, WinSparkle and AppImageUpdate (each a feed or a key outside the provenance), TUF (roles and keys for one maintainer), and the Microsoft Store or Google Play (an account, an identity and a review per release). Not covered: GitHub withholding a newer release reads as up to date.

**Test plan:** The verifier's unit cases run over committed bundles: a real release's verifies, and refused are another repository, another workflow, a branch ref, a digest that differs from `SHA256SUMS.txt`, a missing subject, a root or log key that is not the pinned one, and an equal or lower version; a fuzz harness covers the bundle and release-record parsers. App cases run against a listener the case owns (as `QmlTest.dashedit`'s does): no connection with the setting off, one record request with the fixed headers per press, none while a session is open, no offer after a failed verification, and a download with a wrong digest deleted. Only a test build takes the endpoint from the environment. The check of a published release gains a step: the release before it, on each desktop platform, offers the new one.
