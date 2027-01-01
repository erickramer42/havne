# Core decisions

The Qt-free core, its C ABI, the callback and threading rules, how the bridge coalesces what the core delivers,
and how releases are numbered.

## ADR-0001: Qt-free core behind a stable C ABI

**Status:** Accepted.

**Context:** The product targets desktop and mobile and may get front ends that are not Qt (a native mobile
client, Flutter, scripting). Vehicle I/O, decoding and unit conversion must be correct and testable without a
GUI on every shipped compiler.

**Decision:**
- Core never links Qt. `core/` is plain C++17; CI builds it and its tests on a runner with no Qt, so a stray Qt
  include fails.
- UI layers receive final display values, never raw frames. Decoding, scaling and units live in core.
  Transports encode and never decode.
- The C ABI is the FFI boundary: opaque handles, flat `extern "C"` functions, POD structs. Enum values are
  append-only; structs carry `flags`/`reserved` so they can grow. Public headers compile as strict C
  (`tests/core/abi/test_c_abi.c` checks).
- Every public identifier carries the core's prefix: `ecuio_` functions and `_t` types, `ECUIO_` macros and enum
  values. The prefix names the domain (ECU I/O), not the product. The `ecuio/` include directory, `ecuio-core`,
  `ecuio-j2534-surrogate` and the `ECUIO_*` environment variables follow it.
- The product's name appears only where a user sees it (executable, window title, About, release archive name,
  settings organization, recordings folder, Android package id). Internal app names are neutral (QML module
  `App`, `SessionBridge`, `app_ui`, `app_*` CMake functions, `APP_*` definitions), so a later rename touches only
  the user-visible places. The core keeps `ecuio`.
- The bridge is exposed to QML as a singleton registered from C++ (`app/bridge/bridgesingleton.h`), so qmllint and the
  QML compiler see its properties.
- User data survives a rename: preferences are copied once on the desktop (old store left intact, copy only when
  the new store is empty); recordings stay where they are and the recent list and replay read both folders,
  newest first; Android, where a new package cannot read the old one's files, starts fresh.

**Why:** Any front end can sit on the same core and the Qt bridge is one consumer, not a privileged one; core
tests run headless under GCC, MSVC and AppleClang. A bare `QT_` prefix sits in Qt's macro namespace and
unprefixed names (`MOCK_`, `OBD2_`) collide in consumers' own code. A common word such as `ecu_` is the likeliest
clash with an embedder's automotive code and collides with an existing C utilities library. Moving user files
could fail halfway or meet a folder in use.

**Note (2026-12-16):** a rule the app and `havne-cli` share that reads a reply's bytes is core's, behind flat
functions: the refused signals (ADR-0051) are `ecuio_refused_signals`, `ecuio_refused_unlisted`,
`ecuio_drop_refused` and `ecuio_nrc_name` in `profile.h`, over a set and the reports the caller read (one
snapshot). Refused: a header-only table (public headers are C and hold no code) and a session getter.

## ADR-0002: Callback identity by `(callback, user_data)` pair, snapshot dispatch

**Status:** Accepted.

**Context:** Transports deliver frames on their own worker thread through registered callbacks. A callback may
register or unregister callbacks, itself included, from inside a dispatch.

**Decision:**
- A registration is identified by its `(callback, user_data)` pair. A duplicate pair succeeds and is
  deduplicated; unregister is idempotent.
- `ecuio_session_dispatch_callbacks` (internal) copies the callback list under the mutex, then invokes the copy
  with the mutex released.
- Callbacks run on the worker thread and must not block. They must never call `ecuio_session_close` or
  `ecuio_session_destroy`, because both join that worker.
- Close sets an atomic closed flag before teardown starts; detaching the transport joins the worker.
- A callback unregistered partway through a dispatch can still be invoked for the rest of that dispatch.
- A callback that must name itself is a named free function; a lambda has no identity it can reliably name.
- Thread-identity tests go through `ecuio_session_start` (the real worker); calling dispatch by hand proves
  nothing about the thread.

**Why:** Pair identity gives what opaque registration handles would, without per-caller bookkeeping. Dispatching
under the lock was refused because a re-registering callback would deadlock.

## ADR-0003: Backpressure bounds in-flight frames, not cumulative count

**Status:** Accepted.

**Context:** The bridge's `onFrame` runs on the transport worker and posts one queued lambda per frame to the GUI
thread. A gate on the lifetime frame count stopped delivery for good once the total passed its limit: the UI
froze while the drop counter climbed, and the model's ring eviction never ran.

**Decision:**
- The gate bounds in-flight lambdas (posted, not yet drained), `MaxInFlightFrames = 1000`. Each lambda decrements
  the count before it does any work.
- Memory is bounded separately: `FrameListModel` keeps a 10k-row ring and evicts the oldest rows.
- Drops are counted on the worker (an atomic) and reported to the GUI through at most one pending queued
  notification.
- Queued lambdas use the bridge as their context object, so lambdas pending at bridge destruction are dropped,
  not run against freed memory.
- The test seam `forceFrameCountForTesting` is test-only; app code never calls it.
  `BridgeTest.StreamingContinuesPastTenThousandFrames` is the liveness test.
- Every drop statistic gets a liveness test: a cumulative count mistaken for an in-flight count stays invisible
  until someone leaves the app running.

**Why:** At mock rate in-flight sits at 0-2 and drops rise only under a real backlog. One queued lambda per frame
remains; faster transports may need batching on the worker side.

## ADR-0005: Coalesce signal updates to 10 Hz; pull API for the strip chart

**Status:** Accepted.

**Context:** Notifying the GUI once per frame ties UI work to the bus rate (J2534 can reach about 500 Hz). The
strip chart is a QML `Canvas`, which paints outside any delegate context and cannot cheaply read history through
per-row model roles.

**Decision:**
- Decoded values go into a staging buffer that keeps, per signal, the window's newest value and its lowest and
  highest, each with its frame's time. A 100 ms `QTimer` (started on connect, stopped on disconnect) drains it
  into the model: one contiguous `dataChanged` and one `valuesUpdated` per non-empty batch. The model's work per
  tick grows with the profile, never with the bus rate.
- History samples carry session time (`timestamp_us / 1000`), not the draining tick's. The chart's x-axis is
  session time, so a replay at 10x shows ten seconds of recording each second.
- The history takes the distinct points among a window's newest, lowest and highest, in time order (one to three
  a window), so a short peak stays on the chart at its own time. The row shows the newest value; the Dashboard's
  gauges take the window's high and low (`windowHigh`, `windowLow`) for peak and low holds.
- `updateValues(values, timestampMs)` is the one-point form (each value is its window's low, high and newest);
  the bridge hands the model whole windows (`updateWindow`).
- A row's age, which dims stale values, counts from arrival on the GUI thread on the model's clock
  (`ecuio_clock_us`, which counts sleep, ADR-0033), not from sample time.
- The chart pulls its data: `chartData(windowMs, columns)` (`Q_INVOKABLE`) returns flattened
  `[ts, val, ts, val, ...]` per subscribed signal, oldest first. With columns it returns each of that many equal
  slices' lowest and highest in time order plus the newest sample (at most two points a pixel column); with no
  arguments it returns the whole ring. The Canvas repaints only on `valuesUpdated`.
- Live shows a window of 10, 30, 60 or 120 s (default 30), picked above the chart and kept between runs. Every
  trace covers that span before its newest sample and the time axis spans it whatever the history holds.
- The ring holds 2,400 samples per signal (room for 120 s of a signal at 20 Hz or less; a faster one keeps a
  shorter span). Unsubscribing freezes a signal's history; resubscribing shows the trace again.
- All series share one time axis; each series' values are scaled independently, since RPM and coolant
  temperature on one y-axis would flatten the smaller signals.
- Time ticks step 1, 2 or 5 s by the span, then 10, 15, 30, 60 s and on until each caption fits beside its
  neighbor and "now".
- Flattened arrays are easy to index wrongly (the paint code once read the newest value as the newest
  timestamp); `BridgeTest.ChartDataKeepsTheWindowAndEachSlicesExtremes` and the `QmlTest` chart cases pin it.

**Why:** GUI emissions no longer depend on the frame rate. Per-frame emission would scale UI cost with the bus.
A `HistoryRole` would cost one role lookup per row per repaint where one call does. A time-based ring of every
sample grows with the bus rate, which coalescing exists to stop; newest-only samples lose peaks between windows.

## ADR-0006: Frame ABI v0.3 and the session close/destroy split

**Status:** Accepted.

**Context:** The first `ecuio_frame_t` had an `is_extended` bool, assumed an 8-byte payload and hid padding.
J2534, CAN-FD and the message-ID gate need more. Separately, `ecuio_session_close` freed the session, which made
the closed-flag check on a second `close` a use-after-free.

**Decision:**
- `ecuio_frame_t` fields: `timestamp_us` (`uint64_t`, microseconds since session start), `arbitration_id`
  (`uint32_t`), `channel_id` (`uint16_t`, bus index only, never multiplexes an ID), `data_length` (`uint16_t`,
  bytes used in `data`), `data[ECUIO_FRAME_DATA_MAX]` (`uint8_t`, inline payload), `flags` (`uint32_t`,
  `ECUIO_FRAME_FLAG_*`: EXTENDED, REMOTE, FD, BITRATE_SWITCH, ERROR, TX_ECHO, TRUNCATED = 0x40), `reserved`
  (`uint32_t`, producers leave it zero). No hidden padding; `static_assert`s in `core.h` and `test_c_abi.c` pin
  size and offsets.
- `ECUIO_FRAME_DATA_MAX` is 4096, room for the longest ISO 15765-2 message on classic CAN (4095 bytes), so the
  struct is 4120 bytes with `flags` at 4112. A longer message is cut at the frame's end and carries
  `ECUIO_FRAME_FLAG_TRUNCATED`. Both J2534 read paths hand the transport the vendor's message whole
  (`ecuio_pt_rx_t`) and the transport builds the frame in one place (`frame_from_msg` in
  `j2534_transport.cpp`).
- Timestamps are session-relative. The J2534 transport takes the host's time since attach for the first frame
  and the vendor's deltas after, counts 32-bit wraps (71.6 min) from the host clock and falls back to it when the
  vendor clock steps (`core/src/transports/j2534_clock.h`).
- The session follows `FILE`/`free` discipline: `create` allocates and attaches the transport; `close` stops and
  detaches, and a second call returns `ECUIO_ERR_SESSION_CLOSED`; `destroy` frees the session, closing it first
  if needed.
- Copying a frame is a deep copy (inline payload); the bridge relies on it when moving frames across threads.
- Consumers read `flags & ECUIO_FRAME_FLAG_EXTENDED`, honor `data_length` and treat timestamps as
  session-relative.

**Why:** One layout carries J2534 and CAN-FD without growing again; the append-only `flags` covers the rest. The
cost of an inline 4 KB payload is a heavier copy per frame.

## ADR-0024: Decoding on the worker, a values callback delivers each frame's decoded signals

**Status:** Accepted. The recorder's side is amended by ADR-0049 (the worker feeds the recorder).

**Context:** The decode loop ran in the bridge on the GUI thread, so each front end would rewrite the match, the
decode calls and the staging, one value per signal per window survived (peaks dropped out of the chart), and a
frame dropped at the in-flight cap (ADR-0003) lost its values with its Log row. The cost is not CPU: matching
and decoding cost about 1.4 ns a def a frame, well inside the J2534 worker's 10 ms read slice.

**Decision:**
- Core decodes in the session's dispatch. `ecuio_session_dispatch_callbacks`, which every transport calls once
  per frame, decodes the frame against `session->active_signal_set` after the frame callbacks have run and
  delivers the result to the values callbacks. No transport changes. A session decodes only while a values
  callback is registered or the session records, so a raw session pays nothing.
- The session's set is fixed for its life (written once at create, read-only after). `uds-generic` holds every
  DID it was given from create, polled and scanned alike; a scan changes what the request engine asks, never the
  set. The create-time sizing below rests on this; a change that lets a set change after create must move that
  sizing with it.
- Each frame that matches at least one def produces one batch holding every value decoded, the frame's
  `timestamp_us` (session time) and `arbitration_id`. A frame matching nothing produces none. Core keeps no
  timer and no window: coalescing is the consumer's, because repaint rate is UI policy.
- `profile.h` holds `ecuio_value_t` (`signal_id`, `kind`, `flags` 0, `text_len`, `value`, `text`) and
  `ecuio_value_batch_t` (`timestamp_us`, `arbitration_id`, `count` of at least 1, `flags`, `reserved`,
  `values`), `ecuio_values_callback_t`, `ecuio_register_values_callback` and `ecuio_unregister_values_callback`.
  Each struct's one pointer comes last, so other offsets match on 32- and 64-bit builds; static asserts pin
  offsets and sizes (24 and 32 bytes at 8-byte pointers). A value is a def's decode that returned
  `ECUIO_DECODE_OK`; a failed decode is left out.
- Text values (`TEXT`, `HEX`) point into a scratch the session owns, valid until the callback returns. The
  scratch has `ECUIO_DECODE_TEXT_MAX` bytes per slot and each text value in a batch has its own slot, filled in
  def order from the first for every batch. The slot count, fixed at create, is the most text defs one frame can
  match: per `message_id`, the unkeyed text defs plus, over each mux key shape (`mux_offset`, `mux_length`), the
  largest group sharing one key; the maximum over the set's IDs. A set with no text defs has no scratch.
- The values callback's contract is the frame callback's (ADR-0002): worker thread, must not block, never close
  or destroy, may register or unregister reentrantly (a dispatch under way may call it once more after
  unregister returns, so `user_data` stays valid until close returns), identity by pair.
- Order: for each frame, every frame callback returns before any values callback receives that frame's batch,
  on the same thread. Lifetime: the batch, its values and their text are valid only during the call; a consumer
  copies what it keeps.
- Both callback lists live under the session's one callback mutex and share one snapshot helper: on the stack up
  to four entries, on the heap past that, the frame or batch dropped if that copy fails.
- Nothing allocates on the worker. The batch's value array (one entry per def) and the text scratch are
  allocated by `ecuio_session_create` once the set is known. `CoreTest.WorkersAllocateNothingPerFrame` and
  `J2534AdoptionTest.TheWorkerAllocatesNothingPerFrame` register a values callback so a per-frame allocation
  fails them.
- Create indexes the set by message ID and key shape (`core/src/signal/def_index.h`). A frame looks up its ID, reads
  its key once per shape, and only the defs found go through `ecuio_def_applies_to_frame` and the decode, in the
  set's order, so cost follows the values a frame carries, not the profile. Every def that matches decodes
  whether or not a view shows it.
- The bridge registers a values callback beside its frame callback. It runs on the worker, checks the same
  accept gate as `onFrame` (no value from a session being torn down reaches the next), and writes into staging
  preallocated at connect (two buffers of 16,384 samples and 256 KB of text, swapped by the 100 ms tick, a
  disconnect draining the window it ends) under a mutex. No queued call per value, so a value reaches the model
  whether or not its frame passed the in-flight cap. Past capacity in one window, samples are counted and the
  count goes to the activity log.
- The drain hands the model at most one entry per signal per tick (the window's envelope, ADR-0005).
  `handleFrameInternal` keeps the frame log, `frames.csv` and counters, not decode.
- The worker puts each frame and its values into the recorder's ring as one record (ADR-0049), so `signals.csv`
  does not come from the staging: staging feeds the model alone and past capacity costs Live samples, never the
  recording. Every value decoded is recorded, those of frames the bridge drops at its cap included, and a frame
  and its values are written or dropped together (a `drop` line in `events.log`).
- Units: the bridge converts on the way out (ADR-0022); core delivers values in the def's unit.
- The functions and structs are additive, so the change is `feat(core):`, not breaking.

**Why:** Dispatch is the one place every frame passes. Refused: decode in each transport's worker (a copy per
transport); core coalescing per window (puts a timer and a repaint policy in core and loses samples for a logger
or test); numeric values only (every front end keeps a text loop); a separate text callback (a second list and
contract for one kind of value); values on the frame's queued call (a dropped frame still takes its values); a
live comparison mode in the app (a test seam in the product). Values can outlive frames dropped at the cap, so
a recording's files can differ in the bridge's drop count only. **Note (2026-12-30):** a session decodes every frame while its set has a past step (ADR-0098), as for a recorder or a condition set, so a `total` never depends on who listens; the decoder keeps 32 bytes a call, empty at the session's start.

## ADR-0048: Semantic versioning from v0.4.0, with 1.0.0 the finished reader

**Status:** Accepted.

**Context:** Feature releases under PATCH bumps made the version say nothing about what changed. A version speaks
for four things: the app, the C ABI (core's public headers, checked by CI's `abi` job against the newest
release), `havne-cli`'s output (JSON lines with a `schema` number, ADR-0031) and the plugin formats.

**Decision:**
- Semantic versioning from v0.4.0.
- While 0.x, each feature release bumps MINOR; PATCH is for fixes and for follow-up work on its MINOR's theme
  (a feature finished, UI polished, documents completed). A MINOR may break the C ABI, but only on purpose: the
  break goes in `abi/suppressions.abignore` with its reason and in the CHANGELOG. A PATCH never breaks the C
  ABI, the CLI schema or a plugin format; it adds to them append-only, as a MINOR may. Work that needs a break
  makes that release the next MINOR.
- The CMake package keeps `SameMinorVersion` (`core/CMakeLists.txt`): `find_package(ecuio 0.4)` takes any 0.4.x
  and no other. A consumer that needs a call a PATCH added asks for that PATCH (`find_package(ecuio 0.7.1)`).
- 1.0.0 is the finished reader: the read side complete and hardened on Windows, Linux and Android (macOS and iOS
  as far as manageable). After 1.0, MINOR adds, PATCH fixes, and a break in the C ABI, the CLI schema or a
  plugin format is a MAJOR release; the CMake package moves to `SameMajorVersion`.
- 2.0 is the write path (security access, flashing): it changes what the product can do to a car.
- Alpha and beta are informal names, not version labels: alpha is the 0.x feature releases, beta the freeze
  after the last, run as fix releases before 1.0.0. No `-alpha` or `-beta` suffixes; a pre-release suffix is the
  release dry run's (`-rcN`).
- The ceiling is 0.99.99: the Android version code is major x 10000 + minor x 100 + patch
  (`app/CMakeLists.txt`), so MINOR and PATCH stay under 100. If 1.0's conditions wait on something outside the
  code (a signing certificate), the freeze runs on as fix releases of the last 0.x.
- The CLI `schema` and the C ABI version separately from the product: `schema` rises when a reader would break,
  and the ABI's promises are ADR-0001's. The product's version is the one a user sees.

**Why:** The numbers say where on the road a release is. Refused: PATCH bumps for features (nothing tells a fix
from a feature); `AnyNewerVersion` for the CMake package while 0.x (a 0.x MINOR may break the ABI, so the package
says what semver says, as Cargo's `^0.4` does); alpha and beta suffixes (they collide with `-rcN` and add
nothing the MINOR number doesn't). Every feature release asks a CMake consumer to re-request the new MINOR.

## ADR-0071: One multi-DID 0x22 read through the request engine, never a raw exchange

**Status:** Accepted.

**Context:** The car speed benchmark asks what one ReadDataByIdentifier carrying several DIDs costs on each
adapter. ISO 14229-1 lets one 0x22 name several DIDs; the module answers in one 62 that echoes each DID then its
record, in request order, leaves an unsupported DID out without a word, and refuses the whole with one code (13,
14, 22, 31, 33). No record says its length. `ecuio_session_send` and `_receive` are stubs, and a raw frame would
skip the engine's turn, pacing, hold and ISO-TP handling, map to nothing on an ELM327's text, and open every
service.

**Decision:**
- `ecuio_session_read_dids` asks one 0x22 of 1 to 6 DIDs on a channel; `ecuio_session_get_did_answer` gives its
  state, code, the raw reply and the time from the send to the end on the engine's clock. Any first byte but
  0x22, an even length, 0 or more than 6 DIDs are refused before anything is sent. The stubs stay.
- It rides the engine as a talk of its own kind (`dids`): the door holds it to 22 and 1 to 6 DIDs, it takes
  plain's turn, and its reply is matched on the service alone, since a dropped first DID changes the echo.
  Every requesting transport and the mock's engine ECU take it. An ELM327 sends single frames of 7 bytes, so
  it reads 3 DIDs at most (`TOO_LONG` past that), and a benchmark row through one tops out at 3.
- Core splits the 62: the split that keeps the most asked DIDs, each record at least a byte, a repeated DID
  kept every time or never; a tie is `AMBIGUOUS`, no split `UNMATCHED`. `havne-cli dids` prints the records,
  the DIDs left out, a refusal's code by name and the time.

**Why:** One narrow read keeps the reads-only rule by construction and measures what the engine really does.
Refused: building send and receive (no pacing, every service, per-transport framing); splitting in the UI (the CLI
and Python need it too).

**Note (2026-12-21), the car's answer:** through the VX in the default session, the test car's engine and transmission modules each took 2, 3, 4 and 6 DIDs in one 0x22 and answered one 62 with every DID echoed in order; an unsupported DID among three was passed over without a word and the rest still matched; nothing was refused. From the send to the end, the engine module took 2.0-6.9 ms for 2 DIDs, 10.8-12.9 for 3, 19.4-20.4 for 4 and 24.9 for 6; the transmission module 9.3-10.6, 9.6-9.8, 14.6-18.7 and 27.5-27.8. So a rotation that asks several DIDs a request may ask up to 6 a module through J2534 on these modules (3 through an ELM327), and must match each echo against the DIDs asked.
