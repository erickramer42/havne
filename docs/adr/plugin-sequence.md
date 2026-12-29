# Plugin write sequence decisions

A plugin's own write sequence: sandboxed code that orders a flash and runs past the first erase only at steps the
manifest declares. The gates it runs behind are in [writes.md](writes.md), the flash and its recovery in
[flash.md](flash.md).

## ADR-0102: A write sequence from a plugin's sandboxed code: the guest orders before the floor, and runs past it only at steps the manifest declares

**Status:** Proposed (v0.10.0); nothing of it is built. Built, it builds the plugin-supplied sequence that ADR-0066 section 1 defers to and
amends ADR-0077 (its `protocol` words, "a format 4 plugin's code causes no request at all", "core never changes a
byte", the keys below), ADR-0066 section 2.2 (guest ABI 3), section 2.3 (an unlock past the first erase) and the
flash part ("core sends the plaintext image as given"), ADR-0072 (a `27` past the first erase at a declared step),
ADR-0096 (the journal's `protocol` words; format 2's tagged `rx` is `kwp2000`'s alone) and ADR-0046 (a second
bootloader). Every other gate of ADR-0066, ADR-0072, ADR-0078, ADR-0081, ADR-0085 and ADR-0096 stands.

**Context:** A plan states shapes and core's dialect speaks them, which reaches UDS and, designed, KWP2000. A module
whose bootloader speaks neither needs core changed, and core ships no vehicle knowledge. ADR-0066 section 1 left
the way out open ("a module that needs it waits for a plugin-supplied sequence", its Why leaving the vehicle-specific
sequence to the plugin) and this record chooses it: the plugin supplies the sequence as sandboxed code, each request
through core. Past the first erase the
gates allow one reaction to anything but a positive answer (stop, hold, recover), so a sequence has no branch to take
there. Some bootloaders still want a value there that only the plugin can make: a second unlock before a sector, a
tag over a nonce the module gave after the write, one of two commit forms. And some want their data encrypted or
compressed. Plugin code may therefore run past the erase where the manifest declares the step; there it only
computes an answer or picks among declared choices; a failure is tried once more in a fresh instance and then holds
the module; packed data is made before the erase.

**Decision:**

- **The guest orders only before the floor.** A sequence module orders the run's entry live, one named step at a
  time, and at `COMMIT` hands core the transfer's order and, optionally, a carry of at most 256 bytes. Core checks
  the order, ends the instance, posts the journal `writing`, and runs the order alone.
- **A plugin that declares no late step runs no code past the floor.** No guest instruction runs from its first
  floor-moving request to the run's end, and its consent says nothing of code in the write.
- **A sequence module is guest ABI 3:** `ecuio_abi` (3), `ecuio_buffer`, `key` as ABI 2, `step(event, len)`, and
  optionally `order`, `sum`, `late`, `pack` and `unpack`. A format 4 `files` member of kind `wasm` that exports `step`
  and no `begin` is one; a plugin has at most one, and it is the key module too. `requires.core` names the core that
  reads it.
- **The guest names steps and never writes a request.** Live, before the floor: `TALK`, `ENTER`, `UNLOCK`, `IDENT`,
  `HELPER`, `WAIT`, `DECLINE`, `COMMIT`; at most 256 asks and 60 s of waits a run, which a manifest may lower. The
  order is a list over `ERASE`, `OPEN` (with its blocks and close, which core sends unasked), `VERIFY`, `STEP` and
  `CHECK`; with no `order` export core takes each sector in the plan's order, then the check. Core accepts an order
  only where each chosen sector is opened once after its own erase with nothing written since, a verify follows its
  close, the check is last, a `STEP` frame holds no address, extent or data, and every declared late step has its
  anchor and its captures (below).
- **A late step is declared, and is one of three kinds.** The manifest's `sequence.late` lists at most 8, each with
  an `id`: an `unlock` (a level, and the request it goes before, for the sectors named), a `field` (a frame, a field
  of at most 64 bytes, the captures it reads) or a `pick` (a frame, a field, 2 to 8 declared choices of one length,
  the captures it reads). Core weaves them into the order from the manifest alone; the guest's order cannot add,
  move or drop one, and an order in which a declared step would never run is refused before the floor. On `uds` the
  one kind is `unlock`.
- **A late call is a calculation in a fresh instance.** Core makes a new instance for each, hands it the step's id,
  the run's kind, the sector's index, the carry and the named captures of answers received in this run, and takes
  its bytes: for an `unlock`, ABI 2's `key` over the seed, the whole of ADR-0066 section 2.3 around it (the count on
  disk before the seed, the key once inside its window, a zero seed open) and only with no range open; for a
  `field`, exactly the declared length; for a `pick`, an index into the declared choices. The guest sees no address,
  no byte of the file, and no answer of the check. A field core can copy from a capture (`echo`) calls no code.
- **No plugin byte beside an address.** A late `field` or `pick` is refused in any frame that holds an erase or open
  address, an extent or data. A module that needs a computed tag in such a request is not served until a real
  module needs it; it then gets an opt-in by its own record.
- **Its time.** The work is bounded by the per-call budget. Core also holds each step to `within_ms` (50 to 4,000,
  default 1,000, at most half the wire's session timeout) from the answer before it to its request's offer, the
  repeat included, and sends the module nothing in between, so no keep-alive is owed inside it. A step that lapses
  is not sent.
- **A failure there is tried once more.** Where the instance cannot be made, traps, spends its budget or answers
  the wrong length or an index past the list, core makes one more fresh instance and calls it with the same inputs,
  inside the same time, having sent the module nothing. A second failure or a lapse ends the run held,
  RECOVERY_NEEDED: no leave, the journal `writing` and naming the step and the cause. Before the floor a guest
  failure ends the run clean, with nothing erased, the declared way out sent without the guest
  (`ECUIO_OPERATION_END_PLUGIN_FAULT` 22, appended; a refused ask or order is `ECUIO_OPERATION_END_OUTSIDE_PLAN`).
- **Two wires, one framing word.** On `uds` the steps are core's dialect under tier 3's list, unchanged; such a
  module adds order and names no service. `kwp2000` takes a sequence once its dialect is built. `declared` takes its
  frames from the manifest's `wire`: each frame a role (`talk`, `ident`, `seed`, `key`, `erase`, `open`, `block`,
  `close`, `verify`, `step`, `check`, `read`, `keepalive`, `alive`, `leave`, `way_out`), its request as fields over
  the message (fixed bytes, `address`, `size` or `last`, `offset`, `counter`, `data`, `wire_size`, a checksum of a
  kind core computes, `level`, `key`, `echo`, or a bounded `guest` field) and each answer it may get (positive,
  negative, pending, busy) as a fixed prefix and captures of at most 64 bytes. Every `wire` states `"framing"`, and
  the one word read is `"isotp"`: a message is one PDU on the target's physical pair. Any other word is refused
  whole at load until a record of its own; a frame's `id`, `reply_id`, pad and gap keys and an answer of kind `none`
  are reserved to it, and a frame is declared over a message, never over a PCI byte or a segment. `judge_link` and
  `ecuio_write_link_refusal` take the protocol and the framing, and the gate takes each request as its ID and its
  message.
- **The loader refuses** a `wire` whose frames cannot be told apart by their fixed prefixes, in a request or among
  one frame's answers; an erase or an open without exactly one address and one extent; an erase by index; a `guest`
  field, a late `field` or a `pick` in a frame that holds an address, an extent or data (a checksum computed before
  the floor excepted), or in a block, a read, a seed, a key or a keep-alive; a `guest` field over 16 bytes; a late
  `unlock` before a block or a close; a helper on a `declared` wire; a flash with no check (ADR-0085); no `alive`,
  `leave` or `way_out`; a late step whose export is missing. The bounds are compile-time
  (`core/src/wire_ceiling.h`, pinned by `static_assert`).
- **The gate reads the wire, as before.** Every outgoing request is read from its own bytes, by the dialect or by
  the declared frames, as exactly one frame, and one it cannot read is refused. An erase names one whole chosen
  sector; an open names one sector end to end, its erase final in this run (the open itself where the wire says it
  erases); a block is core's next slice at the gate's cursor, inside the open range and the size the module allowed;
  nothing on a `declared` wire is sent twice. Past the floor a request that carries plugin bytes equals core's own
  build outside one declared span, a `pick`'s span holds a declared choice, a seed or a key goes out only at a
  declared `unlock` with no range open, and no other guest call or guest byte passes. Any other end of a
  floor-moving request than its positive answer is RECOVERY_NEEDED, the module held.
- **A `talk` is opaque, and bounded for it:** fixed bytes under the fingerprint, guest bytes at most 16 a frame and
  512 a run, to the target alone, before the floor alone, each in the request log. A `declared` run is write-class
  from its first request: the whole envelope and the write's confirmation come before it.
- **Packed data is made before the erase, from the file alone.** A region may be declared packed
  (`"transfer": { "packed": true, "bound": "file", "most_bytes": n, "reads": "plain" | "packed" | "none" }`); the
  word `bound` takes `"file"` only, and `"run"` (an artifact that depends on the carry) is reserved: a core refuses
  it whole at load, so a later record adds it without breaking a plugin. Core feeds the person's file to the module's
  `pack` before it connects (120 s at most, cancel open), holds the artifact to its bound, compares `unpack` of it
  with the file where the module exports one, seals it in `backups/` under its SHA-256 and names that hash in the
  journal beside the file's before the journal says `writing`. A block of a packed sector is core's next slice of the
  sealed artifact; its frames hold an `offset` over the stream and no address; the open still names the sector. The
  person's file keeps its SHA-256, its size rule and its marks, and the confirmation says the plugin's code repacks
  it. A recovery under the journal's fingerprint refuses an artifact that hashes otherwise; under a corrected
  version or another plugin the journal takes the new hash before the first erase. The read-back compares core's
  reads with the person's file where the region reads plain, which alone proves the pack, or with the artifact where
  it reads as sent; a CRC core computes over the plain bytes is a proof, one over the artifact proves the transfer
  only (WRITTEN-unverified without a plain read-back). Core still repairs no checksum and changes no byte itself.
- **The journal.** A run of a plugin with a sequence module writes format 2, stating its `protocol` (`uds` or
  `declared`) and its `framing`, both read strictly, so a core that lacks either word, and every shipped core, holds
  the module and recovers nothing; a `uds` plugin without a sequence module keeps format 1. Its mark adds `late` (the
  step, the sector, the cause, and how many runs in a row ended there) and each packed sector's artifact hash. The
  order, the carry and the captures are never journaled.
- **Recovery.** A recovery, a flash over the part-written module and a file flash over it replay the entry with a
  fresh instance told the run's kind, after the wire's `forget_ms`; core chooses the sectors by the journal, each
  erased and written from its first byte, and the late steps run again as declared. A busy answer at the entry is
  ADR-0078's busy end. The same plugin's recovery is offered whatever failed before. From the second run in a row
  that ends at one late step, the recovery's confirmation and the held end say so, say what another try costs (an
  unlock attempt, where the step is one) and name the ways forward. A new version of the plugin recovers the journal
  with its file. Another plugin takes the module over by a flash, never by a recovery, whatever its protocol word:
  the same target, sectors that hold every one the journal names, the module bound by an identifier its own map
  lists (read in that run, else the journaled one by ADR-0072's and ADR-0081's rules), every sector from its first
  byte, the journal naming the new plugin before the first erase, both plugins named in the confirmation
  (`ECUIO_RECOVERY_PLUGIN_STEP`, appended).
- **The drill.** Before a plugin that declares a late step can be consented to for a write, core flashes a stand-in
  module in process, built from the manifest and the plugin's late vectors: at each late step the vectors twice,
  the first call killed, both calls killed, the step's request refused, then a recovery of each held run. A plugin
  that fails gets no write consent, in words naming the step; the record keeps the core that ran it. The example
  plugin passes every simulated fault at every request and late step in CI.
- **Core's alone, unchanged:** the map's pick and every address on the wire, the file's data, the floor and cancel,
  the journal, the check's verdict and the read-back, the ignition-off close (its poll the `alive` frame on a
  `declared` wire), the keep-alive, every wait's ceiling, the voltage and engine checks, each consent and
  confirmation.
- **Consent and confirmation.** Consent gains one line where the protocol is the plugin's own and one where its code
  runs during the write, and the write's confirmation one of each and one where the file is repacked, with the
  request shapes listed beside the terms and the frames that carry plugin bytes after the erase marked
  (`ECUIO_CONSENT_LINE_OWN_PROTOCOL`, `ECUIO_CONSENT_LINE_CODE_IN_WRITE`, `ECUIO_CONFIRM_OWN_PROTOCOL`,
  `ECUIO_CONFIRM_CODE_IN_WRITE`, `ECUIO_CONFIRM_FILE_REPACKED`, appended; no line's text changes, so
  `ECUIO_CONSENT_TEXT_VERSION` stays). The confirmation's unlock count includes the late unlocks.
- **Captures.** On a `declared` channel the recorder and the surrogate's log keep a request's first byte and its
  length; the request log cuts seed, key, data, guest and late fields and their captures by field. An export leaves
  the cut bytes out and says how many.
- **The simulated block loader** (`core/src/sim/sim_loader.h`, `mock://...&loader=1`): fictional, on ISO-TP, with an
  entry that branches on the module's mode, an erase implicit in its open, little-endian fields, an offset in each
  block and no counter, no transfer exit, its own pending and negative forms, a CRC it answers for core to compare,
  a second level one sector needs, a commit that wants a picked bank and a tag over a nonce, and two packed sectors.
  `plugins/example-loader` flashes it in CI on `vcan` and behind the fake J2534 DLL.
- **The model.** `GuestOrder.tla` makes the guest an adversary at the entry, at the commit, at each late call and in
  the pack. `FlashSequence.tla` takes `Seq`, `Wire`, `LateSteps`, `Packed` and `Framing` and proves every invariant
  it has under a rogue guest, with `OrderBeforeFloor`, `EntryFaultIsClean`, `TalkBeforeFloor`, `SentOnce`,
  `GuestOnlyAtDeclaredStep`, `LateCallIsFresh`, `LateRepeatOnce`, `NothingSentBetweenRepeats`, `LateFaultHeld`,
  `GuestBytesInSpan`, `PickAmongDeclared`, `UnlockBetweenSectors`, `LapsedNotSent`, `PackBeforeFloor`,
  `BlockIsSealedSlice` and `ReadBackAgainstFile`; with no late step, `GuestQuietPastFloor`; with a `talk` or a pack
  that may lie, `ProtectedButForTalk` and `ProtectedButForPack`. `FlashRecovery.tla` adds the entry and late steps,
  `GoodEntry`, `GoodLate`, `OtherPlugin`, `BadGuestNeverPastFloor`, `TakeoverCompletes` and `LateFailCounted`. Each
  new property is first broken by its mutant.

**Why:** Order is the one thing a declarative plan cannot bend to a maker's bootloader, and the entry is where
bootloaders differ and where a failure costs nothing, so the guest decides there and commits. What is left past the
erase is a value, never a decision about where bytes go, so a late call is given only what a value needs and core
keeps the address, the data and the verdict. A fresh instance for every late call makes the repeat the tested path
and leaves a recovery nothing of the guest's to restore. Declaring each step puts it under the fingerprint, in the
consent and in the drill, and leaves the plugin without one exactly as safe as a plan. Packing from the file alone
before the erase turns the plugin's transform into a file core can bound, hash, store and send as it sends any file,
and the read-back against the person's own file proves what no gate can; a pack that depends on the run would need a
second artifact made after the connect, and no module is known that wants one. Refused: guest bytes on the wire with
a classifier; a guest that lives through the transfer (state a recovery cannot rebuild, a fallback path nobody
tests); a guest call in a block; a guest byte beside an address; a retry of the module's request after a guest
failure; a fallback order where the guest fails; refusing the same plugin's recovery after repeated failures (a
dead end); a recovery by another plugin under the first one's name; packing during the transfer, or from the run's
carry in v0.10.0; a dialect in core for each maker; a second runner (ADR-0096); `85` and `28` on `uds`; raw CAN
frames on a write link in this record; a helper on a declared wire in v0.10.0 (its own design, after it, over the
helper gates on a declared decode).

**Assumptions:** a declared frame does what its role says, and a `talk`, a `step` and the bytes a late step puts in
one change nothing a recovery cannot undo (the author's word under the fingerprint, shown on the simulated loader
and a bench before a car; `ProtectedButForTalk` states the cost); a module that unpacks a stream writes only inside
the range its open named (`ProtectedButForPack`); a module takes no more bytes than its open named; the late
vectors are the module's behavior as far as the author knows it, and the drill proves the plugin against them, not
the module; ADR-0072's and ADR-0096's.

**Sources:** ADR-0066 section 1 and its Why; the sources of ADR-0078 and ADR-0081 for the lines this record repeats. A public
page search found data packed ahead of time and a seed-and-key routine called by a flash tool, and no module that
agrees a pack key in its session or takes a tag beside an erase address.
