# Research decisions

What a security research tool may send through core and the checks core holds at the wire for it: raw
requests, consented declarations, discovery, raw CAN and the hazard deny-list.

## ADR-0086: Python as a library for security research tools

**Status:** Accepted (owner 2026-12-24); nothing of it is built. Built, it amends ADR-0053 ("What is bound"),
adds a consent record kind to ADR-0066 and lets a declaration's `3D` through ADR-0072's map.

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
