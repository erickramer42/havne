# Research decisions

What a security research tool may send through core and the checks core holds at the wire for it: raw
requests, consented declarations, discovery, raw CAN and the hazard deny-list.

## ADR-0086: Python as a library for security research tools

**Status:** Accepted (owner 2026-12-24); build step 1 is built (2026-12-28), the rest is not. Built, it amends
ADR-0053 ("What is bound"), adds a consent record kind to ADR-0066 and lets a declaration's `3D` through ADR-0072's
map.

**Note (2026-12-28), step 1 as built:** `ecuio_session_request` takes a pair that is one of the session's
modules, physical, at the session's ID width; any other pair is `ECUIO_ERR_INVALID_ARGUMENT` with the words, as a
module joins only at create (writes.md, ADR-0087's discovery first). One request is out at a time
(`ECUIO_ERR_IN_USE` while it waits) and only its answer is kept: `ecuio_session_get_raw_answer` refuses any other
id; a session not yet started takes none (`ECUIO_ERR_INVALID_ARGUMENT`). While a run is starting, armed or running
the call is `ECUIO_ERR_IN_USE` ("a run is under way in this session"), and a request taken once a run is armed is
`BUSY` and never written, on any channel, as a raw `10` would end the run's session and a raw talk in the slot would
make the run's next request busy. A `10` to a module whose session core holds (`?session=03` entering or entered,
or a conversation bound to it) is `BUSY` and never written, as it would relock the module behind the engine's back,
while `3E`, `19`, `22` and `24` still go. Any request to a module whose key window is open (a seed answered, its
key not yet sent) is `BUSY` and never written, as it would wait in the slot for the window's end and make the key's
offer busy. A request still waiting when the worker ends is `UNANSWERED` if it was written and `UNSENT` if not. The
request goes as its module's talk of kind `raw`, whose door holds it to `core/src/raw_ceiling.h` again: `10 01`,
`10 03`, `3E 00`, `3E 80`, `19` with a report sub-function (`01` to `1A`, `42`, `55`, `56`), `22` with one or more
DIDs and `24` with one. A `22` of one DID is matched on the DID's echo; a `22` of more on its service and any DID it
asks, as a module leaves a DID it doesn't know out of its reply. A request outside the ceiling is taken and
answered `ECUIO_RAW_NOT_ALLOWED` at once; a request past the transport's talk bound (60 bytes on ISO-TP, 7 on an
ELM327) is `TOO_LONG`, though the struct holds `ECUIO_RAW_REQUEST_MAX` (4096) for the declared writes of step 3.
Beside the ADR's states, `BUSY` (another talk holds the module, or one of the holds above) and `UNSENT` (the write
failed or never came). The first wait is `timeout_ms`, else the pair's P2 and 50 ms, no less than the engine's
100 ms. Each `78` waits the pair's P2* and 50 ms, no less than the engine's 5.05 s and no more than 25.25 s
(`ECUIO_ENGINE_PENDING_MOST_US`, five times 5.05 s), and the request ends 25.25 s after its write at the latest.
P2 and P2* are ISO 14229-2's 50 and 5000 ms until a positive `50 xx` reply of six bytes gives the pair its own, and
`ECUIO_RAW_ANSWER_TIMING_HEARD` says so; every answer carries them. A `3E 80` that no negative reply followed is
`ANSWERED` with no reply and `ECUIO_RAW_ANSWER_SUPPRESSED`. `ecuio_session_get_pair_stats` counts the pair's raw
requests alone: those written, positive replies, `78`s while the request is on the wire, waits run out and each
final refusal by its code. Python's `Session.request(tx, rx, payload, timeout=None)` waits for the answer and returns
`havne.Answer`, its state a word (`answered`, `refused`, `not-allowed` ...); a pair past `7FF` is 29-bit. Step 2
holds the pair and adds `enter_session` and `Session.nrc_counts`.

**Context:** `python/havne` reads DIDs and every module's codes, reads identity, keeps a module awake, unlocks
through a plugin's key module (ADR-0066) and drives the simulated ECU; `python/examples/isotp_fuzz.py` reaches
the bus through its own `CAN_RAW` socket, vcan only. Security research tools need more: a request to any address
pair, a session held open, discovery and the raw bus. Core sends only what a profile, a plugin's conversation or
an operation plan names, and `ecuio_session_send` and `_receive` answer `ECUIO_ERR_NOT_IMPLEMENTED`. Havne gives
the transport, consent, recording and safety; a tool's own logic stays in the tool.

**Decision:**

- **One door for raw requests.** `ecuio_session_request(session, const ecuio_raw_request_t*, uint32_t* out_id)`
  returns at once and `ecuio_session_get_raw_answer(session, id, ecuio_raw_answer_t*)` reads it, as the DID read
  does. The request is POD: `tx_id`, `rx_id`, `flags` (`ECUIO_RAW_REQUEST_EXTENDED` for 29-bit), `timeout_ms`,
  `length`, `payload[ECUIO_RAW_REQUEST_MAX]`, `reserved`. Physical only; a functional ask is discovery's. Core
  runs ISO-TP both ways (flow control, N_Bs, N_Cr), waits out `7F xx 78` on P2*, takes P2 and P2* from the pair's
  last `50 xx` reply, and fills the answer: `state` (`ECUIO_RAW_*`: answered, refused, unanswered, not-allowed,
  denied), `nrc`, `pending_count`, `p2_ms`, `p2star_ms`, `elapsed_us`, `reply_length`, `reply[]`, `flags`,
  `reserved`. Python: `Session.request(tx, rx, payload, timeout=None)` returns an `Answer` tuple.
- **Read-only without consent.** With no declaration applied, core sends `10 01`, `10 03`, `3E 00`, `3E 80`, the
  `19` report sub-functions, `22` and `24`; anything else is `not-allowed` before the wire. The list is
  compile-time (`core/src/raw_ceiling.h`, pinned by `static_assert`), beside ADR-0066's tier ceilings.
- **An ad-hoc conversation is a declaration the person consents to.** A tool hands core a JSON declaration
  (`havne_declaration` 1, `id`, `version`, `publisher` as in format 3, `services` as SIDs with their
  sub-functions, optional `pairs` the requests are held to, `listen`, `can_send`, `overrides`), read by
  ADR-0051's strict parser through `ecuio_declaration_load`. Its fingerprint is the SHA-256 of
  `havne-declaration-fingerprint 1` and a line feed, then core's canonical text of it (keys sorted, hex in upper
  case, no spaces), so any changed SID, pair or override is a new tool. The store gains
  `ECUIO_CONSENT_RECORD_DECLARATION` and `ECUIO_CONSENT_SET_RESEARCH`; `ecuio_consent_store_give_declaration`
  gives it, only from a person's act as ADR-0066 says, and `ecuio_session_apply_declaration` binds it between
  create and start. Core then refuses every request outside the declaration and its ceiling.
- **Seeds and keys stay a key module's** on a car, with core's counter and delay: a declaration naming `27` is
  refused at apply where a link wants consent, so `27` from a tool runs only on `mock://`, `replay://` and `vcan`.
- **Write services through the write gates.** On a car `2E`, `2F`, `31`, `34` to `37`, `3D`, `14`, `11`, `28`, `85`
  and `10 02` go out only under a consented declaration naming them, each through every ADR-0066 write gate: 0 rpm,
  0 km/h, the 11.5 V floor, the run's consent words naming each, the hazard deny-list, and the ignition-off close
  after a run that entered a session to write. ADR-0072 keys on the module: before a pair's first `10 02`, `34` to
  `37`, `3D` or erase-id `31`, core reads each loaded map's identifier; a listed module is held to its map (a
  `flash` or `ram` range, clear of boot), an unlisted one has no writable byte (`denied`). Off a car none applies.
- **Helpers in Python over core's holds.** `with session.enter_session(tx, rx, 0x03):` sends `10 03`, has core hold
  the pair (`ecuio_session_hold`: `3E 80` within S3, P2 and P2* from the reply) and releases it with `10 01`; core
  sends `10 01` to every held pair at close whatever the script does, as ADR-0066 section 2.5 does for a
  conversation. `ecuio_session_get_pair_stats` gives a pair's requests, answers, `78` count and `nrc_counts[256]`;
  Python's `Session.nrc_counts(tx, rx)`.
- **Discovery in core, called from Python.** `ecuio_session_discover(session, const ecuio_discover_t*, &id)` names
  ranges (11-bit `700` to `7FF`, 29-bit `18DAxxF1`) and steps (`3E 00` presence, identification by `22` `F18C`,
  `F190`, `F187` and `F191`, `19 0A`, `24` for named DIDs, the supported-service map); each module found is
  `ecuio_session_get_found(session, index, ecuio_found_module_t*)`. One request in flight, paced by answers; a
  silent address costs one P2. Without consent the service map probes only the read-only list; a consented
  declaration adds its services, a write service by its SID byte alone (refused `7F xx 13` or `11`, changing
  nothing) but `37`, whole as one byte, never. `havne-cli` moves onto the same call; Python's
  `Session.discover(...)` yields each module.
- **A hazard deny-list in data.** A plugin package may carry a file of `kind` `hazards`: entries with an `id`, a
  pair or range, a byte prefix with a mask, and the words why. Core checks every outgoing request and raw frame
  against the hazards of every plugin the session loads, after the ceiling and the declaration and before the
  transport, and answers `denied` with the entry's words; the request log and recording name the entry. The
  mechanism and its format are public; a make's entries stay in that make's private plugin. Only a consented
  declaration lifts an entry, by plugin id and entry id in `overrides`, and its consent shows the entry's words.
- **Raw CAN where the adapter allows.** `ecuio_session_send` is built: a frame to an ID the declaration's `can_send`
  names, refused for the diagnostic ranges (`7DF`, `700` to `7FF`, `18DA`, `18DB`), whose traffic goes through
  `request`; on `vcan` and `mock://` any ID. Receive is a queue kind, `ECUIO_QUEUE_BUS`, every frame on the bus,
  opened only under a declaration with `listen`; its consent line reads "Listening to the whole bus". SocketCAN and
  J2534 carry both; an ELM327 answers `ECUIO_ERR_NOT_SUPPORTED`. Python: `Session.send_frame` and `Session.bus()`.
- **Recording.** Every raw request, discovery step and raw frame is recorded as the session's frames are; the header
  gains `declaration  <id>,<version>,<fingerprint>`.
- **ABI.** Every call, struct, state and flag above is appended; structs are sized with `static_assert` and grow
  through `flags` and `reserved`; Python reaches them through the generated `_ecuio.py`.
- **What the tests prove, sim and vcan only.** On the sim: a segmented request and reply each way, a `78` then the
  answer inside P2*, P2* taken from `50 03`, a held pair still in `10 03` past S3, `10 01` at close after a script
  raised, an undeclared SID and a denied prefix absent from the sim's stats, an override sent only under its
  consent, a `27` declaration refused at apply, a declared write refused at rpm, speed, low voltage or without its
  words, a `34` outside the map and a `10 02` to an unlisted module `denied`, discovery finding the gateway modules.
  On `vcan`: `isotp_fuzz.py` on `send_frame` and `bus()`, bus drops counted. Never seed and key sweeps or write
  fuzzing on a car (vcan only).

**Why:** The checks a research tool needs (a ceiling, a consented scope, a deny-list, a `10 01` at close, the write
gates) belong in core at the wire, where no front end or script can skip them, so a declared write is held as a
plan's is; what the tool does with the answers is its own. A declaration's fingerprint reuses the consent model the
person already knows. Refused: a raw ISO-TP socket handed to Python (no ceiling, no recording), seeds and keys from
the tool on a car (the attempt counter is core's), a declared write past any gate, the deny-list compiled in (a
make's knowledge made public), consent per tool id rather than per fingerprint, and discovery left to the CLI.

**Build order, one PR each:** (1) `request`, its answer and pair stats under the read-only ceiling, and Python's
`request`; (2) holds and `enter_session`; (3) the declaration, its fingerprint, record kind and consent lines,
`havne-cli plugins consent` for a declaration, the `27` refusal and the gates on declared writes; (4) the hazards
file kind and its check, with overrides; (5) discovery, the CLI moved onto it; (6) raw send and the bus queue on
SocketCAN and J2534, with `isotp_fuzz.py` ported.

## ADR-0090: The research library's wire: STmin, functional bursts, sweeps, replay and private bytes

**Status:** Proposed; nothing of it is built. Built, it amends ADR-0086 (its "Physical only" line, the answer, the
hazards check and the recording) and ADR-0040's sender.

**Context:** ADR-0086 gives a research tool a raw request, a consented ad-hoc conversation, holds, discovery, a
hazard deny-list in plugin data and raw CAN. Work toward a module's unlock on a bench needs what it leaves out: a
segmented request some modules drop when the first Consecutive Frame follows the Flow Control at once; the
functional suppressed burst a reference tool sends inside its conversation; a sweep that finds a responder on
whatever ID it answers, and a frame replay; each request's own timing in the recording; and values (a serial, a
calibration's bytes) kept out of a log that is shared. The net under it must hold with no make's plugin loaded.
Recovery from another tool's failed flash is ADR-0081's, its build behind the flash gates; nothing here unlocks
a module.

**Decision:**

- **STmin before the first CF.** Core's ISO-TP sender (`core/src/isotp.h`, on SocketCAN and `vcan`) waits the Flow
  Control's STmin before the first Consecutive Frame as before each later one, for every request it segments.
  ISO 15765-2 bounds the gap between CFs and lets a sender wait longer inside N_Cs, and a module that times its
  gap from the FC drops a CF sent at once. One sender, one rule, no flag. The sim's modules keep `fc=` as their
  own gap. On J2534 the adapter segments and core sets nothing; the answer says so
  (`ECUIO_RAW_ANSWER_ADAPTER_ISOTP`). An ELM327 refuses a request it would segment, as for ADR-0066's talk.
- **Functional suppressed requests.** `ECUIO_RAW_REQUEST_FUNCTIONAL`: `tx_id` `7DF` or `18DB33F1`, `rx_id` 0, a
  single frame, the sub-function's bit 7 set, or core refuses it before the wire. The answer is `ECUIO_RAW_SENT`
  with `reply_count`; a reply (an NRC sent despite the bit) is recorded, never judged. The functional ceiling
  (`core/src/raw_ceiling.h`, `static_assert`) is `10 81`/`82`/`83`, `3E 80`, `85 81`/`82`, `28 80`/`81`/`83`
  with a communication type, and `11 81`. Without a declaration only `3E 80` and `10 81` go; with one, what its
  `functional` key names. On a car `10 82`, `28`, `85` and `11 81` also pass every ADR-0066 write gate, as a
  plan's functional steps do. Nothing functional goes while a key window is open (ADR-0066).
- **Core undoes what the bus was told.** Core keeps the deepest session a functional `10` entered, each
  communication type `28` disabled and DTC setting turned off by `85 82`, and owns the functional `3E 80` while
  that session stands, as for a plan's burst. At close, after a script raised, and when a lost link comes back, it
  sends `28 80` for each type disabled, `85 81`, the functional `10 81`, then each held pair's physical `10 01`
  (ADR-0086), in that order, as a run's closing returns the modules beside. No script call turns it off.
- **A responder sweep.** `ECUIO_DISCOVER_ANY_REPLY` on `ecuio_discover_t`: for each request ID of the range core
  sends one single-frame `3E 00` and takes as the reply ID any ID whose single frame within P2 is `7E 00` or
  `7F 3E nn`, so a module answering off `tx + 8` is found (`ECUIO_FOUND_REPLY_NOT_PLUS_8`) and a periodic frame
  is never taken for one. One ask in flight, paced by answers, a silent ID costing one P2. Read only, so a car
  needs no declaration; a hazards entry may name IDs a sweep skips. It needs a transport that hears the bus
  (SocketCAN, J2534 with a pass filter); an ELM327 answers `ECUIO_ERR_NOT_SUPPORTED`.
- **Frame replay.** `ecuio_session_send_frames(session, const ecuio_timed_frame_t*, count, &id)` takes up to
  `ECUIO_SEND_FRAMES_MAX` (4096) frames, each with `offset_us` from the first, and sends them on the worker at
  their offsets; a late frame goes at once and is counted late, never dropped. Before the first goes, each passes
  `ecuio_session_send`'s checks (`can_send`, the diagnostic ranges refused on a car, the hazards), and a frame
  flagged `ECUIO_FRAME_FLAG_ACCESS_CUT` or `ECUIO_FRAME_FLAG_PRIVATE_CUT` (its bytes zeros) is refused: one
  refusal refuses the call. On a car a conversation is repeated through `request`, answer by answer, so a
  recorded key or erase never goes out unchecked. Python's `Session.replay(recording, ids=..., start=...,
  end=...)` builds the list through the recording reader.
- **Each request's timing in the recording.** Every raw request, functional request and discovery step writes one
  row to `requests.csv` (`id`, `host_us`, `first_us`, `final_us`, `tx`, `rx`, `flags`, `state`, `nrc`, `pending`,
  `sid`, `sub`, `request_length`, `reply_length`) on the frames file's host clock in microseconds: the first frame
  out, the first reply frame (a `78` included) and the final answer. The header row is the format's version, as
  `frames.csv`'s is. The answer carries `sent_us` and `first_us` beside `elapsed_us`. ADR-0042's refusal of a row
  per request stands for the rotation; a tool's requests go one at a time.
- **Private bytes reach the caller only.** A declaration's `private` key lists marks: an `id`, optional `pairs`,
  a byte prefix with a mask on the request or the reply (`"on"`), and `from`, the first private byte. Core zeroes
  those bytes in every file it writes (`frames.csv`, `requests.csv`, `events.log`, the request log, every export),
  sets `ECUIO_FRAME_FLAG_PRIVATE_CUT` and keeps the length, with no hash (a short value is found from its hash by
  trying). The whole bytes go to the answer, and to the bus queue where the declaration has `listen`; the tool
  picks their home, never a shared log. Marks add to core's own cuts (ADR-0066's `27`, a memory read's `63` and
  `76`) and to ADR-0054's scrub, and never lift one. A declaration that adds no service, functional request,
  `can_send`, `listen` or override applies without consent: it only narrows what is written. Any override needs
  consent, which shows the entry's words.
- **The net with no plugin loaded.** Core ships `data/hazards/iso14229.json` in ADR-0086's `hazards` format,
  loaded beside every plugin's: ISO 14229's own hazards whatever the make (`31 01 FF 00`, `3D`, `34` to `37`,
  `2E F1 90` to `F1 9F`, `11`, `28 01` to `03`, `85 82`, `10 02`, a functional `14`, `2F` with `03`). Its entry
  IDs are stable and never reused, and each lifts only by a declaration's override naming `iso14229` and the
  entry, its words shown at consent. It covers research traffic (raw, functional, frames, replays, discovery),
  never a plan's steps, which ADR-0066 and ADR-0072 hold. A make's entries stay in that make's private plugin.
- **No seed and key or security access sweep on a car.** On a link that wants consent, no declaration, override,
  plugin or build flag lets a tool send `27`: ADR-0086 refuses it at apply and the wire check refuses it again.
  The one `27` on a car is a key module's unlock under ADR-0066's counter and the person's word. Sweeps of
  levels, seeds or keys run on `mock://`, `replay://` and `vcan` only.
- **ABI**, all appended: `ECUIO_RAW_REQUEST_FUNCTIONAL`, `ECUIO_RAW_SENT`, `ECUIO_RAW_ANSWER_ADAPTER_ISOTP`,
  `ECUIO_DISCOVER_ANY_REPLY`, `ECUIO_FOUND_REPLY_NOT_PLUS_8`, `ECUIO_FRAME_FLAG_PRIVATE_CUT`,
  `ECUIO_SEND_FRAMES_MAX`; the answer's `sent_us`, `first_us` and `reply_count` from `reserved`;
  `ecuio_timed_frame_t` (`struct_size`, `offset_us`, an `ecuio_frame_t`, `reserved`) and
  `ecuio_session_send_frames`. `functional` and `private` join declaration format 1, which is unbuilt.
- **What the tests prove, sim and vcan only.** The sim gains `stmin_strict` (a module drops a message whose CF
  comes early, the first counted from its FC): a 20-byte request to a module asking 20 ms is answered, and under
  the mutant that sends the first CF at once it is dropped. The fake J2534 DLL's answer carries the adapter flag.
  On a two-module sim, `10 83`, `85 82` and `28 81 01` are undone in order at close, after a raise and after a
  link loss; a functional request with bit 7 clear and an `85 82` without its override are absent from the sim's
  log. A module answering off `tx + 8` is found and a periodic frame is not. A replay holding a diagnostic ID on a
  link that wants consent, or a cut frame, sends nothing. A `78` answer's row holds `first_us` at the `78`. A
  private `22 F18C` reply reaches the answer whole, and the recording folder and a PCAP export hold no byte of
  it. A declared `31` sends `31 01 0203` and `31 01 FF 00` is `denied`; a dry run's `10 02` is not checked
  against the file. A `27` declaration is refused on a link that wants consent, and so is a declaration holding
  only `private` marks and an override until its consent is given.

**Why:** Each piece sits at the wire for ADR-0086's reason: no script can skip it. A sender that waits STmin
first is never wrong, so one rule serves every door. Core owning a burst's undo keeps a raised script from
leaving the car's modules in a session with codes off, the fault a run's closing exists for. Refused: the
first-CF wait as a raw request's flag (a request's wire depending on its door); private bytes in a sidecar file
(one folder copied whole leaks it); replaying diagnostic IDs on a car (a recorded key or erase sent unpaced and
unchecked); a burst whose return is the script's; a sweep assuming `tx + 8` (it misses the modules it is for); a
net only from plugins (empty with none loaded); the ISO file compiled in (data a person reads, IDs stable); rows
in `latency.csv` (a rotation's histogram, not a request's times); any `27` sweep on a car.

**Build order, after ADR-0086's, one PR each:** (7) the first-CF wait and `stmin_strict`, at any time; (8)
functional requests and core's undo; (9) the ISO hazards file; (10) `requests.csv` and the answer's times; (11)
private marks; (12) the any-reply sweep; (13) `send_frames` and Python's `replay`.
