# Write decisions

What a plugin may send to a module, what core enforces before and during a write, how an interrupted flash is
recovered, and the model that checks that recovery.

## ADR-0066: The conversation tier and the write gates

**Status:** Accepted. Reverses ADR-0052's rule that a writes plugin is signed (sections 1 and 7 there).

**Context:** ADR-0052 bounded two plugin tiers it left unbuilt: tier 2, sandboxed code that opens a module's doors
(session, tester present, security access) and reads, and tier 3, a declarative operation plan core runs, gated
like a clear. This record builds both in one phase: read first, then write, with the safety gates before the
write. The forces: core never links Qt and the C ABI is the boundary; iOS loads no native code, so plugin code
runs in a sandbox on every platform; the request engine sends only what a compile-time list allows; the URI is
complete provenance; nothing touches the network; a change to the car is gated (ADR-0038). Everything is proven on
the simulated ECU, whose seeds, keys, bootloader and flash are fictional, before any car.

**Decision:**

- **Section 1, the spine.** Tier 2 never sends a write or a transfer. Its ceiling is a compile-time allow-list
  (`core/src/tier2_ceiling.h`, pinned by `static_assert`) checked at the sub-function level: `10 03`, `3E 00`,
  `27` (sub-functions 01 to 7E less 5F and 60, never with bit 7 set), `22`, `2A`, `19`, `2C 01` and `2C 03`;
  never `23`, `2E`, `2F`, `31`, `34` to `37`, `3D`, `14`, `04`, `11`, `28`, `85`, `10 02` or `2C 02`. A plugin's
  own `next_request` is narrower still: `19`, `22`, `2C 01`, `2C 03`. The engine's own session entry, keep-alive
  and `10 01` close are core's requests, outside what plugin code may cause. An unlock never widens the ceiling.
  `2A` is allowed but no periodic read is enrolled, so nothing sends it.
- **Tier 3** runs through core with its own `static_assert` list: `10 01`/`02`/`03`, `27`, `23`, `35`/`36`/`37`,
  `34`, `2E`, `31`, `3E`, `11 01`. Its read ceiling (`core/src/tier3_ceiling.h`) is `23`, `35`, `36`, `37`. The
  pre-programming step (`85`, `28`) is not supported; a module that needs it waits for a plugin-supplied
  sequence. Plugin code only computes a value or a key and never touches the wire. Every PDU is checked twice:
  against the manifest's declared `services` and against the ceiling.
- **Section 2.1, the sandbox.** WAMR, vendored at a pinned tag, classic interpreter only, instruction metering on,
  AOT and JIT off on every platform (the fast interpreter's dispatch does not check the limit). Core refuses a
  module with a start function or an export named `__post_instantiate`, `__wasm_call_ctors` or `_initialize`
  (instantiation runs guest code unmetered), an export name holding NUL, a function body over 64 KiB or more than
  1,024 function types. A module's memory is one fixed size, maximum equal to minimum, 1 to 16 pages;
  `memory.grow` answers -1. A call that spends its budget or traps ends that instance for good.
- **Metering holds only for the instructions the build admits.** `third_party/wamr-patches/0001` charges work
  beyond dispatch (block scans, `br_table` walks, local zeroing and copies); `third_party/wamr_port.c` fails the
  build when bulk memory, reference types, tail calls, exceptions or GC are on beside metering. The vendored folder
  changes only by numbered patches, and a test compares it with `third_party/wamr.sha256`. Nothing a module does
  prints. The alignment sanitizer is off for WAMR's objects only, valid while every target is x86, x64 or arm64
  (a 32-bit ARM target needs upstream's fix first); GCC's use-after-return check is off for the same objects.
- **Section 2.2, the guest ABI.** The module exports the four ops-table entry points (`begin`, `next_request`,
  `accept`, `end`) and imports nothing outside the sandbox: no clock, file, socket or thread. Requests and replies
  are offsets and lengths into the guest's own memory. The per-call budget has a compile-time default a manifest
  may lower, never raise (1,000,000 instructions, `ECUIO_PLUGIN_BUDGET_MAX`); the memory cap is 1 MiB. The module
  is loaded once per session's plugin and each ECU is an instance of it, sharing nothing; one load may take 4 MiB
  (`MODULE_BYTES_MAX`) and one instance 1.75 MiB, so 32 ECUs fit the process's 64 MiB. Each function a module
  defines costs the runtime about 149 bytes on x64 and 101 on x86. WAMR's budget in `libhavne.so` is 300 KiB. A budget overrun is a plugin fault: that module's conversation ends, core keeps the session it
  owns and says so in the Log. Native (non-WASM) modules are developer-only; a release runs WASM only.
- **Section 2.3, security access.** The plugin returns key bytes only; core sends `27` and builds `27 <even> <key>`
  from the seed's own sub-function, and refuses any `27` the guest tries to send itself. A `27` goes through the
  engine's door only as a seed or a key. Core owns the attempt counter and the delay: after `7F 27 36` or `37` it
  sends no `27` until the delay passes (the manifest's `delay_ms`, 1,000 to 3,600,000, default 10,000), and after
  any negative response it stops and waits for the user; it never retries on its own, and never resends a key.
  The first `27` to a module needs the front end's word, which names the plugin, the level and the lockout cost.
- **The key's window.** `key_window_ms` reads 50 to 4,000. Between a seed and its key the engine sends nothing
  else to that ECU, and nothing to a functional address while any window is open. A key offered outside its
  seed's window is refused; one whose window lapses is settled `lapsed` and never written, counting nothing. A
  talk is one request of 1 to 60 bytes (echo length 1 to 3) sent once, segmented on SocketCAN with N_Bs 75 ms; an ELM327 carries 7 bytes at most, so a longer one is refused
  before anything is typed. Seeds and keys stay out of every capture: bytes after the sub-function zeroed
  (`ECUIO_FRAME_FLAG_ACCESS_CUT`) with their length and SHA-256 in the text.
- **The attempts' store** (`core/src/security_store.*`). The pending mark is on disk before the seed is asked, so
  a crash between seed and key counts one failed attempt. Every end of an offered key but a positive reply counts
  one. An entry is keyed by vehicle (64 bits of a SHA-256 of an identity the host gives), address and level. The
  store holds 256 entries in 64 KiB; a store that does not read is refused, never taken as empty; a second
  writer is merged keeping the larger counts; the delay across sessions is rebuilt from UTC and is never over one
  whole delay. The file is replaced by a flushed partial, so a failure leaves the old file whole.
- **Section 2.4, trust.** A public build runs any third-party plugin with no signature required: the sandbox, the
  declared services under core's ceiling, the services shown before a session and the write gates are the
  protection. A manifest with a `signature` key is refused in words; a publisher's detached signature is the
  user's to check against the fingerprint. Core carries no signature library.
- **Section 2.8, the package.** Manifest format 2 adds the `conversation` tier; a format 1 reader refuses a format 2
  package whole. A binary file is a `files` entry with `kind` `wasm` or `image`, base64 and a SHA-256 (`wasm` at
  most 1 MiB, an image inside the package's 16 MiB). The module's SHA-256 and shape are checked at load. The tier
  word for plans is `operation`; core derives a plan's class from its steps (only `read` and `upload` steps make
  it read-class), so a manifest cannot call a write a read.
- **Format 3 and the publisher block.** `publisher` (`name` 1 to 127 bytes, `contact` 1 to 255, `license` 1 to 63,
  `terms` 1 byte to 64 KiB; UTF-8, no control characters but line feed and tab) is required with the conversation
  tier, refused in formats 1 and 2, optional on data plugins. Core shows it whole as plain text, never markup, a
  link or an image. A format 2 plugin with the tier loads as data and cannot be consented to.
- **Consent.** A public build carries the dump, flash and restore services; core ships mechanics and no vehicle
  knowledge, so nothing writes unless the user installs a plugin and consents. A consent names one plugin
  version by its fingerprint: SHA-256 of `havne-plugin-fingerprint 1\n`, the manifest without `files` and
  `fixtures`, then each file's path and SHA-256 in byte order of the path. Any changed byte is a new plugin. No
  module binds and no operation starts until `ecuio_session_apply_consent` names the session's fingerprint and
  the store holds its record; core cannot see who gave it. Only a person gives consent (the app's dialog, or
  `havne-cli plugins consent --give` after `plugins terms`); every other run only reads the store.
- **The consent store** is JSON, at most 256 records in 192 KiB, written by replacement under a lock; an
  unreadable store is `ECUIO_ERR_LOAD_FAILED`, never empty. A record keeps the text version and the class set
  (conversation, read, write); `ecuio_consent_again` asks again when Havne's words changed or the plugin now needs
  a wider set (`ECUIO_ERR_CONSENT_REQUIRED`). `mock://`, `replay://` and a `vcan` link need no consent; a
  SocketCAN session learns at attach through `ecuio_session_wants_consent`. Consent is not a confirmation: the
  first `27` and each write's confirmation are asked at the point of action and a write's binds the fingerprint.
  Journal, request log and recording header carry `consent  <fingerprint>,<UTC second>`. The app's dialog starts
  the session as data only on Decline, Escape, back or 120 s of no answer (`consentflow.h` `LimitMs`).
- **Gate 3, the legal record.** Every confirmation names its exposure in its own words at the point of action,
  from one table in core (`ecuio_consent_line`, `ecuio_confirm_line`) so every front end shows one text. The
  emissions line names no law. DISCLAIMER.md and each write's basic warnings (a write can leave the vehicle
  inoperable; you answer for what you write) meet the gate; plugin legal notices are its publisher's.
- **Section 2.5, session ownership.** Core owns the session, the `3E` keep-alive and the `10 01` close on every
  module, since a guest has no clock; `begin` names the session it needs. Each bound module's `begin` runs before
  the worker's loop, so a gated DID never goes out ahead of `10 03`. A bound channel takes no built-in session
  step, and at close each module's `end` comes while its session stands. A recording says which module talked
  (`conversation` header line). An unlock brings back every module's rows refused `33`, asked once more.
- **Section 2.4, an unlock's refusal carries its own reason.** A host that words the no-name refusal its own way
  (the app names the picked vehicle, not the CLI's label) can't learn the cause from a read after the call: a link
  recovery may ask `22 F18C` or `09 02` again in between and move the module's identity. So
  `ecuio_session_security_unlock_ex` fills an `ecuio_unlock_answer_t` as it refuses, its flags'
  `ECUIO_UNLOCK_REFUSED_NO_NAME` set by core's judge at that moment, and `ecuio_session_security_unlock` stays the
  same call without the answer. Additive: a new function, struct and flag.
  `BridgeTest.AnUnlocksWordsFollowItsRefusalNotTheIdentityAfter`.
- **Section 4, gate 1, the dump.** A dump is a first-class tier-3 read operation: no flash planned, started from
  the app or `havne-cli`, after a confirmed `27`/`67` unlock. It reads by `23` or `35`/`36`/`37` as the plan names
  and never sends `31`. It stops on engine running, vehicle moving, module silent, no consent or no parked
  confirmation (`ECUIO_OPERATION_PARKED`); low voltage warns and never stops it (start under 11.8 V, sag under
  11.0 V, over 15.0 V). A transport that cannot carry the manifest's lengths (ELM327's 7 bytes) is refused first.
- **A copy** is a `.havnedump` file in `backups/` named `<yyyymmdd>-<tx>-<64 hex>`, the SHA-256 of the whole file.
  Each range is read once; the file exists under its name only after every block is held to its request (counter,
  length, `77` on exit), the whole file is read back against its checksums, and the module's identification
  DIDs match before and after. The first miss ends the run with nothing kept. Bytes are written by a ring and a
  writer thread, never the worker; every end but SAVED leaves the folder empty. Dump data is zeroed in captures.
  A copy is never pruned and never deleted unasked; an export is scrubbed, says raw bytes may still hold identity
  data, and states the restore-versus-privacy trade on Android; the export is always the user's action.
- **Sections 5 and 7, the envelope.** A write is judged once at its start: refused under 11.5 V or with no reading,
  over 16.0 V, warned from 11.5 to 12.0 V, and refused without `ECUIO_OPERATION_BATTERY_SUPPORT`. Core raises a
  do-not-power-off state, owns the keep-alive from before the first request to after the reset, and refuses a plan
  that declares no recovery path (checked for presence and shape, shown as the plugin's claim) or no point of no
  return. Core sets the point of no return itself: the earlier of the declared mark and the first `31`, `34`, `2E`
  or `3D` in the programming session. Before it, abort is one action (the plan's way out, journaled); after it
  core never stops by itself, it warns, journals and completes or hands the recovery.

  | Failure | Before the point of no return | After it |
  |---|---|---|
  | Voltage under the floor | stop, way out, journal | warn, hold the lock up, go on |
  | `36` refused (`71`, `72`, `73`) | retry the block a bounded number, then stop | retry, then hand the recovery |
  | `78` repeating | wait, bounded | wait, unbounded |
  | surrogate gone or link lost | stop, way out, journal | journal where it stopped, hand the recovery |

- **The dry run** must have passed for a plan, against the simulated ECU, before a real write; core checks the
  record (plugin id and version, plan and image SHA-256). It adopts the plan's range, block length and routine ids
  and stubs the unlock. It proves sequencing, block counting, the covering-copy check, the floor, the journal and
  the log; it does not prove the real key, the ECU's acceptance, that bytes land, or the voltage floor.
- **The flash sequence** (declarative plan): `10 02`, `27`, optional `2E`, erase `31` (`FF00` by default), `34`,
  `36` blocks with a wrapping counter (usable data is the `34` reply's value minus 2), `37`, check `31` (`FF01`),
  `11 01`. The erase precedes the download, so the whole transfer runs past the point of no return. Core owns the
  counter, keep-alive and P2/P2* timing, and computes CRC-16, CRC-32 and running sums itself (a nonstandard
  checksum is fed to the guest in bounded chunks). The plan declares the `dfi`; core sends the plaintext image as
  given and never decrypts or produces a protected vendor format. A read-back compares byte for byte only for
  `dfi=00`; otherwise the `31` check is the verification.
- **The restore check.** At a flash core looks in `backups/` for a verified copy of this ECU, matched on hardware
  ids and software or calibration ids (plus core's own identification read), current and covering every range the
  plan erases or downloads. None is not a block: the user starts a dump or confirms their own restore file
  (`ECUIO_OPERATION_OWN_RESTORE`), and the journal and log note which. Havne keeps no stock-image database.
- **Transport.** Writes run on J2534 only, so real writes are Windows-only; a write-qualified transport carries
  whole PDUs with standard ISO-TP timing and no silent retries, reads voltage or requires a stable-supply
  confirmation, and requires a declared recoverable failure path. A generic ELM327 is refused. A `vcan` write to
  the simulated ECU is allowed for CI. Restore (a copy or the user's file) and recovery re-flash are operations of
  their own under the same envelope.
- **The request log.** A write session writes a permanent log into `backups/` with every request and reply, except
  `27` seeds and keys and `36` payloads, which are a length and a SHA-256.
- **Multi-step plans.** A plan may be an ordered, bounded list of download, upload, routine and reset steps, each
  blob pinned by SHA-256; the only run-time value is the `27` key. A kernel-assisted read (`34` to RAM, a `31`
  to start it) is write-class and runs under the full envelope. A plan names its timings (`settle_ms`,
  `unlock_pause_ms`, `step_pause_ms`, `entry_wait_ms`, `retry_ms`, the `10 82` burst); the `10 02` is resent
  until answered, refused or `entry_wait_ms`; a key answered `7F 27 21` counts and is never resent.
- **Functional steps.** A plan may declare only a functional suppressed `10 82` session, its `3E 80` keep-alive
  and the `11 81` close, each shown in the preview in plain words. Core owns the end: before the point of no
  return a functional `10 81`; after it none while the target is part-written. Replies to a functional request
  are logged and shown, never a stop; without a declared keep-alive the other modules fall back at S3.
- **Closing steps.** A plan may declare steps sent once when the run ends, saved or not: `31 01` plus a routine
  (never `FF00` or `FF01`), `04` and `14 FF FF FF` (one frame, 4 bytes, at most
  `ECUIO_PLUGIN_MAX_CLOSING_STEPS`), never to a part-written module; answers are logged, never judged. A clear
  needs `ECUIO_OPERATION_MAY_CLEAR`. `"leave": "routine"` makes the routine's positive answer the leave; the run's
  module is then polled with `10 01` every 0.5 s and counts as restarted only after two unanswered polls in a row
  (else `ECUIO_OPERATION_CHECK_NOT_RESTARTED`); the modules beside get one physical `10 01` only at that restart,
  and otherwise leave by S3, since a `10 01` while the run's module is silent leaves them monitoring a silent
  powertrain. Clears go one module at a time after a read (`19 02 AF`), a functional `04` and a 2 s floor.
  A module clear (`14 FF FF FF`, confirmation `ECUIO_CONFIRM_CLEAR_MODULES` 0x1000) takes at most three clears
  and ends clean after two reads in a row with no code, 1 s apart. The timing block
  (`ecuio_plugin_operation_timing_t`, 48 bytes) holds `closing_settle_ms` at 28 and `closing_hold_ms` at 32,
  each 0 to 60,000: the settle is one ceiling on the closing's waits from the leave (0 is 30,000 ms), and a
  module that never answers is cleared no sooner than 16 s after the last functional `3E 80`
  (`kClosingS3FloorUs`, the S3 the test car showed), so a closing lasts at most the longer of the two, plus
  about 3 s a module; the hold polls the run's module with `10 01` every 0.5 s for that long after the last
  closing step, outside the ceiling. `ecuio_plugin_operation_closing_t` is 40 bytes.
- **Caused codes.** Every dump and flash reads each module's codes before and after; a new code is recorded in the
  run's code list, then the module gets a whole `14 FF FF FF` and a read back, only with
  `ECUIO_OPERATION_MAY_CLEAR_CAUSED` (0x80; `ECUIO_OPERATION_MAY_CLEAR` is 0x40). A dump's low-voltage sag
  warning is `ECUIO_OPERATION_CHECK_VOLTS_SAG` (0x100). A module whose codes do not all fit (16 a read, 64 a run) is not cleared.
- **The journal** (`<reply ID>.havnejournal`, format 1, in `backups/`) is a module's, not a car's. It names the
  file being flashed by what it is (plan images and raw files by SHA-256, a copy by name; a raw file's path stays
  in the journal only). After a failed flash the module stays held in every later session that names the folder
  and is asked nothing, its VIN included. A recovery may resend the journal's own file over the sectors the
  journal names, the pinned copy or own file, or any other flashable file over every sector. A raw file holds the
  plan's ranges exactly; a copy must verify, be this module's and plugin's, and match the hardware ids; a file
  that cannot be held to ids is written with `ECUIO_OPERATION_CHECK_IDENT_UNCHECKED`. The last whole flash is a
  `flashed` second that never moves back, and a journal that carries one is never removed. One claim a module
  (`.havnejournal.lock`) is taken before the journal is read. `ECUIO_RECOVERY_FILE_AT_HAND` is set only as a
  session starts, from size and last write; a raw file is never looked up then.
- **The first erase.** Once the adapter has taken an erase the module may have erased and still refused, so the
  flash ends RECOVERY_NEEDED, the module is held, no leave is sent and the journal stays `writing`. An erase the
  adapter never took ends with nothing written and the journal `ready`. `ecuio_session_operation_cancel_clean` is
  refused `IN_USE` once the first floor-moving request was offered.
- **Section 8, the simulated ECU.** One model (ADR-0046) serves every transport through `ecuio_sim_ask` on an
  unbound sim: behind the fake J2534 DLL on Windows, on `vcan` on Linux, in-process for the dry run. It models
  security access (two levels, lockout, a gated DID), a readable memory region (a second region only in `10 02`),
  a programming session, writable flash with a block length in `34`'s reply, `31` erase and check, and flash
  faults: power lost, an NRC 78 storm, a refused block or checksum, `requiredTimeDelay`. The fake DLL has a
  settable `READ_VBATT`.
- **Sized structs** (`struct_size` first, growth through `reserved`): `ecuio_plugin_conversation_ecu_t` 64 bytes,
  `ecuio_plugin_service_t` 32 (`subs[14]`), `ecuio_plugin_security_level_t` 40, `ecuio_plugin_fingerprint` 32 bytes.
- **Merged sets.** `ecuio_plugin_register_merged` keeps the plugin's conversation part under a merged set; a set
  never changes whose code it runs (`ECUIO_ERR_IN_USE`).
- **Tools.** `havne-cli dumps verify <file>...` checks sealed copies through the public dump calls and a
  `compare` line says whether two reads hold one image.

**Why:** The safe split puts the wire, the ceiling, metering, the keep-alive, the voltage floor and the abort line
in core and leaves the vehicle-specific sequence to the plugin, so enforcement is one place (a plugin on the
wire would make the gates advice, and on iOS collapses back to this). Containment, not provenance, protects the
user, so a signature would add a crypto dependency for display only. Refused: wasm3 (no metering), native sandboxes
(not on iOS), tier 2 carrying the flash, a generic ELM327 for writes, a forced dump before a flash (the restore
is recommended and recorded), a journal bound to a car (one backups folder serves every car, and the flash file
usually is the restore), and one ADR per gate.

Dated note, 2026-12-05: a flash and a restore write every sector of the
plan, and the copy is only the restore the module can go back to. The
delta path (writing the sectors that differ from a copy) is cut: it
needed the copy to equal what the module holds now, which no check in
Havne could know after a dealer update, another tool or another device.
With it go the last-flash time (`"flashed"` in the journal) and the
journal that was never removed for it, the software-id "current" check
of section 4.5 (never built; the hardware ids still judge a copy and a
recovery), and `current_utf8` of `ecuio_session_operation_restore`,
which stays in the call and is refused `ECUIO_ERR_NOT_IMPLEMENTED` when
given. A flash that may become a delta again does so as an opt-in with a
read-back check.

The journal names its car and module: the VIN the session read and, when
the module answers `22 F18C` with a value other than all zero bytes, that
serial (a serial with a zero prefix is real). A flash that cannot name
the VIN is refused before it writes, with words: `ECUIO_ERR_TOO_SOON`
while the identification still reads it, so the app and `havne-cli` wait
as they do for an unlock's identity, and `ECUIO_ERR_NOT_IMPLEMENTED` for
a car that answers none, or whose VIN items have all settled with none
that reads as a VIN. A journal of another VIN is judged as any module's
identification settles, and holds nothing: the module is asked, cleared
and flashed as usual. The held module is asked nothing, so its serial is
never read: a module swapped in on the same car keeps the hold, and the
journal's serial keys the security store (an all-zero serial is none
there too). A recovery
refuses it in words, and refuses a journal it can't yet match to the car
(`ECUIO_ERR_TOO_SOON`).
A journal that names no car (written before this) holds as it did. This
replaces the 2026-12-03 note's choice that a journal is bound to no car;
its file stays one a module, so another car's unfinished flash at the
same reply ID in the same folder refuses a new flash there until it is
recovered or moved. A recovery that ends before its floor sends the
module no leave.

Dated note, 2026-12-05 (later): a flash takes no copy. With every sector
written there is nothing to compare a copy against, so `copy_utf8` of
`ecuio_session_operation_start_from` names only the person's own restore
file (with `ECUIO_OPERATION_OWN_RESTORE` and `ECUIO_OPERATION_RAW_IMAGE`);
any other name is refused `ECUIO_ERR_NOT_IMPLEMENTED` with words, the
field staying in the call. Section 4.5's restore check is now the
person's word alone: `ECUIO_OPERATION_OWN_RESTORE` is required of every
flash, and the restore it vouches for is a copy they made or a file of
their own; core looks for no copy in `backups/`. The hardware ids a
flash is held to come from the module itself: the run reads the plan's
identifiers before the floor and journals them, and a recovery holds the
bootloader to them. Nothing holds the first flash to an earlier record:
the plan names identifiers, not values, and the session's own
identification reads a fixed set of DIDs as text, so comparing the
module to itself proves nothing the journal's VIN and serial don't
already name. A journal that pins a copy still recovers by it, though no
flash writes one now.

Dated note, 2026-12-05 (held module's identity): a module a flash left
part-written is asked nothing, so where it is the car's VIN source the
identity a recovery is held to never comes from it. A recovery takes the
car's VIN from the session's other modules when one gives it: the same
VIN as the journal's is a checked recovery (the held module's serial,
which it can't answer, is not asked of it), another VIN refuses it in
words. While another module may still give it (its VIN item unasked), the
recovery answers `ECUIO_ERR_TOO_SOON`. With no module left to give it (a
one-module car, or none answers), the recovery goes on only on the
person's confirm (`ECUIO_OPERATION_RECOVER`) and carries
`ECUIO_OPERATION_CHECK_IDENT_UNCHECKED`; a later VIN is still judged
against the journal. The security store's key for the held module's
first unlock is the one the flash's unlock took, from its journal: the
serial it recorded, else its VIN, unless the car's VIN names another car.
A recovery by another copy that holds a VIN is refused while the car's
VIN may still come, and goes on unchecked when it can't.

## ADR-0068: A model-checked spec of the flash journal and its recovery

**Status:** Accepted.

**Context:** The flash journal and its recovery are where a mistake leaves a module that will not start. The rules
are about states and timing: what the journal says at each step, which request moves the floor, what a cancel, a
close or a failed journal write does at each point, and which file a recovery may send. Tests pin the cases
someone thought of; a model checker walks every interleaving of a bounded model.

**Decision:**

- `verification/tla/FlashRecovery.tla` models one module's flash, journal and every recovery, with a README table
  that maps each action to code. It covers the journal on disk and its writer thread (which may fail), a flash from
  a copy or a raw file, recoveries by the plan's images, the pinned file, the journal's own file or any other
  file, each request answered positive, refused, `78` or not at all, a cancel, a clean cancel racing the first
  erase, a close at any step, and the file at the journaled path edited, removed or replaced.
- TLC proves: `WritesJournaledFile` (a recovery from the journal's file never writes while its SHA-256 differs
  from the journal's), `SendsJournaledImages` (no erase, `34` or `36` unless the journal says writing and names
  the images), `EndsTellTruth` (WRITTEN or RECOVERED only when the module holds the images whole; "nothing
  written" only when the run changed nothing), `JournalCoversPartWrite`, `RunsEnd` (under weak fairness) and
  `FileAtHandAdvisory`.
- Assumptions: `ECUIO_RECOVERY_FILE_AT_HAND` is advisory, judged by size and last write, and a replaced file with
  both unchanged is reported wrongly (the recovery hashes the file and refuses it). A run's `sent` marks an erase
  or `34` the adapter took; a refused erase may still erase, so the hold, a recovery's put-back journal and the
  close's verdict key on `sent`, not the gate. Other refused requests leave the module as it was; a module
  answers `78` a bounded number of times; one session holds a module's journal at a time. Bounds: two sectors,
  one block per sector, three runs for safety and two for `RunsEnd`.
- `scripts/tla_check.sh` fetches a pinned tla2tools.jar, checks its SHA-256, runs both configurations, then each
  mutant under `verification/tla/mutants/` (a one-change spec that must break the property its first line
  names). CI's `tla` job runs it for a pull request labeled `safety`, on pushes to main and on deep runs.
- A change to the flash machine, journal, recovery or close verdicts (`operation_flash.h`, `request_flash.h`,
  `core_operation_flash.cpp`, `operation_journal.*`, `core_recovery.cpp`, `ecuio_operation_closed`) updates the
  spec and the README table in the same pull request, or the description says why the model is unchanged.

**Why:** Two reviews of this code went through several rounds of hand-traced interleavings. The spec writes the
flow down and lets a reviewer ask TLC about a new interleaving. It abstracts (one module, no identity reads, no
closing steps beyond the verdict), so a bug in what it omits or in the code-to-action mapping passes TLC. Refused:
more unit tests (they pin the cases written down), a property-based test of the C++ (samples, where TLC covers
every state), and TLC on every pull request (the `safety` label marks the ones that need it).
