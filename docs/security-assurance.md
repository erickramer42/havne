# Security assurance case

Why Havne's design and checks are enough for what it does, and where
they stop. How to report a vulnerability is in
[SECURITY.md](../SECURITY.md).

## Threat model

Havne is a desktop and Android app, with a command-line tool
(`havne-cli`) and a Python package over the same core, that loads third-party J2534
drivers on Windows, talks to ELM327-compatible adapters over a serial
port, a WiFi adapter's TCP socket or (on a phone) Bluetooth, reads a
vehicle's diagnostic replies, runs a plugin's conversation with a
module and, behind the person's consent and confirmations, copies,
flashes and restores a module's memory by that plugin's plan. It
replays recordings from disk. It looks up no host name. It opens a TCP connection out to the IPv4
address and port a URI names, a WiFi adapter's, and listens only where
asked: `havne-cli sim --elm327` on 127.0.0.1 unless another address is
named, and the phone's adapter relay on its own localhost, which only
`adb forward` reaches ([ADR-0055](adr/app-streams.md),
[ADR-0047](adr/app-streams.md)).

- **Assets:** the integrity of the host and the user's account; the
  vehicle, which is sent reads, the clears behind their gates, a
  plugin's conversation (security access and reads, under tier 2's
  ceiling) and, from core's own runner alone, a plan's dump, flash,
  restore and recovery (tier 3's ceilings); the memory of a module a
  write reaches; and the user's vehicle data (VIN, calibration IDs, a
  module's memory copy) and local paths.
- **Adversaries:**
  - a faulty or malicious vendor DLL;
  - a misbehaving adapter or ECU, sending malformed or oversized
    replies;
  - something posing as the adapter: a device on a WiFi adapter's
    network (whose access point usually has no password), or a
    Bluetooth device the user paired or picked from a scan;
  - a crafted recording, URI, dump file, flash journal, consent or
    security store, or plugin package;
  - a plugin's code (a WebAssembly module) that asks for more than
    its tier allows;
  - another local process or user trying to reach the surrogate's
    pipe, or another app on the phone trying to reach the session;
  - a compromised build dependency or CI action.
- **Out of scope:** what a module does with a write it was sent (its
  own checksum or signature check, and a bootloader a plan's boot
  ranges misdeclare: core erases and writes only the plan's sectors,
  never a declared boot range, after the module's hardware id matched
  the plan's list, and holds a recovery), a plugin
  whose publisher means harm and whose plan the person consented to
  (the sandbox and the ceilings bound what its code can cause, and
  Havne checks no signature), attackers beyond the adapter's own link (Havne serves nothing and
  reaches nothing but the adapter), and an attacker who already runs
  code as the user or as an administrator (they can replace the driver
  or the app outright).

## Trust boundaries

| Boundary | What crosses it | Defense |
|---|---|---|
| Registry or URI to loader | A vendor DLL path | A relative path is refused before anything opens the file; the PE header is read first, and a file that isn't a Windows DLL is refused before any process starts ([ADR-0025](adr/j2534-backend.md)). Driver paths come from `HKLM`, which only an administrator can write |
| App to surrogate process | Every vendor call, over a named pipe | The vendor DLL runs in a separate process of its own architecture, so a crash or corruption there ends that process, not the app. The pipe has an unguessable name, is created first-instance-only, rejects remote clients and carries a DACL for the current user alone; the child inherits the session log's handle and no other, and runs in a `KILL_ON_JOB_CLOSE` job object. A build fingerprint of the shared headers is checked at open ([surrogate.md](surrogate.md)) |
| Surrogate and app, the wire between | Ioctls, reads and writes as flat structs | Both ends hold the same ioctl whitelist, and pointer-bearing ioctls are refused at both ([ADR-0011](adr/j2534.md)); a batch or length past the wire limit is refused |
| Vendor driver to transport | Message counts and payloads | A count reported under an error status is never trusted (`ecuio_trusted_count`); a message longer than a frame's 4,096 payload bytes is cut there and flagged `ECUIO_FRAME_FLAG_TRUNCATED` |
| Frame to decoder | Arbitrary payload bytes | The decoder reads nothing past `payload_len`, writes nothing unless it succeeds, and returns only defined codes, which libFuzzer checks on every input in CI ([testing.md](testing.md#fuzzing)) |
| Caller to profile registry | Signal definitions | The set validator accepts exactly what the decoder can decode, requires reserved bytes to be zero, checks the layout version and rejects duplicate IDs ([ADR-0016](adr/signals.md)); also fuzzed |
| User to session | A URI | One strict query grammar for every scheme: an unknown scheme, key or profile is refused at create, before any DLL loads or any port opens; `uds-generic`'s `?did=` parser is fuzzed |
| User to ELM327 port | A port name or address | `COM1` to `COM255` on Windows, a `/dev/` path elsewhere, a dotted IPv4 address with a port (no host names, so nothing is looked up), or the name of a stream the app registered; anything else is refused at create ([ADR-0026](adr/elm327.md)). The socket and the serial handle aren't inherited by the surrogate |
| Adapter to ELM327 transport | Text lines over serial, TCP or Bluetooth | A pure parser (`core/src/transports/elm327_protocol.h`, no allocation) keeps each line to a fixed length and flags a cut one, counts a frame line's digits before indexing it, and reassembles ISO-TP within what its First Frame said and 4,095 bytes; a setup answer that isn't the expected one refuses the connect. Fuzzed (`fuzz_elm327_reply`). Whatever comes back, the requests stay reads |
| App's Bluetooth to core | Bytes from the phone's link, through `ecuio/stream.h` | The same parser behind a fixed 64 KB buffer; bytes past it fail the link rather than resynchronize mid-reply, and nothing calls back into the app under a core lock ([ADR-0028](adr/app-streams.md)) |
| Kernel to SocketCAN transport | Frames, and an interface's netlink description | A listening session refuses an interface that could transmit (a controller not in listen-only mode) before it opens a socket, and never writes to one ([ADR-0032](adr/socketcan.md)). A requesting one sends only through a controller that stops at once on a fault (normal mode at the stated rate, no restart, one-shot, error-active) or `vcan`, writes only its requests and Flow Control, and sends nothing more after a CAN error before its first request comes back from the bus ([ADR-0040](adr/socketcan.md)); ISO-TP's reassembly is bounded by a frame's 4095 bytes and fuzzed (`fuzz_isotp`). `havne-cli play` writes only to a virtual interface. Pure parsers (`core/src/transports/socketcan_wire.h`) read the netlink attributes within their stated lengths and keep the name and kind terminated; `?filter=` takes at most 8 IDs, each within its width. An error frame is reported and never decoded as values. Fuzzed (`fuzz_socketcan_wire`) |
| Android to app | Other apps, the system | The background session's service isn't exported; the permissions are those the features use: Bluetooth connect and scan declared "never for location", notifications, a connected-device foreground service, a wake lock, and internet for the WiFi socket ([ADR-0029](adr/releases.md)). The app's files, which can hold the VIN, are kept out of the system's backup and device-to-device transfer (`allowBackup` off and data-extraction rules that exclude every domain; CI checks the manifest for both) |
| Disk to replay | A recording's `frames.csv` | The whole file is checked at connect, and a row that doesn't parse or is longer than a frame holds is refused, naming its line but never the path; a file that changes during playback (a row that no longer parses, fewer rows) stops it, and rows added since are never played ([ADR-0023](adr/transports.md)). Fuzzed (`fuzz_replay_file`) |
| Host to the ELM327 emulator | Command lines over TCP from whatever connects | It listens on 127.0.0.1 unless an address is named and serves one host at a time; each line is held to 64 characters, and a longer one or a command it doesn't know answers `?` (`cli/sim/elm327_emulator.h`, fuzzed by `fuzz_elm327_emulator`) |
| Disk to import | A candump log, or a logger's CSV and its column map | Bounded readers, fuzzed by `fuzz_candump` and `fuzz_csv_import`; the recording's folder is written under a name of its own and renamed into place only when whole, so a failure leaves nothing behind (`core/src/import.cpp`) |
| Disk to condition set | A condition file, by hand or from an import, and a recording's `conditions.json` | One strict loader in core (`ecuio_condition_set_load`) that refuses what it can't judge with its line and column, bounds every count and length, and reads no more than its bound; fuzzed by `fuzz_condition_file`, with the schema's keys tested against it. A set only judges values and never sends a request ([ADR-0063](adr/conditions.md)) |
| Earlier version's stored data to the app | The vehicle book, the signal copies and the saved addresses, as an older Havne wrote them | Each entry judged by itself, a malformed one left out and a later format left as it is; the old files are never written. No fuzz target (QtCore, outside the Qt-free tier); the hand-built corpus in `tests/data/vehiclebook` and `BridgeTest.OneStoreMigration*` pin the shapes ([testing.md](testing.md#fuzzing)) |
| Recording to someone else | An export or a health report: frames, values, the session's log | Scrubbed by class (identification replies on any CAN ID, text signals, the session's address), then checked whole for the car's identity values and anything shaped like a VIN; a match writes nothing ([ADR-0054](adr/exports.md); fuzzed by `fuzz_export`) |
| ECU to request engine | Replies to the requests, through any adapter | Matched to the one outstanding request by service and key, or a code list's by its service alone; identification's text cut to its field; the diagnostics' code lists, monitors and freeze-frame values copied within their caps, a count past a cap shown as reported against held ([ADR-0037](adr/diagnostics.md)). Fuzzed (`fuzz_diagnostics`) |
| App to vehicle | Requests | The request engine's rotation sends reads, services 0x01, 0x02, 0x03, 0x07, 0x09, 0x0A and 0x22, and refuses any other even if one reaches it ([ADR-0015](adr/requests.md), [ADR-0037](adr/diagnostics.md)). The session requests (`10 01`, `10 03`, `3E 00`) and the enhanced-codes read (`19 01`, `19 02`) are built outside its table, each from a list of its own. Two services clear codes and are built only by a channel's clear: 0x04, and 0x14 on one module's own ID. Each is sent after core sees the report the caller saved (its generation) and the ECU answer 0 rpm to `01 0C`, or, with the caller's word on a running engine, 0 km/h to `01 0D` (any speed with the word on a moving vehicle too); the app sends it only after a confirmation and a saved copy of the report, each ECU by its own ID, and asks once more before clearing a moving vehicle ([ADR-0038](adr/diagnostics.md)). `static_assert`s keep 0x04 and 0x14 out of every list, and the fuzz harness fails on a 0x04 that wasn't preceded by a 0 rpm answer (`fuzz_diagnostics`) |
| Request engine's talk door | One request of up to 60 bytes offered to a channel, by a plugin's conversation or by a run's own step | The door admits what the request's kind lists and nothing else, whatever the caller checked. A plugin's own request is the reads `19` and `22` and `2C 01` and `2C 03` (the guest's list); the session and its keep-alive (`10 03`, `3E 00`) are core's, and `27` (sub-functions 01 to 7E but 5F and 60, never with bit 7) goes out only as a seed or as the key of the seed just answered, built from the caller's word. Tier 2's ceiling holds no service that writes, transfers, resets or clears. A run's own steps have lists of their own (next row). A request past the transport's bound is too long, the bytes sent are the bytes the door judged, and a talk is never sent twice ([ADR-0066](adr/writes.md); `core/src/tier2_ceiling.h`, `core/src/request/request_talk.h`; `Tier2CeilingTest`, `EngineTalkTest`) |
| Operation plan to vehicle | A dump, flash, restore or recovery, run by core from a plan a plugin's manifest declares | Core's runner alone sends these; a plugin's code never does, whatever it has unlocked, and `static_assert`s in `core/src/tier3_ceiling.h` keep each list disjoint from tier 2's and from the guest's. A read's list is `23` and an upload's `35`, `36` and `37`; a write's is `34`, `36`, `37` and `31 01`; a plan's closing steps are `31 01`, `04` and `14`; the run's own session is `10 02`, `10 01`, `11 01` and `3E 00`; a kernel-read dump also sends the functional `10 82` burst that quiets the bus before its read and the `3E 80` keep-alive (no answer asked) until the run ends; its readings before the run are `01 0C`, `01 0D`, `01 40` and `01 42`. A run starts only past `judge_gates` (`core/src/core_operation.cpp`): the consent to the plugin whose plan it is (or a `vcan` link, where no car is), the person's word that the vehicle is parked (a write; a dump warns), the clear a plan ends with confirmed, for a flash an adapter that reads the battery, a J2534 link (SocketCAN on `vcan` alone; every other link is refused by name whatever its write bound: an ELM327 sends no request longer than a frame, and no write has run over `dvi://`; the refusal's text still says "proven against a simulated adapter only"), no run already under way and no module a flash of the session left part-written. A run reads the engine speed and vehicle speed first and stops on a running vehicle, and a flash on a moving one; a flash is refused under 11.5 V or over 16 V, and a dump only warns (under 11.8 V, over 15 V, a sag under 11.0 V) and keeps reading. A flash writes every sector of its plan and takes no copy; the person's word that they hold their own restore is optional and journaled (`havne-cli flash --own-restore`, which may name the file); it writes a journal of its sectors before the first erase, leaves a module part-written asked nothing for the rest of the session or until a recovery writes it back, and stops only before that erase when canceled: past it the write runs to its end and a recovery writes an image or file back. Every step's answer is logged ([ADR-0066](adr/writes.md); `Tier3CeilingTest`, `OperationChecksTest`, `OperationFlashTest`, `OperationJournalTest`; `fuzz_operation`, `fuzz_guest`) |
| Plugin to sandbox | A conversation plugin's WebAssembly module, the binary file of a packed package with a format 2 or 3 manifest | Judged before any runtime sees it (`core/src/wasm_check.h`): at most 1 MiB, no start section, no import, none of the exports the runtime would run with no limit, exactly one memory of a fixed size (1 to 16 pages), each export a function of its wanted type, every count read within its section. The runtime runs it with an instruction budget set before each call, no allocation on the worker, a memory zeroed and counted by core's allocator under a bound for each instance and one for all, and an instance that fails a call is never called again. Core binds it to a session only past the consent gate (`core/src/consent_gate.h`); what it can cause is tier 2's ceiling, and its module's hash is recorded in a dump's file. Fuzzed (`fuzz_wasm_module`, `fuzz_conversation`, `fuzz_guest`; `WasmCheckTest`, `SandboxTest`, `WamrBuildTest`) |
| Disk or person to consent | The consent store, the file that keeps a person's consents to plugins that talk to a module, and the person's word at each run | One strict reader (`core/src/consent_store.h`): at most 192 KiB and 256 entries, a malformed file refused, and only "no such file" an empty store. A consent is a record of one plugin's fingerprint (a change of any kind asks again), the words it was given on (a change of those asks again, as does a plugin that needs lines the person wasn't shown) and the publisher; a save is whole, under a lock, and merges a second writer's records by fingerprint, so a withdraw stands. Without a record a plugin's code does not run on a car's bus, and a plan's run is refused. The app, `havne-cli` and Python show the confirmation lines of each run and ask for each word again for every run. Fuzzed (`fuzz_consent_store`; `ConsentStoreTest`, `ConsentSessionTest`) |
| Disk to security store | The file that keeps each vehicle's, address's and level's failed security-access attempts and delays across a restart | One strict reader (`core/src/security_store.h`): at most 64 KiB and 256 entries, a malformed file refused with one line and no entry, a time past the year 9999 refused. A store is written whole to a file of its own and put over the old one, so a crash leaves the old file or the new. An unlock counts its attempt in the store before the key is sent, and a refused or delayed attempt waits out its time before another. Fuzzed (`fuzz_security_store`; `SecurityStoreTest`) |
| Disk to dump file | A copy of a module's memory a run saved, or one a person imports (`.havnedump`) | One reader (`core/src/dump_file.h`): the magic, the header's fields and a record of at most 64 KiB, each range, identification item and calibration within its bound, and two SHA-256 sums (the image's and the record's) that a read checks, so a damaged or hand-edited file is refused and a flash never takes one as the module's copy. Core writes a copy once, whole, and reads it back before it keeps it. Fuzzed (`fuzz_dump_file`; `DumpFileTest`) |
| Disk to flash journal | The journal a flash or restore writes beside its copy, read after a crash, a disconnect or a hand edit | A bounded reader (`core/src/operation/operation_journal.cpp`, at most 64 KiB) over the JSON reader's types: a journal whose sectors, images, counts or marks don't agree with each other is refused, naming why. The journal raises a notice that a module's flash didn't finish (it holds nothing) and decides what a recovery writes; a recovery is refused when the plugin, plan, images or copy it names are not the ones the journal began with. Each car's journal is named by its VIN (a car whose VIN wasn't read has one name of its own), so a car reads only its own and another car's is never its notice or its recovery. Fuzzed (`fuzz_operation_journal`; `OperationJournalTest`) |
| Disk to plugin package | A plugin's folder or packed file, its manifest, signal files, plans, images and WebAssembly module | The loader (`core/src/plugin/plugin_manifest.cpp`) refuses what it can't judge, with its reason: an unknown key or word, a format it doesn't read, a folder path that names a Windows device. The package's fingerprint is one SHA-256 over the manifest and every file a variant reads, the module's bytes included, so a change in any of them is a new plugin to consent to. Havne checks no signature: the sandbox, the ceilings and the consent are the protection. Fuzzed (`fuzz_plugin_manifest`, `fuzz_plugin_wrap`; `PluginTest`, `PluginWrapTest`) |
| Source to release | The downloads: the Windows zip and its symbols, the Android APK, the Linux AppImage and the core packages | Actions pinned to commit SHAs, a hash-pinned clang-tidy wheel, a release workflow that requires the commit's CI to have passed, checks the zip's imports and version resources and the APK's package, version and debuggability, and starts the AppImage offscreen, a signed SLSA build provenance on every download, and an SPDX SBOM of what each download contains, attested over them ([packaging.md](packaging.md#releases)). The core packages build to the same bytes in CI under varied folders, clocks and locales ([ADR-0035](adr/releases.md)). The APK is signed with the release key, which only the Android job reads, from a `release` environment that only `v*` tags and `main` deploy to; the signing step fails unless the certificate is the one pinned in the repository ([ADR-0030](adr/releases.md)) |

## Design principles applied

| Principle | Where it shows |
|---|---|
| Least privilege | Every workflow defaults to read-only permissions, and a job gets more only for its one task: code-scanning uploads, or the release workflow's release and attestation writes, in its last job only; only its Android job reads the signing key. The surrogate's pipe admits the current user only. The Android app declares only the permissions its features use |
| Isolation | Every vendor DLL in a surrogate process of its own; the core never links Qt, and the UI never parses a frame |
| Fail-safe defaults | Anything unrecognized (scheme, query key, profile, port name, DLL type, ioctl, service, an adapter's setup answer) is refused, never guessed at |
| Complete mediation | Every path to a vendor call goes through the loader's checks and the surrogate's whitelist; there is no in-process backend to bypass them |
| Bounded resources | A fixed in-flight frame cap, a fixed-size frame log, and workers that allocate nothing per frame (tested) |
| Stable interfaces | An append-only C ABI: status codes, enum values and opcodes are never renumbered or reused |

## Assurance evidence

- **Tests:** the Unit, Bridge, QML and HARNESS tiers run in CI on
  Windows, macOS and Linux; the HARNESS tier drives the whole J2534
  stack, surrogate included, against a fake vendor DLL, and the ELM327
  transport against a fake ELM327 behind its port, a loopback socket
  and an app stream ([testing.md](testing.md)).
- **Dynamic analysis:** ASan, UBSan and LeakSanitizer over the core
  and its tests; libFuzzer over every harness in [fuzz/](testing.md)
  (each `fuzz_*.cpp` there is built and run: the decoder, the readers
  of every file and reply that crosses a boundary above, a dump's and
  a flash's run machines and a plugin's module), 60 s each, on every
  push.
- **Static analysis:** clang-tidy's analyzer and bug-finding checks
  over the core, the surrogate, `havne-cli` and the desktop app,
  failing CI on any warning; CodeQL
  on pushes, pull requests and weekly.
- **Supply chain:** OpenSSF Scorecard weekly, Dependabot for the
  pinned actions, and build provenance verifiable with
  `gh attestation verify`.

## Known gaps

- **The pipe's protections have no direct test.** Every surrogate test
  exercises them, but nothing tries to connect as another user, squat
  the name or look for a leaked handle ([testing.md](testing.md#gaps-in-detail)).
- **The surrogate isn't sandboxed beyond its process.** A vendor DLL
  runs with the user's rights, as it would in any J2534 tool; the
  surrogate contains its crashes, not its privileges. A restricted
  token for it is designed, not built ([ADR-0091](adr/j2534-backend.md)).
- **The client's pipe I/O has no fuzzer.** `fuzz_sur_reply` reaches
  the client's checks on a reply's batch and ioctl lengths
  (`core/src/transports/j2534_sur_reply.h`), but the reads, writes and timeouts
  around them compile only on Windows, against a live pipe, and the
  fuzz job runs on Linux.
- **An adapter can't be authenticated.** Nothing in the ELM327
  command set proves which device answers, and a WiFi adapter's open
  access point lets anyone in range join it. The parser treats every
  reply as untrusted and the requests stay reads, so the exposure is
  the session's data: a device posing as the adapter can feed it false
  values.
- **The Windows executables aren't code-signed,** so their integrity
  on disk rests on the provenance and the checksum, which a user has to
  check.
- **The Android release key is one key, kept offline.** A leaked key
  could sign an update that phones accept; APK Signature Scheme v3 can
  rotate to a new key while the old one exists, but a lost key can't be
  replaced without every phone uninstalling the app
  ([ADR-0030](adr/releases.md)).
