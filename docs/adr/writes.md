# Write decisions

What a plugin may send to a module, what core enforces before and during a write, and how an interrupted
flash is recovered, and the format a module family's plugin is written in. The flash, its journal and recovery
are in [flash.md](flash.md).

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
  The first `27` to a module needs the front end's word, which names the plugin, the level and the lockout cost. **Note (2026-12-23), a key module (ADR-0077's key kit, ahead of format 4):** a conversation's module may be a key module: one that exports `key` and no `begin` is judged against the key ABI's exports (`guest_abi.h`: `ecuio_abi` answering 2, `ecuio_buffer`, and `key(level, seed_len)` answering the key's length), and every rule of section 2.1 holds for it (no import, one fixed memory, no start function, the per-call budget). Core answers the rest of the table itself: its begin is the extended session where the manifest declares `10 03` and the default otherwise, it asks no request and is told no reply. Only a seed reaches it, at the buffer, with the level as an argument; the key it writes there is held to the level's `key_bytes`. A trap, a spent budget or a key of another length is a fault as for any module: the attempt ends with no key sent and nothing counted, and the module is called no more in that session. The consent gate, the channels a part binds (a module its `ecus` don't name binds nothing), the store's counts, the delay and the key window are unchanged; a module that exports both `key` and `begin` is an ABI 1 module. Why: a key routine is third-party code at the security-access step, and a guest that sees only a seed and returns only bytes can neither widen what an unlock does nor pass a limit. `havne-cli plugins new` and the key vectors of ADR-0077's kit are not built.
- **The key's window.** `key_window_ms` reads 50 to 4,000. Between a seed and its key the engine sends nothing
  else to that ECU, and nothing to a functional address while any window is open. A key offered outside its
  seed's window is refused; one offered goes past its channel's `?gap=` floor; one whose window lapses is
  settled `lapsed` and never written, counting nothing. A
  talk is one request of 1 to 60 bytes (echo length 1 to 3) sent once, segmented on SocketCAN with N_Bs 75 ms; the
  J2534 hold counts its reply segmented but a key's and a seed's that fits a frame; an ELM327 carries 7 bytes at most, so a longer one is refused
  before anything is typed. Seeds and keys stay out of every capture: bytes after the sub-function zeroed
  (`ECUIO_FRAME_FLAG_ACCESS_CUT`) with their length in the text, and their SHA-256 only when 16 bytes or more were
  cut: a seed or key of a few bytes is found again from its hash by trying every value. The hash of a long cut
  tells one capture from another and is no key into the request log.
- **The attempts' store** (`core/src/security_store.*`). The pending mark is on disk before the seed is asked, so a
  crash between seed and key counts one failed attempt. Every end of an offered key but a positive reply counts one. An
  entry is keyed by vehicle (64 bits of a SHA-256 of a 16-byte random salt and an identity the host gives, the salt in
  `<store>.salt` beside the store, made at the first unlock), address and level; the file no longer matches a model's
  serial range or a VIN list without it. An entry under a salted number carries `"salted": true`; one without is a bare
  hash of before the salt and moves to its salted number when its car is next named, so no count is forgotten. A salt
  file gone while the store holds a salted entry is refused in words (put the file back or remove the store) and the
  counts are kept; with no salted entry a new salt forgets nothing. A lockout a deleted file could reset would break the
  rule that a count that can't be read never reads as zero. A release of before refuses a store with the key, in words.
  The store holds 256 entries in 64 KiB; a store that does not read is refused, never taken as empty; a second writer is
  merged keeping the larger counts; the delay across sessions is rebuilt from UTC and is never over one whole delay. The
  file is replaced by a flushed partial, so a failure leaves the old file whole.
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
  the session as data only on Decline, Escape, back or 120 s of no answer (`consentflow.h` `LimitMs`). **Note (2026-12-17):** the unlock-count line says "1 unlock attempt" and "1 failed attempt" in the singular (owner, 2026-12-17), which changes the consent text, so `ECUIO_CONSENT_TEXT_VERSION` is 3 and a consent given on 2 asks again.
- **Gate 3, the legal record.** Every confirmation names its exposure in its own words at the point of action,
  from one table in core (`ecuio_consent_line`, `ecuio_confirm_line`) so every front end shows one text. The
  emissions line names no law. DISCLAIMER.md and each write's basic warnings (a write can leave the vehicle
  inoperable; you answer for what you write) meet the gate; plugin legal notices are its publisher's. **Note (2026-12-18):** an unlock's outcome is worded in core too (`ecuio_unlock_line`): the app's card and log and `havne-cli`'s `conversation` line show the same sentence. **Note (2026-12-18), a confirmation shows the run's own lines (owner's decision):** a confirmation never repeats what consent covered. `ecuio_confirm_line` gives a dump's and a write's own lines first (the power, the point of no return, the unlock count, the own restore, the recovery, the monitors a write resets, the closing and the clears the run makes), then `ECUIO_CONSENT_LINE_WHAT_RISKS`, then the lines behind it, flagged `ECUIO_CONSENT_LINE_BEHIND`: the consented lines and the terms the run goes on under (engine state, lockout, bricked, restore limits, the exposures, road use, copy data, own risk). A front end shows those one tap or one line away and the person confirms them with the rest. The dry-run line left the confirmations (no write requires a run on the simulated ECU); a dump's own risk is `ECUIO_CONSENT_LINE_OWN_RISK_READ` ("this read", no terms "below"), and its "reading changes nothing" line left, since a dump clears codes. No consent line's text changed, so `ECUIO_CONSENT_TEXT_VERSION` stays 3. An unlock's confirmation is as before. Constant change: `ECUIO_CONSENT_LINE_BEHIND` 0x2, `ECUIO_CONSENT_LINE_WHAT_RISKS` 46, `ECUIO_CONSENT_LINE_OWN_RISK_READ` 47 (appended; `ECUIO_CONSENT_LINE_DRY_RUN_LIMITS` kept, unused). **Note (2026-12-19), every line in full (owner's decision):** a confirmation shows all its lines and nothing waits behind a line or a tap; each flow's words are cut to what still holds and fit a pinned budget (`ConsentLinesTest`). A dump shows the engine state, the unlock count, steady power and `ECUIO_CONSENT_LINE_BLURB_READ`; a flash, restore or recovery the unlock count, the power, Cancel to the first erase, the own restore (flash) or the unfinished write (recovery) and `ECUIO_CONSENT_LINE_BLURB_WRITE`; an unlock the engine state, the lockout and the count; the closing routine and no-way-back lines only when the plan has them. Consent shows the asks, `ECUIO_CONSENT_LINE_BLURB_PLUGIN`, this-version and not-a-confirmation above the publisher and the terms. No line says that a dump or a write clears codes (owner: generally accepted). The lines no flow shows keep their IDs, unused (`ConsentLinesTest` pins them refused), and `ecuio_consent_line_of` refuses them; `ECUIO_CONSENT_LINE_BEHIND` is never set. Nothing sent to a module changed. The consent text changed, so `ECUIO_CONSENT_TEXT_VERSION` is 4. Constant change: `ECUIO_CONSENT_TEXT_VERSION` 4, `ECUIO_CONSENT_LINE_BLURB_READ` 48, `ECUIO_CONSENT_LINE_BLURB_WRITE` 49, `ECUIO_CONSENT_LINE_BLURB_PLUGIN` 50 (appended).
- **Section 2.5, session ownership.** Core owns the session, the `3E` keep-alive and the `10 01` close on every
  module, since a guest has no clock; `begin` names the session it needs. Each bound module's `begin` runs before
  the worker's loop, so a gated DID never goes out ahead of `10 03`. A bound channel takes no built-in session
  step, and at close each module's `end` comes while its session stands. A recording says which module talked
  (`conversation` header line). Every unlock, whatever level is open already, brings back every module's rows
  refused `33`, asked once more; a row refused again drops until the next unlock.
- **Section 2.4, an unlock's refusal carries its own reason.** A host that words the no-name refusal its own way (the
  app names the picked vehicle, not the CLI's label) can't learn the cause from a read after the call: a link recovery
  may ask `22 F18C` or `09 02` again in between and move the module's identity. So `ecuio_session_security_unlock_ex`
  fills an `ecuio_unlock_answer_t` as it refuses, its flags' `ECUIO_UNLOCK_REFUSED_NO_NAME` set by core's judge at that
  moment, and `ecuio_session_security_unlock` stays the same call without the answer. Additive: a new function, struct
  and flag. `BridgeTest.AnUnlocksWordsFollowItsRefusalNotTheIdentityAfter`.
- **Section 4, gate 1, the dump.** A dump is a first-class tier-3 read operation: no flash planned, started from
  the app or `havne-cli`, after a confirmed `27`/`67` unlock. It reads by `23` or `35`/`36`/`37` as the plan names
  and never sends `31`. It stops on engine running, vehicle moving, module silent, no consent or no parked
  confirmation (`ECUIO_OPERATION_PARKED`); low voltage warns and never stops it (start under 11.8 V, sag under
  11.0 V, over 15.0 V). A transport that cannot carry the manifest's lengths (ELM327's 7 bytes) is refused first.
- **A copy** is a `.havnedump` file in `backups/` named `<yyyymmdd>-<tx>-<64 hex>`, the SHA-256 of the whole file.
  Each range is read once; the file exists under its name only after every block is held to its request (counter,
  length, `77` on exit) and the whole file is read back against its checksums. The module's identification DIDs
  are read once, before the reads, and never again after (the Dump identity note below). The first miss ends the
  run with nothing kept. Bytes are written by a ring and a writer thread, never the worker; every end but SAVED leaves the folder empty. Dump data is zeroed in captures.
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
- **Transport.** Writes run on J2534 only (a vendor library named by path, on Windows or Linux; **note 2026-12-21**, ADR-0070); a write-qualified transport carries
  whole PDUs with standard ISO-TP timing and no silent retries, reads voltage or requires a stable-supply
  confirmation, and requires a declared recoverable failure path. A generic ELM327 is refused. A `vcan` write to
  the simulated ECU is allowed for CI. Restore (a copy or the user's file) and recovery re-flash are operations of their own under the same envelope. (2026-12-20) The gate names each link it lets through: J2534, SocketCAN on `vcan`, or `mock://` and `replay://` in tests. It refuses every other scheme by name (`ecuio_write_link_refusal`) before consent or any request, `dvi://` because it is proven against a simulated adapter only. DVI used to be refused only because its engine carries no write (`write_max` 0), and raising that bound would have opened writes over a link no car has proven. Reads are unchanged.
- **The request log.** A write session writes a permanent log into `backups/` with every request and reply, except
  `27` seeds and keys and `36` payloads, which are a length (and, for a `27` cut of 16 bytes or more, a SHA-256).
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
  needs `ECUIO_OPERATION_MAY_CLEAR`. The routine goes before the leave, the clears after it.
- **The closing.** A programming plan leaves by `"default"` (`10 01`), `"reset"` (`11 01`; a flash always) or `"routine"` (`10 01` after the closing routine; a routine answered restarts the module, waited for as a reset's). Each
  step waits for the module's answer; a time is only a give-up ceiling. After a reset, a leave left unanswered, or a
  `10 82` burst sent before the module's session was entered (a run canceled then sends no leave), the run's
  module is asked `10 01` again at each unanswered one until it answers or 30 s pass. At that answer, never while
  the run's module is silent and none while a module is part-written, a functional suppressed `10 81` goes first, then the modules a functional `10 82` held get one physical `10 01` each, a canceled run's too; one that holds no filter, is not opened within the 2 s visit, or never answered its codes read before the run is not asked, the `10 81` being its return (Known Issue #51).
  A module silent past the ceiling stops the closing: nothing is read or cleared and the end words say to turn the ignition off and on. A closing step's `"modules"`,
  `ECUIO_OPERATION_CHECK_NOT_RESTARTED`, `ECUIO_CONFIRM_CLEAR_MODULES`, `ECUIO_CONSENT_LINE_CLEAR_MODULES` and
  `ECUIO_OPERATION_CLOSING_MODULES` are unused since v0.9.1; a plan that states a `"modules"`, `closing_settle_ms` or
  `closing_hold_ms` still loads (the values ignored) with `ECUIO_OPERATION_CLOSING_IGNORED` in the
  operation's `flags`, which `havne-cli plugins check` shows as a `warning`; `ecuio_plugin_operation_timing_t` (48 bytes) keeps
  `reserved[5]` at 28, whose first two words held `closing_settle_ms` and `closing_hold_ms`, read and ignored. `ecuio_plugin_operation_closing_t` is 40 bytes. **Note (2026-12-11, dump 6's close):** the close copies the reference tool's read close, adding no stop: `"leave": "routine"` is a leave again (`10 01` after the closing routine), and a routine that answered `71` restarts the module, so the close asks `10 01` until it goes silent and answers again (30 s give-up, as after a reset); a refused routine means no restart. The functional `3E 80` stops at the last block's (`36`) answer: the reference tool sends none through the `37`'s pending answers or before its routine. After a functional closing request, a module gets nothing until P2 has passed and, if it answered pending (`78`), until its final answer or its P2* ends (the run's module's from its `50 02`, ISO's 5 s for a module beside), and a later functional request waits so for every module: in dump 5 the engine module's ~3 s silence after `04` was that pending answer, not a restart, and every request sent it meanwhile went unanswered.
- **Dump identity (2026-12-06).** A dump reads the identification DIDs once, before its reads, and never again
  after: a module swapped mid-dump is not a case the run guards, and the per-block counter and length checks and the
  file's SHA-256 stand. `ECUIO_OPERATION_END_IDENTITY_CHANGED` stays defined and is unused since v0.9.1; the simulator's `ident:<n>` fault is gone.
- **Caused codes.** Every dump and flash reads each module's codes (`19 02 AF`) before the run and, after the closing, again on each module read before; a new code is recorded in the run's code list (64 a run) for the report. A module judged (read before and after, no read over 16 codes) where the run caused a code gets
  one whole `14 FF FF FF` and one read back (none after a clear that never reached it); a module with no caused code is sent no clear, so its codes, freeze frames and learned values stay. The clear goes for a dump always, under its own consent, a write only with `ECUIO_OPERATION_MAY_CLEAR_CAUSED` (0x80; `ECUIO_OPERATION_MAY_CLEAR` is 0x40). The second read clears a module again only for a new caused code, never where a code it cleared is set again. A dump's low-voltage sag warning is `ECUIO_OPERATION_CHECK_VOLTS_SAG` (0x100).
- **Section 8, the simulated ECU.** One model (ADR-0046) serves every transport through `ecuio_sim_ask` on an unbound
  sim: behind the fake J2534 DLL on Windows, on `vcan` on Linux, in-process for the dry run. It models security access
  (two levels, lockout, a gated DID), a readable memory region (a second region only in `10 02`), a programming session,
  writable flash with a block length in `34`'s reply, `31` erase and check, and flash faults: power lost, an NRC 78
  storm, a refused block or checksum, `requiredTimeDelay`. The fake DLL has a settable `READ_VBATT`.
- **Sized structs** (`struct_size` first, growth through `reserved`): `ecuio_plugin_conversation_ecu_t` 64 bytes,
  `ecuio_plugin_service_t` 32 (`subs[14]`), `ecuio_plugin_security_level_t` 40, `ecuio_plugin_fingerprint` 32 bytes.
- **Merged sets.** `ecuio_plugin_register_merged` keeps the plugin's conversation part under a merged set; a set
  never changes whose code it runs (`ECUIO_ERR_IN_USE`).
- **Tools.** `havne-cli dumps verify <file>...` checks sealed copies through the public dump calls and a
  `compare` line says whether two reads hold one image.

**Why:** The safe split puts the wire, the ceiling, metering, the keep-alive, the voltage floor and the abort line in
core and leaves the vehicle-specific sequence to the plugin, so enforcement is one place (a plugin on the wire would
make the gates advice, and on iOS collapses back to this). Containment, not provenance, protects the user, so a
signature would add a crypto dependency for display only. Refused: wasm3 (no metering), native sandboxes (not on iOS),
tier 2 carrying the flash, a generic ELM327 for writes, a forced dump before a flash (the restore is recommended and
recorded), and one ADR per gate.

**Note, 2026-12-06 (v0.9.1):** Sections 4, 5 and 7 are amended by the owner's rule of 2026-11-26 (a dump's only
hard stop is diagnostic mode: engine off, ignition on; everything else warns) and the cuts of 2026-12-06. A dump
warns and reads on when the vehicle moves or the parked confirmation is missing (`ECUIO_OPERATION_CHECK_MOVING`,
`ECUIO_OPERATION_CHECK_NOT_PARKED`); a write keeps both refusals. A write without battery support confirmed, with
the host's battery under 10%, or with the keep-awake hold refused warns (`ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT`,
`ECUIO_OPERATION_CHECK_ON_BATTERY`, `ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE`); core reads
`ECUIO_OPERATION_BATTERY_SUPPORT` only to leave out the no-battery-support warning. The 11.5 V floor, the 16 V
ceiling and the engine-running stop stand. The dry-run bullet above is no rule: core never enforced it, a plan's
dry run is a test its author runs against the simulator, and no write waits for one.
`ECUIO_CONSENT_LINE_DRY_RUN_LIMITS`'s text is unchanged.

**Note (2026-12-06):** the closing became the reset rule above (owner: the dump and flash code took safety steps
commercial tools don't). Gone: the routine leave and its two missed polls, the 16 s S3 floor and the burst's hold,
`closing_hold_ms`, the modules clear with its three clears and two clean reads, the reads before the clear, the
2 s floor after a functional `04`, and the caused clear's re-read and retries. Kept, each for a fault the test car
showed: the return of the modules beside only at the run's module's answer (they came back to default against a
silent powertrain and latched codes no clear took); the explicit `11 01` in place of a routine trusted to restart
the module (the module never did the restart its routine asked for); the stop when the run's module stays silent
(a closing that read and cleared through a silent powertrain); the keep-alive and burst stopping at the leave
(a `3E 80` after the leave held the modules beside in the burst's session).

**Note (2026-12-10):** a dump and a kernel read wait for answers, not clocks (owner, 2026-12-10). A run's request is
judged silent at the module's P2* or half of S3, the shorter (2.5 s by default), and a `23` is asked again once: at
100 ms a late `63`, which names no address, answered the next `23` and shifted the copy with every check passing. Each
block after a re-ask is read twice and must match, until a block unlike the one before it shows the replies in step; a
mismatch ends the run with nothing kept. A started kernel is asked `3E 00` until it answers at all (ceiling
`entry_wait_ms`, else 10 s, then the reads go on). The closing's restart is an answer after a silence: a `10 01`
answered right after `51 01` may come before the restart and returns nothing beside; a module that answers to the 30 s
ceiling is "restart not seen", the modules beside fall back at S3 and the codes read after still judge the car. A
module beside silent or answering `21`, a caused clear and a codes read answering `21` are asked again. A seed
answered `7F 27 37` waits the module's delay once whatever `retry_ms` says. During a run an ELM327 sends `AT AT0` and
`AT ST` 100 ms (longer lapses a key's window) but `FF` (1.02 s) for a `23`, then 1.5 times its slowest answer between
100 ms and `FF`; a read's NO DATA asks again at once, a write's waits whole; a module slower than `FF` ends the run
with nothing kept. To prove on a car (dump 4): answer times, the kernel's start and the restart's silence.

**Note (2026-12-11):** dump 4 returned every module beside it named within 0.55 s of the restart, yet two brake modules logged a park brake module lost, one still failing 33 s on: the burst also holds modules no channel names, which no physical `10 01` reaches. So the return starts with a functional suppressed `10 81` (option A, for every burst), and a module silent at its read before the run is no longer polled to the 30 s ceiling. To prove on a car (dump 5): `closing_capture.py check` passes; Known Issue #51 stays open until it does.

**Note (2026-12-11, dump 5):** the functional `10 81` returned every module, but one module beside answered each of the burst's `10 82` with `7F 10 22` and stayed live through the run, logging every module it lost; in the reference tool's read and in dump 4 the same module took the session. Core judges no answer to the burst (owner, 2026-12-11: no stop or warning for it), and a dump's own consent now clears whole each module where the run set a code, a write still asking `ECUIO_OPERATION_MAY_CLEAR_CAUSED`. Codes the run sets late (a brake module's was active 16.6 s after the restart, past core's read after) are caught by a second read: once every module's clear has its last answer, each module judged on its read after is read once more, each read following an answer (no wait, no poll), and its new caused codes are judged and cleared alike. A code cleared and then found set again is reported as left (`ECUIO_OPERATION_CODE_SET_AGAIN`), never cleared again. Known Issue #51 stays open.

**Note (2026-12-11, owner's ruling):** the close now clears every module it judged (read before and after, every code kept), whether the run set a code there or not, as the reference tool clears all 15 of the test car's modules, each clear asked after the previous answer; codes from before the run go too. The caused-code judgment stays for the report, as do the second read and `ECUIO_OPERATION_CODE_SET_AGAIN`: the second read clears a module again only for a new caused code. A write still asks `ECUIO_OPERATION_MAY_CLEAR_CAUSED`, a module not judged (over 16 codes a read) is not cleared, and the run list's 64-code ceiling no longer holds a clear back. Known Issue #51 stays open. **Note (2026-12-22), no clear without a caused code:** this amends the 2026-12-11 ruling. A run sends its `14 FF FF FF` to a module only where, by its own reads before and after, it left a code there that it caused, and only under the consent to clear caused codes; a module with no caused code is sent nothing, so its codes, freeze frames and learned values stay. On a test vehicle a dump that caused no code still cleared the engine module, which reset its fuel trims, and P0172 set at idle. A plan's own clears, the second read's rule and the report of earlier codes cleared with a caused one are unchanged.

**Note (2026-12-15):** an abort past the burst (`10 82` written) runs the same ignition-off close as a clean dump, its 15 clears included, once the module answers `10 01` after its leave; a module that never comes back still gets no close. The run's cancel is spent on that abort, so a second cancel at the ignition-off question ends it (nothing cleared), and `closing_capture.py check --close ignition_off` judges the abort by that close. An abort before the burst sends nothing.

**Note (2026-12-18, owner's ruling, e2e review):** a write's close clears like a dump's, as the reference tools do. The front ends set `ECUIO_OPERATION_MAY_CLEAR_CAUSED` on every flash, restore and recover and always show its clear line (`ECUIO_CONFIRM_CLEAR_CAUSED`) among the write's confirmation lines, so the write's one confirmation is the clear's word (**note 2026-12-21**: no confirmation line names a clear, see 2026-12-19 above): the app has no tick, `havne-cli` takes `--keep-codes` to send none (refused for a plan whose own close clears, which the flag never reached) and Python `clear_caused=False`. The flag (append-only) and every write gate are unchanged, and core now sends a write's caused clear only after a whole write (ended written or recovered), never on a module left part-written or held: on any other end where a module's codes were read and a clear was due, its words say the clear wasn't sent, and an opted-out run's end names each code it set as left with no consent. A dump clears at its end as before; an ignition-off close still runs on every end past the burst (2026-12-16), its plan's own clear included, and the caused clear stays off there. A dump's own word never fronts a write: `havne-cli dump` picks among its plugin's dump and kernel-read plans (a plugin with one needs no `--operation`) and refuses a flash plan before connecting, and Python's `dump()` raises; core's starts still take any plan's kind, and the app's start refuses a plan of the other kind than its question's. The TLA+ models hold no clear.

**Note (2026-12-11, later):** a plan's frames are all a run sends (owner, probe runs of 2026-12-11). A programming plan's answered leave (`10 01`, or `11 01`) leaves its module in default: the engine no longer enters a conversation's extended session again after the run, and the close sends that module no second `10 01`; a data row refused `31` afterwards enters the session again, as for a session never entered. The close's `10 01` after an extended plan stays: core owns the session it entered (section 2.5), and the commercial tool's read close also ends with `10 01`.

**Note (2026-12-12, operation sessions):** a session that runs a plan asks no data row (owner, 2026-12-12): the reference tool sends none, and a row's `22` beside a run is traffic the run never needed. `ECUIO_FOCUS_NO_ROWS` (`ecuio_session_set_focus_with`'s flag, with no signals) parks every row, an attached condition's included, until the next focus call, and no row goes as a link check; the probe, the DID scan, identification (the VIN and the serial a journal and a copy check rely on), diagnostics, the run's checks and the keep-alive go on. `havne-cli`'s dump, flash, restore and recover set it before start; an operation's start sets it in core, so the app's and a script's runs ask no row from the run on, after it too, until they pick again. A flag rather than an operation-session mode: one append-only constant, and a session's rows stay the caller's choice.

**Note (2026-12-12):** an ELM327 hears the bus only while it waits for a request's reply, at most `AT ST FF` (1.02 s), and a `63` names no address, so a slow module's late reply can be kept only while that read is the one request out. A run's memory read answered NO DATA is therefore listened for, not asked again: the adapter sends `3E 80` (no answer asked) with its wait fitted to the read's own, until the read's answer, a `78` (which extends the wait) or the end of the wait (2.5 s by default); only then is it asked again. A module slower than `FF` now yields its data with each block asked once. A reply later than the whole wait still lands after a re-ask, and the read-twice rule above ends that run with nothing kept.

**Note (2026-12-12, ignition-off close):** a dump plan may close as the reference tool's read closes (owner, 2026-12-12: "ignition off, clear codes, then mark the operation successful"): `"close": "ignition_off"`. After the leave, the module's return and the burst's return as in any close (a closing routine sent after that return, as an extended plan's is, has its restart waited out as a leave's: silence, then an answer, or the closing's ceiling; so its silence is never taken for the key off), the run shows `ECUIO_OPERATION_PHASE_IGNITION_OFF` and polls `10 01` to its module, each poll after the last one's answer and the closing's 0.5 s retry, or at once after an unanswered one; three polls in a row left unanswered, after the module answered one, are the key off (owner, 2026-12-13: one dropped answer, or the module's own restart, never clears a car with the key on; any answer, positive or negative, starts the count again, and a poll that never went is neither an answer nor silence; no new timer: the give-up is the request's own ceiling, and only a cancel ends the question otherwise, keeping the saved copy and sending no clear). The clears then go in the plan's order, each after the last one's final answer or its give-up: a step's `"to"` names one ECU of the manifest's `"ecus"` and `"each": true` every ECU in that list's order. With the key off most clears go unanswered, which is success: no code is read after the run and the run ends saved. There is no key-on step and no clear after one; codes a module sets at the key transition are accepted. A read that didn't finish asks nothing and clears nothing. A flash can't declare the close. A new phase and closing flags, not a confirm call: the key off is judged on the wire, so the hosts only show the question. ELM327 refuses only a functional clear now; a physical one to each module goes. (2026-12-13, owner) A module silent from the first key-off poll is never judged off: the question waits for a cancel and its codes are cleared by hand.

**Note (2026-12-14, a flash's close):** a flash may declare the ignition-off close too (owner, 2026-12-14: the first car flash closes as the reference tool's flash does, key off after the `11 81`, then the clears). It runs after the flash's leave as a dump's does, with the same phase, the same three-poll rule and no confirm call, and only for a flash that wrote and read back every sector: a held flash sends nothing after its end, and one that ended before it wrote anything leaves and clears nothing. A lost or unanswered `11 81` changes nothing: the module answers the polls until the key goes off. `FlashSequence.tla` models the close (`KeyOffIsReal`, `KeyOffByRule`, `ClearAfterKeyOff`, `HeldStaysQuiet`, `CloseEnds`).

**Note (2026-12-16, every end past the burst closes):** every state a run set is undone on every end (owner, 2026-12-16). A dump, flash, restore or recovery that ends after its `10 82` burst was written, by a cancel, a refusal, a fault, an unanswered request or a failed check, runs the same ignition-off close as a clean one unless its module is held: the key-off polls, then the clears, an unanswered UDS clear judged by its re-read. This widens the 2026-12-15 note (a cancel only) and the 2026-12-12 and 2026-12-14 notes (a read that didn't finish, a flash that didn't write). A held module (past the first erase, or a recovery's before its own) gets no traffic but its recovery; a module that never comes back gets no close; an end before the burst only leaves. A cancel's run spends its cancel there, so a second cancel at the ignition-off question ends it, nothing cleared. `FlashSequence.tla` models it (`CloseNeedsBurst`, `EveryEndCloses`).

**Note (2026-12-16), a held end asks the modules beside nothing:** a held flash, restore or recovery sends no physical `10 01` to the modules its burst held and reads and clears none of their codes, as it sends its own module nothing: the modules beside fall back to their default session at S3 by themselves. `FlashSequence.tla` models what goes to the modules beside after the leave (`ReturnBeside`; `HeldStaysQuiet` carries what `CodesBeside` did, gone since #374), and `HeldStaysQuiet` fails under the mutant `beside-when-held`.


**Note (2026-12-14, after the key off):** the key is off for the whole car, so once the close judges it off no module gets a session change from the session: no `10 03` while it runs (a conversation's step, a data row refused `31` or a lapsed keep-alive enters none) and no `10 01` at its close, as the reference tool sends nothing after its close; the next run's start ends this. A plan's functional `14 FF FF FF` is the one clear only of a module that answers its address by ISO 15765-4 (`7E0`-`7E7` for `7DF`, `18DA xx F1` for `18DB33F1`); any other module keeps the codes sweep's own `14`.

**Note (2026-12-17), no physical tester present in a run:** a run keeps its module's session as the reference tool does (owner, 2026-12-17: Havne's wire follows the reference tool's and improves only where that guards the bootloader). A plan with the `10 82` burst and the functional `3E 80` keeps the session with that `3E 80` alone, between blocks; from the run's own entry until the session is returned the engine sends the run's module no `3E 00`. On the 2026-12-17 car flash the engine's `3E 00` went in the 7 ms between the last `37`'s `77` (after 3.5 s of `78`s) and the `31 01 0304`, where the reference tool sends nothing. A kernel read no longer asks a started kernel `3E 00` until it answers (the 2026-12-10 note): every car dump's kernel answered it within 2 ms of the start's `71`, and the reference tool sends its `35` 1.4 ms after the `71`; the `35` waits for its answer as any request does. A plan without the burst or the `3E 80` keeps the engine's `3E 00`, as does the identification a plan asks before its burst. In a flash the `3E 80` also goes, at its period, while the module has heard nothing for that period with no request out and no key awaited: a plan's `step_pause_ms`, `unlock_pause_ms` or a journal write before an erase can outlast S3 before the first block, where the engine's `3E 00` used to fill the gap.

**Note (2026-12-18), the app's vehicle set talks:** a vehicle's merged set is registered with the conversation part of the vehicle's one picked plugin that talks (`ecuio_plugin_register_merged`), so its consent, unlock and plans run under the set as under the plugin's own variant; with two, the vehicle names one (its book's `talker`, chosen on its card) and until then the set runs no plugin's code and Diagnostics says why. A choice per vehicle, not a guess: a set never changes whose code it runs, and two plugins' plans for one module can't both hold it.

## ADR-0077: Plugin format 4: one module family and one protocol, in a package dropped into a folder

**Status:** Accepted as a design; nothing of it is built. **Note (2026-12-23):** built so far are the key module's guest ABI 2 (the key kit's module, run in a format 2 or 3 conversation as well) and the format 4 loader (the manifest, its memory maps, the lowered plans, the key module checked and not yet run); not built are `havne-cli plugins new`, `plugins pack`, the map pick, the plan runtime and the file picked at run time. Built, it amends ADR-0052 (the registry's "no search path", the formats read) and ADR-0066 sections 2.2 and 2.8 (the guest ABI, the package). Formats 1 to 3 and every gate of ADR-0066 and ADR-0072 stand.

**Context:** A format 3 operation plugin spells out every request: the services, each step's address and widths, each sector, a plan for each hardware layout, and an image inside the package. Its author knows a module family (its regions and its key) and writes out what core could derive; each line is a place for a mistake, and a package that ships an image ships one car's software. Commercial flash tools keep three things apart: a definition names the family and its memory, the tool holds the protocol, and the image is a file the person picks. Forces: the ABI is append-only; a consent names a fingerprint that is one value for a folder and its packed file; core reads no zip; every write stays inside ADR-0072's map; nothing talks to a car that a person did not put there and consent to.

**Decision:**

- **One family, one protocol.** A format 4 manifest (`"havne_plugin": 4`) states `"protocol"`, `"uds"` or `"kwp2000"`, once and required, and `"target"`, the one of its `ecus` that every plan, security level and map is for; its other `ecus` serve signals and the close's clears alone. A second module or protocol is a second plugin. The protocol picks the runner's dialect and its compile-time ceiling and only narrows: `uds` is ADR-0066's tier 2 and tier 3 lists unchanged; `kwp2000` is a list of its own, settled with the K-line writes, and a core that runs none refuses the plugin whole at load ("this Havne runs no kwp2000 plan"). A plugin is refused at attach, before any request, on a link that doesn't carry its protocol. No format 4 key widens a ceiling, and a plan can't name a service: no key holds one.
- **Services are derived.** Format 4 drops `tiers`, `conversation.services`, `conversation.ecus`, a plan's `ecu`, `memory` and `steps` (each step's `address`, `bytes`, widths and `session`), `flash.sectors` and an image's `file`. A plan is its `kind` and the `regions` it names. Core lowers it, for the bound map, to the internal plan a format 3 manifest states, so the runner, `wire_ok`, the journal and recovery run one form. The services shown before a session and checked on each PDU are the lowered plans' own, under the protocol's ceiling. Where a key is left out ISO 14229-1's value applies: a dump in `10 03`, a kernel read and a flash in `10 02`, erase `FF00`, check `FF01`, `dfi` `00`, a flash's leave `11 01`. The defaults belong to format 4 and never change (another default is another format): the fingerprint hashes the manifest as written, so a moved default would change a plugin already consented to. A committed lowering of the example plugin pins them.
- **What stays written,** because no standard gives it or because it is the safety statement: `protocol`, `target`, the memory maps whole, the address and size widths (once, in the map), each security level with its seed and key lengths and the level a plan runs under, the check's `pass` bytes, a dump's method (`read` with its `chunk`, or `upload`), the identifiers a plan reads, a helper's RAM window and start routines, every timing, the closing and `close`, and the publisher.
- **A map for each hardware, picked by the module.** `memory` holds one ADR-0072 map for each layout of the family, each range with a `name`. A plan names regions, never a map: before the first floor-moving request core reads the maps' identifiers, and exactly one map must list the value answered, else IDENTITY_UNMATCHED with nothing sent. The loader refuses two maps sharing a value of one identifier, a plan's region that a map lacks, a flash's region that isn't `flash`, and all that ADR-0072 refuses. A region is one sector: erased whole, then one download. A lowered sector is therefore a `flash` range by construction, and is held to it again by the load checks and on the wire, so `NoProtectedWrite`'s terms (`FlashRanges`, `RamRanges`, `Allowed`) are the bound map's. `FlashSequence.tla` gains the pick: one module, two maps, and `BoundMapOnly` (every erase, `34` and `36` lies in the map whose value the module answered), with the mutants first-map-wins and match-by-prefix.
- **A package carries no image.** A format 4 `files` member is a data file, a page, the key module (`wasm`) or a helper (`bin`). Each binary stays at most 1 MiB decoded and a package 16 MiB, as in format 3, and nothing larger has to be carried or split across steps. A flash's bytes come at the run: a sealed copy (a restore) or a file the person names (`havne-cli flash --file <path> --image <sha256>`, the app's file picker), at most the 64 MiB an operation holds.
- **A file is judged before anything is sent,** in order: it is read whole and its SHA-256 is the one the person gave; the map is picked as above; its size is the plan's regions end to end, or the map's `"file"` window (`address`, `bytes`: a whole-memory image), from which core cuts each region by its address and sends no other byte; and where the map states `"marks"` (an address inside a region and the byte strings allowed there, such as a part number in the calibration) the file holds one. Core never changes a byte (no checksum repair): the module's check judges the image. Before the first erase core seals a copy of the file under its SHA-256 in `backups/` and the journal names that copy, so a recovery never needs the person's path.
- **Consent and the file.** A plugin's consent covers its plans, maps and key, never a file it didn't ship. The write's confirmation (ADR-0066's gate 3) names the file's SHA-256, its size and the regions it lands in, and says in core's words that the file is the person's own, outside the publisher's terms, and, where the map has no marks, bound to this module by their word alone (`ECUIO_CONFIRM_FLASH_FILE`, appended). The journal, the request log and the end's report carry the hash beside the fingerprint. A `vcan` run asks no consent, as any does.
- **The key kit.** The author writes `key(seed, level)`. The kit (written by `havne-cli plugins new`: one C file and the one command that builds it with a stock `clang --target=wasm32`, no library) wraps it as guest ABI 2: the exports `ecuio_abi` (2), `ecuio_buffer` and `key(level, seed_len) -> key_len`, the seed and the key at the buffer, and no other export. A format 4 module is ABI 2 alone, so a format 4 plugin's code causes no request at all; ABI 1 stays format 2's and 3's. It runs where ABI 1 runs: core's WAMR classic interpreter (ADR-0066 section 2.1), Qt-free, on every platform, its instances made on the caller's thread. **Note (2026-12-23):** the key kit's module is built ahead of format 4, as ADR-0066's note of this date says: core runs a key module (ABI 2) in a format 2 or 3 conversation as well, so "ABI 1 stays format 2's and 3's" now reads "formats 2 and 3 take either ABI; format 4 takes ABI 2 alone". Core judges a key module by the exports it needs, not by "no other export": a `next_request`, `accept` or `end` beside them is never called. The rest of this record, `havne-cli plugins new` and the key vectors included, is not built.
- **The sandbox's limits** are ADR-0066's, said for a key: no import (no file, socket, clock or random source), one fixed memory of at most 16 pages, no start function, and a budget of 1,000,000 metered units a call that a manifest may lower. The cap counts work, not time, so one module and one seed give one key and one verdict on every machine; time is the level's `key_window_ms`, past which a key is `lapsed` and never sent. A key of another length than the level's, a trap or a spent budget is a plugin fault and no key goes out. A folder's fixtures may hold key vectors (level, seed, key); `plugins check` runs each twice on one instance and fails a module whose answers differ. Vectors never enter a packed file.
- **Format 3 keeps loading.** `havne_plugin` 1 to 3 take the loader and schema they have, untouched; format 4 is a second front end onto the same `ecuio_plugin`. The existing getters answer the lowered plans (the bound map's after a bind, each map's before), so a host shows both formats alike. New facts come through appended calls and `reserved` fields (`ecuio_plugin_protocol`, a range's name, a map's window and marks), no struct changes size, and `least_core.h` gains format 4's row. The fingerprint keeps its domain line and its rule. In a format 4 folder a `sha256` may be left out: the loader takes the file's own and hashes the manifest so filled, and `plugins pack` writes the same values into the packed file, where each is required. So a folder and its packed file stay one fingerprint, every format 3 fingerprint is the same bytes (pinned on committed packages), and no consent is asked again.
- **The plugins folder.** One folder, `plugins/` in the data folder the host names, which is where the app keeps its imports (`havne-cli --plugins-folder`, by default the app's). Core scans it (`ecuio_plugin_folder_scan`), so the app, `havne-cli` and Python list one set in one wording. One level, no recursion and no watcher: at start, and when asked. An entry is a file `<id>.havne-plugin.json` or a folder `<id>` holding `manifest.json`; a file named by 64 hex digits is an import's copy (ADR-0064), and anything else is passed over. `--plugin` takes a path, or an id found there. A dropped plugin is listed and its variants are profiles; nothing of it talks to a car before its consent, as for an import. Where a person can't reach the data folder (a phone), Import stays the way in.
- **A clash is refused, never ranked.** An entry's name is its manifest's id. Two entries of one id, or an entry and an import of that id, are one plugin when their fingerprints are equal (the folder is the one read); otherwise the entries are refused and the import stays. No version decides: a version is the file's own claim. The words name the entry and never a path: "`<name>`: named for another plugin (`<id>`)"; "`<id>`: two plugins of this id with different contents; remove one"; "`<id>`: already imported with different contents; remove one"; "`<name>`: a link, not read"; "the plugins folder holds more than 64 entries; the rest aren't read"; else the loader's own refusal after the entry's name. A rescan never replaces a plugin a session uses (`ECUIO_ERR_IN_USE`, said in the list).
- **Milestone 1** is met when CI copies `plugins/example-uds` (a folder: its maps, its `key.c` and built module, its key vectors) into an empty plugins folder and, by id, dumps the simulated ECU over CAN (`vcan` on Linux, the fake J2534 DLL on Windows), flashes a changed file of that dump, and finds the sim's memory equal to the file inside the plan's regions and untouched outside them; the packed file `plugins pack` makes has the same fingerprint and sends the same requests; and a file of the wrong size, mark or hash, and a module answering no map's value, each send nothing.

**Why:** Commercial tools add a car by a definition dropped in a folder and flash a file the person picks; format 4 takes that split and holds it to what Havne already proves: an allow-list bound to the hardware answered, a consent for each fingerprint and a model-checked write. Lowering to format 3's plan leaves one runner, one gate and one journal, and the map pick as the one new thing to prove. Refusing a clash fails closed where a wrong pick is a wrong flash. A key-only module is narrower than ABI 1 and is all a family's author needs. Refused: a zip container (ADR-0052); an image in the package (one car's software, not its publisher's to license, and past 1 MiB split by hand); a protocol for each plan, or a service list the author edits (the gate would be the author's claim); hashing the lowered plan (the fingerprint would move with core); defaults that follow the standard's revisions; newest-version-wins; a folder watcher; a scan in each host (three wordings); checksum repair; native key code (not on iOS).

**Assumptions:** the identifier answered names the layout (ADR-0072's); a mark, where stated, tells one layout's file from another's; the kit's `key` keeps no state between calls, which the vectors show and nothing enforces. **Note (2026-12-23), the loader is built; the map pick and the runtime are not:** a core reads format 4 manifests, with `schema/plugin-manifest-4.schema.json` as their schema. Constant change: `ECUIO_PLUGIN_FORMAT_MAX` is 4, and `ECUIO_PLUGIN_PROTOCOL_NONE`, `_UDS` and `_KWP2000` are new, read with the appended `ecuio_plugin_protocol` (a `least_core.h` row raises a format 4 plugin's least core to 0.9.3). A loaded plugin holds each plan lowered for every map, checked as a format 3 plan is, and lists no operation until the map pick exists; the key module is guest ABI 2 (`ecuio_abi`, `ecuio_buffer`, `key`; the loader sets the part's `key_module`, so it is never published as an ABI 1 module), its exports checked at load and its `ecuio_abi() == 2` (`ECUIO_GUEST_KEY_ABI`) checked once, where the bind makes its instance, and run once consented; the conversation's services are derived: 27 with each level's two sub-functions (at most 7 levels) and 10 03 unless every plan runs in the programming session. A `kwp2000` manifest is refused at load. A folder's manifest may leave out the `sha256` of its key module and of a helper, which core takes from the files. The loader adds bounds the design left open: a map holds at most 8 marks of at most 16 values of at most 32 bytes, each inside one flash range, a file window of at most the dump image bound, and a conversation lists at least one security level.
